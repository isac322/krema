// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "sectionitemsmodel.h"

#include "foldercontentsmodel.h"
#include "taskbackend.h"

#include <KConfig>
#include <KConfigGroup>
#include <KDirWatch>
#include <KIO/CopyJob>
#include <KIO/DeleteOrTrashJob>
#include <KIO/FileUndoManager>
#include <KIO/Global>
#include <KIO/OpenFileManagerWindowJob>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KService>

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMap>
#include <QPalette>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStyleHints>
#include <QTimer>

#include <algorithm>
#include <limits>

namespace krema
{

namespace
{
/// KIO's trash worker records whether the Trash is empty in trashrc.
QString trashrcPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/trashrc");
}

QVariantMap menuEntry(const QString &id, const QString &text, const QString &icon)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("text"), text}, {QStringLiteral("icon"), icon}};
}

/// Icon name of a window's application: its desktop entry's icon, else the app id.
QString applicationIconName(const QModelIndex &index)
{
    const auto &roles = tasks::roles();
    const QUrl launcher = index.data(roles.LauncherUrlWithoutIcon).toUrl();
    if (launcher.scheme() == QLatin1String("applications")) {
        if (const KService::Ptr service = KService::serviceByMenuId(launcher.path())) {
            return service->icon();
        }
    }
    const QString appId = index.data(roles.AppId).toString();
    if (const KService::Ptr service = KService::serviceByDesktopName(appId)) {
        return service->icon();
    }
    return appId;
}

bool readTrashFull()
{
    const KConfig trashConfig(QStringLiteral("trashrc"), KConfig::SimpleConfig);
    return !trashConfig.group(QStringLiteral("Status")).readEntry("Empty", true);
}
} // namespace

SectionItemsModel::SectionItemsModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_trashFull(readTrashFull())
{
    if (auto *guiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(guiApp->styleHints(), &QStyleHints::colorSchemeChanged, this, [this]() {
            if (m_trashIconTheme != QLatin1String("krema")) {
                return;
            }
            for (int row = 0; row < m_items.size(); ++row) {
                if (m_items[row].kind == Trash) {
                    m_items[row] = trashItem();
                    const QModelIndex idx = index(row, 0);
                    Q_EMIT dataChanged(idx, idx, {SectionIconRole});
                }
            }
            Q_EMIT trashIconThemeChanged();
        });
    }
}

SectionItemsModel::~SectionItemsModel() = default;

QString SectionItemsModel::Item::key() const
{
    return QString::number(kind) + QLatin1Char(':') + (kind == MinimizedWindow ? windowId : url.toString());
}

QString SectionItemsModel::folderEntry(const QUrl &url, int sort, int display, int view, bool isFile)
{
    return url.toString() + QLatin1Char('\t') + QString::number(sort) + QLatin1Char('\t') + QString::number(display) + QLatin1Char('\t') + QString::number(view)
        + (isFile ? QStringLiteral("\tfile") : QString());
}

QString SectionItemsModel::iconNameForUrl(const QUrl &url)
{
    return KIO::iconNameForUrl(url);
}

bool SectionItemsModel::isDirectoryUrl(const QUrl &url)
{
    return url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir();
}

QStringList SectionItemsModel::folders() const
{
    QStringList entries;
    for (const FolderStack &folder : m_folders) {
        entries.append(folderEntry(folder.url, folder.sort, folder.display, folder.view, folder.isFile));
    }
    return entries;
}

