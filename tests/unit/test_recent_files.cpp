// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Reads a database made here, in the format of KDE's activity manager.

#include "models/recentfiles.h"

#include <catch2/catch_test_macros.hpp>

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <optional>

using namespace Qt::StringLiterals;

namespace
{

const QString kActivity = u"11111111-2222-3333-4444-555555555555"_s;
const QString kApp = u"org.example.editor"_s;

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

    [[nodiscard]] static QList<krema::RecentFile> find(int count = 5)
    {
        std::optional<QList<krema::RecentFile>> found;
        QObject context;
        krema::findRecentFiles(&context, kApp, kActivity, count, [&found](const QList<krema::RecentFile> &files) {
            REQUIRE_FALSE(found);
            found = files;
        });
        REQUIRE_FALSE(found); // never waits for the database
        QElapsedTimer timer;
        timer.start();
        while (!found && timer.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
        REQUIRE(found);
        return *found;
    }
    [[nodiscard]] static QStringList names()
    {
        QStringList names;
        const auto files = find();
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
