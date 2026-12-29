// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Undo of drops on the Trash, with KIO's real trash in a throwaway home.

#include "../isolatedsession.h"
#include "models/trashmanager.h"
#include "models/trashundo.h"

#include <KIO/CopyJob>
#include <KIO/FileUndoManager>
#include <KIO/RestoreJob>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QVariantMap>

#include <array>
#include <atomic>
#include <climits>
#include <functional>
#include <semaphore>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{

/// Holds one call about one path until the test lets it go on.
struct Gate {
    QByteArray path;
    std::atomic<bool> armed = false;
    std::atomic<int> skip = 0; ///< calls to let pass before
    std::binary_semaphore reached{0};
    std::binary_semaphore release{0};

    void pass(const char *name)
    {
        if (armed && path == name && skip-- <= 0 && armed.exchange(false)) {
            reached.release();
            release.acquire();
        }
    }
    void arm(const QString &name, int calls = 0)
    {
        skip = calls;
        path = QFile::encodeName(name);
        armed = true;
    }
};
Gate s_folderGate;
Gate s_recordGate;

} // namespace

// Called instead of those of the C library: a slow file system cannot be had in
// a test.
extern "C" int access(const char *path, int mode) noexcept
{
    s_folderGate.pass(path);
    return ::faccessat(AT_FDCWD, path, mode, 0);
}

extern "C" int fstat(int descriptor, struct stat *info) noexcept
{
    if (s_recordGate.armed) {
        std::array<char, PATH_MAX> name{};
        const QByteArray link = "/proc/self/fd/" + QByteArray::number(descriptor);
        if (::readlink(link.constData(), name.data(), name.size() - 1) > 0) {
            s_recordGate.pass(name.data());
        }
    }
    return ::fstatat(descriptor, "", info, AT_EMPTY_PATH);
}

class NotificationServer : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    QStringList bodies;

public Q_SLOTS:
    QStringList GetCapabilities()
    {
        return {QStringLiteral("body"), QStringLiteral("body-markup")};
    }
    uint Notify(const QString &, uint, const QString &, const QString &, const QString &body, const QStringList &, const QVariantMap &, int)
    {
        bodies.append(body);
        return bodies.size();
    }
};