void SectionItemsModel::setFolders(const QStringList &entries)
{
    if (entries == folders()) {
        return;
    }
    // Entries already in the dock keep their contents model (an open stack
    // may be showing it) and preview.
    QList<FolderStack> old = m_folders;
    m_folders.clear();
    for (const QString &entry : entries) {
        const QStringList fields = entry.split(QLatin1Char('\t'));
        const QUrl url(fields.value(0));
        if (!url.isValid() || url.isEmpty()) {
            continue;
        }
        if (std::any_of(m_folders.cbegin(), m_folders.cend(), [&url](const FolderStack &f) {
                return f.url == url;
            })) {
            continue;
        }
        const QFileInfo info(url.toLocalFile());
        const auto known = std::find_if(old.begin(), old.end(), [&url](const FolderStack &f) {
            return f.url == url;
        });
        const bool markedFile = fields.value(4) == QLatin1String("file") || (known != old.end() && known->isFile);
        // Missing on disk: a file has gone away (it leaves the dock); a
        // missing folder (an unmounted drive, say) stays.
        if (url.isLocalFile() && !info.exists() && markedFile) {
            continue;
        }
        const bool isFile = url.isLocalFile() && info.exists() ? !info.isDir() : markedFile;
        FolderStack folder{
            .url = url,
            .sort = fields.value(1, QStringLiteral("1")).toInt(),
            .display = fields.value(2, QStringLiteral("0")).toInt(),
            .view = fields.value(3, QStringLiteral("0")).toInt(),
            .isFile = isFile,
        };
        // Reuse the entry's model only while it is still the same kind (a file
        // replaced by a folder of the same name needs a contents model).
        const auto previous = std::find_if(old.begin(), old.end(), [&url, isFile](const FolderStack &f) {
            return f.url == url && f.isFile == isFile;
        });
        if (previous != old.end()) {
            folder.contents = previous->contents;
            old.erase(previous);
        } else if (isFile) {
            if (!m_fileWatch) {
                m_fileWatch = new KDirWatch(this);
                connect(m_fileWatch, &KDirWatch::deleted, this, &SectionItemsModel::onFileDeleted);
            }
            m_fileWatch->addFile(info.absoluteFilePath());
        } else {
            folder.contents = new FolderContentsModel(url, this);
            connect(folder.contents, &FolderContentsModel::contentsChanged, this, &SectionItemsModel::scheduleRebuild);
        }
        if (folder.contents) {
            folder.contents->setSortOrder(folder.sort);
        }
        m_folders.append(folder);
    }
    for (const FolderStack &gone : std::as_const(old)) {
        delete gone.contents;
        if (gone.isFile && m_fileWatch) {
            m_fileWatch->removeFile(gone.url.toLocalFile());
        }
    }
    rebuild();
    Q_EMIT foldersChanged();
}

void SectionItemsModel::onFileDeleted(const QString &path)
{
    // Editors often save by replacing the file: only a file that stays gone
    // leaves the dock.
    QTimer::singleShot(1000, this, [this, path]() {
        if (QFileInfo::exists(path)) {
            return;
        }
        for (int i = 0; i < m_folders.size(); ++i) {
            if (m_folders.at(i).isFile && m_folders.at(i).url.toLocalFile() == path) {
                QStringList entries = folders();
                entries.removeAt(i);
                setFolders(entries);
                return;
            }
        }
    });
}

void SectionItemsModel::addFolder(const QUrl &url)
{
    insertUrls(entryCount(), {url});
}

void SectionItemsModel::insertUrls(int position, const QList<QUrl> &urls)
{
    QList<FolderStack> current = m_folders;
    QStringList entries;
    QStringList inserted;
    for (const QUrl &url : urls) {
        if (!url.isValid() || url.isEmpty()) {
            continue;
        }
        const QUrl clean = url.adjusted(QUrl::StripTrailingSlash);
        const auto existing = std::find_if(current.begin(), current.end(), [&clean](const FolderStack &f) {
            return f.url.matches(clean, QUrl::StripTrailingSlash);
        });
        if (existing != current.end()) {
            // Already in the dock: moved here, keeping its options.
            const int at = static_cast<int>(existing - current.begin());
            if (at < position) {
                --position;
            }
            inserted.append(folderEntry(existing->url, existing->sort, existing->display, existing->view, existing->isFile));
            current.erase(existing);
        } else {
            inserted.append(folderEntry(clean, 1, 0, 0, clean.isLocalFile() && QFileInfo(clean.toLocalFile()).isFile()));
        }
    }
    if (inserted.isEmpty()) {
        return;
    }
    for (const FolderStack &folder : std::as_const(current)) {
        entries.append(folderEntry(folder.url, folder.sort, folder.display, folder.view, folder.isFile));
    }
    position = std::clamp(position, 0, static_cast<int>(entries.size()));
    for (int i = 0; i < inserted.size(); ++i) {
        entries.insert(position + i, inserted.at(i));
    }
    setFolders(entries);
}

int SectionItemsModel::entryCount() const
{
    return static_cast<int>(m_folders.size());
}

bool SectionItemsModel::isEntry(int row) const
{
    return entryIndexForRow(row) >= 0;
}

void SectionItemsModel::moveEntry(int fromRow, int toRow)
{
    const int from = entryIndexForRow(fromRow);
    if (from < 0) {
        return;
    }
    const int to = std::clamp(toRow, 0, static_cast<int>(m_folders.size()) - 1);
    if (from == to) {
        return;
    }
    m_folders.move(from, to);
    rebuild();
    Q_EMIT foldersChanged();
}

