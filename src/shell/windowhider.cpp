// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "windowhider.h"

#include <QCoreApplication>
#include <QEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QRunnable>
#include <qpa/qplatformwindow.h>

#include <utility>

namespace krema
{

namespace
{
/// Calls back on the GUI thread when it is destroyed: after it ran between two
/// frames, or when Qt drops it because the window no longer renders.
class IdleJob : public QRunnable
{
public:
    explicit IdleJob(std::function<void()> idle)
        : m_idle(std::move(idle))
    {
    }

    ~IdleJob() override
    {
        QMetaObject::invokeMethod(QCoreApplication::instance(), std::move(m_idle), Qt::QueuedConnection);
    }

    void run() override
    {
    }

private:
    std::function<void()> m_idle;
};
}

WindowHider::WindowHider(QQuickWindow *window)
    : QObject(window)
    , m_window(window)
{
    window->installEventFilter(this);
    // Emitted on the GUI thread right before it hands a frame to the render
    // thread. An expose event starts one without an update request.
    connect(window, &QQuickWindow::afterAnimating, this, [this]() {
        m_newFrame = true;
    });
}

void WindowHider::hide(std::function<void()> hidden)
{
    m_hidden = std::move(hidden);
    m_pending = true;
    if (m_window->isExposed()) {
        waitForRenderThread();
    } else {
        finish();
    }
}

void WindowHider::cancel()
{
    m_pending = false;
    m_hidden = nullptr;
    if (std::exchange(m_heldFrame, false)) {
        m_window->update();
    }
}

bool WindowHider::isPending() const
{
    return m_pending;
}

bool WindowHider::eventFilter(QObject *watched, QEvent *event)
{
    if (m_pending && watched == m_window && event->type() == QEvent::UpdateRequest) {
        m_heldFrame = true;
        return true;
    }
    // Qt queues expose events. One of the surface before a hide can arrive after
    // the next show(), and Qt Quick would draw before the compositor has
    // configured the new surface, which is a fatal protocol error. The new
    // surface gets an expose event of its own.
    if (watched == m_window && event->type() == QEvent::Expose && m_window->isExposed() && m_window->handle() && !m_window->handle()->isExposed()) {
        return true;
    }
    return QObject::eventFilter(watched, event);
}

void WindowHider::waitForRenderThread()
{
    m_newFrame = false;
    auto idle = [self = QPointer(this), request = ++m_request]() {
        if (!self || !self->m_pending || request != self->m_request) {
            return;
        }
        if (self->m_newFrame) {
            self->waitForRenderThread();
        } else {
            self->finish();
        }
    };
    m_window->scheduleRenderJob(new IdleJob(std::move(idle)), QQuickWindow::NoStage);
}

void WindowHider::finish()
{
    m_pending = false;
    m_heldFrame = false; // show() draws anew
    const auto hidden = std::exchange(m_hidden, nullptr);
    m_window->hide();
    if (hidden) {
        hidden();
    }
}

} // namespace krema
