// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "folderstacks.h"

#include "openpath.h"
#include "trashmanager.h"
#include "utils/offthread.h"
#include "utils/plaintextundo.h"

#include <KIO/CopyJob>
#include <KIO/FileUndoManager>
#include <KJobUiDelegate>
#include <KLocalizedString>
#include <KSandbox>

#include <QActionGroup>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMenu>

#include <algorithm>
#include <array>
#include <ctime>
#include <memory>
#include <utility>

namespace krema
{

namespace
{

constexpr std::chrono::seconds Patience{3};

// As written to the settings; the position is the value of the enum.
constexpr std::array ViewNames{"auto", "fan", "grid", "list"};
constexpr std::array SortNames{"name", "modified", "created", "type", "size"};

template<typename Enum, std::size_t Size>
Enum named(const std::array<const char *, Size> &names, QStringView name)
{
    const auto found = std::ranges::find_if(names, [name](const char *known) {
        return name == QLatin1String(known);
    });
    return found == names.end() ? Enum{} : static_cast<Enum>(found - names.begin());
}

/// The local file or folder @p url names, in one spelling.
QUrl normalized(const QUrl &url)
{
    if (!url.isLocalFile() || !url.host().isEmpty()) {
        return {};
    }
    return QUrl::fromLocalFile(url.toLocalFile()).adjusted(QUrl::StripTrailingSlash | QUrl::NormalizePathSegments);
}

/// Names what a look-up touches, for offThreadOnce().
QString placeOf(const QString &what, const QList<QUrl> &urls)
{
    return what + QLatin1Char(' ') + QUrl::toStringList(urls, QUrl::FullyEncoded).join(QLatin1Char(' '));
}

qint64 nanoseconds(const timespec &time)
{
    return qint64(time.tv_sec) * 1'000'000'000 + time.tv_nsec;
}

/// Time of the last change in ns, 0 if there is no such file.
qint64 modifiedAt(const QString &path)
{
    struct stat info{};
    return ::lstat(QFile::encodeName(path).constData(), &info) == 0 ? nanoseconds(info.st_mtim) : 0;
}

/// The clock that file systems take the time of birth from.
qint64 fileClock()
{
    timespec now{};
    ::clock_gettime(CLOCK_REALTIME_COARSE, &now);
    return nanoseconds(now);
}

struct DropFacts {
    QList<QUrl> urls; ///< those that are not in the folder yet
    bool possible = false;
    bool sameDrive = false;
    bool undoable = false; ///< files put there can be identified at once
    QHash<QString, FolderStacks::Origin> origins;
};

/// Slow on a slow mount.
DropFacts lookAtDrop(const QList<QUrl> &urls, const QString &folder)
{
    DropFacts facts;
    const QString target = QFileInfo(folder).canonicalFilePath();
    const QFileInfo targetInfo(target);
    if (target.isEmpty() || !targetInfo.isDir() || !targetInfo.isWritable() || !TrashManager::canMove(urls)
        || !TrashManager::canMove({QUrl::fromLocalFile(target)})) {
        return facts;
    }
    facts.sameDrive = true;
    facts.undoable = isLocalDisk(target);
    const std::optional<FileId> drive = FileId::at(target);
    for (const QUrl &url : urls) {
        const QFileInfo file(url.adjusted(QUrl::StripTrailingSlash).toLocalFile());
        // Not a folder into itself.
        const QString resolved = file.isSymbolicLink() ? QString() : file.canonicalFilePath();
        if (resolved == target || (!resolved.isEmpty() && target.startsWith(resolved + QLatin1Char('/')))) {
            return facts;
        }
        if (QFileInfo(file.path()).canonicalFilePath() == target) {
            continue;
        }
        facts.urls.append(QUrl::fromLocalFile(file.filePath()));
        const std::optional<FileId> id = FileId::at(file.filePath());
        const std::optional<FileId> parent = FileId::ofFolder(file.path());
        // By the folder a file is in: on an overlay file system (containers, live
        // systems) files have another device number than the folders around them.
        const std::optional<FileId> &place = id && S_ISDIR(id->type) ? id : parent;
        facts.sameDrive = facts.sameDrive && drive && id && place && place->device == drive->device;
        if (id && parent) {
            facts.origins.insert(file.filePath(), {.file = *id, .folder = *parent});
        }
    }
    facts.possible = true;
    return facts;
}

} // namespace

QString FolderStacks::Entry::toString() const
{
    // An encoded URL has no spaces.
    QString text = url.toString(QUrl::FullyEncoded);
    if (!isFolder) {
        return text + QStringLiteral(" file");
    }
    if (view != View::Automatic) {
        text += QStringLiteral(" view=") + QLatin1String(ViewNames.at(static_cast<int>(view)));
    }
    if (sort != FolderSort::Name) {
        text += QStringLiteral(" sort=") + QLatin1String(SortNames.at(static_cast<int>(sort)));
    }
    return text;
}

FolderStacks::Entry FolderStacks::Entry::fromString(const QString &text)
{
    Entry entry;
    const QList<QStringView> words = QStringView(text).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        return entry;
    }
    entry.url = normalized(QUrl(words.first().toString()));
    for (const QStringView word : words.sliced(1)) {
        if (word == QLatin1String("file")) {
            entry.isFolder = false;
        } else if (word.startsWith(QLatin1String("view="))) {
            entry.view = named<View>(ViewNames, word.sliced(5));
        } else if (word.startsWith(QLatin1String("sort="))) {
            entry.sort = named<FolderSort>(SortNames, word.sliced(5));
        }
    }
    entry.iconName = entry.isFolder ? QStringLiteral("folder") : QStringLiteral("unknown");
    return entry;
}