void SectionItemsModel::removeEntry(int row)
{
    const int index = entryIndexForRow(row);
    if (index >= 0) {
        removeFolder(index);
    }
}

QObject *SectionItemsModel::folderContents(int row) const
{
    const int folderIndex = folderIndexForRow(row);
    return folderIndex >= 0 ? m_folders.at(folderIndex).contents : nullptr;
}

int SectionItemsModel::folderIndexForRow(int row) const
{
    const int index = entryIndexForRow(row);
    return index >= 0 && !m_folders.at(index).isFile ? index : -1;
}

int SectionItemsModel::entryIndexForRow(int row) const
{
    if (row < 0 || row >= m_items.size() || (m_items.at(row).kind != Folder && m_items.at(row).kind != File)) {
        return -1;
    }
    for (int i = 0; i < m_folders.size(); ++i) {
        if (m_folders.at(i).url == m_items.at(row).url) {
            return i;
        }
    }
    return -1;
}

void SectionItemsModel::changeFolder(int folderIndex, int sort, int display, int view)
{
    FolderStack &folder = m_folders[folderIndex];
    folder.sort = sort;
    folder.display = display;
    folder.view = view;
    if (folder.contents) {
        folder.contents->setSortOrder(sort);
    }
    rebuild();
    Q_EMIT foldersChanged();
}

void SectionItemsModel::removeFolder(int folderIndex)
{
    const FolderStack folder = m_folders.takeAt(folderIndex);
    delete folder.contents;
    if (folder.isFile && m_fileWatch) {
        m_fileWatch->removeFile(folder.url.toLocalFile());
    }
    rebuild();
    Q_EMIT foldersChanged();
}

QList<SectionItemsModel::Item> SectionItemsModel::folderItems() const
{
    QList<Item> items;
    for (const FolderStack &folder : m_folders) {
        QString title = folder.url.fileName();
        if (title.isEmpty()) {
            title = folder.url.toDisplayString(QUrl::PreferLocalFile);
        }
        if (folder.isFile) {
            items.append({
                .kind = File,
                .title = title,
                // The file type's icon, as in the macOS Dock (no preview).
                .iconName = KIO::iconNameForUrl(folder.url),
                .url = folder.url,
            });
            continue;
        }
        items.append({
            .kind = Folder,
            .title = title,
            .iconName = KIO::iconNameForUrl(folder.url),
            .url = folder.url,
            .windowId = QString(),
            .aspect = 0,
            .badgeIcon = QString(),
            .stackIcons = folder.contents->topIconNames(3),
            .stackPreviews = folder.contents->topPreviewUrls(3),
            .folderDisplay = folder.display,
            .folderView = folder.view,
            .folderSort = folder.sort,
        });
    }
    return items;
}

void SectionItemsModel::setTasksModel(QAbstractItemModel *tasks)
{
    if (m_tasks == tasks) {
        return;
    }
    if (m_tasks) {
        disconnect(m_tasks, nullptr, this, nullptr);
    }
    m_tasks = tasks;
    if (m_tasks) {
        for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved}) {
            connect(m_tasks, signal, this, &SectionItemsModel::scheduleRebuild);
        }
        connect(m_tasks, &QAbstractItemModel::modelReset, this, &SectionItemsModel::scheduleRebuild);
        connect(m_tasks, &QAbstractItemModel::layoutChanged, this, &SectionItemsModel::scheduleRebuild);
        // Task data only feeds the minimized-window tiles.
        connect(m_tasks, &QAbstractItemModel::dataChanged, this, [this]() {
            if (m_showMinimizedWindows) {
                scheduleRebuild();
            }
        });
    }
    scheduleRebuild();
}

bool SectionItemsModel::showMinimizedWindows() const
{
    return m_showMinimizedWindows;
}

void SectionItemsModel::setShowMinimizedWindows(bool show)
{
    if (m_showMinimizedWindows == show) {
        return;
    }
    m_showMinimizedWindows = show;
    rebuild();
    Q_EMIT showMinimizedWindowsChanged();
}

int SectionItemsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant SectionItemsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Item &item = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case SectionTitleRole:
        return item.title;
    case ItemKindRole:
        return static_cast<int>(item.kind);
    case SectionIconRole:
        return item.iconName;
    case SectionUrlRole:
        return item.url;
    case SectionWindowIdRole:
        return item.windowId;
    case SectionAspectRole:
        return item.aspect;
    case SectionBadgeIconRole:
        return item.badgeIcon;
    case SectionStackIconsRole:
        return item.stackIcons;
    case SectionStackPreviewsRole:
        return item.stackPreviews;
    case SectionFolderDisplayRole:
        return item.folderDisplay;
    case SectionFolderViewRole:
        return item.folderView;
    case SectionFolderSortRole:
        return item.folderSort;
    case SectionStreamActiveRole:
        return item.streamActive;
    default:
        return {};
    }
}

