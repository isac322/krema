// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "waylanddragoffer.h"

#include <QtWaylandClient/private/qwaylanddatadevice_p.h>
#include <QtWaylandClient/private/qwaylanddataoffer_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSet>
#include <QWindow>

#include <array>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <wayland-client.h>

namespace krema::dragoffer
{

namespace
{

using QtWaylandClient::QWaylandDataDevice;
using QtWaylandClient::QWaylandDataOffer;

// QWaylandDataDevice::dragOffer() is not exported. Naming a private member in
// an explicit instantiation is allowed, and a renamed member fails to compile.
template<auto Member>
struct Reveal {
    friend auto &dragOfferOf(QWaylandDataDevice &device)
    {
        return device.*Member;
    }
};
auto &dragOfferOf(QWaylandDataDevice &device);
template struct Reveal<&QWaylandDataDevice::m_dragOffer>;

QWaylandDataDevice *currentDevice(QWindow *window)
{
    if (!window || !window->handle() || !QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        return nullptr;
    }
    auto *seat = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display()->currentInputDevice();
    return seat ? seat->dataDevice() : nullptr;
}

QWaylandDataOffer *currentOffer(QWindow *window)
{
    QWaylandDataDevice *device = currentDevice(window);
    return device ? dragOfferOf(*device).get() : nullptr;
}

} // namespace

void limitToCopy(QWindow *window)
{
    QWaylandDataOffer *offer = currentOffer(window);
    if (!offer || !offer->supportedActions().testFlag(Qt::MoveAction)) {
        return;
    }
    // Replay the source_actions event without Move through Qt's own listener.
    auto *proxy = reinterpret_cast<wl_proxy *>(offer->object());
    const auto *listener = static_cast<const wl_data_offer_listener *>(wl_proxy_get_listener(proxy));
    const uint32_t actions =
        offer->supportedActions().testFlag(Qt::CopyAction) ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    listener->source_actions(wl_proxy_get_user_data(proxy), offer->object(), actions);
}

void repeatMotion(QWindow *window, const QPoint &position)
{
    if (!currentOffer(window)) {
        return;
    }
    QWaylandDataDevice *device = currentDevice(window);
    auto *proxy = reinterpret_cast<wl_proxy *>(device->object());
    const auto *listener = static_cast<const wl_data_device_listener *>(wl_proxy_get_listener(proxy));
    listener->motion(wl_proxy_get_user_data(proxy), device->object(), 0, wl_fixed_from_int(position.x()), wl_fixed_from_int(position.y()));
}

void refuse(QWindow *window)
{
    if (QWaylandDataOffer *offer = currentOffer(window)) {
        // KWin ignores the serial; a null type means "not accepted".
        offer->accept(0, QString());
    }
}

QList<QUrl> portalFiles(const QString &key)
{
    if (key.isEmpty()) {
        return {};
    }
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Documents"),
                                                  QStringLiteral("/org/freedesktop/portal/documents"),
                                                  QStringLiteral("org.freedesktop.portal.FileTransfer"),
                                                  QStringLiteral("RetrieveFiles"));
    message.setArguments({key, QVariantMap()});
    // The source has just used the portal, so it is running and answers at once.
    const QDBusReply<QStringList> reply = QDBusConnection::sessionBus().call(message, QDBus::Block, 1000);
    QList<QUrl> files;
    for (const QString &path : reply.value()) {
        files.append(QUrl::fromLocalFile(path));
    }
    return files;
}

QByteArray uriList(QWindow *window)
{
    QWaylandDataOffer *offer = currentOffer(window);
    int pipe[2];
    if (!offer || ::pipe2(pipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        return {};
    }
    offer->startReceiving(QStringLiteral("text/uri-list"), pipe[1]);
    ::close(pipe[1]);
    wl_display_flush(static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display()->wl_display());

    QByteArray data;
    std::array<char, 4096> buffer;
    QDeadlineTimer deadline(1000);
    bool complete = false;
    pollfd readable{pipe[0], POLLIN, 0};
    while (::poll(&readable, 1, static_cast<int>(deadline.remainingTime())) > 0) {
        const ssize_t size = ::read(pipe[0], buffer.data(), buffer.size());
        if (size <= 0) {
            complete = size == 0;
            break;
        }
        data.append(buffer.data(), size);
    }
    ::close(pipe[0]);
    // Part of a list is no list.
    return complete ? data : QByteArray();
}

bool namesFiles(const QByteArray &uriList, const QList<QUrl> &files)
{
    // The canonical directory, but the name as it is.
    const auto location = [](const QUrl &url) {
        const QFileInfo file(url.path());
        return QString(file.canonicalPath() + QLatin1Char('/') + file.fileName());
    };
    QSet<QString> listed;
    for (const QByteArray &line : uriList.split('\n')) {
        const QByteArray uri = line.trimmed();
        if (uri.isEmpty() || uri.startsWith('#')) {
            continue;
        }
        const QUrl url = QUrl::fromEncoded(uri).adjusted(QUrl::StripTrailingSlash);
        if (!url.isLocalFile()) {
            return false;
        }
        listed.insert(location(url));
    }
    QSet<QString> found;
    for (const QUrl &file : files) {
        found.insert(location(file));
    }
    return !found.isEmpty() && found == listed;
}

} // namespace krema::dragoffer
