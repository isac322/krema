// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "recentfiles.h"

#include "utils/offthread.h"
#include "utils/plaintexterrors.h"

#include <KApplicationTrader>
#include <KConfig>
#include <KConfigGroup>
#include <KIO/ApplicationLauncherJob>
#include <KLocalizedString>
#include <KProtocolInfo>

#ifdef KREMA_HAVE_ACTIVITIES_STATS
#include <PlasmaActivities/Stats/Cleaning>
#include <PlasmaActivities/Stats/Query>
#include <PlasmaActivities/Stats/ResultSet>
#include <PlasmaActivities/Stats/Terms>
#endif

#include <QCoreApplication>
#include <QFile>
#include <QMimeDatabase>
#include <QMutex>
#include <QPointer>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cerrno>
#include <memory>

#include <sys/stat.h>

using namespace std::chrono_literals;

namespace krema
{

namespace
{

/// How long a menu waits for the database, and then for the files. Both answer
/// within a few milliseconds unless a disk or mount is in trouble.
constexpr auto QueryDeadline = 100ms;
constexpr auto FilesDeadline = 50ms;
/// A sleeping disk gets this long to answer once the user picked a file on it.
constexpr auto OpenDeadline = 8s;

/// False only for a file that is certainly not there.
bool mayExist(const QUrl &url)
{
    struct stat info;
    return !url.isLocalFile() || ::stat(QFile::encodeName(url.toLocalFile()).constData(), &info) == 0 || (errno != ENOENT && errno != ENOTDIR);
}

#ifdef KREMA_HAVE_ACTIVITIES_STATS

namespace Stats = KActivities::Stats;
namespace Terms = KActivities::Stats::Terms;
using KActivities::Stats::operator|;

/// More than a menu shows, as some files may be gone.
constexpr int QueryLimit = 4 * MaxRecentFiles;

Stats::Query historyOf(const QString &agent, const QString &activity)
{
    return Terms::UsedResources | Terms::RecentlyUsedFirst | Terms::Agent(agent) | Terms::Type::any() | Terms::Activity(activity);
}

/// "Remember: Do not remember" in System Settings > Recent Files. Plasma's own
/// menus then show nothing, although older entries stay in the database.
bool isHistoryOff()
{
    constexpr int NoApplications = 2;
    const KConfig config(QStringLiteral("kactivitymanagerd-pluginsrc"), KConfig::CascadeConfig);
    return config.group(QStringLiteral("Plugin-org.kde.ActivityManager.Resources.Scoring")).readEntry("what-to-remember", 0) == NoApplications;
}

/// By type and name only: KIO::iconNameForUrl() would read the file.
QString iconFor(const QUrl &url, const QString &mimeType)
{
    const QMimeDatabase database;
    QMimeType type = database.mimeTypeForName(mimeType);
    if (!type.isValid() || type.isDefault()) {
        if (!url.isLocalFile() && url.fileName().isEmpty()) {
            return KProtocolInfo::icon(url.scheme());
        }
        type = database.mimeTypeForFile(url.fileName(), QMimeDatabase::MatchExtension);
    }
    return type.iconName();
}

QList<RecentFile> readHistory(const QString &agent, const QString &activity)
{
    QList<RecentFile> files;
    if (isHistoryOff()) {
        return files;
    }
    const Stats::ResultSet results(historyOf(agent, activity) | Terms::Limit(QueryLimit));
    for (const auto &result : results) {
        const QUrl url = result.url();
        if (!url.isValid()) {
            continue;
        }
        const QString fileName = url.isLocalFile() ? url.fileName() : QString();
        files.append({
            .url = url,
            .name = fileName.isEmpty() ? url.toDisplayString(QUrl::PreferLocalFile) : fileName,
            .icon = iconFor(url, result.mimetype()),
            .mimeType = result.mimetype(),
        });
    }
    return files;
}

/// Lives in the thread that reads the database. Always the same one: the
/// library keeps a connection per thread ID, which no other thread can use.
QObject *historyReader()
{
    static QObject *const reader = [] {
        auto *thread = new QThread;
        thread->setObjectName(QStringLiteral("RecentFiles"));
        auto *object = new QObject;
        object->moveToThread(thread);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, thread, [thread] {
            thread->quit();
            thread->wait(200ms); // not deleted: it may be stuck
        });
        thread->start();
        return object;
    }();
    return reader;
}

/// Call @p done with the first files of @p files that are not known to be gone.
void dropMissing(QObject *context, const QList<RecentFile> &files, const std::function<void(const QList<RecentFile> &)> &done)
{
    // One check at a time. While one is stuck on a dead mount the next menus
    // neither wait for that mount nor block another thread on it.
    static std::atomic<bool> checking = false;

    struct Found {
        QMutex mutex;
        QList<RecentFile> files;
    };
    const auto found = std::make_shared<Found>();
    found->files = files;

    const auto finish = [found, done] {
        QMutexLocker lock(&found->mutex);
        const QList<RecentFile> result = found->files.first(qMin<qsizetype>(found->files.size(), MaxRecentFiles));
        lock.unlock();
        done(result);
    };
    if (files.isEmpty() || checking) {
        finish();
        return;
    }
    offThread(
        context,
        FilesDeadline,
        [found, files] {
            checking = true;
            int existing = 0;
            for (const RecentFile &file : files) {
                if (mayExist(file.url)) {
                    if (++existing == MaxRecentFiles) {
                        break;
                    }
                    continue;
                }
                const QMutexLocker lock(&found->mutex);
                found->files.removeOne(file);
            }
            checking = false;
            return true;
        },
        [finish](std::optional<bool>) {
            finish();
        });
}

#endif

void reportError(const QString &text)
{
    class FailedJob : public KJob
    {
    public:
        explicit FailedJob(const QString &text)
        {
            setError(UserDefinedError);
            setErrorText(text);
            setUiDelegate(new PlainTextErrors);
        }
        void start() override
        {
            emitResult();
        }
    };
    (new FailedJob(text))->start();
}

void launch(const RecentFile &file, KService::Ptr service)
{
    // An application need not open what it creates, e.g. Spectacle.
    if (!file.mimeType.isEmpty() && file.mimeType != QLatin1String("application/octet-stream") && !service->hasMimeType(file.mimeType)) {
        service = KApplicationTrader::preferredService(file.mimeType);
    }
    if (!service) {
        reportError(i18nc("@info:status %1 is a file name", "No application can open “%1”.", file.name));
        return;
    }
    auto *job = new KIO::ApplicationLauncherJob(service);
    job->setUrls({file.url});
    job->setUiDelegate(new PlainTextErrors);
    job->start();
}

} // namespace

