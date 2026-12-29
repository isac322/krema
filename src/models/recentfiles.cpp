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
#include <PlasmaActivities/Stats/Query>
#include <PlasmaActivities/Stats/ResultSet>
#include <PlasmaActivities/Stats/Terms>
#endif

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QHash>
#include <QMimeDatabase>
#include <QMutex>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <algorithm>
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

bool isOfKind(RecentKind kind, const QUrl &url, const QString &mimeType)
{
    switch (kind) {
    case RecentKind::Files:
        return true;
    case RecentKind::Downloads:
        return url.toLocalFile().startsWith(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + QLatin1Char('/'));
    case RecentKind::Connections:
        return !url.isLocalFile() && url.fileName().isEmpty();
    case RecentKind::Places:
        return mimeType == QLatin1String("inode/directory");
    }
    return false;
}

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
constexpr int QueryFactor = 4;
constexpr int MinQuery = 20;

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

QList<RecentFile> readHistory(const QString &agent, const QString &activity, int count)
{
    QList<RecentFile> files;
    if (isHistoryOff()) {
        return files;
    }
    const Stats::ResultSet results(historyOf(agent, activity) | Terms::Limit(std::max(MinQuery, QueryFactor * count)));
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

/// What the history knows about a file, once for all apps.
struct Details {
    QString title;
    QString mimeType;
};

/// Of everything that any app has in its history.
QHash<QString, Details> allDetails()
{
    QHash<QString, Details> details;
    const Stats::ResultSet results(Terms::AllResources | Terms::Agent::any() | Terms::Type::any() | Terms::Activity::any() | Terms::Limit(0));
    for (const auto &result : results) {
        details.insert(result.resource(), {.title = result.title(), .mimeType = result.mimetype()});
    }
    return details;
}

/// Wait for the answer of the service that keeps the history.
bool callHistory(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments)
{
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.ActivityManager"), path, interface, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, 5000).type() == QDBusMessage::ReplyMessage;
}

/// Put back what is gone from @p before and an app still has in its history.
/// One failure does not keep the rest from coming back.
bool restoreDetails(const QHash<QString, Details> &before)
{
    bool complete = true;
    const auto put = [&complete](const QString &method, const QString &resource, const QString &value) {
        if (!callHistory(QStringLiteral("/ActivityManager/Resources"), QStringLiteral("org.kde.ActivityManager.Resources"), method, {resource, value})) {
            complete = false;
        }
    };
    const auto left = allDetails();
    for (const auto &[resource, details] : left.asKeyValueRange()) {
        const Details old = before.value(resource);
        if (details.mimeType.isEmpty() && !old.mimeType.isEmpty()) {
            put(QStringLiteral("RegisterResourceMimetype"), resource, old.mimeType);
        }
        // Without a title the address stands in for it.
        if (details.title == resource && !old.title.isEmpty() && old.title != resource) {
            put(QStringLiteral("RegisterResourceTitle"), resource, old.title);
        }
    }
    return complete;
}

/// Calls of forgetRecentFiles() that are not done.
std::atomic<int> s_forgetting = 0;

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
            thread->wait(s_forgetting > 0 ? 2s : 200ms); // not deleted: it may be stuck
        });
        thread->start();
        return object;
    }();
    return reader;
}