FolderStacks::FolderStacks(QObject *parent)
    : DockItemSource(parent)
{
    connect(this, &QAbstractItemModel::rowsInserted, this, &FolderStacks::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &FolderStacks::countChanged);
}

bool FolderStacks::isAvailable()
{
    return !KSandbox::isFlatpak();
}

QStringList FolderStacks::entries() const
{
    QStringList texts;
    texts.reserve(m_entries.size());
    for (const Entry &entry : m_entries) {
        texts.append(entry.toString());
    }
    return texts;
}

void FolderStacks::setEntries(const QStringList &entries)
{
    QList<Entry> wanted;
    for (const QString &text : entries) {
        const Entry entry = Entry::fromString(text);
        const bool known = std::ranges::contains(wanted, entry.url, &Entry::url);
        if (entry.url.isValid() && !entry.url.isEmpty() && !known) {
            wanted.append(entry);
        }
    }
    apply(wanted);
}

void FolderStacks::apply(const QList<Entry> &entries)
{
    for (int row = count() - 1; row >= 0; --row) {
        const Entry &entry = m_entries.at(row);
        const bool stays = std::ranges::any_of(entries, [&entry](const Entry &other) {
            return other.url == entry.url && other.isFolder == entry.isFolder;
        });
        if (!stays) {
            beginRemoveRows({}, row, row);
            m_entries.removeAt(row);
            endRemoveRows();
        }
    }
    for (int row = 0; row < entries.size(); ++row) {
        const Entry &wanted = entries.at(row);
        const int from = rowOf(wanted.url);
        if (from < 0) {
            beginInsertRows({}, row, row);
            m_entries.insert(row, wanted);
            endInsertRows();
            continue;
        }
        if (from != row) {
            beginMoveRows({}, from, from, {}, row); // always upwards
            m_entries.move(from, row);
            endMoveRows();
        }
        Entry &entry = m_entries[row];
        entry.view = wanted.view;
        entry.sort = wanted.sort;
    }
    Q_EMIT itemsChanged();
    if (m_mayLookUp) {
        lookUpIcons();
    }
}

