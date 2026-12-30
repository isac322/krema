// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractItemModel>
#include <QDeadlineTimer>
#include <QList>
#include <QObject>
#include <QQuickItem>
#include <QUrl>

#include "appmedia.h"
#include "folderstacks.h"
#include "minimizedwindows.h"
#include "taskbackend.h"
#include "trashmanager.h"

namespace krema
{

class BackgroundApps;
class DockItemsModel;
class DockItemSource;
class RecentApps;

/// Theme name or opaque raw source key (see TaskIconProvider) for the icon of
/// @p task, a row of a task model.
[[nodiscard]] QString taskIconName(const QModelIndex &task);

/**
 * Central model for the dock's task manager section.
 *
 * Wraps the runtime-loaded Plasma TasksModel and configures it for dock usage:
 * grouped by application, with pinned launchers + running windows merged.
 * Exposes the model to QML and provides action methods.
 */
class DockModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *tasksModel READ tasksModel CONSTANT)
    /// What the dock shows: the top-level tasks, then the items that are no
    /// tasks (see DockItemSource), and Trash. Every @p index of this class,
    /// DockActions, DockContextMenu and PreviewController is a row of this model.
    Q_PROPERTY(QAbstractItemModel *items READ items CONSTANT)
    Q_PROPERTY(krema::TrashManager *trash READ trash CONSTANT)
    /// Index of Trash, or -1 while it is hidden.
    Q_PROPERTY(int trashIndex READ trashIndex NOTIFY trashIndexChanged)
    Q_PROPERTY(krema::AppMedia *media READ media CONSTANT)
    /// The user's folders and files among the items.
    Q_PROPERTY(krema::FolderStacks *stacks READ stacks CONSTANT)
    Q_PROPERTY(krema::MinimizedWindows *minimizedWindows READ minimizedWindows CONSTANT)
    /// Index the next minimized window will get; -1 when it gets no item.
    Q_PROPERTY(int nextTileIndex READ nextTileIndex NOTIFY nextTileIndexChanged)
    Q_PROPERTY(QStringList pinnedLaunchers READ pinnedLaunchers WRITE setPinnedLaunchers NOTIFY pinnedLaunchersChanged)
    Q_PROPERTY(int pinnedTaskCount READ pinnedTaskCount NOTIFY pinnedTaskCountChanged)
    /// Number of items behind all applications: those of the sources in
    /// Section::Rest, and Trash unless the user put it among the applications.
    Q_PROPERTY(int restCount READ restCount NOTIFY restCountChanged)
    Q_PROPERTY(int chatStateRevision READ chatStateRevision NOTIFY chatStateRevisionChanged)
    Q_PROPERTY(int virtualDesktopMode READ virtualDesktopMode WRITE setVirtualDesktopMode NOTIFY virtualDesktopModeChanged)
    Q_PROPERTY(QVariant currentDesktop READ currentDesktop NOTIFY currentDesktopChanged)

