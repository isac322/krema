// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dragfiles.h"

#include "utils/offthread.h"

#include <QtWaylandClient/private/qwaylanddatadevice_p.h>
#include <QtWaylandClient/private/qwaylanddataoffer_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMimeData>
#include <QSocketNotifier>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcDragFiles, "krema.platform.dragfiles", QtInfoMsg)

namespace krema
{

namespace
{

using QtWaylandClient::QWaylandDataDevice;
using QtWaylandClient::QWaylandDataOffer;

const QString UriList = QStringLiteral("text/uri-list");
const QString PortalKey = QStringLiteral("application/vnd.portal.filetransfer");
constexpr int MaxSize = 16 * 1024 * 1024;
constexpr std::chrono::milliseconds Timeout{3000};
constexpr std::chrono::minutes HoverTimeout{1}; // release() still allows only Timeout
constexpr std::chrono::milliseconds PortalWait{250}; // for the key and the portal; about 1 ms in practice
constexpr int MaxKeySize = 4096;

// QWaylandDataDevice::dragOffer() is not exported, and the rest is private. An
// explicit instantiation may name a private member, and a renamed one fails to
// compile.
template<typename Tag, typename Object, auto Member>
struct Reveal {
    friend auto &reveal(Tag, Object &object)
    {
        return object.*Member;
    }
};
struct DragOffer { };
struct EnterSerial { };
struct SupportedActions { };
auto &reveal(DragOffer, QWaylandDataDevice &device);
auto &reveal(EnterSerial, QWaylandDataDevice &device);
auto &reveal(SupportedActions, QWaylandDataOffer &offer);
template struct Reveal<DragOffer, QWaylandDataDevice, &QWaylandDataDevice::m_dragOffer>;
template struct Reveal<EnterSerial, QWaylandDataDevice, &QWaylandDataDevice::m_enterSerial>;
template struct Reveal<SupportedActions, QWaylandDataOffer, &QWaylandDataOffer::m_supportedActions>;

/// The seats that drag something over this application.
QList<QWaylandDataDevice *> draggingDevices(QWindow *window)
{
    QList<QWaylandDataDevice *> devices;
    if (window && window->handle() && QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        const auto seats = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display()->inputDevices();
        for (const auto *seat : seats) {
            if (QWaylandDataDevice *device = seat->dataDevice(); device && reveal(DragOffer{}, *device)) {
                devices.append(device);
            }
        }
    }
    return devices;
}

QWaylandDataOffer *currentOffer(QWindow *window)
{
    if (!window || !window->handle() || !QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        return nullptr;
    }
    const QList<QtWaylandClient::QWaylandInputDevice *> seats = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display()->inputDevices();
    QWaylandDataDevice *device = seats.size() == 1 ? seats.first()->dataDevice() : nullptr;
    return device ? reveal(DragOffer{}, *device).get() : nullptr;
}

/// The directory resolved, the name kept as it is.
QString entryPath(const QString &path)
{
    const QFileInfo info(path);
    const QString directory = info.canonicalPath();
    return directory.isEmpty() ? QString() : directory + QLatin1Char('/') + info.fileName();
}

} // namespace

DragFiles::DragFiles(QWindow *window, QObject *parent)
    : QObject(parent)
    , m_window(window)
{
    if (QWaylandDataOffer *offer = currentOffer(window)) {
        m_hasOffer = true;
        m_hasPortal = offer->mimeData()->hasFormat(PortalKey);
        std::array<int, 2> pipe{};
        if (m_hasPortal && ::pipe2(pipe.data(), O_CLOEXEC) == 0) {
            offer->startReceiving(PortalKey, pipe[1]);
            ::close(pipe[1]);
            m_keyPipe = pipe[0];
        }
    }
    receive(UriList, [this](const QByteArray &data) {
        m_urls = parseUriList(data);
        m_listRead = true;
        ++m_reading;
        const auto identify = [urls = m_urls]() {
            QList<std::optional<Identity>> identities;
            std::ranges::transform(urls, std::back_inserter(identities), &DragFiles::identity);
            return identities;
        };
        offThread(this, HoverTimeout, identify, [this](const std::optional<QList<std::optional<Identity>>> &identities) {
            m_identities = identities.value_or(QList<std::optional<Identity>>());
            --m_reading;
            if (m_released) {
                check();
            }
        });
        Q_EMIT urlsChanged();
    });
}

void DragFiles::withholdMove(QWindow *window)
{
    for (QWaylandDataDevice *device : draggingDevices(window)) {
        reveal(SupportedActions{}, *reveal(DragOffer{}, *device)) &= ~Qt::DropActions(Qt::MoveAction);
    }
}

void DragFiles::acceptCopy(QWindow *window)
{
    for (QWaylandDataDevice *device : draggingDevices(window)) {
        QWaylandDataOffer *offer = reveal(DragOffer{}, *device).get();
        if (offer->version() >= WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION) {
            offer->set_actions(WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
        }
        offer->accept(reveal(EnterSerial{}, *device), offer->firstFormat());
    }
}

DragFiles::~DragFiles()
{
    if (m_keyPipe >= 0) {
        ::close(m_keyPipe);
    }
}

bool DragFiles::pending() const
{
    return !m_listRead;
}

QList<QUrl> DragFiles::urls() const
{
    return m_urls;
}

void DragFiles::receive(const QString &mimeType, std::function<void(const QByteArray &)> done)
{
    ++m_reading;
    const auto end = [this, done = std::move(done)](const QByteArray &data) {
        done(data);
        --m_reading;
        if (m_released) {
            check();
        }
    };
    QWaylandDataOffer *offer = currentOffer(m_window);
    std::array<int, 2> pipe{};
    if (!offer || ::pipe2(pipe.data(), O_CLOEXEC) != 0) {
        QTimer::singleShot(0, this, [end]() {
            end({});
        });
        return;
    }
    // Only this end: the source may not expect a pipe that refuses data.
    ::fcntl(pipe[0], F_SETFL, O_NONBLOCK);
    offer->startReceiving(mimeType, pipe[1]);
    ::close(pipe[1]);

    auto *notifier = new QSocketNotifier(pipe[0], QSocketNotifier::Read, this);
    connect(notifier, &QObject::destroyed, [fd = pipe[0]]() {
        ::close(fd);
    });
    m_listPipe = pipe[0];
    m_readList = [this, notifier, end, data = QByteArray()]() mutable {
        std::array<char, 16384> buffer;
        ssize_t size = 0;
        while ((size = ::read(notifier->socket(), buffer.data(), buffer.size())) > 0 && data.size() < MaxSize) {
            data.append(buffer.data(), size);
        }
        if (size < 0 && (errno == EAGAIN || errno == EINTR)) {
            return;
        }
        m_listPipe = -1;
        notifier->setEnabled(false);
        notifier->deleteLater();
        end(size == 0 ? data : QByteArray()); // part of a list is no list
    };
    connect(notifier, &QSocketNotifier::activated, this, [this]() {
        m_readList();
    });
}

QList<QUrl> DragFiles::awaitUrls()
{
    const QDeadlineTimer deadline(PortalWait);
    while (m_listPipe >= 0) {
        pollfd source{.fd = m_listPipe, .events = POLLIN, .revents = 0};
        const int ready = ::poll(&source, 1, int(deadline.remainingTime()));
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready <= 0) {
            break;
        }
        m_readList();
    }
    return m_urls;
}

bool DragFiles::release()
{
    if (m_released) {
        return false;
    }
    m_released = true;
    if (!m_hasOffer || (m_listRead && m_urls.isEmpty()) || (m_hasPortal && !redeemKey())) {
        finish(false);
        return false;
    }
    QTimer::singleShot(Timeout, this, [this]() {
        finish(false);
    });
    check();
    return true;
}

void DragFiles::discard()
{
    if (!m_released) {
        deleteLater();
    }
}

bool DragFiles::redeemKey()
{
    const QDeadlineTimer deadline(PortalWait);
    const QByteArray key = readKey(m_keyPipe, deadline);
    if (key.isEmpty()) {
        qCWarning(lcDragFiles) << "The source did not send its transfer key";
        return false;
    }
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Documents"),
                                                  QStringLiteral("/org/freedesktop/portal/documents"),
                                                  QStringLiteral("org.freedesktop.portal.FileTransfer"),
                                                  QStringLiteral("RetrieveFiles"));
    message.setArguments({QString::fromUtf8(key), QVariantMap()});
    const int remaining = std::max<int>(1, int(deadline.remainingTime()));
    const QDBusReply<QStringList> reply = QDBusConnection::sessionBus().call(message, QDBus::Block, remaining);
    if (!reply.isValid()) {
        qCWarning(lcDragFiles) << "The document portal did not name the files:" << reply.error().message();
        return false;
    }
    m_granted = reply.value();
    return true;
}