void FolderStacks::lookUpIcons()
{
    m_mayLookUp = true;
    const auto unknown = std::ranges::find(m_entries, false, &Entry::iconKnown);
    // Two threads may hang on dead mounts, not more.
    if (m_lookingUp || unknown == m_entries.end() || m_silent >= 2) {
        return;
    }
    m_lookingUp = true;
    const QUrl url = unknown->url;
    const auto look = [url]() {
        return QFileInfo::exists(url.toLocalFile()) ? themeIconFor(url.toLocalFile()) : QString();
    };
    offThread(this, Patience, look, [this, url](const std::optional<QString> &iconName) {
        m_lookingUp = false;
        if (!iconName) {
            ++m_silent;
        }
        if (const int row = rowOf(url); row >= 0) {
            Entry &entry = m_entries[row];
            entry.iconKnown = true;
            const QString found = iconName.value_or(QString());
            if (!found.isEmpty() && found != entry.iconName) {
                entry.iconName = found;
                Q_EMIT dataChanged(index(row), index(row), {Qt::DecorationRole});
                Q_EMIT itemsChanged();
            }
        }
        lookUpIcons();
    });
}

QStringList FolderStacks::withUrl(const QUrl &url, bool isFolder) const
{
    QStringList texts = entries();
    Entry entry;
    entry.url = normalized(url);
    entry.isFolder = isFolder;
    if (!entry.url.isEmpty() && rowOf(entry.url) < 0) {
        texts.append(entry.toString());
    }
    return texts;
}

QStringList FolderStacks::withView(int row, int view) const
{
    QStringList texts = entries();
    if (row >= 0 && row < count() && view >= 0 && view < static_cast<int>(ViewNames.size())) {
        Entry entry = m_entries.at(row);
        entry.view = static_cast<View>(view);
        texts[row] = entry.toString();
    }
    return texts;
}

void FolderStacks::add(const QList<QUrl> &urls, int row)
{
    if (urls.size() > MaxAdded) {
        showPlainTextError(i18ncp("@info",
                                  "Nothing was added to the dock: more than %1 file at once.",
                                  "Nothing was added to the dock: more than %1 files at once.",
                                  MaxAdded));
        return;
    }
    const auto look = [urls]() {
        QList<Entry> found;
        for (const QUrl &url : urls) {
            const QUrl clean = normalized(url);
            const QFileInfo info(clean.toLocalFile());
            if (clean.isEmpty() || !info.exists()) {
                continue;
            }
            Entry entry = Entry::fromString(clean.toString(QUrl::FullyEncoded) + (info.isDir() ? QString() : QStringLiteral(" file")));
            entry.iconName = themeIconFor(clean.toLocalFile());
            entry.iconKnown = true;
            found.append(entry);
        }
        return found;
    };
    const auto done = [this, row](const std::optional<QList<Entry>> &found) {
        if (!found || found->isEmpty()) {
            showPlainTextError(i18nc("@info", "Nothing was added to the dock: only files and folders of this computer can be."));
            return;
        }
        QList<Entry> wanted = m_entries;
        qsizetype at = std::clamp<qsizetype>(row, 0, wanted.size());
        for (Entry entry : *found) {
            const auto known = std::ranges::find(wanted, entry.url, &Entry::url);
            if (known != wanted.end()) {
                if (known->isFolder == entry.isFolder) {
                    entry = *known;
                }
                at -= known - wanted.begin() < at ? 1 : 0;
                wanted.erase(known);
            }
            wanted.insert(at++, entry);
        }
        apply(wanted);
        Q_EMIT entriesChanged();
    };
    if (!offThreadOnce(this, placeOf(QStringLiteral("add"), urls), Patience, look, done)) {
        done(std::nullopt);
    }
}