QHash<int, QByteArray> SectionItemsModel::roleNames() const
{
    return {
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {ItemKindRole, QByteArrayLiteral("ItemKind")},
        {SectionTitleRole, QByteArrayLiteral("SectionTitle")},
        {SectionIconRole, QByteArrayLiteral("SectionIcon")},
        {SectionUrlRole, QByteArrayLiteral("SectionUrl")},
        {SectionWindowIdRole, QByteArrayLiteral("SectionWindowId")},
        {SectionAspectRole, QByteArrayLiteral("SectionAspect")},
        {SectionBadgeIconRole, QByteArrayLiteral("SectionBadgeIcon")},
        {SectionStackIconsRole, QByteArrayLiteral("SectionStackIcons")},
        {SectionStackPreviewsRole, QByteArrayLiteral("SectionStackPreviews")},
        {SectionFolderDisplayRole, QByteArrayLiteral("SectionFolderDisplay")},
        {SectionFolderViewRole, QByteArrayLiteral("SectionFolderView")},
        {SectionFolderSortRole, QByteArrayLiteral("SectionFolderSort")},
        {SectionStreamActiveRole, QByteArrayLiteral("SectionStreamActive")},
    };
}

bool SectionItemsModel::showTrash() const
{
    return m_showTrash;
}

void SectionItemsModel::setShowTrash(bool show)
{
    if (m_showTrash == show) {
        return;
    }
    m_showTrash = show;
    if (show && !m_trashWatch) {
        m_trashWatch = new KDirWatch(this);
        m_trashWatch->addFile(trashrcPath());
        connect(m_trashWatch, &KDirWatch::dirty, this, &SectionItemsModel::refreshTrashState);
        connect(m_trashWatch, &KDirWatch::created, this, &SectionItemsModel::refreshTrashState);
        connect(m_trashWatch, &KDirWatch::deleted, this, &SectionItemsModel::refreshTrashState);
        refreshTrashState();
    }
    rebuild();
    Q_EMIT showTrashChanged();
}

bool SectionItemsModel::trashFull() const
{
    return m_trashFull;
}

QString SectionItemsModel::trashIconTheme() const
{
    return m_trashIconTheme;
}

void SectionItemsModel::setTrashIconTheme(const QString &theme)
{
    if (m_trashIconTheme == theme) {
        return;
    }
    m_trashIconTheme = theme;
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].kind == Trash) {
            m_items[row] = trashItem();
            const QModelIndex idx = index(row, 0);
            Q_EMIT dataChanged(idx, idx, {SectionIconRole});
        }
    }
    Q_EMIT trashIconThemeChanged();
}

QString SectionItemsModel::themeIconFile(const QString &theme, const QString &name)
{
    if (theme.isEmpty() || name.isEmpty()) {
        return {};
    }
    QStringList roots = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons/") + theme, QStandardPaths::LocateDirectory);
    roots.prepend(QDir::homePath() + QStringLiteral("/.icons/") + theme);

    QString best;
    int bestSize = -1;
    for (const QString &root : std::as_const(roots)) {
        const KConfig index(root + QStringLiteral("/index.theme"), KConfig::SimpleConfig);
        const KConfigGroup group = index.group(QStringLiteral("Icon Theme"));
        const QStringList directories = group.readEntry("Directories", QStringList()) + group.readEntry("ScaledDirectories", QStringList());
        for (const QString &directory : directories) {
            // Symbolic icons are monochrome glyphs, not dock artwork.
            if (directory.contains(QLatin1String("symbolic"))) {
                continue;
            }
            const KConfigGroup dirGroup = index.group(directory);
            const bool scalable = dirGroup.readEntry("Type", QString()) == QLatin1String("Scalable");
            const int size = scalable ? std::numeric_limits<int>::max() : dirGroup.readEntry("Size", 0) * dirGroup.readEntry("Scale", 1);
            if (size <= bestSize) {
                continue;
            }
            for (const QLatin1String suffix : {QLatin1String(".svg"), QLatin1String(".png")}) {
                const QString candidate = root + QLatin1Char('/') + directory + QLatin1Char('/') + name + suffix;
                if (QFileInfo::exists(candidate)) {
                    best = candidate;
                    bestSize = size;
                    break;
                }
            }
        }
    }
    return best;
}

