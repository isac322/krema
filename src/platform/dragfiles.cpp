// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dragfiles.h"

#include <QtWaylandClient/private/qwaylanddatadevice_p.h>
#include <QtWaylandClient/private/qwaylanddataoffer_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMimeData>
#include <QSocketNotifier>
#include <QTimer>
#include <QWindow>

#include <array>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcDragFiles, "krema.platform.dragfiles")

namespace krema
{

namespace
{

using QtWaylandClient::QWaylandDataDevice;
using QtWaylandClient::QWaylandDataOffer;

const QString UriList = QStringLiteral("text/uri-list");
const QString PortalKey = QStringLiteral("application/vnd.portal.filetransfer");
constexpr int MaxSize = 16 * 1024 * 1024;
constexpr int TimeoutMs = 3000;

// QWaylandDataDevice::dragOffer() is not exported. An explicit instantiation
// may name a private member, and a renamed one fails to compile.
template<auto Member>
struct Reveal {
    friend auto &dragOfferOf(QWaylandDataDevice &device)
    {
        return device.*Member;
    }
};
auto &dragOfferOf(QWaylandDataDevice &device);
template struct Reveal<&QWaylandDataDevice::m_dragOffer>;

QWaylandDataOffer *currentOffer(QWindow *window)
{
    if (!window || !window->handle() || !QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        return nullptr;
    }
    auto *seat = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display()->currentInputDevice();
    QWaylandDataDevice *device = seat ? seat->dataDevice() : nullptr;
    return device ? dragOfferOf(*device).get() : nullptr;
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
        m_hasPortal = offer->mimeData()->hasFormat(PortalKey);
    }
    receive(UriList, [this](const QByteArray &data) {
        m_urls = parseUriList(data);
        for (const QUrl &url : std::as_const(m_urls)) {
            m_identities.append(identity(url));
        }
        m_listRead = true;
        Q_EMIT urlsChanged();
    });
    if (m_hasPortal) {
        receive(PortalKey, [this](const QByteArray &data) {
            m_key = data;
        });
    }
}

DragFiles::~DragFiles() = default;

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
    connect(notifier, &QSocketNotifier::activated, this, [notifier, end, data = QByteArray()]() mutable {
        std::array<char, 16384> buffer;
        ssize_t size = 0;
        while ((size = ::read(notifier->socket(), buffer.data(), buffer.size())) > 0 && data.size() < MaxSize) {
            data.append(buffer.data(), size);
        }
        if (size < 0 && (errno == EAGAIN || errno == EINTR)) {
            return;
        }
        notifier->setEnabled(false);
        notifier->deleteLater();
        end(size == 0 ? data : QByteArray()); // part of a list is no list
    });
}

void DragFiles::release()
{
    if (m_released) {
        return;
    }
    m_released = true;
    QTimer::singleShot(TimeoutMs, this, [this]() {
        finish(false);
    });
    check();
}

void DragFiles::discard()
{
    if (!m_released) {
        deleteLater();
    }
}

void DragFiles::check()
{
    if (m_reading > 0) {
        return;
    }
    if (!m_hasPortal || m_urls.isEmpty()) {
        finish(true);
        return;
    }
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Documents"),
                                                  QStringLiteral("/org/freedesktop/portal/documents"),
                                                  QStringLiteral("org.freedesktop.portal.FileTransfer"),
                                                  QStringLiteral("RetrieveFiles"));
    message.setArguments({QString::fromUtf8(m_key), QVariantMap()});
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, TimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        const QDBusPendingReply<QStringList> reply = *watcher;
        finish(!reply.isError() && matches(m_urls, reply.value()));
    });
}

void DragFiles::finish(bool valid)
{
    // Also refuse files that were replaced since the drag came in.
    for (qsizetype i = 0; valid && i < m_urls.size(); ++i) {
        valid = !m_urls.at(i).isLocalFile() || (m_identities.at(i) && m_identities.at(i) == identity(m_urls.at(i)));
    }
    if (!valid) {
        qCWarning(lcDragFiles) << "Drop refused: its files could not be verified";
    }
    disconnect(this, &DragFiles::urlsChanged, nullptr, nullptr);
    Q_EMIT released(valid ? m_urls : QList<QUrl>());
    disconnect(this, &DragFiles::released, nullptr, nullptr); // once
    deleteLater();
}

QList<QUrl> DragFiles::parseUriList(const QByteArray &data)
{
    QList<QUrl> urls;
    const QList<QByteArray> lines = data.split('\n');
    for (const QByteArray &line : lines) {
        const QByteArray uri = line.trimmed();
        if (uri.isEmpty() || uri.startsWith('#')) {
            continue;
        }
        // "link/" would mean the directory behind the link.
        const QUrl url = QUrl::fromEncoded(uri).adjusted(QUrl::StripTrailingSlash);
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