void FolderStacks::drop(const QString &key, const QList<QUrl> &urls, bool copy)
{
    const int row = rowOf(key);
    if (row < 0 || !m_entries.at(row).isFolder || urls.isEmpty()) {
        return;
    }
    const auto refuse = [folder = path(row)]() {
        showPlainTextError(
            i18nc("@info %1 is a folder name", "Nothing was moved or copied to “%1”. The folder may be read-only or not available.", folderName(folder)));
    };
    const auto done = [this, refuse, key, copy, folder = m_entries.at(row).url](const std::optional<DropFacts> &facts) {
        if (!facts || !facts->possible) {
            refuse();
            return;
        }
        if (facts->urls.isEmpty()) {
            return; // everything is there already
        }
        // Without the Overwrite flag KIO asks when a name is taken.
        const bool moves = !copy && facts->sameDrive;
        KIO::CopyJob *job = moves ? KIO::move(facts->urls, folder) : KIO::copy(facts->urls, folder);
        showErrorInPlainText(job);
        if (facts->undoable) {
            follow(job, key, facts->origins);
        }
    };
    // First the folder alone: one that does not answer holds one thread, whatever
    // is dropped on it, and files that do not answer keep no other out of it.
    const auto answers = [folder = path(row)]() {
        return QFileInfo(folder).isDir();
    };
    const auto lookAtFiles = [this, urls, refuse, done, folder = path(row)](const std::optional<bool> &answered) {
        const auto look = [urls, folder]() {
            return lookAtDrop(urls, folder);
        };
        if (!answered.value_or(false) || !offThreadOnce(this, placeOf(QStringLiteral("drop"), urls), Patience, look, done)) {
            refuse();
        }
    };
    if (!offThreadOnce(this, QStringLiteral("into:") + path(row), Patience, answers, lookAtFiles)) {
        refuse();
    }
}

void FolderStacks::follow(KIO::CopyJob *job, const QString &key, const QHash<QString, Origin> &origins)
{
    enum class What {
        File,
        Directory,
        Link,
    };
    struct Seen {
        quint64 before = 0;
        qint64 lastStep = fileClock();
        QList<Transfer> files;
        bool certain = true;
    };
    const auto seen = std::make_shared<Seen>();
    const bool moves = job->operationMode() == KIO::CopyJob::Move;
    // KIO undoes by name, and checks only copied files, not links. So know each
    // file as soon as it is there: later, another one may have its name.
    const auto note = [seen, moves, origins](const QUrl &from, const QUrl &to, What what, const QDateTime &modified) {
        const qint64 lastStep = std::exchange(seen->lastStep, fileClock());
        const auto path = [](const QUrl &url) {
            return url.adjusted(QUrl::StripTrailingSlash).toLocalFile();
        };
        const std::optional<FileId> file = FileId::at(path(to));
        const auto origin = origins.constFind(path(from));
        const qint64 now = !moves && what == What::File ? modifiedAt(path(to)) : 0;
        if (!file || file->born == 0) {
            // Without a time of birth, a new file with a used inode number passes
            // for the old one.
            seen->certain = false;
        } else if (!moves && what == What::Directory && file->born < lastStep) {
            // KIO tells no difference between a directory that it made and one
            // that was there and got the files. It would remove the latter, too.
            seen->certain = false;
        } else if (!moves && what == What::File && now / 1'000'000'000 != modified.toSecsSinceEpoch()) {
            // This disk keeps the time less exactly, which KIO takes for a change.
            seen->certain = false;
        } else if (moves && (origin == origins.cend() || origin->file != *file)) {
            seen->certain = false;
        } else if (moves) {
            seen->files.append({.from = path(from), .home = origin->folder, .to = path(to), .file = *file});
        } else {
            seen->files.append({.from = {}, .home = {}, .to = path(to), .file = *file, .modified = now});
        }
    };
    connect(job, &KIO::CopyJob::copyingDone, this, [note](KIO::Job *, const QUrl &from, const QUrl &to, const QDateTime &modified, bool directory) {
        note(from, to, directory ? What::Directory : What::File, modified);
    });
    connect(job, &KIO::CopyJob::copyingLinkDone, this, [note](KIO::Job *, const QUrl &from, const QString &, const QUrl &to) {
        note(from, to, What::Link, {});
    });

    // KIO records no command for a job of which everything was skipped, nor for
    // one that failed. So look before and after it handles the result.
    auto *manager = KIO::FileUndoManager::self();
    connect(job, &KJob::result, this, [seen, manager]() {
        seen->before = manager->currentCommandSerialNumber();
    });
    manager->recordCopyJob(job);
    connect(job, &KJob::result, this, [this, seen, manager, key]() {
        const quint64 id = manager->currentCommandSerialNumber();
        if (id != 0 && id != seen->before && seen->certain) {
            m_drop = {.id = id, .key = key, .files = std::move(seen->files)};
        }
    });
}

