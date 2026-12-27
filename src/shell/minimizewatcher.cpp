// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "minimizewatcher.h"

#include "models/dockmodel.h"

namespace krema
{

MinimizeWatcher::MinimizeWatcher(DockModel *model, QObject *parent)
    : QObject(parent)
{
    const auto filtered = [model] {
        return model->virtualDesktopMode() == 2; // only the current desktop's windows
    };
    auto *windows = tasks::Backend::instance().createTasksModel("groupMode: TasksModel.GroupDisabled",
                                                                {
                                                                    {QStringLiteral("filterByVirtualDesktop"), filtered()},
                                                                    {QStringLiteral("virtualDesktop"), model->currentDesktop()},
                                                                },
                                                                this);
    if (!windows) {
        return;
    }
    m_windows = tasks::TasksModel(windows);
    // Up to Plasma 6.6 KWin measured between the top left corners. Its version
    // is not exposed; this property of the task model came with 6.7.
    m_measuresCenters = windows->metaObject()->indexOfProperty("filterByCurrentVirtualDesktop") >= 0;

    connect(model, &DockModel::virtualDesktopModeChanged, this, [this, filtered] {
        m_windows.setProperty("filterByVirtualDesktop", filtered());
    });
    connect(model, &DockModel::currentDesktopChanged, this, [this, model] {
        m_windows.setProperty("virtualDesktop", model->currentDesktop());
    });
    connect(windows, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &first, const QModelIndex &last, const QList<int> &roles) {
        const auto &taskRoles = tasks::roles();
        // Sent when a window's state changes, not for one that appears minimized.
        if (!roles.contains(taskRoles.IsMinimized)) {
            return;
        }
        for (int row = first.row(); row <= last.row(); ++row) {
            const QModelIndex window = first.siblingAtRow(row);
            if (window.data(taskRoles.IsMinimized).toBool()) {
                Q_EMIT windowMinimized(window.data(taskRoles.Geometry).toRect());
            }
        }
    });
}

int MinimizeWatcher::targetDistance(const QRect &window, const QRect &dock) const
{
    return targetDistance(window, dock, m_measuresCenters);
}

int MinimizeWatcher::targetDistance(const QRect &window, const QRect &dock, bool betweenCenters)
{
    if (!betweenCenters) {
        return (dock.topLeft() - window.topLeft()).manhattanLength();
    }
    // KWin only drops the fraction of the result; QRect::center() would round
    // each center first.
    return static_cast<int>((QRectF(dock).center() - QRectF(window).center()).manhattanLength());
}

} // namespace krema
