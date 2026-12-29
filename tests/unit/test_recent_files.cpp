// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Reads a database made here, in the format of KDE's activity manager.

#include "models/recentfiles.h"
#include "utils/offthread.h"
#include "waitlimit.h"

#include <catch2/catch_test_macros.hpp>

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <optional>

#include <sys/stat.h>

using namespace Qt::StringLiterals;

namespace
{

const QString kActivity = u"11111111-2222-3333-4444-555555555555"_s;
const QString kApp = u"org.example.editor"_s;

/// The limits of a lookup, which keep a menu from waiting for a slow disk.
enum class Deadline {
    None,
    Query, ///< for the database
    Files, ///< for the check which files are gone
};

/// Lets only @p kept of the deadlines pass while a lookup for @p context runs. On
/// a busy machine the others end the first lookup of a process too early.
class OnlyDeadline : public QObject
{
public:
    OnlyDeadline(const QObject *context, Deadline kept)
        : m_context(context)
        , m_kept(kept)
    {
        qApp->installEventFilter(this);
    }
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::Timer || !watched->parent()) {
            return false;
        }
        if (watched->parent() == m_context) {
            return m_kept != Deadline::Query;
        }
        return watched->parent()->parent() == m_context && m_kept != Deadline::Files;
    }

private:
    const QObject *m_context;
    Deadline m_kept;
};

/// While one exists, stat() does not answer, as on a dead mount.
class StalledFiles
{
public:
    StalledFiles()
    {
        s_reached = false;
        s_stalled = true;
    }
    ~StalledFiles()
    {
        s_stalled = false;
        s_stalled.notify_all();
        while (krema::offThreadRunning > 0) {
            QThread::msleep(1);
        }
    }
    StalledFiles(const StalledFiles &) = delete;
    StalledFiles &operator=(const StalledFiles &) = delete;

    static void wait()
    {
        s_reached = true;
        s_stalled.wait(true);
    }
    /// Whether a check got stuck.
    [[nodiscard]] static bool wasReached()
    {
        return QTest::qWaitFor(
            [] {
                return s_reached.load();
            },
            krema::test::kTimeoutMs);
    }

private:
    inline static std::atomic<bool> s_stalled = false;
    inline static std::atomic<bool> s_reached = false;
};

/// While one exists, a lookup hangs where it opens the database: in the debug
/// message of the library, as that is the one place a test can reach.
class StalledHistory
{
public:
    StalledHistory()
    {
        s_reached = false;
        s_stalled = true;
        s_previous = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &message) {
            if (QThread::currentThread()->objectName() == u"RecentFiles"_s) {
                s_reached = true;
                s_stalled.wait(true);
            } else if (type != QtDebugMsg && type != QtInfoMsg) {
                s_previous(type, context, message);
            }
        });
        QLoggingCategory::setFilterRules(u"*.debug=true"_s);
    }
    ~StalledHistory()
    {
        QLoggingCategory::setFilterRules({});
        qInstallMessageHandler(s_previous);
        s_stalled = false;
        s_stalled.notify_all();
    }
    StalledHistory(const StalledHistory &) = delete;
    StalledHistory &operator=(const StalledHistory &) = delete;

    /// Whether a lookup got stuck.
    [[nodiscard]] static bool wasReached()
    {
        return QTest::qWaitFor(
            [] {
                return s_reached.load();
            },
            krema::test::kTimeoutMs);
    }

private:
    inline static std::atomic<bool> s_stalled = false;
    inline static std::atomic<bool> s_reached = false;
    inline static QtMessageHandler s_previous = nullptr;
};

