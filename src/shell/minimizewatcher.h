// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "models/taskbackend.h"

#include <QObject>
#include <QRect>

namespace krema
{

class DockModel;

/**
 * Reports windows being minimized that have an icon in the dock.
 *
 * Has every window on a row of its own, where the dock's model can hide it in
 * a group, and follows the dock's virtual desktop filter. One instance serves
 * all docks.
 */
class MinimizeWatcher : public QObject
{
    Q_OBJECT

public:
    explicit MinimizeWatcher(DockModel *model, QObject *parent = nullptr);

    /// How far KWin considers @p window from the surface @p dock. Of the
    /// surfaces with an icon for a window, it animates into the nearest.
    [[nodiscard]] int targetDistance(const QRect &window, const QRect &dock) const;

    /// KWin's Window::iconGeometry(): between the centers, or up to Plasma 6.6
    /// between the top left corners.
    [[nodiscard]] static int targetDistance(const QRect &window, const QRect &dock, bool betweenCenters);

Q_SIGNALS:
    /// @p geometry is the window's frame before it was minimized.
    void windowMinimized(const QRect &geometry);

private:
    tasks::TasksModel m_windows;
    bool m_measuresCenters = true;
};

} // namespace krema
