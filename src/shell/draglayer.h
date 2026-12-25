// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "platform/dockplatform.h"

#include <QQuickWindow>

namespace krema
{

class WindowHider;

/**
 * Transparent surface over the dock's whole screen that takes no input.
 *
 * The dock surface ends right above the zoomed icons, so an icon dragged out
 * of the dock is drawn here. Mapped only while a drag needs it.
 */
class DragLayer : public QQuickWindow
{
    Q_OBJECT

public:
    DragLayer();

    /// Map the layer so that it shares @p dock's screen edge @p edge.
    void showOver(QWindow *dock, DockPlatform::Edge edge);

    /// Take the layer off the screen once its last frame is out.
    void dismiss();

    /// False from dismiss() on.
    [[nodiscard]] bool isShown() const;

Q_SIGNALS:
    /// A frame is on its way to the screen.
    void painted();

private:
    WindowHider *m_hider;
};

} // namespace krema
