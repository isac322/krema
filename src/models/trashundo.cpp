// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "trashundo.h"

#include "trashmanager.h"
#include "utils/offthread.h"
#include "utils/plaintexterrors.h"

#include <KIO/CopyJob>
#include <KIO/DeleteOrTrashJob>
#include <KIO/FileUndoManager>
#include <KIO/SimpleJob>
#include <KLocalizedString>
#include <KStringHandler>

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

#include <algorithm>
#include <cerrno>
#include <memory>
#include <optional>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using KIO::FileUndoManager;

namespace krema
{

namespace
{

constexpr std::chrono::seconds Patience{3};

/// KIO's undo starts at most this long after the last look at any file or
/// folder began, however slow the drive or this program is. Another program can
/// go unnoticed for that long, and until KIO gets to the file.
constexpr std::chrono::milliseconds LastLook{500};

/// The default one opens a message box.
class UndoErrors : public FileUndoManager::UiInterface
{
public:
    void jobError(KIO::Job *job) override
    {
        auto *delegate = new PlainTextErrors;
        job->setUiDelegate(delegate); // owns it
        delegate->showErrorMessage();
    }
};

/// ID and NAME of trash:/ID-NAME.
std::pair<QString, QString> splitTrashUrl(const QUrl &url)
{
    const QString path = url.path().mid(1);
    const qsizetype dash = path.indexOf(QLatin1Char('-'));
    return {path.left(dash), path.mid(dash + 1)};
}

enum class Problem {
    None,
    Gone,
    Changed,
    Unreachable,
    Remounted,
    NotListed,
    NotLast,
    Busy,
    Changing,
    TooSlow,
    Taken,
    NoFolder,
    OtherFolder,
    NoAccess,
};

struct Finding {
    Problem problem = Problem::None;
    QString path;
    TrashUndo::Clock::time_point lookedAt; ///< when the last look at everything began
};

bool isMissing(int error)
{
    return error == ENOENT || error == ENOTDIR;
}

/// Of the entry itself, also if it is a link. Leaves errno.
std::optional<TrashUndo::FileId> fileId(const QString &path)
{
    struct stat info;
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0) {
        return {};
    }
    return TrashUndo::FileId{
        .device = info.st_dev,
        .inode = info.st_ino,
        .type = info.st_mode & S_IFMT,
        .size = info.st_size,
        .seconds = info.st_mtim.tv_sec,
        .nanoseconds = info.st_mtim.tv_nsec,
    };
}

/// Behind symbolic links. Leaves errno.
std::optional<TrashUndo::Folder> folderId(const QString &path)
{
    struct stat info;
    if (::stat(QFile::encodeName(path).constData(), &info) != 0) {
        return {};
    }
    if (!S_ISDIR(info.st_mode)) {
        errno = ENOTDIR;
        return {};
    }
    return TrashUndo::Folder{.path = QFileInfo(path).canonicalFilePath(), .device = info.st_dev, .inode = info.st_ino};
}

/// Whether @p trashed is what became of @p source.
bool isSameFile(const TrashUndo::FileId &source, const TrashUndo::FileId &trashed)
{
    if (source.device == trashed.device) {
        return source == trashed;
    }
    // Copied, as between Btrfs subvolumes. A copy keeps the time, on some file
    // systems without fractions, and directories have a size of their own.
    return source.type == trashed.type && source.seconds == trashed.seconds && (source.size == trashed.size || S_ISDIR(source.type));
}

QString storedFile(const TrashUndo::Item &item)
{
    return item.trash + QLatin1String("/files/") + splitTrashUrl(item.trashed).second;
}

struct Record {
    Problem problem = Problem::None;
    QByteArray text;
};

Record readRecord(const TrashUndo::Item &item)
{
    // Other programs can put anything here: no links, nothing that blocks, no
    // more than a record can have. KIO writes a path and a date.
    constexpr qint64 MaxSize = 64 * 1024;
    const QString path = item.trash + QLatin1String("/info/") + splitTrashUrl(item.trashed).second + QLatin1String(".trashinfo");
    const int descriptor = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (descriptor < 0) {
        const bool replaced = errno == ELOOP || errno == ENXIO; // a link, a socket
        return {.problem = replaced ? Problem::Changed : isMissing(errno) ? Problem::Gone : Problem::Unreachable, .text = {}};
    }
    QFile file;
    if (!file.open(descriptor, QIODevice::ReadOnly | QIODevice::Unbuffered, QFileDevice::AutoCloseHandle)) {
        ::close(descriptor);
        return {.problem = Problem::Unreachable, .text = {}};
    }
    struct stat info;
    if (::fstat(descriptor, &info) != 0) {
        return {.problem = Problem::Unreachable, .text = {}};
    }
    if (!S_ISREG(info.st_mode) || info.st_size > MaxSize) {
        return {.problem = Problem::Changed, .text = {}};
    }
    const QByteArray text = file.read(MaxSize + 1);
    if (file.error() != QFileDevice::NoError) {
        return {.problem = Problem::Unreachable, .text = {}};
    }
    if (text.size() > MaxSize) {
        return {.problem = Problem::Changed, .text = {}};
    }
    return {.problem = Problem::None, .text = text};
}

/// Whether the .trashinfo of @p item says it was where its source was.
bool namesSource(const TrashUndo::Item &item)
{
    const QList<QByteArray> lines = item.record.split('\n');
    const auto line = std::ranges::find_if(lines, [](const QByteArray &line) {
        return line.startsWith("Path=");
    });
    if (line == lines.cend()) {
        return false;
    }
    QString path = QFile::decodeName(QByteArray::fromPercentEncoding(line->mid(5)));
    if (!path.startsWith(QLatin1Char('/'))) {
        // Relative to the volume, whose trash is .Trash-UID or .Trash/UID.
        QString top = QFileInfo(item.trash).path();
        if (top.endsWith(QLatin1String("/.Trash"))) {
            top = QFileInfo(top).path();
        }
        path = QDir(top).filePath(path);
    }
    return path == item.source.path || path == QDir(item.source.folder.path).filePath(QFileInfo(item.source.path).fileName());
}

/// An unmounted volume leaves an empty directory of another file system, or none.
bool isVolumeThere(const TrashUndo::Item &item)
{
    const auto parent = folderId(QFileInfo(item.trash).path());
    return parent && parent->device == item.device;
}

Problem compareWithTrash(const TrashUndo::Item &item)
{
    const auto file = fileId(storedFile(item));
    if (!file) {
        return isMissing(errno) ? Problem::Gone : Problem::Unreachable;
    }
    if (*file != item.file) {
        return Problem::Changed;
    }
    const Record record = readRecord(item);
    if (record.problem != Problem::None) {
        return record.problem;
    }
    return record.text == item.record ? Problem::None : Problem::Changed;
}

Problem problemInTrash(const TrashUndo::Item &item)
{
    if (!isVolumeThere(item)) {
        return Problem::Unreachable;
    }
    const Problem problem = compareWithTrash(item);
    // The volume may have gone away in between.
    return problem == Problem::None || isVolumeThere(item) ? problem : Problem::Unreachable;
}

/// Whether some of @p items left the trash. Otherwise one that cannot be
/// reached now, if any.
Finding checkTrash(const QList<TrashUndo::Item> &items)
{
    Finding found;
    for (const TrashUndo::Item &item : items) {
        const Problem problem = problemInTrash(item);
        if (problem == Problem::Gone || problem == Problem::Changed) {
            return {.problem = problem, .path = item.source.path, .lookedAt = {}};
        }
        if (problem != Problem::None) {
            found = {.problem = problem, .path = item.source.path, .lookedAt = {}};
        }
    }
    return found;
}

Problem problemAtOrigin(const TrashUndo::Item &item)
{
    const QString path = QFileInfo(item.source.path).path();
    const auto folder = folderId(path);
    if (!folder) {
        return isMissing(errno) ? Problem::NoFolder : errno == EACCES ? Problem::NoAccess : Problem::Unreachable;
    }
    if (*folder != item.source.folder) {
        return Problem::OtherFolder;
    }
    if (::access(QFile::encodeName(path).constData(), W_OK | X_OK) != 0) {
        return Problem::NoAccess;
    }
    if (fileId(item.source.path)) {
        return Problem::Taken;
    }
    return isMissing(errno) ? Problem::None : Problem::Unreachable;
}

/// The first reason not to put @p items back where they were.
Finding checkOrigins(const QList<TrashUndo::Item> &items, const TrashUndo::Volumes &volumes)
{
    for (const TrashUndo::Item &item : items) {
        // KIO will go by the URL.
        Problem problem = Problem::None;
        switch (TrashUndo::listing(item, volumes)) {
        case TrashUndo::Listing::Same:
            problem = problemAtOrigin(item);
            break;
        case TrashUndo::Listing::Moved:
            problem = Problem::Remounted;
            break;
        case TrashUndo::Listing::Missing:
            problem = Problem::NotListed;
            break;
        case TrashUndo::Listing::NoAnswer:
            problem = Problem::Unreachable;
            break;
        }
        if (problem != Problem::None) {
            return {.problem = problem, .path = item.source.path, .lookedAt = {}};
        }
    }
    return {};
}

/// The reason not to restore @p items, if any.
Finding checkAll(const QList<TrashUndo::Item> &items, const TrashUndo::Volumes &volumes)
{
    // Take the time it needs, find the reasons and fill the caches.
    const Finding origins = checkOrigins(items, volumes);
    if (const Finding trash = checkTrash(items); trash.problem != Problem::None) {
        return trash;
    }
    if (origins.problem != Problem::None) {
        return origins;
    }
    // Then everything at one go, which only counts if it was fast: see LastLook.
    const auto start = TrashUndo::Clock::now();
    Finding last = checkTrash(items);
    if (last.problem == Problem::None) {
        last = checkOrigins(items, volumes);
    }
    last.lookedAt = start;
    return last;
}

QString explain(const Finding &found)
{
    const QFileInfo file(found.path);
    const QString name = file.fileName();
    const QString folder = file.path();
    switch (found.problem) {
    case Problem::None:
        break;
    case Problem::Gone:
        return i18nc("@info %1 is a file name", "Nothing was restored: \"%1\" is no longer in the Trash.", name);
    case Problem::Changed:
        return i18nc("@info %1 is a file name", "Nothing was restored: \"%1\" was changed or replaced in the Trash.", name);
    case Problem::Unreachable:
        return i18nc("@info %1 is a file name",
                     "Nothing was restored: \"%1\" cannot be reached now. If its drive is disconnected, connect it and undo again.",
                     name);
    case Problem::Remounted:
        return i18nc("@info %1 is a file name",
                     "Nothing was restored: the drive of \"%1\" was disconnected in the meantime. Restore the file in the Trash instead.",
                     name);
    case Problem::NotListed:
        return i18nc("@info %1 is a file name",
                     "Nothing was restored: the system does not know the Trash on the drive of \"%1\" yet. Undo again in five minutes, or restore the file in "
                     "the Trash.",
                     name);
    case Problem::NotLast:
        return i18nc("@info %1 is a file name", "Nothing was restored: other files were moved to the Trash after \"%1\". Undo that first.", name);
    case Problem::Busy:
        return i18nc("@info", "Nothing was restored: another undo is still running. Undo again when it is done.");
    case Problem::Changing:
        return i18nc("@info", "Nothing was restored: the Trash is changing right now. Undo again in a moment.");
    case Problem::TooSlow:
        return i18nc("@info", "Nothing was restored: checking the files took too long. Undo again in a moment.");
    case Problem::Taken:
        return i18nc("@info %1 is a file name, %2 a folder",
                     "Nothing was restored: there is another \"%1\" in %2 now. Move or rename it, then undo again.",
                     name,
                     folder);
    case Problem::NoFolder:
        return i18nc("@info %1 is a file name, %2 a folder",
                     "Nothing was restored: \"%1\" was in %2, which does not exist any more. The Trash still has the file.",
                     name,
                     folder);
    case Problem::OtherFolder:
        return i18nc("@info %1 is a file name, %2 a folder",
                     "Nothing was restored: \"%1\" was in %2, which is another folder now. The Trash still has the file.",
                     name,
                     folder);
    case Problem::NoAccess:
        return i18nc("@info %1 is a file name, %2 a folder",
                     "Nothing was restored: \"%1\" was in %2, where you cannot write. The Trash still has the file.",
                     name,
                     folder);
    }
    return {};
}

/// File name as a menu shows it: short, on one line, without mnemonics.
QString menuName(const QString &path)
{
    QString name = QFileInfo(path).fileName();
    std::ranges::replace_if(
        name,
        [](QChar c) {
            return c.category() == QChar::Other_Control;
        },
        QLatin1Char(' '));
    return KStringHandler::csqueeze(name).replace(QLatin1Char('&'), QLatin1String("&&"));
}

} // namespace