quint64 FolderStacks::undoableDrop(const QString &key) const
{
    // Asked for only after a drop, as asking creates KIO's undo history.
    if (m_drop.id == 0 || m_drop.key != key) {
        return 0;
    }
    const auto *manager = KIO::FileUndoManager::self();
    return manager->isUndoAvailable() && manager->currentCommandSerialNumber() == m_drop.id ? m_drop.id : 0;
}

void FolderStacks::undo(quint64 id)
{
    if (id == 0 || undoableDrop(m_drop.key) != id) {
        return; // something else is the latest by now
    }
    // All or nothing: KIO forgets the rest when one file fails.
    const auto look = [files = m_drop.files]() {
        for (const Transfer &transfer : files) {
            const bool returns = !transfer.from.isEmpty();
            if (FileId::at(transfer.to) != transfer.file || (transfer.modified != 0 && modifiedAt(transfer.to) != transfer.modified)
                || (returns && (FileId::at(transfer.from) || FileId::ofFolder(QFileInfo(transfer.from).path()) != transfer.home))) {
                return transfer.to;
            }
        }
        return QString();
    };
    offThread(this, Patience, look, [this, id](const std::optional<QString> &wrong) {
        if (!wrong) {
            showPlainTextError(i18nc("@info", "Nothing was undone: the files do not respond."));
            Q_EMIT undoRefused();
        } else if (!wrong->isEmpty()) {
            showPlainTextError(PlainTextUndo::notTheSame(*wrong));
            Q_EMIT undoRefused();
        } else if (undoableDrop(m_drop.key) == id) {
            PlainTextUndo::install();
            KIO::FileUndoManager::self()->undo();
        }
    });
}

QVariantList FolderStacks::items() const
{
    QVariantList items;
    items.reserve(count());
    for (int row = 0; row < count(); ++row) {
        const Entry &entry = m_entries.at(row);
        items.append(QVariantMap{
            {QStringLiteral("key"), key(row)},
            {QStringLiteral("name"), folderName(path(row))},
            {QStringLiteral("icon"), entry.iconName},
            {QStringLiteral("isFolder"), entry.isFolder},
            {QStringLiteral("view"), static_cast<int>(entry.view)},
            {QStringLiteral("entry"), entry.toString()},
        });
    }
    return items;
}

int FolderStacks::count() const
{
    return static_cast<int>(m_entries.size());
}

int FolderStacks::rowOf(const QUrl &url) const
{
    const auto found = std::ranges::find(m_entries, url, &Entry::url);
    return found == m_entries.cend() ? -1 : static_cast<int>(found - m_entries.cbegin());
}

int FolderStacks::rowOf(const QString &key) const
{
    for (int row = 0; row < count(); ++row) {
        if (this->key(row) == key) {
            return row;
        }
    }
    return -1;
}

QString FolderStacks::path(int row) const
{
    return m_entries.at(row).url.toLocalFile();
}

FolderStacks::View FolderStacks::view(int row) const
{
    return m_entries.at(row).view;
}

FolderSort FolderStacks::sort(int row) const
{
    return m_entries.at(row).sort;
}

int FolderStacks::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant FolderStacks::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Entry &entry = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return folderName(entry.url.toLocalFile());
    case Qt::DecorationRole:
        return QIcon::fromTheme(entry.iconName);
    case IsFolderRole:
        return entry.isFolder;
    default:
        return {};
    }
}

QHash<int, QByteArray> FolderStacks::roleNames() const
{
    QHash<int, QByteArray> names = DockItemSource::roleNames();
    names.insert(IsFolderRole, QByteArrayLiteral("IsFolder"));
    return names;
}

QString FolderStacks::kind() const
{
    return QStringLiteral("stack");
}

DockItemSource::Section FolderStacks::section() const
{
    return Section::Rest;
}

QString FolderStacks::key(int row) const
{
    return m_entries.at(row).url.toString(QUrl::FullyEncoded);
}

