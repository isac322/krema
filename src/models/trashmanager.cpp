// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "trashmanager.h"

#include <KDirNotify>
#include <KDirWatch>
#include <KIO/DeleteOrTrashJob>
#include <KIO/ListJob>
#include <KIO/OpenUrlJob>
#include <KModifierKeyInfo>
#include <KNotificationJobUiDelegate>

#include <QDBusConnection>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QIcon>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <memory>

Q_LOGGING_CATEGORY(lcTrash, "krema.trash")

namespace krema
{

namespace
{

QUrl trashRoot()
{
    return QUrl(QStringLiteral("trash:/"));
}

QString homeTrash()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QLatin1String("/Trash");
}

// An entry is a .trashinfo record together with its file, as in kio_trash.
bool homeTrashHasItems()
{
    const QString trash = homeTrash();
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

bool isInTrash(const QString &url)
{
    return url.startsWith(QLatin1String("trash:"));
}

// Dolphin's Trash view drags the stored file (file:///.../Trash/files/x), and
// trashing that again would lose where it came from. Other volumes use
// .Trash/$uid or .Trash-$uid at their top directory.
bool isTrashedFile(const QString &path)
{
    static const QRegularExpression volumeTrash(QStringLiteral("/\\.Trash(-|/)\\d+/(files|info)(/|$)"));
    const auto inTrash = [](const QString &clean, const QString &trash) {
        return clean == trash || clean.startsWith(trash + QLatin1Char('/')) || volumeTrash.match(clean).hasMatch();
    };
    if (inTrash(QDir::cleanPath(path), homeTrash())) {
        return true;
    }
    // The same through a symlinked directory (/home is one on some systems).
    const QString directory = QFileInfo(path).dir().canonicalPath();
    const QString trash = QFileInfo(homeTrash()).canonicalFilePath();
    return !directory.isEmpty() && !trash.isEmpty() && inTrash(directory, trash);
}

// The path of @p url if it is exactly one existing entry of the local file
// system and no symbolic link, else empty. KIO works on path() alone:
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
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path || entry.fileName().isEmpty() || entry.isSymbolicLink() || !entry.exists()) {
        return {};
    }
    return path;
}

// Where @p path is, whatever links its directory goes through.
QString location(const QString &path)
{
    const QFileInfo entry(path);
    return QString(QFileInfo(entry.path()).canonicalFilePath() + QLatin1Char('/') + entry.fileName());
}

QList<QUrl> parseList(const QString &list)
{
    QList<QUrl> urls;
    const auto lines = QStringView(list).split(QLatin1Char('\n'));
    for (QStringView line : lines) {
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('/'))) {
            urls.append(QUrl::fromLocalFile(line.toString()));
            continue;
        }
        QUrl url = QUrl::fromEncoded(line.toUtf8());
        // Plasma's desktop names its files like this (kio_desktop).
        if (url.scheme() == QLatin1String("desktop") && url.authority().isEmpty()) {
            url = QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) + QLatin1Char('/')
                                      + url.path(QUrl::FullyDecoded).section(QLatin1Char('/'), 0, -1, QString::SectionSkipEmpty));
        }
        urls.append(url);
    }
    return urls;
}

void startWithNotifiedErrors(KJob *job)
{
    job->setUiDelegate(new KNotificationJobUiDelegate(KJobUiDelegate::AutoErrorHandlingEnabled));
    job->start();
}

} // namespace

TrashManager::TrashManager(QObject *parent)
    : QObject(parent)
{
}

TrashManager::~TrashManager() = default;

void TrashManager::setActive(bool active)
{
    if (active == (m_watch != nullptr)) {
        return;
    }
    if (!active) {
        delete std::exchange(m_watch, nullptr);
        delete std::exchange(m_dirNotify, nullptr);
        delete std::exchange(m_keys, nullptr);
        return;
    }

    m_keys = new KModifierKeyInfo(this);
    connect(m_keys, &KModifierKeyInfo::keyPressed, this, [this](Qt::Key key) {
        if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt) {
            Q_EMIT heldModifiersChanged();
        }
    });

    m_watch = new KDirWatch(this);
    // Works for a trash that does not exist yet, too.
    m_watch->addDir(homeTrash() + QLatin1String("/info"));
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

bool TrashManager::canTrash(const QList<QUrl> &urls) const
{
    return !urls.isEmpty() && std::all_of(urls.cbegin(), urls.cend(), [](const QUrl &url) {
        const QString path = localEntry(url);
        return !path.isEmpty() && !isTrashedFile(path);
    });
}

QList<QUrl> TrashManager::draggedFiles(const QString &uriList, const QString &original, bool fromPortal) const
{
    const QList<QUrl> files = parseList(uriList);
    if (!canTrash(files)) {
        return {};
    }
    if (fromPortal) {
        const auto locations = [](const QList<QUrl> &urls) {
            QStringList found;
            for (const QUrl &url : urls) {
                found.append(location(localEntry(url)));
            }
            found.sort();
            return found;
        };
        const QList<QUrl> named = parseList(original);
        if (!canTrash(named) || locations(named) != locations(files)) {
            return {};
        }
    }
    return files;
}

void TrashManager::openTrash()
{
    startWithNotifiedErrors(new KIO::OpenUrlJob(trashRoot(), QStringLiteral("inode/directory")));
}

void TrashManager::trashUrls(const QList<QUrl> &urls)
{
    if (!canTrash(urls)) {
        return;
    }
    auto *job = new KIO::DeleteOrTrashJob(urls, KIO::AskUserActionInterface::Trash, KIO::AskUserActionInterface::DefaultConfirmation, this);
    connect(job, &KJob::result, this, &TrashManager::refresh);
    startWithNotifiedErrors(job);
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
    // A running listing may have started before this change.
    m_listAgain = m_listJob;
    // One record in the home trash answers the question; only an empty home
    // trash needs KIO to look at the other volumes.
    if (homeTrashHasItems()) {
        setEmpty(false);
    } else {
        listAllVolumes();
    }
}

void TrashManager::listAllVolumes()
{
    if (m_listJob) {
        return;
    }
    auto *job = KIO::listDir(trashRoot(), KIO::HideProgressInfo);
    m_listJob = job;
    const auto found = std::make_shared<bool>(false);
    connect(job, &KIO::ListJob::entries, this, [found](KIO::Job *, const KIO::UDSEntryList &entries) {
        *found = *found || std::any_of(entries.cbegin(), entries.cend(), [](const KIO::UDSEntry &entry) {
            const QString name = entry.stringValue(KIO::UDSEntry::UDS_NAME);
            return name != QLatin1String(".") && name != QLatin1String("..");
        });
    });
    connect(job, &KJob::result, this, [this, found](KJob *finished) {
        m_listJob = nullptr;
        if (std::exchange(m_listAgain, false)) {
            refresh();
        } else if (finished->error()) {
            qCWarning(lcTrash) << "Could not list the trash:" << finished->errorString();
        } else {
            setEmpty(!*found);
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
