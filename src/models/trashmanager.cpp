// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "trashmanager.h"

#include <KDirNotify>
#include <KDirWatch>
#include <KIO/DeleteOrTrashJob>
#include <KIO/ListJob>
#include <KIO/OpenUrlJob>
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
    const QString clean = QDir::cleanPath(path);
    return clean == homeTrash() || clean.startsWith(homeTrash() + QLatin1Char('/')) || volumeTrash.match(clean).hasMatch();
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
        return;
    }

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

QString TrashManager::iconName() const
{
    const QString full = QStringLiteral("user-trash-full");
    return !m_empty && QIcon::hasThemeIcon(full) ? full : QStringLiteral("user-trash");
}

bool TrashManager::canTrash(const QList<QUrl> &urls) const
{
    return !urls.isEmpty() && std::all_of(urls.cbegin(), urls.cend(), [](const QUrl &url) {
        return url.isLocalFile() && !isTrashedFile(url.toLocalFile());
    });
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
    startWithNotifiedErrors(new KIO::DeleteOrTrashJob(urls, KIO::AskUserActionInterface::Trash, KIO::AskUserActionInterface::DefaultConfirmation, this));
}

void TrashManager::emptyTrash()
{
    // One confirmation dialog at a time.
    if (m_emptyJob) {
        return;
    }
    m_emptyJob = new KIO::DeleteOrTrashJob({}, KIO::AskUserActionInterface::EmptyTrash, KIO::AskUserActionInterface::DefaultConfirmation, this);
    startWithNotifiedErrors(m_emptyJob);
}

void TrashManager::refresh()
{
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
        m_listAgain = true;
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