public:
    explicit DockModel(QObject *parent = nullptr);
    ~DockModel() override;

    [[nodiscard]] QAbstractItemModel *tasksModel() const;
    /// Media of the applications; off until enabled.
    [[nodiscard]] AppMedia *media() const;
    [[nodiscard]] BackgroundApps *backgroundApps() const;
    /// Null without a usable Plasma task model.
    [[nodiscard]] RecentApps *recentApps() const;
    [[nodiscard]] FolderStacks *stacks() const;
    [[nodiscard]] MinimizedWindows *minimizedWindows() const;
    /// Give each minimized window an item of its own.
    void setMinimizedWindowsShown(bool shown);
    [[nodiscard]] int nextTileIndex() const;
    /// The source and the row there of an item that is neither a task nor Trash.
    struct Extra {
        DockItemSource *source = nullptr;
        int row = -1;
        explicit operator bool() const
        {
            return source;
        }
    };
    [[nodiscard]] Extra extraAt(int index) const;
    [[nodiscard]] krema::tasks::TasksModel tasks() const;
    [[nodiscard]] QAbstractItemModel *items() const;
    [[nodiscard]] TrashManager *trash() const;
    [[nodiscard]] QObject *virtualDesktopInfo() const;
    [[nodiscard]] QObject *activityInfo() const;

    [[nodiscard]] QStringList pinnedLaunchers() const;
    void setPinnedLaunchers(const QStringList &launchers);

    /// Keep pinned applications (including their windows) before unpinned tasks.
    [[nodiscard]] bool separateLaunchers() const;
    void setSeparateLaunchers(bool separate);
    [[nodiscard]] int pinnedTaskCount() const;
    [[nodiscard]] int restCount() const;
    [[nodiscard]] int chatStateRevision() const;

    /// Pin the application @p url (a menu id the caller has validated). Launchers
    /// follow the visual order when that decides where Trash goes.
    bool addLauncher(const QUrl &url);
    /// Move the item at @p from to @p to as an explicit user reorder and save
    /// the new launcher order and Trash position. Returns true on success.
    bool moveTask(int from, int to);

    /// Files are dragged over a dock: follow the held keys, also without Trash
    /// and folders.
    Q_INVOKABLE void setFilesDragged(bool dragged);

    /// Keep the rows where they are while something is dragged over the dock:
    /// repairs of the order wait for the last hold to end. Calls nest.
    Q_INVOKABLE void holdRows(bool hold);
    /// Do a waiting repair now: before the drop that ended the drag is applied,
    /// or before a frame shows a new task out of its place.
    Q_INVOKABLE void settleRows();
    /// No repair is waiting: every task is in its place, and an app that was
    /// opened again is no longer there twice.
    [[nodiscard]] bool rowsSettled() const;
    [[nodiscard]] int trashIndex() const;
    void setTrashVisible(bool visible);
    /// Persistent Trash position: the number of pinned launchers in front of
    /// it, or -1 for the end of the dock.
    [[nodiscard]] int trashSlot() const;
    /// Puts Trash back among the running apps it left in this slot, else right
    /// behind the launchers.
    void setTrashSlot(int slot);

    /// Row in tasksModel of the item at @p index, or -1 for all other items.
    Q_INVOKABLE int taskRow(int index) const;
    /// Index of the @p app-th application of the dock: tasks, recently closed
    /// apps and background players, but not Trash. -1 past them.
    [[nodiscard]] int itemIndex(int app) const;

    /// Virtual desktop display mode: 0=ShowAll, 1=DimOtherDesktops, 2=CurrentOnly
    [[nodiscard]] int virtualDesktopMode() const;
    void setVirtualDesktopMode(int mode);

    [[nodiscard]] QVariant currentDesktop() const;

    /// Check if the task at @p index is on the current virtual desktop.
    /// Returns true for launchers, tasks on all desktops, and tasks on current desktop.
    Q_INVOKABLE bool isOnCurrentDesktop(int index) const;

    /// Return the theme name or opaque raw source key for the task icon at @p index.
    Q_INVOKABLE QString iconName(int index) const;

    /// Return the launcher URL for the task at @p index.
    Q_INVOKABLE QUrl launcherUrl(int index) const;

    /// Check whether the given URL refers to a .desktop file or applications: scheme.
    Q_INVOKABLE bool isDesktopFile(const QUrl &url) const;

    /// Return true if the task at @p index is a pinned launcher.
    Q_INVOKABLE bool isPinned(int index) const;

    /// Whether dragging the item at @p index off the dock removes it.
    Q_INVOKABLE bool isRemovable(int index) const;

    /// Return window IDs (UUIDs on Wayland) for the task at @p index.
    Q_INVOKABLE QVariantList windowIds(int index) const;

    /// Name of the application of the item at @p index.
    [[nodiscard]] QString appName(int index) const;

    /// Finds an item again after rows changed: the row with one of these
    /// windows, else the windowless one with this launcher, else -1. An item
    /// without windows may have got one since; one that had windows only turns
    /// into a launcher, never into other windows. An item with an itemId() is
    /// first looked for by that.
    Q_INVOKABLE int findItem(const QVariantList &windows, const QUrl &launcherUrl, const QString &itemId = {}) const;

    /// Names an item that is no task for as long as it exists: "trash" or the
    /// kind and key of its source ("background:vlc"). Empty for tasks.
    Q_INVOKABLE QString itemId(int index) const;

    /// Return the number of child windows for the task at @p index.
    Q_INVOKABLE int childCount(int index) const;

    /// Return a QModelIndex for use as DelegateModel.rootIndex.
    Q_INVOKABLE QModelIndex taskModelIndex(int index) const;

    /// Publish the delegate geometry for a window task to KWin.
    /// Leaves out windows that have an item of their own.
    Q_INVOKABLE void publishDelegateGeometry(int index, QObject *delegate);

    /// Publish the place for its picture as the minimize target of each window
    /// of the item at @p index: @p icon is the icon square of the window's own
    /// item, or of the next one for a task. In coordinates of the parent of
    /// @p target, an item that is moved there for each window.
    Q_INVOKABLE void publishTileGeometry(int index, QQuickItem *target, const QRectF &icon);

    /// Return the service desktop-entry or executable identity for the task
    /// at @p index (not necessarily the raw Wayland app_id).
    Q_INVOKABLE QString appId(int index) const;

    /// Return the chat unread state: 0=None, 1=Unread, 2=Mention.
    Q_INVOKABLE int taskChatUnreadState(int row) const;

    /// Return the chat mention count for the task at @p row.
    Q_INVOKABLE int taskChatMentionCount(int row) const;
    [[nodiscard]] static int chatUnreadStateForTitles(const QString &appId, const QStringList &titles);
    [[nodiscard]] static int chatMentionCountForTitles(const QString &appId, const QStringList &titles);