QVariantList SectionItemsModel::trashIconThemes()
{
    QStringList roots = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons"), QStandardPaths::LocateDirectory);
    roots.prepend(QDir::homePath() + QStringLiteral("/.icons"));

    QMap<QString, QString> themes; // id -> display name
    for (const QString &root : std::as_const(roots)) {
        const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &id : ids) {
            if (themes.contains(id)) {
                continue;
            }
            const QString indexPath = root + QLatin1Char('/') + id + QStringLiteral("/index.theme");
            if (!QFileInfo::exists(indexPath) || themeIconFile(id, QStringLiteral("user-trash")).isEmpty()) {
                continue;
            }
            const KConfig index(indexPath, KConfig::SimpleConfig);
            themes.insert(id, index.group(QStringLiteral("Icon Theme")).readEntry("Name", id));
        }
    }

    QVariantList result;
    for (auto it = themes.cbegin(); it != themes.cend(); ++it) {
        result.append(QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("name"), it.value()}});
    }
    std::sort(result.begin(), result.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return result;
}

int SectionItemsModel::kind(int row) const
{
    if (row < 0 || row >= m_items.size()) {
        return -1;
    }
    return static_cast<int>(m_items.at(row).kind);
}

QString SectionItemsModel::title(int row) const
{
    if (row < 0 || row >= m_items.size()) {
        return {};
    }
    return m_items.at(row).title;
}

void SectionItemsModel::activate(int row)
{
    if (row < 0 || row >= m_items.size()) {
        return;
    }
    const Item &item = m_items.at(row);
    if (item.kind == MinimizedWindow) {
        const QModelIndex index = taskIndexForWindow(item.windowId);
        if (index.isValid()) {
            tasks::TasksModel(m_tasks).requestActivate(index);
        }
        return;
    }
    if (item.url.isValid()) {
        auto *job = new KIO::OpenUrlJob(item.url);
        job->start();
    }
}

QVariantList SectionItemsModel::menuEntries(int row) const
{
    if (row < 0 || row >= m_items.size()) {
        return {};
    }
    const Item &item = m_items.at(row);
    switch (item.kind) {
    case Folder: {
        // macOS: labelled Sort by / Display as / View content as sections,
        // then Options (Remove from Dock, Show in Finder) and Open "<folder>".
        const auto choice = [](const QString &id, const QString &text, bool checked) {
            QVariantMap entry{{QStringLiteral("id"), id}, {QStringLiteral("text"), text}};
            entry.insert(QStringLiteral("checked"), checked);
            return entry;
        };
        const auto label = [](const QString &text) {
            return QVariantMap{{QStringLiteral("label"), text}};
        };
        const auto separator = QVariantMap{{QStringLiteral("separator"), true}};
        return {
            label(i18nc("@title:menu", "Sort by")),
            choice(QStringLiteral("sort:1"), i18nc("@action:inmenu sort", "Name"), item.folderSort == 1),
            choice(QStringLiteral("sort:2"), i18nc("@action:inmenu sort", "Date Added"), item.folderSort == 2),
            choice(QStringLiteral("sort:3"), i18nc("@action:inmenu sort", "Date Modified"), item.folderSort == 3),
            choice(QStringLiteral("sort:4"), i18nc("@action:inmenu sort", "Date Created"), item.folderSort == 4),
            choice(QStringLiteral("sort:5"), i18nc("@action:inmenu sort", "Kind"), item.folderSort == 5),
            separator,
            label(i18nc("@title:menu", "Display as")),
            choice(QStringLiteral("display:1"), i18nc("@action:inmenu display as", "Folder"), item.folderDisplay == DisplayAsFolder),
            choice(QStringLiteral("display:0"), i18nc("@action:inmenu display as", "Stack"), item.folderDisplay == DisplayAsStack),
            separator,
            label(i18nc("@title:menu", "View content as")),
            choice(QStringLiteral("view:1"), i18nc("@action:inmenu view as", "Fan"), item.folderView == ViewFan),
            choice(QStringLiteral("view:2"), i18nc("@action:inmenu view as", "Grid"), item.folderView == ViewGrid),
            choice(QStringLiteral("view:3"), i18nc("@action:inmenu view as", "List"), item.folderView == ViewList),
            choice(QStringLiteral("view:0"), i18nc("@action:inmenu view as", "Automatic"), item.folderView == ViewAutomatic),
            separator,
            QVariantMap{
                {QStringLiteral("text"), i18nc("@title:menu", "Options")},
                {QStringLiteral("submenu"),
                 QVariantList{menuEntry(QStringLiteral("remove"), i18nc("@action:inmenu", "Remove from Dock"), QStringLiteral("list-remove")),
                              menuEntry(QStringLiteral("show"), i18nc("@action:inmenu", "Show in File Manager"), QStringLiteral("system-file-manager"))}}},
            menuEntry(QStringLiteral("open"), i18nc("@action:inmenu %1 is a folder name", "Open \"%1\"", item.title), QStringLiteral("document-open-folder")),
        };
    }
    case File:
        // macOS: Options (Remove from Dock, Show in Finder), then Open.
        return {menuEntry(QStringLiteral("open"), i18nc("@action:inmenu", "Open"), QStringLiteral("document-open")),
                menuEntry(QStringLiteral("show"), i18nc("@action:inmenu", "Show in File Manager"), QStringLiteral("system-file-manager")),
                QVariantMap{{QStringLiteral("separator"), true}},
                menuEntry(QStringLiteral("remove"), i18nc("@action:inmenu", "Remove from Dock"), QStringLiteral("list-remove"))};
    case MinimizedWindow:
        // macOS offers just one entry for a minimized window.
        return {menuEntry(QStringLiteral("open"), i18nc("@action:inmenu %1 is a window title", "Open \"%1\"", item.title), QStringLiteral("window-restore"))};
    case Trash: {
        // macOS: Open, separator, Empty Trash.
        QVariantMap empty = menuEntry(QStringLiteral("empty"), i18nc("@action:inmenu", "Empty Trash"), QStringLiteral("trash-empty"));
        empty.insert(QStringLiteral("enabled"), m_trashFull);
        return {menuEntry(QStringLiteral("open"), i18nc("@action:inmenu", "Open"), QStringLiteral("document-open-folder")),
                QVariantMap{{QStringLiteral("separator"), true}},
                empty};
    }
    default:
        return {};
    }
}

