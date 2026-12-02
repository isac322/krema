// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPointer>
#include <QString>
#include <QUrl>

class KDirWatch;

namespace krema
{
class FolderContentsModel;
}

namespace krema
{

/**
 * Items of the dock's trailing section: folder stacks, minimized windows and
 * the Trash, in that order (as in the macOS Dock).
 *
 * The rows follow the task rows in DockItemsModel, after their own divider.
 */
class SectionItemsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool showTrash READ showTrash WRITE setShowTrash NOTIFY showTrashChanged)
    Q_PROPERTY(bool trashFull READ trashFull NOTIFY trashFullChanged)
    Q_PROPERTY(QString trashIconTheme READ trashIconTheme WRITE setTrashIconTheme NOTIFY trashIconThemeChanged)
    Q_PROPERTY(bool showMinimizedWindows READ showMinimizedWindows WRITE setShowMinimizedWindows NOTIFY showMinimizedWindowsChanged)
    Q_PROPERTY(QStringList folders READ folders WRITE setFolders NOTIFY foldersChanged)

public:
    /// Kind of a dock row. Task rows (Plasma task manager rows) are 0.
    enum Kind {
        Task = 0,
        Folder = 1,
        MinimizedWindow = 2,
        Trash = 3,
        RecentApp = 4, ///< A recently closed app (RecentAppsModel)
        File = 5, ///< A single file kept in the dock
    };
    Q_ENUM(Kind)

    /// Role ids are far above LibTaskManager's so DockItemsModel can merge both.
    enum Roles {
        ItemKindRole = Qt::UserRole + 5000,
        SectionTitleRole,
        SectionIconRole,
        SectionUrlRole,
        SectionWindowIdRole, ///< Minimized window: KWin window UUID
        SectionAspectRole, ///< Minimized window: width / height (0 when unknown)
        SectionBadgeIconRole, ///< Minimized window: icon of its application
        SectionStackIconsRole, ///< Folder: icon names of its first items (stack display)
        SectionStackPreviewsRole, ///< Folder: their URLs for previews (empty for folders)
        SectionFolderDisplayRole, ///< Folder: FolderDisplay
        SectionFolderViewRole, ///< Folder: FolderView
        SectionFolderSortRole, ///< Folder: FolderContentsModel::SortOrder
        SectionStreamActiveRole, ///< Minimized window: whether live PipeWire streaming is active
    };
    Q_ENUM(Roles)

    /// macOS "Display as" (com.apple.dock "displayas").
    enum FolderDisplay {
        DisplayAsStack = 0,
        DisplayAsFolder = 1,
    };
    Q_ENUM(FolderDisplay)

    /// macOS "View content as" (com.apple.dock "showas").
    enum FolderView {
        ViewAutomatic = 0,
        ViewFan = 1,
        ViewGrid = 2,
        ViewList = 3,
    };
    Q_ENUM(FolderView)

    /// Builds a folders() entry: "url<TAB>sort<TAB>display<TAB>view".
    /// A single file is marked with a fifth field, "file", so a file that has
    /// gone away can be told from a folder that is merely unavailable (an
    /// unmounted drive), which stays.
    Q_INVOKABLE static QString folderEntry(const QUrl &url, int sort = 1, int display = 0, int view = 0, bool isFile = false);
    /// Icon name of a folder or file (for the settings list).
    Q_INVOKABLE static QString iconNameForUrl(const QUrl &url);
    /// True when @p url points to an existing local directory.
    Q_INVOKABLE static bool isDirectoryUrl(const QUrl &url);
    explicit SectionItemsModel(QObject *parent = nullptr);

    /// The dock's task model, the source of minimized windows.
    void setTasksModel(QAbstractItemModel *tasks);
    ~SectionItemsModel() override;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool showTrash() const;
    void setShowTrash(bool show);
    [[nodiscard]] bool trashFull() const;

    /// Show each minimized window as its own live thumbnail before the Trash
    /// (macOS: "Minimize windows into application icon" turned off).
    [[nodiscard]] bool showMinimizedWindows() const;
    void setShowMinimizedWindows(bool show);

    /// Folder stacks and single files, in dock order, each a folderEntry()
    /// string (persisted by the caller as the DockFolders setting). An entry
    /// whose local file no longer exists is dropped (macOS removes it too).
    [[nodiscard]] QStringList folders() const;
    void setFolders(const QStringList &entries);
    /// Add a folder stack or file at the end (no-op when already present).
    Q_INVOKABLE void addFolder(const QUrl &url);
    /// Add folders/files at entry position @p position (0 = first row),
    /// moving those already in the dock there instead.
    Q_INVOKABLE void insertUrls(int position, const QList<QUrl> &urls);
    /// Number of folder and file rows; they come first in the section.
    Q_INVOKABLE int entryCount() const;
    /// True for rows the user put in the dock (folders and files): those can
    /// be dragged to reorder or off the dock to remove.
    Q_INVOKABLE bool isEntry(int row) const;
    /// Move the folder/file at @p fromRow to entry row @p toRow.
    Q_INVOKABLE void moveEntry(int fromRow, int toRow);
    /// Remove the folder/file at @p row from the dock.
    Q_INVOKABLE void removeEntry(int row);
    /// The live contents of the folder at @p row (null for other rows).
    Q_INVOKABLE QObject *folderContents(int row) const;

    /// Icon theme the Trash icon comes from; empty follows the system theme.
    [[nodiscard]] QString trashIconTheme() const;
    void setTrashIconTheme(const QString &theme);

    /// Path of icon @p name in icon theme @p theme (scalable preferred, else
    /// the largest size), or an empty string when the theme lacks it.
    [[nodiscard]] static QString themeIconFile(const QString &theme, const QString &name);

    /// Installed icon themes that have a Trash icon, as {id, name} maps sorted
    /// by name (id is the theme's directory name, used by trashIconTheme).
    Q_INVOKABLE static QVariantList trashIconThemes();
    /// Icon path or theme icon name for Trash under icon theme @p theme.
    Q_INVOKABLE static QString trashIconForTheme(const QString &theme, bool full = false);

    /// Kind of @p row, or -1 when out of range.
    Q_INVOKABLE int kind(int row) const;
    /// Accessible/tooltip title of @p row.
    Q_INVOKABLE QString title(int row) const;

    /// Primary action (left click / Enter) on @p row.
    Q_INVOKABLE void activate(int row);

    /// Context menu entries for @p row (see DockContextMenu::showEntries).
    Q_INVOKABLE QVariantList menuEntries(int row) const;
    /// Run the context menu entry @p id for @p row.
    Q_INVOKABLE void triggerMenuEntry(int row, const QString &id);

    /// Tell the task manager that the minimized window at @p row minimizes
    /// to and restores from @p delegate (its tile), for KWin's minimize effects.
    Q_INVOKABLE void publishWindowGeometry(int row, QObject *delegate) const;

    /// True when files dropped on @p row do something (the Trash, a folder).
    Q_INVOKABLE bool acceptsDrop(int row) const;
    /// Handle files dropped on @p row: the Trash moves them to the Trash; a
    /// folder takes them, moved within a drive and copied across drives or
    /// with Ctrl held (as in macOS with Option). Both can be undone.
    /// Returns true when the files are moved away from where they were.
    Q_INVOKABLE bool dropUrls(int row, const QList<QUrl> &urls);
    /// Whether dropping @p urls on folder @p folder moves them (else copies).
    [[nodiscard]] static bool dropMoves(const QList<QUrl> &urls, const QUrl &folder, bool copyModifier);