bool hasRecentFiles()
{
#ifdef KREMA_HAVE_ACTIVITIES_STATS
    return true;
#else
    return false;
#endif
}

void findRecentFiles(QObject *context, const QString &agent, const QString &activity, std::function<void(const QList<RecentFile> &)> done)
{
#ifdef KREMA_HAVE_ACTIVITIES_STATS
    auto *deadline = new QTimer(context);
    deadline->setSingleShot(true);
    QObject::connect(deadline, &QTimer::timeout, context, [deadline, done] {
        deadline->deleteLater();
        done({});
    });
    deadline->start(QueryDeadline);

    const auto deliver = [context, deadline = QPointer(deadline), done](const QList<RecentFile> &files) {
        if (deadline && deadline->isActive()) {
            deadline->stop();
            deadline->deleteLater();
            dropMissing(context, files, done);
        }
    };
    QMetaObject::invokeMethod(historyReader(), [agent, activity, deliver] {
        const QList<RecentFile> files = readHistory(agent, activity);
        QMetaObject::invokeMethod(qApp, [files, deliver] {
            deliver(files);
        });
    });
#else
    Q_UNUSED(context)
    Q_UNUSED(agent)
    Q_UNUSED(activity)
    done({});
#endif
}

void forgetRecentFiles(const QString &agent, const QString &activity)
{
#ifdef KREMA_HAVE_ACTIVITIES_STATS
    Stats::forgetResources(historyOf(agent, activity));
#else
    Q_UNUSED(agent)
    Q_UNUSED(activity)
#endif
}

void openRecentFile(QObject *context, const RecentFile &file, const KService::Ptr &service)
{
    // KIO looks at a local file in the GUI thread, so it must answer first.
    offThread(
        context,
        OpenDeadline,
        [url = file.url] {
            return mayExist(url);
        },
        [file, service](std::optional<bool> exists) {
            if (!exists) {
                reportError(i18nc("@info:status %1 is a file name", "“%1” cannot be opened: its drive does not respond.", file.name));
            } else if (!*exists) {
                reportError(i18nc("@info:status %1 is a file name", "“%1” no longer exists.", file.name));
            } else {
                launch(file, service);
            }
        });
}

} // namespace krema