QByteArray DragFiles::readKey(int pipe, const QDeadlineTimer &deadline)
{
    QByteArray key;
    pollfd source{.fd = pipe, .events = POLLIN, .revents = 0};
    while (pipe >= 0 && key.size() <= MaxKeySize) {
        const int ready = ::poll(&source, 1, int(deadline.remainingTime()));
        if (ready < 0 && errno == EINTR) {
            continue;
        }
        if (ready <= 0) {
            break;
        }
        std::array<char, 512> buffer;
        const ssize_t size = ::read(pipe, buffer.data(), buffer.size());
        if (size == 0) {
            return key;
        }
        if (size < 0) {
            break;
        }
        key.append(buffer.data(), size);
    }
    return {};
}

void DragFiles::check()
{
    if (m_reading == 0 && !m_finished) {
        verify();
    }
}

void DragFiles::verify()
{
    const auto isUnchanged = [urls = m_urls, identities = m_identities, granted = m_granted]() {
        // The identities last: the shorter the gap before the caller acts.
        return (!granted || matches(urls, *granted)) && std::ranges::equal(urls, identities, [](const QUrl &url, const std::optional<Identity> &before) {
                   return !url.isLocalFile() || (before && before == identity(url));
               });
    };
    offThread(this, Timeout, isUnchanged, [this](const std::optional<bool> &unchanged) {
        finish(unchanged.value_or(false));
    });
}