TrashUndo::TrashUndo(QObject *parent)
    : QObject(parent)
{
}

QList<TrashUndo::Source> TrashUndo::look(const QList<QUrl> &urls)
{
    QList<Source> sources;
    sources.reserve(urls.size());
    QHash<QString, Folder> folders; // a large selection usually shares one
    for (const QUrl &url : urls) {
        const QString path = url.adjusted(QUrl::StripTrailingSlash).path();
        const QString parent = QFileInfo(path).path();
        auto folder = folders.constFind(parent);
        if (folder == folders.cend()) {
            folder = folders.insert(parent, folderId(parent).value_or(Folder()));
        }
        sources.append({.path = path, .file = fileId(path).value_or(FileId()), .folder = *folder});
    }
    return sources;
}

bool TrashUndo::locate(Item &item)
{
    QStringList candidates;
    if (splitTrashUrl(item.trashed).first == QLatin1String("0")) {
        candidates.append(TrashManager::homeTrash());
    } else {
        // At the top of the volume. Do not ask KIO: each of its workers lists
        // the trash directories once, so it may not know a new one.
        const QString uid = QString::number(::getuid());
        QDir folder(item.source.folder.path);
        do {
            candidates.append(folder.filePath(QLatin1String(".Trash/") + uid));
            candidates.append(folder.filePath(QLatin1String(".Trash-") + uid));
        } while (folder.cdUp());
    }
    return std::ranges::any_of(candidates, [&item](const QString &trash) {
        item.trash = trash;
        const auto file = fileId(storedFile(item));
        const auto parent = file ? folderId(QFileInfo(trash).path()) : std::nullopt;
        if (!parent || !isSameFile(item.source.file, *file)) {
            return false;
        }
        item.device = parent->device;
        item.file = *file;
        item.record = readRecord(item).text;
        return namesSource(item);
    });
}