namespace
{

/// Patient: the machine may be busy, and a check may take three seconds.
template<typename Condition>
bool waitFor(Condition condition)
{
    return QTest::qWaitFor(condition, 30000);
}

/// Waits with events: a click may have to wait for a look in progress first.
bool isReached(Gate &gate)
{
    return waitFor([&gate] {
        return gate.reached.try_acquire();
    });
}

struct Fixture {
    Fixture()
        : bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"notification-server"_s))
    {
        REQUIRE(dir.isValid());
        REQUIRE(bus.registerObject(u"/org/freedesktop/Notifications"_s, &server, QDBusConnection::ExportAllSlots));
        REQUIRE(bus.registerService(u"org.freedesktop.Notifications"_s));
        trash.setActive(true);
    }

    QString path(const QString &name) const
    {
        return dir.filePath(name);
    }
    void write(const QString &name, const QByteArray &data) const
    {
        REQUIRE(QDir().mkpath(QFileInfo(path(name)).path()));
        QFile file(path(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(data);
    }
    /// Contents, or "-" if there is no such file.
    QByteArray read(const QString &name) const
    {
        QFile file(path(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("-");
    }
    bool drop(const QStringList &names)
    {
        const quint64 before = undo().current();
        QList<QUrl> urls;
        for (const QString &name : names) {
            urls.append(QUrl::fromLocalFile(path(name)));
        }
        trash.trashUrls(urls);
        return waitFor([&] {
            return undo().current() != 0 && undo().current() != before;
        });
    }
    krema::TrashUndo &undo() const
    {
        return *trash.undo();
    }
    /// Whether the last notification asks to undo again. That can come at any
    /// time on a busy machine, where a look at the trash may take too long.
    bool asksToTryAgain() const
    {
        return server.bodies.last().contains(u"cannot be reached now"_s) || server.bodies.last().contains(u"Trash is changing right now"_s)
            || server.bodies.last().contains(u"took too long"_s);
    }
    /// Undo drop @p id, again if asked to, until @p done. False after any other
    /// refusal.
    template<typename Condition>
    bool restores(quint64 id, Condition done)
    {
        for (int attempt = 0; attempt < 20; ++attempt) {
            const qsizetype before = server.bodies.size();
            undo().undo(id);
            if (!waitFor([&] {
                    return done() || server.bodies.size() > before;
                })) {
                return false;
            }
            if (done()) {
                return true;
            }
            UNSCOPED_INFO(server.bodies.last().toStdString());
            if (!asksToTryAgain()) {
                return false;
            }
        }
        return false;
    }
    /// Whether undoing drop @p id says @p reason, at the latest when undone again
    /// as asked.
    bool refused(const QString &reason, quint64 id)
    {
        const qsizetype before = server.bodies.size();
        return restores(id, [&] {
            return server.bodies.size() > before && server.bodies.last().contains(reason);
        });
    }
    bool refused(const QString &reason)
    {
        return refused(reason, undo().current());
    }
    bool offersNothing() const
    {
        return waitFor([&] {
            return undo().current() == 0;
        });
    }

    QTemporaryDir dir;
    NotificationServer server;
    QDBusConnection bus;
    krema::TrashManager trash;
};

QStringList stored()
{
    return QDir(krema::TrashManager::homeTrash() + u"/files"_s).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
}

/// What emptying does to one entry. Never use KIO::emptyTrash() here: it empties
/// the trash of every mounted volume, also those of the developer.
void removeStored(const QString &name)
{
    REQUIRE(QFile::remove(krema::TrashManager::homeTrash() + u"/files/"_s + name));
    REQUIRE(QFile::remove(krema::TrashManager::homeTrash() + u"/info/"_s + name + u".trashinfo"_s));
}

/// Another file in the place of a trashed one, with the same .trashinfo.
void replaceStored(const QString &name)
{
    const QString payload = krema::TrashManager::homeTrash() + u"/files/"_s + name;
    // Written first, so that it cannot get the inode of the old one.
    QFile other(payload + u".new"_s);
    REQUIRE(other.open(QIODevice::WriteOnly));
    other.write("another");
    other.close();
    REQUIRE(QFile::remove(payload));
    REQUIRE(other.rename(payload));
}

} // namespace

TEST_CASE("Undo restores every file of a drop", "[trash][undo]")
{
    Fixture f;
    CHECK(f.undo().current() == 0);
    CHECK(f.undo().text().isEmpty());

    f.write(u"보고서 100%#1.txt"_s, "report");
    f.write(u"b.txt"_s, "b");
    f.write(u"folder/inside.txt"_s, "inside");
    REQUIRE(f.drop({u"보고서 100%#1.txt"_s, u"b.txt"_s, u"folder"_s}));
    CHECK(stored().size() == 3);
    CHECK(f.undo().text() == u"Undo: Move 3 Items to Trash"_s);

    const quint64 id = f.undo().current();
    f.undo().undo(id);
    REQUIRE(f.restores(id, [] { // a second click
        return stored().isEmpty();
    }));
    CHECK(f.read(u"보고서 100%#1.txt"_s) == "report");
    CHECK(f.read(u"b.txt"_s) == "b");
    CHECK(f.read(u"folder/inside.txt"_s) == "inside");
    CHECK(f.undo().current() == 0);
}

TEST_CASE("Drops are undone from the last to the first", "[trash][undo]")
{
    Fixture f;
    f.write(u"one/same.txt"_s, "1");
    f.write(u"two/same.txt"_s, "2");
    f.write(u"R&D\n.txt"_s, "3");
    REQUIRE(f.drop({u"one/same.txt"_s}));
    const quint64 first = f.undo().current();
    REQUIRE(f.drop({u"two/same.txt"_s}));
    REQUIRE(f.drop({u"R&D\n.txt"_s}));
    CHECK(f.undo().text() == u"Undo: Move \"R&&D .txt\" to Trash"_s);

    // A menu opened before the other drops.
    CHECK(f.refused(u"other files were moved to the Trash after &quot;same.txt&quot;"_s, first));
    CHECK(stored().size() == 3);

    REQUIRE(f.restores(f.undo().current(), [&] {
        return f.undo().text() == u"Undo: Move \"same.txt\" to Trash"_s;
    }));
    CHECK(f.read(u"R&D\n.txt"_s) == "3");

    REQUIRE(f.restores(f.undo().current(), [&] {
        return f.undo().current() == first;
    }));
    CHECK(f.read(u"two/same.txt"_s) == "2");
    CHECK(f.read(u"one/same.txt"_s) == "-");

    REQUIRE(f.restores(first, [] {
        return stored().isEmpty();
    }));
    CHECK(f.read(u"one/same.txt"_s) == "1");
}

TEST_CASE("Undo never restores a file that took the place of an emptied one", "[trash][undo]")
{
    Fixture f;
    f.write(u"one/notes.txt"_s, "dropped");
    f.write(u"two/notes.txt"_s, "other");
    REQUIRE(f.drop({u"one/notes.txt"_s}));
    const quint64 id = f.undo().current();

    removeStored(u"notes.txt"_s);
    // Another application, which gets the same trash:/0-notes.txt.
    REQUIRE(KIO::trash({QUrl::fromLocalFile(f.path(u"two/notes.txt"_s))}, KIO::HideProgressInfo)->exec());
    REQUIRE(stored() == QStringList{u"notes.txt"_s});
    // Also before the dock has noticed.
    CHECK(f.refused(u"changed or replaced"_s, id));
    REQUIRE(f.offersNothing());
    CHECK(f.refused(u"changed or replaced"_s, id));
    CHECK(stored() == QStringList{u"notes.txt"_s});
    CHECK(f.read(u"one/notes.txt"_s) == "-");

    // A later drop works as usual.
    f.write(u"three.txt"_s, "3");
    REQUIRE(f.drop({u"three.txt"_s}));
    REQUIRE(f.restores(f.undo().current(), [&] {
        return f.read(u"three.txt"_s) == "3";
    }));
}

TEST_CASE("Undo is not offered for a file restored from the Trash", "[trash][undo]")
{
    Fixture f;
    f.write(u"a.txt"_s, "a");
    REQUIRE(f.drop({u"a.txt"_s}));
    const quint64 id = f.undo().current();
    REQUIRE(KIO::restoreFromTrash({QUrl(u"trash:/0-a.txt"_s)}, KIO::HideProgressInfo)->exec());
    CHECK(waitFor([&] {
        return f.undo().current() == 0;
    }));
    CHECK(f.refused(u"no longer in the Trash"_s, id)); // a menu that was open
    CHECK(f.read(u"a.txt"_s) == "a");
}

TEST_CASE("Undo keeps what is at the original path", "[trash][undo]")
{
    Fixture f;
    f.write(u"a.txt"_s, "old a");
    f.write(u"b.txt"_s, "old b");
    REQUIRE(f.drop({u"a.txt"_s, u"b.txt"_s}));

    SECTION("a new file")
    {
        f.write(u"b.txt"_s, "new b");
        REQUIRE(f.refused(u"another &quot;b.txt&quot;"_s));
        CHECK(f.read(u"b.txt"_s) == "new b");
    }
    SECTION("a link to nowhere")
    {
        REQUIRE(QFile::link(u"/nowhere"_s, f.path(u"b.txt"_s)));
        REQUIRE(f.refused(u"another &quot;b.txt&quot;"_s));
        CHECK(QFileInfo(f.path(u"b.txt"_s)).isSymbolicLink());
    }
    // All or nothing, and nothing is forgotten.
    CHECK(f.read(u"a.txt"_s) == "-");
    CHECK(stored().size() == 2);

    REQUIRE(QFile::remove(f.path(u"b.txt"_s)));
    REQUIRE(f.undo().current() != 0);
    REQUIRE(f.restores(f.undo().current(), [] {
        return stored().isEmpty();
    }));
    CHECK(f.read(u"a.txt"_s) == "old a");
    CHECK(f.read(u"b.txt"_s) == "old b");
}

TEST_CASE("Undo tells a replaced file by more than its record", "[trash][undo]")
{
    // Whoever notices first: the click gets a reason.
    enum class First {
        Click,
        Both,
        Watcher,
    };
    Fixture f;
    for (const First first : {First::Click, First::Both, First::Watcher}) {
        CAPTURE(int(first));
        const QString name = u"%1.txt"_s.arg(int(first));
        f.write(name, "dropped");
        REQUIRE(f.drop({name}));
        const quint64 id = f.undo().current();
        replaceStored(name); // the .trashinfo stays the same, as within one second
        if (first != First::Click) {
            f.undo().refresh();
        }
        if (first == First::Watcher) {
            REQUIRE(f.offersNothing());
        }
        CHECK(f.refused(u"changed or replaced"_s, id));
        CHECK(f.offersNothing());
        CHECK(f.read(name) == "-");
        CHECK(stored().contains(name));
    }
}

TEST_CASE("Undo notices a file that is replaced while it checks", "[trash][undo]")
{
    Fixture f;
    const auto check = [&f](Gate &gate, const QString &gated, const QString &name) {
        const quint64 id = f.undo().current();
        const qsizetype before = f.server.bodies.size();
        gate.arm(gated);
        const auto open = qScopeGuard([&gate] {
            gate.armed = false;
            gate.release.release();
        });
        f.undo().undo(id);
        REQUIRE(isReached(gate));
        replaceStored(name);
        f.undo().refresh();
        REQUIRE(f.offersNothing());
        return std::pair(id, before);
    };
    const auto refusedSince = [&f](const std::pair<quint64, qsizetype> &click, const QString &name) {
        CHECK(waitFor([&] {
            return f.server.bodies.size() > click.second;
        }));
        CHECK(f.refused(u"changed or replaced"_s, click.first));
        CHECK(f.read(name) == "-");
        CHECK(stored().contains(name));
    };

    f.write(u"folder/a.txt"_s, "dropped");
    REQUIRE(f.drop({u"folder/a.txt"_s}));
    const auto slowFolder = check(s_folderGate, f.path(u"folder"_s), u"a.txt"_s);
    refusedSince(slowFolder, u"a.txt"_s);
    CHECK(f.read(u"folder/a.txt"_s) == "-");

    // After the check compared the file, and before it is done.
    f.write(u"b.txt"_s, "dropped");
    REQUIRE(f.drop({u"b.txt"_s}));
    const QString record = QFileInfo(krema::TrashManager::homeTrash()).canonicalFilePath() + u"/info/b.txt.trashinfo"_s;
    refusedSince(check(s_recordGate, record, u"b.txt"_s), u"b.txt"_s);

    // While the click waits for the dock, which is busy looking.
    f.write(u"c.txt"_s, "dropped");
    REQUIRE(f.drop({u"c.txt"_s}));
    const quint64 id = f.undo().current();
    const qsizetype before = f.server.bodies.size();
    s_recordGate.arm(QFileInfo(krema::TrashManager::homeTrash()).canonicalFilePath() + u"/info/c.txt.trashinfo"_s);
    const auto open = qScopeGuard([] {
        s_recordGate.armed = false;
        s_recordGate.release.release();
    });
    f.undo().refresh();
    REQUIRE(isReached(s_recordGate));
    f.undo().undo(id);
    replaceStored(u"c.txt"_s);
    f.undo().refresh();
    refusedSince({id, before}, u"c.txt"_s);
}

TEST_CASE("Undo does not take a look that never ended for a clean one", "[trash][undo]")
{
    Fixture f;
    f.write(u"a.txt"_s, "dropped");
    REQUIRE(f.drop({u"a.txt"_s}));
    QTest::qWait(1000); // the last news of the drop
    const quint64 id = f.undo().current();
    REQUIRE(id != 0);
    s_recordGate.arm(QFileInfo(krema::TrashManager::homeTrash()).canonicalFilePath() + u"/info/a.txt.trashinfo"_s);
    const auto open = qScopeGuard([] {
        s_recordGate.armed = false;
        s_recordGate.release.release();
    });
    f.undo().refresh();
    REQUIRE(isReached(s_recordGate));
    f.undo().undo(id);
    replaceStored(u"a.txt"_s);
    // The look stays closed until it is given up.
    REQUIRE(waitFor([&] {
        return !f.server.bodies.isEmpty();
    }));
    CHECK(f.refused(u"changed or replaced"_s, id));
    CHECK(f.read(u"a.txt"_s) == "-");
    CHECK(stored() == QStringList{u"a.txt"_s});
}

TEST_CASE("Undo notices a folder that is replaced while it looks at the trash", "[trash][undo]")
{
    Fixture f;
    f.write(u"folder/a.txt"_s, "dropped");
    REQUIRE(f.drop({u"folder/a.txt"_s}));
    const quint64 id = f.undo().current();
    s_recordGate.arm(QFileInfo(krema::TrashManager::homeTrash()).canonicalFilePath() + u"/info/a.txt.trashinfo"_s);
    f.undo().undo(id);
    REQUIRE(isReached(s_recordGate));
    const bool replaced = QDir().rename(f.path(u"folder"_s), f.path(u"away"_s)) && QDir().mkdir(f.path(u"folder"_s));
    s_recordGate.release.release();
    REQUIRE(replaced);
    REQUIRE(waitFor([&] {
        return !f.server.bodies.isEmpty() || stored().isEmpty();
    }));
    CHECK(f.refused(u"another folder now"_s, id));
    CHECK(f.read(u"folder/a.txt"_s) == "-");
    CHECK(stored() == QStringList{u"a.txt"_s});
}

TEST_CASE("Undo does not start long after the last look", "[trash][undo]")
{
    Fixture f;
    f.write(u"folder/a.txt"_s, "dropped");
    REQUIRE(f.drop({u"folder/a.txt"_s}));
    QTest::qWait(1000); // the last news of the drop
    const quint64 id = f.undo().current();
    // Undo, and hold its last look at the folder: the one after the last look at
    // the trashed file.
    const auto hold = [&f, id] {
        s_folderGate.arm(f.path(u"folder"_s), 1);
        f.undo().undo(id);
        REQUIRE(isReached(s_folderGate));
    };
    const auto refusedForNow = [&f] {
        REQUIRE(waitFor([&] {
            return !f.server.bodies.isEmpty() || stored().isEmpty();
        }));
        REQUIRE_FALSE(f.server.bodies.isEmpty());
        INFO(f.server.bodies.last().toStdString());
        CHECK(f.asksToTryAgain()); // it took too long, or there was late news after all
        CHECK(f.read(u"folder/a.txt"_s) == "-");
        CHECK(stored() == QStringList{u"a.txt"_s});
    };

    SECTION("a slow folder")
    {
        hold();
        QTest::qWait(700);
        s_folderGate.release.release();
        refusedForNow();
        CHECK(f.undo().current() == id);
    }
    SECTION("this program is busy when the answer comes")
    {
        hold();
        s_folderGate.release.release();
        QThread::sleep(std::chrono::milliseconds(700));
        refusedForNow();
        CHECK(f.undo().current() == id);
    }
    SECTION("the file is replaced meanwhile, which nobody reports")
    {
        hold();
        replaceStored(u"a.txt"_s);
        QTest::qWait(700);
        s_folderGate.release.release();
        refusedForNow();
        CHECK(f.refused(u"changed or replaced"_s, id));
        CHECK(stored() == QStringList{u"a.txt"_s});
        removeStored(u"a.txt"_s);
        return;
    }
    CHECK(f.restores(id, [&] {
        return f.read(u"folder/a.txt"_s) == "dropped";
    }));
}

TEST_CASE("Undo waits for news that change nothing", "[trash][undo]")
{
    Fixture f;
    f.write(u"older.txt"_s, "older");
    REQUIRE(f.drop({u"older.txt"_s}));
    const quint64 older = f.undo().current();
    f.write(u"a.txt"_s, "dropped");
    REQUIRE(f.drop({u"a.txt"_s}));
    // From here on the only news is that of this test. Late news of the drop
    // that came during the check would refuse the undo, and rightly so.
    f.trash.setActive(false);
    s_recordGate.arm(QFileInfo(krema::TrashManager::homeTrash()).canonicalFilePath() + u"/info/a.txt.trashinfo"_s);
    f.undo().refresh();
    REQUIRE(isReached(s_recordGate));
    f.undo().undo(f.undo().current());
    CHECK(f.refused(u"another undo is still running"_s, older));
    CHECK(f.read(u"a.txt"_s) == "-"); // still waiting
    s_recordGate.release.release();
    CHECK(f.restores(f.undo().current(), [&] { // the first click still counts
        return f.read(u"a.txt"_s) == "dropped";
    }));
    CHECK(f.server.bodies.filter(u"Trash is changing right now"_s).isEmpty());
}

TEST_CASE("A file replaced before the drop was recorded is not taken for the dropped one", "[trash][undo]")
{
    Fixture f;
    f.write(u"a.txt"_s, "dropped");
    bool replaced = false;
    QObject::connect(KIO::FileUndoManager::self(), &KIO::FileUndoManager::jobRecordingFinished, &f.server, [&replaced] {
        replaceStored(u"a.txt"_s);
        replaced = true;
    });
    f.trash.trashUrls({QUrl::fromLocalFile(f.path(u"a.txt"_s))});
    REQUIRE(waitFor([&] {
        return replaced;
    }));
    QTest::qWait(500);
    CHECK(f.undo().current() == 0);
    CHECK(stored() == QStringList{u"a.txt"_s});
}

TEST_CASE("Undo restores only into the original folder", "[trash][undo]")
{
    Fixture f;
    f.write(u"work/a.txt"_s, "a");
    f.write(u"elsewhere/keep.txt"_s, "keep");
    REQUIRE(f.drop({u"work/a.txt"_s}));
    REQUIRE(QDir().rename(f.path(u"work"_s), f.path(u"away"_s)));

    REQUIRE(f.refused(u"does not exist any more"_s));
    CHECK_FALSE(QFile::exists(f.path(u"work"_s)));

    REQUIRE(QFile::link(f.path(u"elsewhere"_s), f.path(u"work"_s)));
    REQUIRE(f.refused(u"another folder now"_s));
    CHECK(f.read(u"elsewhere/a.txt"_s) == "-");
    REQUIRE(QFile::remove(f.path(u"work"_s)));

    REQUIRE(QDir().mkdir(f.path(u"work"_s)));
    REQUIRE(f.refused(u"another folder now"_s));
    REQUIRE(QDir().rmdir(f.path(u"work"_s)));
    CHECK(stored() == QStringList{u"a.txt"_s});

    REQUIRE(QDir().rename(f.path(u"away"_s), f.path(u"work"_s)));
    REQUIRE(f.restores(f.undo().current(), [&] {
        return f.read(u"work/a.txt"_s) == "a";
    }));
}

TEST_CASE("Undo needs to write to and search every folder", "[trash][undo]")
{
    if (geteuid() == 0) {
        SKIP("root may do everything");
    }
    Fixture f;
    f.write(u"open/a.txt"_s, "a");
    f.write(u"closed/b.txt"_s, "b");
    REQUIRE(f.drop({u"open/a.txt"_s, u"closed/b.txt"_s}));
    const QString closed = f.path(u"closed"_s);
    const auto unlock = qScopeGuard([&closed] {
        QFile::setPermissions(closed, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    });
    for (const QFile::Permissions permissions : {QFile::ReadOwner | QFile::WriteOwner, QFile::ReadOwner | QFile::ExeOwner}) {
        REQUIRE(QFile::setPermissions(closed, permissions));
        REQUIRE(f.refused(u"cannot write"_s));
        CHECK(f.read(u"open/a.txt"_s) == "-");
    }
    REQUIRE(QFile::setPermissions(closed, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    REQUIRE(f.restores(f.undo().current(), [] {
        return stored().isEmpty();
    }));
    CHECK(f.read(u"open/a.txt"_s) == "a");
    CHECK(f.read(u"closed/b.txt"_s) == "b");
}

TEST_CASE("Undo stays while the volume of the trash is away", "[trash][undo]")
{
    Fixture f;
    f.write(u"a.txt"_s, "a");
    REQUIRE(f.drop({u"a.txt"_s}));
    // The directory that holds the trash, as when a drive is unmounted.
    const QString volume = QFileInfo(krema::TrashManager::homeTrash()).path();
    REQUIRE(QDir().rename(volume, volume + u".away"_s));
    const bool refused = f.refused(u"cannot be reached now"_s);
    QTest::qWait(300);
    const bool offered = f.undo().current() != 0;
    QDir(volume).removeRecursively(); // if someone made a new one
    REQUIRE(QDir().rename(volume + u".away"_s, volume));
    CHECK(refused);
    CHECK(offered);

    REQUIRE(f.restores(f.undo().current(), [&] {
        return f.read(u"a.txt"_s) == "a";
    }));
}

TEST_CASE("Undo stays while the record of a file cannot be read", "[trash][undo]")
{
    if (geteuid() == 0) {
        SKIP("root may read everything");
    }
    Fixture f;
    f.write(u"a.txt"_s, "a");
    REQUIRE(f.drop({u"a.txt"_s}));
    const QString record = krema::TrashManager::homeTrash() + u"/info/a.txt.trashinfo"_s;
    REQUIRE(QFile::setPermissions(record, {}));
    REQUIRE(f.refused(u"cannot be reached now"_s));
    QTest::qWait(300);
    CHECK(f.undo().current() != 0);

    REQUIRE(QFile::setPermissions(record, QFile::ReadOwner | QFile::WriteOwner));
    REQUIRE(f.restores(f.undo().current(), [&] {
        return f.read(u"a.txt"_s) == "a";
    }));
}

TEST_CASE("A record that is no plain file is not read", "[trash][undo]")
{
    Fixture f;
    const auto recordOf = [](const QString &name) {
        return krema::TrashManager::homeTrash() + u"/info/"_s + name + u".trashinfo"_s;
    };
    const auto spoiled = [&](const QString &name, const std::function<void(const QString &)> &spoil) {
        f.write(name, "a");
        REQUIRE(f.drop({name}));
        const quint64 id = f.undo().current();
        spoil(recordOf(name));
        CHECK(f.refused(u"changed or replaced"_s, id));
        CHECK(f.offersNothing());
        CHECK(f.read(name) == "-");
        CHECK(stored().contains(name));
    };
    // The same text, behind a link.
    spoiled(u"link.txt"_s, [&](const QString &record) {
        REQUIRE(QFile::rename(record, f.path(u"record"_s)));
        REQUIRE(QFile::link(f.path(u"record"_s), record));
    });
    // Opening a pipe waits for someone who writes to it.
    spoiled(u"pipe.txt"_s, [](const QString &record) {
        REQUIRE(QFile::remove(record));
        REQUIRE(::mkfifo(QFile::encodeName(record).constData(), 0600) == 0);
    });
}

TEST_CASE("A record of excessive size is not read", "[trash][undo]")
{
    Fixture f;
    f.write(u"a.txt"_s, "a");
    bool grown = false;
    // Names the right file, but is no record that KIO wrote.
    QObject::connect(KIO::FileUndoManager::self(), &KIO::FileUndoManager::jobRecordingFinished, &f.server, [&grown] {
        QFile record(krema::TrashManager::homeTrash() + u"/info/a.txt.trashinfo"_s);
        REQUIRE(record.open(QIODevice::Append));
        REQUIRE(record.write(QByteArray(64 * 1024, '\n')) == 64 * 1024);
        grown = true;
    });
    f.trash.trashUrls({QUrl::fromLocalFile(f.path(u"a.txt"_s))});
    REQUIRE(waitFor([&] {
        return grown;
    }));
    QTest::qWait(500);
    CHECK(f.undo().current() == 0);
    CHECK(stored() == QStringList{u"a.txt"_s});
}

TEST_CASE("The trash of another volume is found without KIO", "[trash][undo]")
{
    const QTemporaryDir volume;
    REQUIRE(volume.isValid());
    const QString uid = QString::number(::getuid());
    const QString trash = GENERATE_COPY(u".Trash-"_s + uid, u".Trash/"_s + uid);
    QDir top(QFileInfo(volume.path()).canonicalFilePath());
    REQUIRE(top.mkpath(u"some/folder"_s));
    REQUIRE(top.mkpath(trash + u"/files"_s));
    REQUIRE(top.mkpath(trash + u"/info"_s));
    const auto write = [&top](const QString &name, const QByteArray &data) {
        QFile file(top.filePath(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(data);
    };
    write(u"some/folder/a b.txt"_s, "a");
    krema::TrashUndo::Item item;
    item.source = krema::TrashUndo::look({QUrl::fromLocalFile(top.filePath(u"some/folder/a b.txt"_s))}).first();
    item.trashed = QUrl(u"trash:/42-a b.txt"_s);
    CHECK_FALSE(krema::TrashUndo::locate(item));

    REQUIRE(top.rename(u"some/folder/a b.txt"_s, trash + u"/files/a b.txt"_s));
    const QString record = trash + u"/info/a b.txt.trashinfo"_s;
    write(record, "[Trash Info]\nPath=some/other/a%20b.txt\n");
    CHECK_FALSE(krema::TrashUndo::locate(item));
    write(record, "[Trash Info]\nPath=some/folder/a%20b.txt\n");
    REQUIRE(krema::TrashUndo::locate(item));
    CHECK(item.trash == top.filePath(trash));
}

TEST_CASE("No answer about the volumes is not the same as a missing volume", "[trash][undo]")
{
    using Listing = krema::TrashUndo::Listing;
    krema::TrashUndo::Item item;
    item.trashed = QUrl(u"trash:/42-a-b.txt"_s);
    item.trash = u"/mnt/usb/.Trash-1000"_s;
    const QString home = u"/home/me/.local/share/Trash"_s;
    CHECK(krema::TrashUndo::listing(item, {}) == Listing::NoAnswer);
    CHECK(krema::TrashUndo::listing(item, {{u"0"_s, home}}) == Listing::Missing);
    CHECK(krema::TrashUndo::listing(item, {{u"0"_s, home}, {u"42"_s, item.trash}}) == Listing::Same);
    CHECK(krema::TrashUndo::listing(item, {{u"0"_s, home}, {u"43"_s, item.trash}}) == Listing::Moved);
    CHECK(krema::TrashUndo::listing(item, {{u"0"_s, home}, {u"42"_s, u"/mnt/other/.Trash-1000"_s}}) == Listing::Moved);
    item.trashed = QUrl(u"trash:/0-a-b.txt"_s);
    CHECK(krema::TrashUndo::listing(item, {}) == Listing::Same);
}

int main(int argc, char **argv)
{
    krema::test::requireIsolatedSession();
    // KIO's trash also looks at the home directory, for its volume.
    qputenv("HOME", qgetenv("KREMA_TEST_SESSION"));
    QApplication app(argc, argv);
    return Catch::Session().run(argc, argv);
}

#include "test_trash_undo.moc"