QString FolderStacks::iconName(int row) const
{
    return m_entries.at(row).iconName;
}

bool FolderStacks::opensPopup(int row) const
{
    return m_entries.at(row).isFolder;
}

bool FolderStacks::open(int row)
{
    openPath(this, path(row));
    return false;
}

void FolderStacks::change(const QString &key, const std::function<void(Entry &)> &how)
{
    if (const int row = rowOf(key); row >= 0) {
        QList<Entry> entries = m_entries;
        how(entries[row]);
        apply(entries);
        Q_EMIT entriesChanged();
    }
}

void FolderStacks::addActions(QMenu *menu, int row)
{
    const QString id = key(row);
    const Entry &entry = m_entries.at(row);

    if (entry.isFolder) {
        const auto choices = [menu](const QString &title, const QString &icon, const QStringList &names, int current, const std::function<void(int)> &choose) {
            QMenu *submenu = menu->addMenu(QIcon::fromTheme(icon), title);
            auto *group = new QActionGroup(submenu);
            for (int i = 0; i < names.size(); ++i) {
                QAction *action = submenu->addAction(names.at(i), submenu, [choose, i]() {
                    choose(i);
                });
                action->setCheckable(true);
                action->setChecked(i == current);
                group->addAction(action);
            }
        };
        choices(i18nc("@title:menu how a folder is shown", "View"),
                QStringLiteral("view-list-icons"),
                {i18nc("@item:inmenu folder view", "Automatic"),
                 i18nc("@item:inmenu folder view", "Fan"),
                 i18nc("@item:inmenu folder view", "Grid"),
                 i18nc("@item:inmenu folder view", "List")},
                static_cast<int>(entry.view),
                [this, id](int view) {
                    change(id, [view](Entry &entry) {
                        entry.view = static_cast<View>(view);
                    });
                });
        choices(i18nc("@title:menu", "Sort By"),
                QStringLiteral("view-sort"),
                {i18nc("@item:inmenu sort by", "Name"),
                 i18nc("@item:inmenu sort by", "Date Modified"),
                 i18nc("@item:inmenu sort by", "Date Created"),
                 i18nc("@item:inmenu sort by", "Type"),
                 i18nc("@item:inmenu sort by", "Size")},
                static_cast<int>(entry.sort),
                [this, id](int sort) {
                    change(id, [sort](Entry &entry) {
                        entry.sort = static_cast<FolderSort>(sort);
                    });
                });
        menu->addSeparator();
    }

    menu->addAction(QIcon::fromTheme(entry.isFolder ? QStringLiteral("system-file-manager") : QStringLiteral("document-open")),
                    entry.isFolder ? i18nc("@action:inmenu", "Open in File Manager") : i18nc("@action:inmenu", "Open"),
                    this,
                    [this, path = path(row)]() {
                        openPath(this, path);
                    });
    if (!entry.isFolder) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")),
                        i18nc("@action:inmenu", "Open Containing Folder"),
                        this,
                        [this, path = path(row)]() {
                            openPath(this, QFileInfo(path).path());
                        });
    }

    if (const quint64 drop = undoableDrop(id)) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-undo")), KIO::FileUndoManager::self()->undoText(), this, [this, drop]() {
            undo(drop);
        });
    }
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("window-unpin")), i18nc("@action:inmenu", "Remove from Dock"), this, [this, id]() {
        if (const int row = rowOf(id); row >= 0) {
            remove(row);
        }
    });
}

bool FolderStacks::isMovable() const
{
    return true;
}

bool FolderStacks::move(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= count() || to >= count()) {
        return false;
    }
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_entries.move(from, to);
    endMoveRows();
    Q_EMIT itemsChanged();
    Q_EMIT entriesChanged();
    return true;
}

bool FolderStacks::isRemovable() const
{
    return true;
}

void FolderStacks::remove(int row)
{
    beginRemoveRows({}, row, row);
    m_entries.removeAt(row);
    endRemoveRows();
    Q_EMIT itemsChanged();
    Q_EMIT entriesChanged();
}

} // namespace krema