Q_SIGNALS:
    void showTrashChanged();
    void trashFullChanged();
    void trashIconThemeChanged();
    void showMinimizedWindowsChanged();
    void foldersChanged();

private:
    struct Item {
        Kind kind = Trash;
        QString title;
        QString iconName;
        QUrl url;
        QString windowId;
        qreal aspect = 0;
        QString badgeIcon;
        QStringList stackIcons;
        QStringList stackPreviews;
        int folderDisplay = DisplayAsStack;
        int folderView = ViewAutomatic;
        int folderSort = 1;
        bool streamActive = false;

        /// Identity across rebuilds: rows with the same key are the same item.
        [[nodiscard]] QString key() const;
    };

    void rebuild();
    void scheduleRebuild();
    /// Replace m_items with @p items using row inserts/removes/changes, so
    /// unchanged rows (and their live thumbnails) keep their delegates.
    void applyItems(const QList<Item> &items);
    [[nodiscard]] QList<Item> minimizedWindowItems();
    [[nodiscard]] QModelIndex taskIndexForWindow(const QString &windowId) const;

    /// A folder stack, or a single file (no contents).
    struct FolderStack {
        QUrl url;
        int sort = 1;
        int display = DisplayAsStack;
        int view = ViewAutomatic;
        FolderContentsModel *contents = nullptr;
        bool isFile = false;
    };
    [[nodiscard]] QList<Item> folderItems() const;
    /// Index in m_folders of the folder at @p row (folders only).
    [[nodiscard]] int folderIndexForRow(int row) const;
    /// Index in m_folders of the folder or file at @p row.
    [[nodiscard]] int entryIndexForRow(int row) const;
    void onFileDeleted(const QString &path);
    void changeFolder(int folderIndex, int sort, int display, int view);
    void removeFolder(int folderIndex);
    QList<FolderStack> m_folders;
    void refreshTrashState();
    [[nodiscard]] Item trashItem() const;
    [[nodiscard]] QString trashIconName() const;

    QList<Item> m_items;
    bool m_showTrash = false;
    bool m_trashFull = false;
    QString m_trashIconTheme = QStringLiteral("krema");
    QPointer<QAbstractItemModel> m_tasks;
    bool m_showMinimizedWindows = false;
    bool m_rebuildPending = false;
    /// Window UUIDs in the order they were minimized (oldest first).
    QStringList m_minimizeOrder;
    KDirWatch *m_trashWatch = nullptr;
    KDirWatch *m_fileWatch = nullptr;
};

} // namespace krema