TrashUndo::Listing TrashUndo::listing(const Item &item, const Volumes &volumes)
{
    const QString volume = splitTrashUrl(item.trashed).first;
    if (volume == QLatin1String("0")) {
        return Listing::Same; // always the home trash
    }
    if (volumes.isEmpty()) {
        return Listing::NoAnswer;
    }
    if (const auto trash = volumes.constFind(volume); trash != volumes.cend()) {
        return *trash == item.trash ? Listing::Same : Listing::Moved;
    }
    return std::ranges::find(volumes, item.trash) != volumes.cend() ? Listing::Moved : Listing::Missing;
}

void TrashUndo::follow(KIO::DeleteOrTrashJob *job, const QList<Source> &sources)
{
    auto *manager = FileUndoManager::self();
    if (!dynamic_cast<UndoErrors *>(manager->uiInterface())) {
        manager->setUiInterface(new UndoErrors);
        connect(manager, &FileUndoManager::undoJobFinished, this, &TrashUndo::refresh);
    }

    // The job that moves the files exists only once the user has confirmed. KIO
    // announces it just before it becomes a child of @p job, hence the queued
    // call. Another drop may be announced first.
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(
        manager,
        &FileUndoManager::jobRecordingStarted,
        job,
        [this, job, sources, connection]() {
            if (auto *copy = job->findChild<KIO::CopyJob *>(Qt::FindDirectChildrenOnly)) {
                disconnect(*connection);
                remember(copy, sources);
            }
        },
        Qt::QueuedConnection);
}