void SectionItemsModel::triggerMenuEntry(int row, const QString &id)
{
    const int folderIndex = folderIndexForRow(row);
    if (folderIndex >= 0) {
        const FolderStack &folder = m_folders.at(folderIndex);
        const QString value = id.section(QLatin1Char(':'), 1);
        if (id.startsWith(QLatin1String("sort:"))) {
            changeFolder(folderIndex, value.toInt(), folder.display, folder.view);
        } else if (id.startsWith(QLatin1String("display:"))) {
            changeFolder(folderIndex, folder.sort, value.toInt(), folder.view);
        } else if (id.startsWith(QLatin1String("view:"))) {
            changeFolder(folderIndex, folder.sort, folder.display, value.toInt());
        } else if (id == QLatin1String("remove")) {
            removeFolder(folderIndex);
        } else if (id == QLatin1String("show")) {
            KIO::highlightInFileManager({folder.url});
        } else if (id == QLatin1String("open")) {
            auto *job = new KIO::OpenUrlJob(folder.url);
            job->start();
        }
        return;
    }
    if (const int fileIndex = entryIndexForRow(row); fileIndex >= 0) {
        if (id == QLatin1String("remove")) {
            removeFolder(fileIndex);
        } else if (id == QLatin1String("show")) {
            KIO::highlightInFileManager({m_folders.at(fileIndex).url});
        } else if (id == QLatin1String("open")) {
            activate(row);
        }
        return;
    }
    if (id == QLatin1String("open")) {
        activate(row);
    } else if (id == QLatin1String("empty") && kind(row) == Trash) {
        // KIO asks for confirmation (honouring "Do not ask again") and
        // updates trashrc, which flips the icon back to empty.
        auto *job = new KIO::DeleteOrTrashJob({}, KIO::AskUserActionInterface::EmptyTrash, KIO::AskUserActionInterface::DefaultConfirmation, this);
        job->start();
    }
}

void SectionItemsModel::publishWindowGeometry(int row, QObject *delegate) const
{
    if (!delegate || kind(row) != MinimizedWindow) {
        return;
    }
    const QModelIndex index = taskIndexForWindow(m_items.at(row).windowId);
    if (index.isValid()) {
        tasks::TasksModel(m_tasks).requestPublishDelegateGeometry(index, QRect{}, delegate);
    }
}

bool SectionItemsModel::acceptsDrop(int row) const
{
    return kind(row) == Trash || folderIndexForRow(row) >= 0;
}