/// Call @p done with the first @p count files of @p files that are not known to be gone.
void dropMissing(QObject *context, const QList<RecentFile> &files, int count, const std::function<void(const QList<RecentFile> &)> &done)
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

    const auto finish = [found, count, done] {
        QMutexLocker lock(&found->mutex);
        const QList<RecentFile> result = found->files.first(qMin<qsizetype>(found->files.size(), count));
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
        [found, files, count] {
            checking = true;
            int existing = 0;
            for (const RecentFile &file : files) {
                if (mayExist(file.url)) {
                    if (++existing == count) {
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

void findRecentFiles(QObject *context, const QString &agent, const QString &activity, int count, std::function<void(const QList<RecentFile> &)> done)
{
#ifdef KREMA_HAVE_ACTIVITIES_STATS
    auto *deadline = new QTimer(context);
    deadline->setSingleShot(true);
    QObject::connect(deadline, &QTimer::timeout, context, [deadline, done] {
        deadline->deleteLater();
        done({});
    });
    deadline->start(QueryDeadline);

    const auto deliver = [context, deadline = QPointer(deadline), count, done](const QList<RecentFile> &files) {
        if (deadline && deadline->isActive()) {
            deadline->stop();
            deadline->deleteLater();
            dropMissing(context, files, count, done);
        }
    };
    QMetaObject::invokeMethod(historyReader(), [agent, activity, count, deliver] {
        const QList<RecentFile> files = readHistory(agent, activity, count);
        QMetaObject::invokeMethod(qApp, [files, deliver] {
            deliver(files);
        });
    });
#else
    Q_UNUSED(context)
    Q_UNUSED(agent)
    Q_UNUSED(activity)
    Q_UNUSED(count)
    done({});
#endif
}

RecentKind kindOf(const QList<RecentFile> &files)
{
    for (const RecentKind kind : {RecentKind::Downloads, RecentKind::Connections, RecentKind::Places}) {
        if (std::ranges::all_of(files, [kind](const RecentFile &file) {
                return isOfKind(kind, file.url, file.mimeType);
            })) {
            return kind;
        }
    }
    return RecentKind::Files;
}

QStringList resourcesOfKind(const QString &agent, const QString &activity, RecentKind kind)
{
    QStringList resources;
#ifdef KREMA_HAVE_ACTIVITIES_STATS
    // Without a limit of its own a query stops at 50; 0 is no limit.
    const Stats::ResultSet results(historyOf(agent, activity) | Terms::Limit(0));
    for (const auto &result : results) {
        if (isOfKind(kind, result.url(), result.mimetype())) {
            resources.append(result.resource());
        }
    }
#else
    Q_UNUSED(agent)
    Q_UNUSED(activity)
    Q_UNUSED(kind)
#endif
    return resources;
}

void forgetRecentFiles(const QString &agent, const QString &activity, RecentKind kind)
{
#ifdef KREMA_HAVE_ACTIVITIES_STATS
    // Not Stats::forgetResources(), the call Plasma makes: it also deletes the
    // titles and types in the history of every other app. And it forgets all
    // kinds, though the list shows only the last few entries and older ones may
    // be of another kind than the title says.
    ++s_forgetting;
    QMetaObject::invokeMethod(historyReader(), [agent, activity, kind] {
        const auto before = allDetails();
        const QStringList resources = resourcesOfKind(agent, activity, kind);
        const bool forgotten = std::ranges::all_of(resources, [&](QString resource) {
            // Taken as a pattern. Versions of the service differ in how to
            // escape a "*" or "\", so a "*" may match similar names of this app,
            // too, and an old service misses a "\". Where all of them go, match
            // too much.
            if (kind == RecentKind::Files) {
                resource.replace(QLatin1Char('\\'), QLatin1Char('*'));
            }
            return callHistory(QStringLiteral("/ActivityManager/Resources/Scoring"),
                               QStringLiteral("org.kde.ActivityManager.ResourcesScoring"),
                               QStringLiteral("DeleteStatsForResource"),
                               {activity, agent, resource});
        });
        // Deleting an entry takes the details of the file from the other apps.
        const bool restored = restoreDetails(before);
        --s_forgetting;
        if (!forgotten || !restored) {
            QMetaObject::invokeMethod(qApp, [] {
                showPlainTextError(i18nc("@info:status", "The history was only partly changed: the service that keeps it does not answer."));
            });
        }
    });
#else
    Q_UNUSED(agent)
    Q_UNUSED(activity)
    Q_UNUSED(kind)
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
