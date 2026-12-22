// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "waylanddragoffer.h"

#include <QtWaylandClient/private/qwaylanddatadevice_p.h>
#include <QtWaylandClient/private/qwaylanddataoffer_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <QGuiApplication>
#include <QWindow>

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

QWaylandDataOffer *currentOffer(QWindow *window)
{
    if (!window || !window->handle() || !QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
        return nullptr;
    }
    auto *seat = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display()->currentInputDevice();
    QWaylandDataDevice *device = seat ? seat->dataDevice() : nullptr;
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

void refuse(QWindow *window)
{
    if (QWaylandDataOffer *offer = currentOffer(window)) {
        // KWin ignores the serial; a null type means "not accepted".
        offer->accept(0, QString());
    }
}

} // namespace krema::dragoffer