bool SectionItemsModel::dropMoves(const QList<QUrl> &urls, const QUrl &folder, bool copyModifier)
{
    if (copyModifier || !folder.isLocalFile()) {
        return false;
    }
    const QString destinationRoot = QStorageInfo(folder.toLocalFile()).rootPath();
    return std::all_of(urls.cbegin(), urls.cend(), [&destinationRoot](const QUrl &url) {
        return url.isLocalFile() && QStorageInfo(url.toLocalFile()).rootPath() == destinationRoot;
    });
}

bool SectionItemsModel::dropUrls(int row, const QList<QUrl> &urls)
{
    if (urls.isEmpty()) {
        return false;
    }
    if (kind(row) == Trash) {
        // Moving to the Trash is undoable from Dolphin/Ctrl+Z like any KIO trash.
        KIO::Job *job = KIO::trash(urls);
        KIO::FileUndoManager::self()->recordJob(KIO::FileUndoManager::Trash, urls, QUrl(QStringLiteral("trash:/")), job);
        return true;
    }
    const int folderIndex = folderIndexForRow(row);
    if (folderIndex < 0) {
        return false;
    }
    const QUrl folder = m_folders.at(folderIndex).url;
    // Skip the folder itself and items already directly in it.
    QList<QUrl> sources;
    for (const QUrl &url : urls) {
        if (!url.matches(folder, QUrl::StripTrailingSlash)
            && !url.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash).matches(folder, QUrl::StripTrailingSlash)) {
            sources.append(url);
        }
    }
    if (sources.isEmpty()) {
        return false;
    }
    const bool copyModifier = QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ControlModifier);
    const bool moves = dropMoves(sources, folder, copyModifier);
    KIO::CopyJob *job = moves ? KIO::move(sources, folder) : KIO::copy(sources, folder);
    KIO::FileUndoManager::self()->recordCopyJob(job);
    return moves;
}

QModelIndex SectionItemsModel::taskIndexForWindow(const QString &windowId) const
{
    if (!m_tasks || windowId.isEmpty()) {
        return {};
    }
    const auto &roles = tasks::roles();
    const auto matches = [&](const QModelIndex &index) {
        const QVariantList ids = index.data(roles.WinIdList).toList();
        return std::any_of(ids.cbegin(), ids.cend(), [&](const QVariant &id) {
            return id.toString() == windowId;
        });
    };
    for (int row = 0; row < m_tasks->rowCount(); ++row) {
        const QModelIndex parent = m_tasks->index(row, 0);
        if (parent.data(roles.IsGroupParent).toBool()) {
            for (int child = 0; child < m_tasks->rowCount(parent); ++child) {
                const QModelIndex childIndex = m_tasks->index(child, 0, parent);
                if (matches(childIndex)) {
                    return childIndex;
                }
            }
        } else if (matches(parent)) {
            return parent;
        }
    }
    return {};
}

QList<SectionItemsModel::Item> SectionItemsModel::minimizedWindowItems()
{
    QHash<QString, Item> minimized;
    if (m_showMinimizedWindows && m_tasks) {
        const auto &roles = tasks::roles();
        const auto collect = [&](const QModelIndex &index) {
            if (!index.data(roles.IsWindow).toBool() || !index.data(roles.IsMinimized).toBool()) {
                return;
            }
            const QVariantList ids = index.data(roles.WinIdList).toList();
            if (ids.isEmpty()) {
                return;
            }
            const QRect geometry = index.data(roles.Geometry).toRect();
            Item item{
                .kind = MinimizedWindow,
                .title = index.data(Qt::DisplayRole).toString(),
                .iconName = QString(),
                .url = QUrl(),
                .windowId = ids.first().toString(),
                .aspect = geometry.height() > 0 ? qreal(geometry.width()) / geometry.height() : 0,
                .badgeIcon = applicationIconName(index),
            };
            minimized.insert(item.windowId, item);
        };
        for (int row = 0; row < m_tasks->rowCount(); ++row) {
            const QModelIndex parent = m_tasks->index(row, 0);
            if (parent.data(roles.IsGroupParent).toBool()) {
                for (int child = 0; child < m_tasks->rowCount(parent); ++child) {
                    collect(m_tasks->index(child, 0, parent));
                }
            } else {
                collect(parent);
            }
        }
    }

    // Keep minimize order: drop restored windows, append newly minimized ones.
    m_minimizeOrder.erase(std::remove_if(m_minimizeOrder.begin(),
                                         m_minimizeOrder.end(),
                                         [&](const QString &id) {
                                             return !minimized.contains(id);
                                         }),
                          m_minimizeOrder.end());
    QStringList fresh;
    for (auto it = minimized.cbegin(); it != minimized.cend(); ++it) {
        if (!m_minimizeOrder.contains(it.key())) {
            fresh.append(it.key());
        }
    }
    std::sort(fresh.begin(), fresh.end()); // deterministic when several appear at once
    m_minimizeOrder.append(fresh);

    QList<Item> items;
    items.reserve(m_minimizeOrder.size());
    for (const QString &id : std::as_const(m_minimizeOrder)) {
        Item item = minimized.value(id);
        item.streamActive = true;
        items.append(std::move(item));
    }
    return items;
}

