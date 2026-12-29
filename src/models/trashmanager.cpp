// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "trashmanager.h"

#include "trashundo.h"
#include "utils/offthread.h"
#include "utils/plaintexterrors.h"

#include <KDirNotify>
#include <KDirWatch>
#include <KIO/DeleteOrTrashJob>
#include <KIO/OpenUrlJob>
#include <KModifierKeyInfo>
#include <KMountPoint>
#include <KSandbox>
#include <kio_version.h>

#include <QDBusConnection>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QIcon>
#include <QLoggingCategory>
#include <QPromise>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

#include <sys/stat.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcTrash, "krema.trash", QtInfoMsg)

namespace krema
{

namespace
{

QUrl trashRoot()
{
    return QUrl(QStringLiteral("trash:/"));
}

// An entry is a .trashinfo record together with its file, as in kio_trash.
bool hasItems(const QString &trash)
{
    QDirIterator records(trash + QLatin1String("/info"), {QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden);
    while (records.hasNext()) {
        records.next();
        const QFileInfo file(trash + QLatin1String("/files/") + records.fileInfo().completeBaseName());
        if (file.exists() || file.isSymLink()) {
            return true;
        }
    }
    return false;
}

// Whether kio_trash looks for a trash on @p mount. Up to 6.23 it asked Solid.
bool canHaveTrash(const KMountPoint &mount)
{
#if KIO_VERSION >= QT_VERSION_CHECK(6, 24, 0)
    return !mount.isPseudoFs() || mount.isEncryptedFs();
#else
    return mount.mountedFrom().startsWith(QLatin1String("/dev/")) || mount.isOnNetwork();
#endif
}

// Whether a volume other than that of the home directory has trashed items.
// Slow on a slow mount.
bool otherTrashHasItems()
{
    const KMountPoint::List mounts = KMountPoint::currentMountPoints();
    const KMountPoint::Ptr home = mounts.findByPath(QDir::homePath());
    return std::any_of(mounts.cbegin(), mounts.cend(), [&home](const KMountPoint::Ptr &mount) {
        // Files on the device of the home directory go to the home trash.
        if (!canHaveTrash(*mount) || (home && mount->deviceId() == home->deviceId())) {
            return false;
        }
        const QString trash = TrashManager::volumeTrash(mount->mountPoint());
        return !trash.isEmpty() && hasItems(trash);
    });
}

bool isInTrash(const QString &url)
{
    return url.startsWith(QLatin1String("trash:"));
}

// Whether the clean @p path is in a trash, given the @p homeTrash directory.
// Other volumes use .Trash/$uid or .Trash-$uid at their top directory.
bool isInTrashDirectory(const QString &path, const QString &homeTrash)
{
    static const QRegularExpression volumeTrash(QStringLiteral("/\\.Trash(-|/)\\d+/(files|info)(/|$)"));
    return (!homeTrash.isEmpty() && (path == homeTrash || path.startsWith(homeTrash + QLatin1Char('/')))) || volumeTrash.match(path).hasMatch();
}

// The path of @p url if it is exactly one existing entry of the local file
// system, which can be a symbolic link, else empty. KIO works on path() alone:
// file://other-host/x would hit the local /x.
QString localEntry(const QUrl &url)
{
    if (!url.isValid() || url.scheme() != QLatin1String("file") || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment()) {
        return {};
    }
    QString path = url.path(QUrl::FullyDecoded);
    // "link/" would be the directory behind the link.
    if (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    const QFileInfo entry(path);
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path || entry.fileName().isEmpty() || (!entry.isSymbolicLink() && !entry.exists())) {
        return {};
    }
    return path;
}

/// Two KIO workers that create the home trash at once break one of them: it then
/// refuses everything until KIO ends it, minutes later.
void createHomeTrash()
{
    const QString trash = TrashManager::homeTrash();
    QDir().mkpath(QFileInfo(trash).path());
    for (const char *folder : {"", "/info", "/files"}) {
        QDir().mkdir(trash + QLatin1String(folder), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
}

void startWithNotifiedErrors(KJob *job)
{
    job->setUiDelegate(new PlainTextErrors);
    job->start();
}

} // namespace

TrashManager::TrashManager(QObject *parent)
    : QObject(parent)
    , m_undo(new TrashUndo(this))
{
}

TrashManager::~TrashManager()
{
    finishOffThread();
}

void TrashManager::setActive(bool active)
{
    if (active == (m_watch != nullptr)) {
        return;
    }
    if (!active) {
        delete std::exchange(m_watch, nullptr);
        delete std::exchange(m_dirNotify, nullptr);
        return;
    }

    // Before any worker of ours can start. Not again later: the directory that
    // holds the trash may be on a drive that is away.
    createHomeTrash();

    m_watch = new KDirWatch(this);
    // Works for a trash that does not exist yet, too.
    m_watch->addDir(homeTrash() + QLatin1String("/info"));
    // A file can arrive long after its record.
    m_watch->addDir(homeTrash() + QLatin1String("/files"));
    connect(m_watch, &KDirWatch::dirty, this, &TrashManager::refresh);
    connect(m_watch, &KDirWatch::created, this, &TrashManager::refresh);
    connect(m_watch, &KDirWatch::deleted, this, &TrashManager::refresh);

    m_dirNotify = new OrgKdeKDirNotifyInterface(QString(), QString(), QDBusConnection::sessionBus(), this);
    connect(m_dirNotify, &OrgKdeKDirNotifyInterface::FilesAdded, this, [this](const QString &directory) {
        if (isInTrash(directory)) {
            refresh();
        }
    });
    connect(m_dirNotify, &OrgKdeKDirNotifyInterface::FilesRemoved, this, [this](const QStringList &files) {
        if (std::any_of(files.cbegin(), files.cend(), isInTrash)) {
            refresh();
        }
    });
    // Emptying reports a change of trash:/ itself.
    connect(m_dirNotify, &OrgKdeKDirNotifyInterface::FilesChanged, this, [this](const QStringList &files) {
        if (std::any_of(files.cbegin(), files.cend(), isInTrash)) {
            refresh();
        }
    });
    connect(m_dirNotify, &OrgKdeKDirNotifyInterface::FileMoved, this, [this](const QString &source, const QString &destination) {
        if (isInTrash(source) || isInTrash(destination)) {
            refresh();
        }
    });

    refresh();
}

void TrashManager::watchModifiers(bool watch)
{
    if (watch == (m_keys != nullptr)) {
        return;
    }
    if (!watch) {
        delete std::exchange(m_keys, nullptr);
        return;
    }
    m_keys = new KModifierKeyInfo(this);
    connect(m_keys, &KModifierKeyInfo::keyPressed, this, [this](Qt::Key key) {
        if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt) {
            Q_EMIT heldModifiersChanged();
        }
    });
}

bool TrashManager::isAvailable()
{
    return !KSandbox::isFlatpak();
}

bool TrashManager::isEmpty() const
{
    return m_empty;
}

int TrashManager::heldModifiers() const
{
    Qt::KeyboardModifiers held;
    if (m_keys) {
        held.setFlag(Qt::ControlModifier, m_keys->isKeyPressed(Qt::Key_Control));
        held.setFlag(Qt::ShiftModifier, m_keys->isKeyPressed(Qt::Key_Shift));
        held.setFlag(Qt::AltModifier, m_keys->isKeyPressed(Qt::Key_Alt));
    }
    return held.toInt();
}

QString TrashManager::iconName() const
{
    const QString full = QStringLiteral("user-trash-full");
    return !m_empty && QIcon::hasThemeIcon(full) ? full : QStringLiteral("user-trash");
}

bool TrashManager::canTrash(const QList<QUrl> &urls)
{
    return canMove(urls) && std::ranges::none_of(urls, [](const QUrl &url) {
               return QFileInfo(localEntry(url)).isSymbolicLink();
           });
}

bool TrashManager::canMove(const QList<QUrl> &urls)
{
    // Dolphin's Trash view drags the stored files (file:///.../Trash/files/x),
    // and moving those would lose where they came from.
    const QString trash = homeTrash();
    QSet<QString> directories;
    for (const QUrl &url : urls) {
        const QString path = localEntry(url);
        if (path.isEmpty() || isInTrashDirectory(path, trash)) {
            return false;
        }
        directories.insert(QFileInfo(path).path());
    }
    // The same through a symlinked directory (/home is one on some systems).
    // Resolve each directory once: a large selection usually shares one.
    const QString canonicalTrash = QFileInfo(trash).canonicalFilePath();
    return !urls.isEmpty() && std::none_of(directories.cbegin(), directories.cend(), [&canonicalTrash](const QString &directory) {
        return isInTrashDirectory(QFileInfo(directory).canonicalFilePath(), canonicalTrash);
    });
}

QString TrashManager::homeTrash()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1String("/Trash");
}

QString TrashManager::volumeTrash(const QString &top)
{
    const auto isDirectory = [](const QString &path, int access, mode_t bits = 0) {
        const QByteArray name = QFile::encodeName(path);
        struct stat info;
        return ::lstat(name.constData(), &info) == 0 && S_ISDIR(info.st_mode) && (info.st_mode & bits) == bits && ::access(name.constData(), access) == 0;
    };
    const QString uid = QString::number(::getuid());
    const QString shared = QDir(top).filePath(QStringLiteral(".Trash"));
    if (isDirectory(shared, W_OK, S_ISVTX)) {
        const QString trash = shared + QLatin1Char('/') + uid;
        if (isDirectory(trash, W_OK | X_OK)) {
            return trash;
        }
    }
    const QString trash = shared + QLatin1Char('-') + uid;
    return isDirectory(trash, W_OK | X_OK) ? trash : QString();
}

TrashUndo *TrashManager::undo() const
{
    return m_undo;
}

void TrashManager::openTrash()
{
    startWithNotifiedErrors(new KIO::OpenUrlJob(trashRoot(), QStringLiteral("inode/directory")));
}

void TrashManager::trashUrls(const QList<QUrl> &urls)
{
    // Nothing if they cannot go to the trash.
    const auto look = [urls]() {
        return canTrash(urls) ? TrashUndo::look(urls) : QList<TrashUndo::Source>();
    };
    // The files may be on a mount that does not answer.
    offThread(this, std::chrono::seconds(3), look, [this, urls](const std::optional<QList<TrashUndo::Source>> &sources) {
        if (!sources || sources->isEmpty()) {
            qCWarning(lcTrash) << "Drop refused: not everything in it can go to the trash";
            return;
        }
        auto *job = new KIO::DeleteOrTrashJob(urls, KIO::AskUserActionInterface::Trash, KIO::AskUserActionInterface::DefaultConfirmation, this);
        connect(job, &KJob::result, this, &TrashManager::refresh);
        m_undo->follow(job, *sources);
        startWithNotifiedErrors(job);
    });
}

void TrashManager::emptyTrash()
{
    // One confirmation dialog at a time, and never none: "Do not ask again" in
    // another application must not turn a menu click into permanent deletion.
    if (m_emptyJob) {
        return;
    }
    m_emptyJob = new KIO::DeleteOrTrashJob({}, KIO::AskUserActionInterface::EmptyTrash, KIO::AskUserActionInterface::ForceConfirmation, this);
    connect(m_emptyJob, &KJob::result, this, &TrashManager::refresh);
    startWithNotifiedErrors(m_emptyJob);
}

void TrashManager::refresh()
{
    if (!m_watch) {
        return;
    }
    m_undo->refresh();
    // A running look may have started before this change.
    m_lookAgain = m_looking;
    // One item in the home trash answers the question; only an empty home
    // trash needs a look at the other volumes.
    if (hasItems(homeTrash())) {
        setEmpty(false);
    } else {
        lookAtOtherVolumes();
    }
}

void TrashManager::lookAtOtherVolumes()
{
    // One thread at a time, also for a mount that does not answer.
    if (m_looking) {
        return;
    }
    m_looking = true;
    QPromise<bool> promise;
    promise.future()
        .then(this,
              [this](bool found) {
                  m_looking = false;
                  if (std::exchange(m_lookAgain, false)) {
                      refresh();
                  } else {
                      setEmpty(!found);
                  }
              })
        .onCanceled(this, [this] {
            m_looking = false; // too many threads: it never ran
        });
    // Not by listing trash:/, which deletes the .trashinfo of a file that is
    // still on its way into the trash.
    auto look = [promise = std::move(promise)]() mutable {
        promise.start();
        promise.addResult(otherTrashHasItems());
        promise.finish();
        return true;
    };
    // A late answer still counts: a drive may have to wake up first.
    offThread(this, std::chrono::seconds(3), std::move(look), [](const std::optional<bool> &answered) {
        if (!answered) {
            qCWarning(lcTrash) << "No answer yet about the trash of other volumes";
        }
    });
}

void TrashManager::setEmpty(bool empty)
{
    if (m_empty == empty) {
        return;
    }
    m_empty = empty;
    Q_EMIT emptyChanged();
}

} // namespace krema
