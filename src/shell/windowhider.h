// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QObject>

#include <functional>

class QQuickWindow;

namespace krema
{

/**
 * Hides a Qt Quick window that is shown again later, between two frames.
 *
 * QWindow::hide() does not wait for the render thread: its commit can fall
 * between the attach and the commit of a frame. The compositor never sees that
 * buffer and never releases it. The surface outlives hide(), so the losses add
 * up, and after four of them rendering blocks for good, with the GUI thread.
 *
 * The render thread can itself wait for the compositor, so the GUI thread does
 * not wait for it: the window stays visible until the frame is out. It starts
 * no other one meanwhile.
 *
 * It also keeps the window from drawing on its next surface too early, because
 * of an event that was meant for the last one.
 */
class WindowHider : public QObject
{
    Q_OBJECT

public:
    /// Owned by @p window.
    explicit WindowHider(QQuickWindow *window);

    /// Hide the window as soon as no frame is in flight, then call @p hidden.
    /// Replaces a pending hide. Immediate if the window does not render.
    void hide(std::function<void()> hidden = {});

    /// Keep the window visible after all. Its callback is not called.
    void cancel();

    [[nodiscard]] bool isPending() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void waitForRenderThread();
    void finish();

    QQuickWindow *m_window;
    std::function<void()> m_hidden;
    bool m_pending = false;
    bool m_newFrame = false; // started since the render thread was asked
    bool m_heldFrame = false; // an update request was held back
    int m_request = 0;
};

} // namespace krema