void TrashUndo::remember(KIO::CopyJob *job, const QList<Source> &sources)
{
    auto trashed = std::make_shared<QHash<QString, QUrl>>();
    connect(job, &KIO::CopyJob::copyingDone, this, [trashed](KIO::Job *, const QUrl &from, const QUrl &to) {
        trashed->insert(from.adjusted(QUrl::StripTrailingSlash).path(), to);
    });
    // KIO connected first, so the drop is on top of its history by now.
    connect(job, &KJob::result, this, [this, trashed, sources](KJob *finished) {
        if (finished->error() || trashed->size() != sources.size()) {
            return;
        }
        QList<Item> items;
        items.reserve(sources.size());
        for (const Source &source : sources) {
            const QUrl url = trashed->value(source.path);
            if (url.isEmpty()) {
                return;
            }
            items.append({.source = source, .trashed = url, .trash = {}, .device = 0, .file = {}, .record = {}});
        }
        const quint64 id = FileUndoManager::self()->currentCommandSerialNumber();
        const auto look = [items]() mutable {
            return std::ranges::all_of(items, &TrashUndo::locate) ? std::move(items) : QList<Item>();
        };
        offThread(this, Patience, look, [this, id](const std::optional<QList<Item>> &items) {
            if (items && !items->isEmpty()) {
                m_drops.append({.id = id, .items = *items});
                refresh();
            }
        });
    });
}

