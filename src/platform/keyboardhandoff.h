// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QObject>
#include <QWindow>

struct wl_array;
struct wl_keyboard;
struct wl_surface;

namespace krema
{

/**
 * Moves the keyboard focus to a window without losing what is typed meanwhile.
 *
 * QtWayland moves its focus one round trip after wl_keyboard.enter and enables
 * text input on the surface only then. On a busy machine keys arrive before
 * that: Qt drops them, and an input method does not see them, so Hangul would
 * come out as Latin letters. This enables text input before the window has the
 * focus, and moves Qt's focus together with the compositor's.
 */
class KeyboardHandoff : public QObject
{
    Q_OBJECT

public:
    /// @p window was just shown. It asks for the keyboard itself.
    explicit KeyboardHandoff(QWindow *window);
    ~KeyboardHandoff() override;

    /// The window has the focus, but QtWayland still discards what an input
    /// method sends, until the compositor has confirmed the new text field.
    [[nodiscard]] bool isSettling() const;

private:
    void enter(wl_surface *surface);
    void release();

    QWindow *m_window;
    wl_keyboard *m_keyboard = nullptr;
    bool m_settling = false;
};

} // namespace krema
