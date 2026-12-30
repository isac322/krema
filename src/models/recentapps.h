// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockitemsource.h"

#include <KService>

#include <QHash>
#include <QList>
#include <QSet>
#include <QStringList>

namespace krema
{

/**
 * Applications whose last window closed, newest last. Each keeps a dock item
 * until it runs again, is pinned, or newer ones take its place.
 *
 * Only installed applications of the menus count, so neither system dialogs
 * nor Krema's own windows. Applications are named by the launcher URL that the
 * task manager gives their windows ("applications:org.kde.kate.desktop").
 *
 * While a task of the application is in the dock, its item stays until
 * DockModel has put the task in its place and calls release().
 */
class RecentApps : public DockItemSource
{
    Q_OBJECT

public:
    /// @p tasks are those of the dock. @p background are the applications that
    /// play without a window and have an item for that; can be null.
    RecentApps(QAbstractItemModel *tasks, const DockItemSource *background, QObject *parent = nullptr);

    /// The tasks of all desktops, while the dock hides some of them; else null.
    void setAllTasks(QAbstractItemModel *tasks);
    /// Switching it off forgets the closed applications.
    void setEnabled(bool enabled);
    void setLimit(int limit);
    /// Applications that are never kept, and forgotten if they were.
    void setExcluded(const QStringList &launchers);
    /// The closed applications, oldest first, for the next start.
    [[nodiscard]] QStringList apps() const;
    void setApps(const QStringList &launchers);

    /// Row of the item that @p task takes over, or -1.
    [[nodiscard]] int rowForTask(const QModelIndex &task) const;
    /// Drop the item at @p row, whose place a task has taken: a window or, with
    /// @p isStarting, a startup notification.
    void release(int row, bool isStarting);
    /// Compare with the tasks again.
    void update();
    /// While the tasks are being moved they can be incomplete for a moment, and
    /// the rows here have to stay: changes wait for the last hold to end.
    void holdRows(bool hold);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QString kind() const override;
    [[nodiscard]] Section section() const override;
    [[nodiscard]] QString key(int row) const override;
    [[nodiscard]] QStringList successorKeys(const QModelIndex &task) const override;
    [[nodiscard]] QString iconName(int row) const override;
    [[nodiscard]] QUrl launcherUrl(int row) const override;
    [[nodiscard]] QString appId(int row) const override;
    bool open(int row) override;
    void addAction(QMenu *menu, int row, const QString &entry) override;
    [[nodiscard]] bool isMovable() const override;
    [[nodiscard]] bool isRemovable() const override;
    void remove(int row) override;

Q_SIGNALS:
    void appsChanged();
    /// The user never wants to see this application here again.
    void excludeRequested(const QString &launcher);

private:
    struct App {
        QString launcher;
        QString name;
        QString icon;
        bool operator==(const App &) const = default;
    };

    void watch(QAbstractItemModel *tasks);
    /// @p tasks reported a change.
    void onTasksChanged(const QAbstractItemModel *tasks);
    void forget(const QString &launcher);
    /// The names the application of @p task may have in the list.
    [[nodiscard]] QStringList launchersOf(const QModelIndex &task) const;
    /// The task manager takes some windows for those of a desktop entry that no
    /// menu shows, such as Gwenview's for its importer. Returns the application
    /// that it belongs to, by icon and by program or name; else nothing.
    [[nodiscard]] QString visibleLauncher(const KService::Ptr &hidden) const;
    /// Null when the application may not have an item.
    [[nodiscard]] App resolve(const QString &launcher) const;
    void addRow(const App &app);
    void removeRow(int row);
    void refreshRows(const QSet<QString> &tasks, const QSet<QString> &elsewhere);

    QAbstractItemModel *m_tasks;
    const DockItemSource *m_background;
    QAbstractItemModel *m_allTasks = nullptr;
    bool m_enabled = false;
    int m_holds = 0;
    bool m_updateHeld = false;
    bool m_updateQueued = false;
    int m_limit = 3;
    QStringList m_excluded;
    QStringList m_apps; ///< launchers, newest last
    QHash<QString, QStringList> m_running; ///< windows by launcher
    QSet<QString> m_starting; ///< launchers whose item a startup notification replaced
    QList<App> m_rows;
    mutable QHash<QString, QString> m_visible; ///< visibleLauncher() by menu id
};

} // namespace krema