void DragFiles::finish(bool valid)
{
    if (m_finished) {
        return; // too late
    }
    m_finished = true;
    if (!valid) {
        qCWarning(lcDragFiles) << "Drop refused: its files could not be verified";
    }
    disconnect(this, &DragFiles::urlsChanged, nullptr, nullptr);
    Q_EMIT released(valid ? m_urls : QList<QUrl>());
    deleteLater();
}

QList<QUrl> DragFiles::parseUriList(const QByteArray &data)
{
    QList<QUrl> urls;
    const QByteArrayView list(data);
    int lines = 0;
    for (qsizetype start = 0, end = 0; start < list.size(); start = end + 1) {
        end = list.indexOf('\n', start);
        if (end < 0) {
            end = list.size();
        }
        if (++lines > 2 * MaxEntries) {
            return {};
        }
        const QByteArrayView uri = list.sliced(start, end - start).trimmed();
        if (uri.isEmpty() || uri.startsWith('#')) {
            continue;
        }
        // "link/" would mean the directory behind the link.
        const QUrl url = urls.size() < MaxEntries ? QUrl::fromEncoded(uri).adjusted(QUrl::StripTrailingSlash) : QUrl();
        if (!url.isValid() || url.isRelative()) {
            return {};
        }
        urls.append(url);
    }
    return urls;
}

bool DragFiles::matches(const QList<QUrl> &listed, const QStringList &granted)
{
    return std::equal(listed.cbegin(), listed.cend(), granted.cbegin(), granted.cend(), [](const QUrl &url, const QString &grantedPath) {
        if (!url.isLocalFile()) {
            return false;
        }
        const QString path = url.toLocalFile();
        const QString entry = entryPath(path);
        if (!entry.isEmpty() && entry == entryPath(grantedPath)) {
            return true;
        }
        const QFileInfo info(path);
        const QString target = info.canonicalFilePath();
        return info.isSymLink() && !target.isEmpty() && target == QFileInfo(grantedPath).canonicalFilePath();
    });
}

std::optional<DragFiles::Identity> DragFiles::identity(const QUrl &url)
{
    struct statx info{};
    if (!url.isLocalFile() || ::statx(AT_FDCWD, QFile::encodeName(url.toLocalFile()).constData(), AT_SYMLINK_NOFOLLOW, STATX_INO | STATX_BTIME, &info) != 0) {
        return std::nullopt;
    }
    return Identity{.device = (quint64(info.stx_dev_major) << 32) | info.stx_dev_minor,
                    .inode = info.stx_ino,
                    .created = qint64(info.stx_btime.tv_sec) * 1'000'000'000 + info.stx_btime.tv_nsec};
}

} // namespace krema