/// A home directory with an activity history.
class History
{
public:
    History()
    {
        qputenv("XDG_CONFIG_HOME", m_directory.path().toLocal8Bit());
        // How the library lets its own tests choose the database.
        qApp->setProperty("org.kde.KActivities.ResourcesDatabase.overrideDatabase", true);
        qApp->setProperty("org.kde.KActivities.ResourcesDatabase.overrideDatabaseFile", path(u"database"_s));

        m_database = QSqlDatabase::addDatabase(u"QSQLITE"_s, u"test"_s);
        m_database.setDatabaseName(path(u"database"_s));
        REQUIRE(m_database.open());
        run(u"PRAGMA journal_mode = WAL"_s);
        run(u"CREATE TABLE ResourceScoreCache (usedActivity TEXT, initiatingAgent TEXT, targettedResource TEXT, scoreType INTEGER, "
            "cachedScore FLOAT, firstUpdate INTEGER, lastUpdate INTEGER, PRIMARY KEY(usedActivity, initiatingAgent, targettedResource))"_s);
        run(u"CREATE TABLE ResourceInfo (targettedResource TEXT, title TEXT, mimetype TEXT, autoTitle INTEGER, autoMimetype INTEGER, "
            "PRIMARY KEY(targettedResource))"_s);
    }
    ~History()
    {
        m_database = {};
        QSqlDatabase::removeDatabase(u"test"_s);
        qunsetenv("XDG_CONFIG_HOME");
    }
    History(const History &) = delete;
    History &operator=(const History &) = delete;