Q_SIGNALS:
    void pinnedLaunchersChanged();
    void pinnedTaskCountChanged();
    void restCountChanged();
    void trashIndexChanged();
    /// Trash was moved on the dock, or its slot counts other launchers now.
    /// Not emitted by setTrashSlot().
    void trashMoved();
    void chatStateRevisionChanged();
    void virtualDesktopModeChanged();
    void rowsSettledChanged();
    void currentDesktopChanged();
    void nextTileIndexChanged();

private:
    /// Create the desktop and activity information and the model filtered by it.
    [[nodiscard]] QAbstractItemModel *createTasksModel();

    /// Identity of a row in the last settled dock order. A pinned row is
    /// matched by launcher (its launcher or task row), any other row by a
    /// shared window ID, or by AppId when it has no window.
    struct SettledRow {
        QUrl launcherUrl;
        QStringList windowIds;
        QString appId;
        /// Application of an unpinned row. Without window IDs the row is a
        /// startup notification, which the application's window replaces.
        QUrl appUrl;
        bool beforeTrash = false;
        /// Not shown now, but expected back at this place. Counts up, so that
        /// the lowest number has been gone the longest; 0 for shown rows.
        int gone = 0;
        /// When the window for an ended startup notification is too late.
        QDeadlineTimer startupEnd{QDeadlineTimer::Forever};
    };

    /// A current row, resolved once per launcher-slot pass.
    struct CurrentRow {
        int launcherPosition = -1;
        bool isLauncher = false;
        QStringList windowIds;
        QString appId;
        QUrl url;
    };

    /// A drop on Trash or a folder asks for the held keys.
    void watchModifiers();
    bool m_filesDragged = false;
    /// Put Trash where its slot says: as close to @p row as the slot allows.
    void placeTrash(int row);
    /// Put Trash where its slot says, moving it only when it has to.
    void placeTrash();
    /// The slot does not say between which running apps Trash is. Remember that
    /// for the slot it leaves, so that a canceled or undone move returns there.
    void rememberTrashPlace();
    void updateRestCount();
    /// Put Trash back where it was when it left the slot, if it is that one.
    void returnTrash();
    void forgetTrashPlace();
    /// Derive the slot from where the user put Trash.
    void storeTrashPosition();
    /// Keep the slot next to the same launchers when some are (un)pinned.
    void followLauncherChanges();
    [[nodiscard]] int launcherPositionAt(int taskRow) const;
    /// Number of tasks in front of the item at @p from once it is at @p to.
    [[nodiscard]] int tasksBefore(int from, int to) const;
    /// Move the task at item @p from to where item @p to is, past Trash and the
    /// recently closed apps in between.
    bool placeTask(int from, int to);
    /// The same for rows of tasksModel, leaving Trash alone.
    bool moveTaskRow(int from, int to);
    /// Put the tasks of recently closed apps that run or are pinned again in
    /// their place. Returns whether there were any.
    bool replaceRecentApps();
    void scheduleTaskPartition();
    void reconcileTaskPartition();
    /// Do a waiting repair now, also while the rows are held.
    void repairRows();
    /// addLauncher() for rows that are settled.
    bool pinLauncher(const QUrl &url);
    bool placeStartedTasksInLauncherSlots();
    [[nodiscard]] static int findRow(const QList<CurrentRow> &rows, const SettledRow &settled, int settledLauncherPosition, int excludedRow);
    [[nodiscard]] QList<CurrentRow> currentRows() const;
    [[nodiscard]] static SettledRow settledRow(const CurrentRow &row);
    /// Row of the window that came for a startup notification, or -1.
    [[nodiscard]] int startedRow(const QList<CurrentRow> &rows, const SettledRow &startup) const;
    /// First row behind all tasks that came back and were in front of Trash.
    [[nodiscard]] int rowBehindReturnedTasks() const;
    /// Row of the startup notification itself, or -1.
    [[nodiscard]] static int startupRow(const QList<CurrentRow> &rows, const SettledRow &startup);
    /// Apply the rules for startup notifications to the remembered place of
    /// Trash: the window that comes in time takes over, a later one does not.
    void followStartupsBeforeTrash();
    void noteTrashSides();
    /// Trash was put somewhere: rows that are not shown now come back behind
    /// it, unless it is behind a row that follows them.
    void settleHiddenSides();
    void snapshotSettledRows();
    void updateNextTile();
    /// The windows of @p task that keep to its icon.
    [[nodiscard]] QModelIndexList windowsWithoutTile(const QModelIndex &task) const;
    [[nodiscard]] QStringList windowTitlesForRow(int row) const;

    bool m_separateLaunchers = false;
    bool m_partitionPending = false;
    int m_rowHolds = 0;
    bool m_partitionHeld = false;
    bool m_reconcilingPartition = false;
    int m_pinnedTaskCount = 0;
    int m_restCount = 0;
    int m_chatStateRevision = 0;
    int m_virtualDesktopMode = 0;
    QList<SettledRow> m_settledRows;
    int m_lastGone = 0;
    QStringList m_knownLaunchers;
    bool m_movingItem = false;
    bool m_trashVisible = false;
    int m_trashSlot = -1;
    int m_rememberedSlot = -1;
    QList<SettledRow> m_tasksBeforeTrash;
    TrashManager *m_trash;
    QObject *m_virtualDesktopInfo = nullptr;
    QObject *m_activityInfo = nullptr;
    QAbstractItemModel *m_tasksModel; ///< null without a usable Plasma task model
    AppMedia *m_media;
    BackgroundApps *m_background;
    FolderStacks *m_stacks;
    MinimizedWindows *m_minimized;
    int m_nextTileIndex = -1;
    DockItemsModel *m_items;
    RecentApps *m_recent = nullptr;
    /// Tasks of every desktop, for m_media; exists while the dock filters.
    QAbstractItemModel *m_allTasksModel = nullptr;
};

} // namespace krema