const TrashUndo::Drop *TrashUndo::find(quint64 id) const
{
    const auto it = std::ranges::find(m_drops, id, &Drop::id);
    return it == m_drops.cend() ? nullptr : &*it;
}

void TrashUndo::forget(quint64 id)
{
    m_drops.removeIf([id](const Drop &drop) {
        return drop.id == id;
    });
}

quint64 TrashUndo::current() const
{
    // Do not create KIO's manager before there is a drop.
    if (m_offered == 0) {
        return 0;
    }
    const auto *manager = FileUndoManager::self();
    return manager->isUndoAvailable() && manager->currentCommandSerialNumber() == m_offered ? m_offered : 0;
}

QString TrashUndo::text() const
{
    const Drop *drop = find(current());
    if (!drop) {
        return {};
    }
    if (drop->items.size() == 1) {
        return i18nc("@action:inmenu %1 is a file name", "Undo: Move \"%1\" to Trash", menuName(drop->items.first().source.path));
    }
    return i18ncp("@action:inmenu", "Undo: Move %1 Item to Trash", "Undo: Move %1 Items to Trash", drop->items.size());
}

void TrashUndo::refresh()
{
    if (m_drops.isEmpty()) {
        m_offered = 0;
        return;
    }
    if (m_looking) {
        m_lookAgain = true;
        return;
    }
    const Drop *drop = find(FileUndoManager::self()->currentCommandSerialNumber());
    if (!drop) {
        m_offered = 0;
        return;
    }
    m_looking = true;
    const auto look = [items = drop->items]() {
        return checkTrash(items).problem;
    };
    offThread(this, Patience, look, [this, id = drop->id](const std::optional<Problem> &problem) {
        m_looking = false;
        // A drive that is away may come back, and undo() can say so.
        const bool changed = problem == Problem::Gone || problem == Problem::Changed;
        m_offered = find(id) && !changed ? id : 0;
        // To restore takes more than to offer: see moveBack().
        if (changed) {
            m_news = News::Changed;
        } else if (problem != Problem::None && m_news == News::Clean) {
            m_news = News::Unclear;
        }
        if (std::exchange(m_lookAgain, false)) {
            refresh();
        }
        if (!m_looking) {
            Q_EMIT settled();
        }
    });
}