    [[nodiscard]] QString path(const QString &name) const
    {
        return m_directory.filePath(name);
    }
    void write(const QString &name, const QByteArray &contents = "text") const
    {
        QFile file(path(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }
    /// @p app used @p resource at @p time.
    void use(const QString &resource, int time, const QString &app = kApp, const QString &activity = kActivity, const QString &type = u"text/plain"_s)
    {
        run(u"INSERT INTO ResourceScoreCache VALUES ('%1', '%2', '%3', 0, 1.0, %4, %4)"_s.arg(activity, app, resource).arg(time));
        run(u"INSERT OR IGNORE INTO ResourceInfo VALUES ('%1', '%1', '%2', 1, 1)"_s.arg(resource, type));
    }

    [[nodiscard]] static QList<krema::RecentFile> find(int count = 5, Deadline deadline = Deadline::None)
    {
        std::optional<QList<krema::RecentFile>> found;
        QObject context;
        const OnlyDeadline onlyDeadline(&context, deadline);
        krema::findRecentFiles(&context, kApp, kActivity, count, [&found](const QList<krema::RecentFile> &files) {
            REQUIRE_FALSE(found);
            found = files;
        });
        REQUIRE_FALSE(found); // never waits for the database
        QElapsedTimer timer;
        timer.start();
        while (!found && timer.elapsed() < krema::test::kTimeoutMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        REQUIRE(found);
        return *found;
    }
    [[nodiscard]] static QStringList names(Deadline deadline = Deadline::None)
    {
        QStringList names;
        const auto files = find(5, deadline);
        for (const krema::RecentFile &file : files) {
            names << file.name;
        }
        return names;
    }

private:
    void run(const QString &statement)
    {
        QSqlQuery query(m_database);
        INFO(statement.toStdString());
        REQUIRE(query.exec(statement));
    }

    QTemporaryDir m_directory;
    QSqlDatabase m_database;
};

bool canRun()
{
    if (!QCoreApplication::instance()) { // finds the database driver
        static int argc = 1;
        static char name[] = "krema-unit-tests";
        static char *argv[] = {name, nullptr};
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QGuiApplication(argc, argv);
    }
    return krema::hasRecentFiles() && QSqlDatabase::isDriverAvailable(u"QSQLITE"_s);
}

} // namespace

// The linker sends the calls of Krema's code here (--wrap in CMakeLists.txt).
extern "C" int __real_stat(const char *path, struct stat *info);
extern "C" int __wrap_stat(const char *path, struct stat *info)
{
    StalledFiles::wait();
    return __real_stat(path, info);
}

TEST_CASE("Recent files are the existing ones an application used last", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    for (int i = 1; i <= 7; ++i) {
        const QString name = u"file %1.txt"_s.arg(i);
        history.write(name);
        history.use(history.path(name), i);
    }
    history.use(history.path(u"deleted.txt"_s), 100);
    history.write(u"other.txt"_s);
    history.use(history.path(u"other.txt"_s), 101, u"org.example.viewer"_s);
    history.use(history.path(u"other.txt"_s), 102, kApp, u"another-activity"_s);

    // A deleted file does not take the place of one that can be opened.
    CHECK(History::names() == QStringList{u"file 7.txt"_s, u"file 6.txt"_s, u"file 5.txt"_s, u"file 4.txt"_s, u"file 3.txt"_s});

    // Each lookup reads the history again, on a connection that still works.
    history.write(u"new.txt"_s);
    history.use(history.path(u"new.txt"_s), 200);
    CHECK(History::names().value(0) == u"new.txt"_s);
}

TEST_CASE("Deleted files do not use up a short list of recent files", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    history.write(u"kept.txt"_s);
    history.use(history.path(u"kept.txt"_s), 1);
    for (int i = 2; i <= 12; ++i) {
        history.use(history.path(u"deleted %1.txt"_s.arg(i)), i);
    }
    const auto files = History::find(1);
    REQUIRE(files.size() == 1);
    CHECK(files.constFirst().name == u"kept.txt"_s);
}

TEST_CASE("Recent files name addresses without their password", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    history.use(u"sftp://user:secret@example.org/"_s, 1, kApp, kActivity, QString());
    const auto files = History::find();
    REQUIRE(files.size() == 1);
    CHECK(files.first().name.contains(u"example.org"_s));
    CHECK_FALSE(files.first().name.contains(u"secret"_s));
}

TEST_CASE("Recent files stay hidden while the user keeps no history", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    history.write(u"file.txt"_s);
    history.use(history.path(u"file.txt"_s), 1);
    REQUIRE(History::names().size() == 1);

    history.write(u"kactivitymanagerd-pluginsrc"_s, "[Plugin-org.kde.ActivityManager.Resources.Scoring]\nwhat-to-remember=2\n");
    CHECK(History::names().isEmpty());
}

TEST_CASE("A history that does not answer in time gives no recent files", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    history.write(u"file.txt"_s);
    history.use(history.path(u"file.txt"_s), 1);
    {
        const StalledHistory stalled;
        CHECK(History::names(Deadline::Query).isEmpty());
        CHECK(StalledHistory::wasReached());
    }
    // The late answer is dropped, and the next lookup works.
    CHECK(History::names() == QStringList{u"file.txt"_s});
}

TEST_CASE("Files that cannot be checked in time stay in the list", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    history.write(u"kept.txt"_s);
    history.use(history.path(u"kept.txt"_s), 1);
    history.use(history.path(u"deleted.txt"_s), 2);
    const QStringList both{u"deleted.txt"_s, u"kept.txt"_s};
    {
        const StalledFiles stalled;
        CHECK(History::names(Deadline::Files) == both);
        CHECK(StalledFiles::wasReached());
        // Does not start a second check beside the stuck one.
        CHECK(History::names() == both);
        CHECK(krema::offThreadRunning == 1);
    }
    CHECK(History::names() == QStringList{u"kept.txt"_s});
}

TEST_CASE("A list of recent files is named after what all of them are", "[recent-files]")
{
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const krema::RecentFile download{.url = QUrl::fromLocalFile(downloads + u"/a.txt"_s), .name = {}, .icon = {}, .mimeType = u"text/plain"_s};
    const krema::RecentFile lookalike{.url = QUrl::fromLocalFile(downloads + u"-old/a.txt"_s), .name = {}, .icon = {}, .mimeType = u"text/plain"_s};
    const krema::RecentFile folder{.url = QUrl::fromLocalFile(u"/srv"_s), .name = {}, .icon = {}, .mimeType = u"inode/directory"_s};
    const krema::RecentFile server{.url = QUrl(u"sftp://example.org"_s), .name = {}, .icon = {}, .mimeType = {}};

    CHECK(krema::kindOf({download}) == krema::RecentKind::Downloads);
    CHECK(krema::kindOf({download, lookalike}) == krema::RecentKind::Files);
    CHECK(krema::kindOf({folder}) == krema::RecentKind::Places);
    CHECK(krema::kindOf({server}) == krema::RecentKind::Connections);
    CHECK(krema::kindOf({folder, server}) == krema::RecentKind::Files);
}

TEST_CASE("Forgetting a kind of recent files finds all of them, however many", "[recent-files]")
{
    if (!canRun()) {
        SKIP("no activity history or no SQLite");
    }
    History history;
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    for (int i = 0; i < 60; ++i) {
        history.use(downloads + u"/%1.txt"_s.arg(i), 100 + i);
    }
    history.use(history.path(u"older.txt"_s), 1);

    CHECK(krema::resourcesOfKind(kApp, kActivity, krema::RecentKind::Downloads).size() == 60);
    CHECK(krema::resourcesOfKind(kApp, kActivity, krema::RecentKind::Files).size() == 61);
}