QString SectionItemsModel::trashIconForTheme(const QString &theme, bool full)
{
    if (theme == QLatin1String("krema")) {
        const bool dark = QGuiApplication::instance() && QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
        return QStringLiteral("qrc:/icons/trash/krema-trash-%1-%2.svg")
            .arg(full ? QStringLiteral("full") : QStringLiteral("empty"), dark ? QStringLiteral("dark") : QStringLiteral("light"));
    }
    const QString name = full ? QStringLiteral("user-trash-full") : QStringLiteral("user-trash");
    const QString file = themeIconFile(theme, name);
    return file.isEmpty() ? name : file;
}

QString SectionItemsModel::trashIconName() const
{
    return trashIconForTheme(m_trashIconTheme, m_trashFull);
}

SectionItemsModel::Item SectionItemsModel::trashItem() const
{
    return {
        .kind = Trash,
        .title = i18nc("@info:tooltip dock item", "Trash"),
        .iconName = trashIconName(),
        .url = QUrl(QStringLiteral("trash:/")),
    };
}

void SectionItemsModel::scheduleRebuild()
{
    if (m_rebuildPending) {
        return;
    }
    // Coalesce bursts of task-model changes into one pass after they settle.
    m_rebuildPending = true;
    QMetaObject::invokeMethod(
        this,
        [this]() {
            m_rebuildPending = false;
            rebuild();
        },
        Qt::QueuedConnection);
}

void SectionItemsModel::rebuild()
{
    // macOS order: folders, minimized windows (in minimize order), Trash.
    QList<Item> items = folderItems();
    items.append(minimizedWindowItems());
    if (m_showTrash) {
        items.append(trashItem());
    }
    applyItems(items);
}

void SectionItemsModel::applyItems(const QList<Item> &items)
{
    QStringList wanted;
    wanted.reserve(items.size());
    for (const Item &item : items) {
        wanted.append(item.key());
    }

    // 1. Remove rows that are gone (from the end, so rows above stay valid).
    for (int row = static_cast<int>(m_items.size()) - 1; row >= 0; --row) {
        if (!wanted.contains(m_items.at(row).key())) {
            beginRemoveRows({}, row, row);
            m_items.removeAt(row);
            endRemoveRows();
        }
    }
    // 2. Walk the wanted list in order: a kept row found further down moves
    //    up (the user reordered folders and files), a new row is inserted.
    for (int row = 0; row < items.size(); ++row) {
        if (row < m_items.size() && m_items.at(row).key() == wanted.at(row)) {
            continue;
        }
        int from = -1;
        for (int later = row + 1; later < m_items.size(); ++later) {
            if (m_items.at(later).key() == wanted.at(row)) {
                from = later;
                break;
            }
        }
        if (from >= 0) {
            beginMoveRows({}, from, from, {}, row);
            m_items.move(from, row);
            endMoveRows();
        } else {
            beginInsertRows({}, row, row);
            m_items.insert(row, items.at(row));
            endInsertRows();
        }
    }
    // 3. Refresh changed data in place.
    for (int row = 0; row < items.size(); ++row) {
        const Item &now = items.at(row);
        Item &old = m_items[row];
        if (old.title != now.title || old.iconName != now.iconName || old.aspect != now.aspect || old.badgeIcon != now.badgeIcon
            || old.stackIcons != now.stackIcons || old.stackPreviews != now.stackPreviews || old.folderDisplay != now.folderDisplay
            || old.folderView != now.folderView || old.folderSort != now.folderSort || old.streamActive != now.streamActive) {
            old = now;
            const QModelIndex idx = index(row, 0);
            Q_EMIT dataChanged(idx, idx);
        }
    }
}

void SectionItemsModel::refreshTrashState()
{
    const bool full = readTrashFull();
    if (full == m_trashFull) {
        return;
    }
    m_trashFull = full;
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].kind == Trash) {
            m_items[row] = trashItem();
            const QModelIndex idx = index(row, 0);
            Q_EMIT dataChanged(idx, idx, {SectionIconRole});
        }
    }
    Q_EMIT trashFullChanged();
}

} // namespace krema