void TrashUndo::undo(quint64 id)
{
    const Drop *drop = find(id);
    if (!drop || id == m_undoing) {
        return; // a second click
    }
    if (m_undoing != 0) {
        showPlainTextError(explain({.problem = Problem::Busy, .path = drop->items.first().source.path, .lookedAt = {}}));
        return;
    }
    m_undoing = id;
    if (!m_looking) {
        check(id);
        return;
    }
    // Often only the last news of the drop itself. Wait for it, but not for ever,
    // and not after the check, which would be out of date then.
    auto *patience = new QTimer(this);
    const auto go = [this, id, patience]() {
        disconnect(this, nullptr, patience, nullptr);
        patience->stop();
        patience->deleteLater();
        check(id);
    };
    connect(this, &TrashUndo::settled, patience, go);
    connect(patience, &QTimer::timeout, patience, go);
    patience->start(Patience);
}

void TrashUndo::check(quint64 id)
{
    m_news = News::Clean;
    // There: only the undo in progress forgets one.
    findVolumes(find(id)->items, [this, id](const Volumes &volumes) {
        restore(id, volumes);
    });
}

void TrashUndo::restore(quint64 id, const Volumes &volumes)
{
    const Drop *drop = find(id);
    const auto look = [items = drop->items, volumes]() {
        return checkAll(items, volumes);
    };
    const QString first = drop->items.first().source.path;
    offThread(this, Patience, look, [this, id, first](const std::optional<Finding> &answer) {
        const Finding found = answer.value_or(Finding{.problem = Problem::Unreachable, .path = first, .lookedAt = {}});
        if (found.problem != Problem::None) {
            m_undoing = 0;
            showPlainTextError(explain(found));
            if (found.problem == Problem::Remounted) {
                forget(id); // KIO's URLs lead nowhere from now on
            }
            refresh();
            return;
        }
        moveBack(id, found.lookedAt);
    });
}

void TrashUndo::moveBack(quint64 id, Clock::time_point lookedAt)
{
    m_undoing = 0;
    // The menu may be older than another drop, and the check older than what
    // refresh() saw. Whoever clicked gets the files or a reason.
    auto *manager = FileUndoManager::self();
    Finding found{.problem = Problem::None, .path = find(id)->items.first().source.path, .lookedAt = lookedAt};
    if (!manager->isUndoAvailable()) {
        found.problem = Problem::Busy;
    } else if (manager->currentCommandSerialNumber() != id) {
        found.problem = Problem::NotLast;
    } else if (m_offered != id || m_looking || m_news == News::Changed) {
        found.problem = Problem::Changing;
    } else if (m_news != News::Clean) {
        found.problem = Problem::Unreachable;
    } else if (Clock::now() - lookedAt > LastLook) {
        found.problem = Problem::TooSlow;
    }
    if (found.problem != Problem::None) {
        showPlainTextError(explain(found));
        refresh();
        return;
    }
    forget(id);
    manager->undo();
}

void TrashUndo::findVolumes(const QList<Item> &items, const std::function<void(const Volumes &)> &done)
{
    if (std::ranges::all_of(items, [](const Item &item) {
            return splitTrashUrl(item.trashed).first == QLatin1String("0");
        })) {
        done({});
        return;
    }
    // KIO numbers volumes anew when they are mounted, so ask every time. Not
    // with KIO::stat() or a listing: they delete the .trashinfo of a file that
    // cannot be read at the moment.
    QByteArray command;
    QDataStream(&command, QIODevice::WriteOnly) << int(4); // trash directories
    auto *job = KIO::special(QUrl(QStringLiteral("trash:/")), command, KIO::HideProgressInfo);
    job->setUiDelegate(nullptr);
    connect(job, &KJob::result, this, [job, done]() {
        Volumes volumes;
        if (!job->error()) {
            const QJsonObject answer = QJsonDocument::fromJson(job->queryMetaData(QStringLiteral("TRASH_DIRECTORIES")).toLocal8Bit()).object();
            for (auto it = answer.begin(); it != answer.end(); ++it) {
                volumes.insert(it.key(), QDir::cleanPath(it.value().toString()));
            }
        }
        done(volumes);
    });
    // A mount that does not answer.
    QTimer::singleShot(Patience, job, [job]() {
        job->kill(KJob::EmitResult);
    });
}

} // namespace krema
