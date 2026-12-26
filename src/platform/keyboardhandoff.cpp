// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "keyboardhandoff.h"

#include "waylanddockplatform.h"

#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwaylandtextinputinterface_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <QGuiApplication>
#include <qpa/qwindowsysteminterface.h>

#include <unistd.h>

namespace krema
{

namespace
{

QtWaylandClient::QWaylandWindow *waylandWindow(QWindow *window)
{
    return dynamic_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
}

} // namespace

KeyboardHandoff::KeyboardHandoff(QWindow *window)
    : m_window(window)
{
    const auto *application = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    const auto *platformWindow = waylandWindow(window);
    if (!application || !application->seat() || !platformWindow) {
        return;
    }

    // Not with an input method module of Qt, which takes the keys itself.
    auto *display = platformWindow->display();
    if (display->isWaylandInputContextRequested() && display->defaultInputDevice()) {
        if (auto *textInput = display->defaultInputDevice()->textInput()) {
            textInput->enableSurface(waylandWindow(window)->wlSurface());
        }
    }

    // A second wl_keyboard of the same seat: the compositor sends it the same
    // events, and QtWayland does not tell when its own one is entered.
    static constexpr wl_keyboard_listener listener = {
        .keymap =
            [](void *, wl_keyboard *, uint32_t, int32_t fd, uint32_t) {
                ::close(fd);
            },
        .enter =
            [](void *data, wl_keyboard *, uint32_t, wl_surface *surface, wl_array *) {
                static_cast<KeyboardHandoff *>(data)->enter(surface);
            },
        .leave = [](void *, wl_keyboard *, uint32_t, wl_surface *) { },
        .key = [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t) { },
        .modifiers = [](void *, wl_keyboard *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) { },
        .repeat_info = [](void *, wl_keyboard *, int32_t, int32_t) { },
    };
    m_keyboard = wl_seat_get_keyboard(application->seat());
    wl_keyboard_add_listener(m_keyboard, &listener, this);
}

KeyboardHandoff::~KeyboardHandoff()
{
    release();
}

bool KeyboardHandoff::isSettling() const
{
    return m_settling;
}

void KeyboardHandoff::enter(wl_surface *surface)
{
    const auto *platformWindow = waylandWindow(m_window);
    if (!surface || !platformWindow || platformWindow->wlSurface() != surface) {
        return; // still the window that had the focus
    }
    m_settling = true;
    afterCompositorCaughtUp(this, [this]() {
        m_settling = false;
        release();
    });
    QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(m_window);
}

void KeyboardHandoff::release()
{
    if (!m_keyboard) {
        return;
    }
    if (wl_keyboard_get_version(m_keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
        wl_keyboard_release(m_keyboard);
    } else {
        wl_keyboard_destroy(m_keyboard);
    }
    m_keyboard = nullptr;
}

} // namespace krema
