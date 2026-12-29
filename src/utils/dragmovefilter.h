// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QCoreApplication>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QWindow>

#include <memory>

namespace krema
{

/// Lets a window see one pointer move per frame while a button is held: the
/// latest one, as the frame begins. A mouse can report 1000 moves a second, and
/// each would change a setting that no frame shows. What ends or follows a drag
/// finds the pointer where it was last.
class DragMoveFilter : public QObject
{
public:
    explicit DragMoveFilter(QWindow *window)
        : QObject(window)
        , m_window(window)
    {
        window->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_isDelivering || watched != m_window) {
            return false;
        }
        const QEvent::Type type = event->type();
        if (type == QEvent::MouseMove && static_cast<QMouseEvent *>(event)->buttons() != Qt::NoButton) {
            m_move.reset(static_cast<QMouseEvent *>(event)->clone());
            m_window->requestUpdate();
            return true;
        }
        if (m_move && (type == QEvent::UpdateRequest || type == QEvent::Leave || type == QEvent::FocusOut || type == QEvent::Hide || event->isInputEvent())) {
            const QScopedValueRollback delivering(m_isDelivering, true);
            const std::unique_ptr<QMouseEvent> move = std::move(m_move);
            QCoreApplication::sendEvent(m_window, move.get());
        }
        return false;
    }

private:
    QWindow *m_window;
    std::unique_ptr<QMouseEvent> m_move;
    bool m_isDelivering = false;
};

} // namespace krema
