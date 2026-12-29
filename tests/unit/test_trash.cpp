// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "ownprocess.h"

#include "models/dockitemsmodel.h"
#include "models/trashmanager.h"

#include <catch2/catch_test_macros.hpp>

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QStringListModel>
#include <QTemporaryDir>

#include <sys/stat.h>
#include <unistd.h>

using krema::DockItemsModel;
using krema::TrashManager;

namespace
{

QGuiApplication &guiApplication()
{
    static int argc = 1;
    static char appName[] = "krema-unit-tests";
    static char *argv[] = {appName, nullptr};
    qputenv("QT_QPA_PLATFORM", "offscreen");
    static auto *application = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    if (!application) {
        application = new QGuiApplication(argc, argv);
    }
    return *application;
}

// Task rows A, B, C... and background players x, y, z... shown through
// DockItemsModel; Trash reads as "*".
struct Fixture {
    explicit Fixture(const QStringList &names)
        : tasks(names)
        , items(&tasks, &background, &trash)
        , tester(&items, QAbstractItemModelTester::FailureReportingMode::Fatal)
    {
    }

    QString order() const
    {
        QString result;
        for (int row = 0; row < items.rowCount(); ++row) {
            result += items.index(row).data(DockItemsModel::IsTrashRole).toBool() ? QStringLiteral("*") : items.index(row).data().toString();
        }
        return result;
    }

    TrashManager trash;
    QStringListModel tasks;
    QStringListModel background;
    DockItemsModel items;
    QAbstractItemModelTester tester;
};

void insertTask(QStringListModel &tasks, int row, const QString &name)
{
    REQUIRE(tasks.insertRow(row));
    REQUIRE(tasks.setData(tasks.index(row), name));
}

} // namespace

TEST_CASE("Dock items equal the task rows while Trash is hidden", "[trash]")
{
    guiApplication();
    Fixture f({QStringLiteral("A"), QStringLiteral("B")});
    CHECK(f.order() == QStringLiteral("AB"));
    CHECK(f.items.trashRow() == -1);
    CHECK(f.items.taskRow(1) == 1);
    CHECK(f.items.itemRow(1) == 1);
    CHECK(f.items.taskRow(2) == -1);
}

TEST_CASE("Task rows map around Trash", "[trash]")
{
    guiApplication();
    Fixture f({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    f.items.setTrashRow(1, false);
    CHECK(f.order() == QStringLiteral("A*BC"));
    CHECK(f.items.taskRow(0) == 0);
    CHECK(f.items.taskRow(1) == -1);
    CHECK(f.items.taskRow(2) == 1);
    CHECK(f.items.itemRow(0) == 0);
    CHECK(f.items.itemRow(1) == 2);

    f.items.setTrashRow(3, false);
    CHECK(f.order() == QStringLiteral("ABC*"));
    f.items.setTrashRow(0, false);
    CHECK(f.order() == QStringLiteral("*ABC"));
    f.items.setTrashRow(-1, false);
    CHECK(f.order() == QStringLiteral("ABC"));
}

TEST_CASE("Tasks come and go around Trash without resetting the dock", "[trash]")
{
    guiApplication();
    Fixture f({QStringLiteral("A"), QStringLiteral("B")});
    QSignalSpy resets(&f.items, &QAbstractItemModel::modelReset);

    SECTION("Trash at the end stays last")
    {
        f.items.setTrashRow(2, true);
        const QPersistentModelIndex trash = f.items.index(2);
        insertTask(f.tasks, 2, QStringLiteral("C"));
        CHECK(f.order() == QStringLiteral("ABC*"));
        CHECK(trash.row() == 3);
        REQUIRE(f.tasks.removeRow(0));
        CHECK(f.order() == QStringLiteral("BC*"));
    }
    SECTION("Trash placed after a task keeps new tasks behind it")
    {
        f.items.setTrashRow(2, false);
        insertTask(f.tasks, 2, QStringLiteral("C"));
        CHECK(f.order() == QStringLiteral("AB*C"));
        insertTask(f.tasks, 0, QStringLiteral("D"));
        CHECK(f.order() == QStringLiteral("DAB*C"));
        REQUIRE(f.tasks.removeRow(3));
        CHECK(f.order() == QStringLiteral("DAB*"));
    }
    CHECK(resets.isEmpty());
}

TEST_CASE("Task moves keep Trash between its neighbours", "[trash]")
{
    guiApplication();
    Fixture f({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("D")});
    f.items.setTrashRow(2, false);
    REQUIRE(f.order() == QStringLiteral("AB*CD"));
    QSignalSpy resets(&f.items, &QAbstractItemModel::modelReset);
    const auto move = [&f](int from, int destination) {
        return f.tasks.moveRow({}, from, {}, destination);
    };

    SECTION("in front")
    {
        REQUIRE(move(0, 2));
        CHECK(f.order() == QStringLiteral("BA*CD"));
    }
    SECTION("behind")
    {
        REQUIRE(move(3, 2));
        CHECK(f.order() == QStringLiteral("AB*DC"));
    }
    SECTION("across to the end")
    {
        REQUIRE(move(0, 4));
        CHECK(f.order() == QStringLiteral("B*CDA"));
    }
    SECTION("across to the start")
    {
        REQUIRE(move(3, 0));
        CHECK(f.order() == QStringLiteral("DAB*C"));
    }
    CHECK(resets.isEmpty());
}

TEST_CASE("Layout and data changes reach the shifted rows", "[trash]")
{
    guiApplication();
    Fixture f({QStringLiteral("C"), QStringLiteral("B"), QStringLiteral("A")});
    f.items.setTrashRow(1, false);
    const QPersistentModelIndex trash = f.items.index(1);
    const QPersistentModelIndex c = f.items.index(0);

    f.tasks.sort(0);
    CHECK(f.order() == QStringLiteral("A*BC"));
    CHECK(trash.row() == 1);
    CHECK(c.row() == 3);

    QSignalSpy changes(&f.items, &QAbstractItemModel::dataChanged);
    Q_EMIT f.tasks.dataChanged(f.tasks.index(0), f.tasks.index(2), {Qt::DisplayRole});
    REQUIRE(changes.size() == 2);
    CHECK(changes.at(0).at(0).toModelIndex().row() == 0);
    CHECK(changes.at(0).at(1).toModelIndex().row() == 0);
    CHECK(changes.at(1).at(0).toModelIndex().row() == 2);
    CHECK(changes.at(1).at(1).toModelIndex().row() == 3);
}

TEST_CASE("Background players stand behind the tasks and in front of a last Trash", "[trash][background]")
{
    guiApplication();
    Fixture f({QStringLiteral("A"), QStringLiteral("B")});
    QSignalSpy resets(&f.items, &QAbstractItemModel::modelReset);
    QSignalSpy trashShifts(&f.items, &DockItemsModel::trashIndexChanged);
    const auto rowsAgree = [&f] {
        const int tasks = f.tasks.rowCount();
        for (int app = 0; app < tasks + f.background.rowCount(); ++app) {
            const int row = f.items.itemRow(app);
            CHECK(f.items.taskRow(row) == (app < tasks ? app : -1));
            CHECK(f.items.backgroundRow(row) == (app < tasks ? -1 : app - tasks));
        }
        const int trash = f.items.trashIndex();
        CHECK(f.items.taskRow(trash) == -1);
        CHECK(f.items.backgroundRow(trash) == -1);
        // One past the last application is no item, and not Trash.
        CHECK(f.items.itemRow(tasks + f.background.rowCount()) == f.items.rowCount());
    };

    insertTask(f.background, 0, QStringLiteral("x"));
    CHECK(f.order() == QStringLiteral("ABx"));
    rowsAgree();

    SECTION("a last Trash stays last")
    {
        f.items.setTrashRow(2, true);
        const QPersistentModelIndex trash = f.items.index(3);
        trashShifts.clear();
        insertTask(f.background, 1, QStringLiteral("y"));
        CHECK(f.order() == QStringLiteral("ABxy*"));
        CHECK(trashShifts.size() == 1);
        insertTask(f.tasks, 2, QStringLiteral("C"));
        CHECK(f.order() == QStringLiteral("ABCxy*"));
        CHECK(trash.row() == 5);
        CHECK(f.items.trashIndex() == 5);
        CHECK(f.items.trashRow() == 3);
        rowsAgree();
        REQUIRE(f.background.removeRow(0));
        REQUIRE(f.tasks.removeRow(0));
        CHECK(f.order() == QStringLiteral("BCy*"));
        rowsAgree();
    }
    SECTION("Trash among the tasks leaves them at the end")
    {
        f.items.setTrashRow(1, false);
        const QPersistentModelIndex player = f.items.index(3);
        trashShifts.clear();
        CHECK(f.order() == QStringLiteral("A*Bx"));
        insertTask(f.background, 1, QStringLiteral("y"));
        CHECK(trashShifts.isEmpty());
        rowsAgree();
        REQUIRE(f.tasks.moveRow({}, 0, {}, 2));
        CHECK(f.order() == QStringLiteral("*BAxy"));
        f.tasks.sort(0);
        CHECK(f.order() == QStringLiteral("*ABxy"));
        CHECK(player.data().toString() == QStringLiteral("x"));
    }
    SECTION("Trash dragged to the end passes them, and back")
    {
        f.items.setTrashRow(1, false);
        f.items.setTrashRow(2, false);
        CHECK(f.order() == QStringLiteral("AB*x"));
        f.items.setTrashRow(2, true);
        CHECK(f.order() == QStringLiteral("ABx*"));
        f.items.setTrashRow(0, false);
        CHECK(f.order() == QStringLiteral("*ABx"));
        f.items.setTrashRow(-1, false);
        CHECK(f.order() == QStringLiteral("ABx"));
    }
    CHECK(resets.isEmpty());
}

TEST_CASE("The home trash exists before KIO is asked about it", "[trash]")
{
    guiApplication();
    const QTemporaryDir root;
    REQUIRE(root.isValid());
    const QString data = root.filePath(QStringLiteral("not/there/yet"));
    const QByteArray previous = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", data.toLocal8Bit());
    const auto restore = qScopeGuard([&previous] {
        previous.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", previous);
    });
    QString trashDir = data + QStringLiteral("/Trash");

    SECTION("no data directory yet")
    {
    }
    SECTION("a link to a directory")
    {
        const QString target = root.filePath(QStringLiteral("elsewhere"));
        REQUIRE(QDir().mkpath(data));
        REQUIRE(QDir().mkpath(target));
        REQUIRE(QFile::link(target, trashDir));
        trashDir = target;
    }

    TrashManager trash;
    trash.setActive(true);

    // Without events: no KIO worker has done anything yet.
    for (const char *name : {"/info", "/files"}) {
        const QFileInfo folder(trashDir + QLatin1String(name));
        INFO(folder.filePath().toStdString());
        CHECK(folder.isDir());
        CHECK_FALSE(folder.permission(QFile::ReadGroup));
        CHECK_FALSE(folder.permission(QFile::ReadOther));
    }
    CHECK(QFileInfo(data + QStringLiteral("/Trash")).isSymLink() == (trashDir != data + QStringLiteral("/Trash")));
}

TEST_CASE("The record of a file on its way into the trash stays", "[trash][kio]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    guiApplication();
    const QTemporaryDir data;
    REQUIRE(data.isValid());
    const QByteArray previous = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    const auto restore = qScopeGuard([&previous] {
        previous.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", previous);
    });
    const auto write = [&data](const QString &path, const QByteArray &text) {
        QFile file(data.filePath(path));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    REQUIRE(QDir(data.path()).mkpath(QStringLiteral("Trash/info")));
    REQUIRE(QDir(data.path()).mkpath(QStringLiteral("Trash/files")));
    const QString record = QStringLiteral("Trash/info/a.txt.trashinfo");
    write(record, "[Trash Info]\nPath=/home/me/a.txt\nDeletionDate=2026-12-01T00:00:00\n");

    TrashManager trash;
    QSignalSpy changed(&trash, &TrashManager::emptyChanged);
    trash.setActive(true);
    // Long enough for KIO to start a worker and list the trash.
    CHECK_FALSE(changed.wait(3000));
    CHECK(trash.isEmpty());
    CHECK(QFile::exists(data.filePath(record)));

    write(QStringLiteral("Trash/files/a.txt"), "a");
    CHECK((changed.count() == 1 || changed.wait(5000)));
    CHECK_FALSE(trash.isEmpty());
    CHECK(QFile::exists(data.filePath(record)));
}

TEST_CASE("The trash of a volume follows the rules of KIO", "[trash]")
{
    const QTemporaryDir volume;
    REQUIRE(volume.isValid());
    const QString uid = QString::number(::getuid());
    const QString own = volume.filePath(QStringLiteral(".Trash-") + uid);
    const QString shared = volume.filePath(QStringLiteral(".Trash"));
    const QString ownInShared = shared + QLatin1Char('/') + uid;
    const auto sticky = [&shared](bool on) {
        REQUIRE(::chmod(QFile::encodeName(shared).constData(), on ? 01777 : 0777) == 0);
    };
    const auto found = [&volume] {
        return TrashManager::volumeTrash(volume.path());
    };
    CHECK(found().isEmpty());

    SECTION("a trash of the user")
    {
        REQUIRE(QDir().mkpath(own));
        CHECK(found() == own);
        if (::geteuid() != 0) { // root may write everywhere
            REQUIRE(QFile::setPermissions(own, QFile::ReadOwner | QFile::ExeOwner));
            CHECK(found().isEmpty());
        }
    }
    SECTION("a shared trash comes first, but only with the sticky bit")
    {
        REQUIRE(QDir().mkpath(ownInShared));
        sticky(true);
        CHECK(found() == ownInShared);
        REQUIRE(QDir().mkpath(own));
        CHECK(found() == ownInShared);
        sticky(false);
        CHECK(found() == own);
        REQUIRE(QDir().rmdir(own));
        CHECK(found().isEmpty());
    }
    SECTION("a shared trash without a directory of the user")
    {
        REQUIRE(QDir().mkpath(shared));
        sticky(true);
        CHECK(found().isEmpty());
        REQUIRE(QDir().mkpath(own));
        CHECK(found() == own);
    }
    SECTION("no links")
    {
        const QString target = volume.filePath(QStringLiteral("elsewhere"));
        REQUIRE(QDir().mkpath(target + QLatin1Char('/') + uid));
        REQUIRE(QFile::link(target, own));
        CHECK(found().isEmpty());
        REQUIRE(QFile::link(target, shared));
        REQUIRE(::chmod(QFile::encodeName(target).constData(), 01777) == 0);
        CHECK(found().isEmpty());
        REQUIRE(QFile::remove(shared));
        REQUIRE(QDir().mkpath(shared));
        sticky(true);
        REQUIRE(QFile::link(target, ownInShared));
        CHECK(found().isEmpty());
    }
}

TEST_CASE("Trash state follows files written by other programs", "[trash]")
{
    guiApplication();
    const QTemporaryDir data;
    REQUIRE(data.isValid());
    const QByteArray previous = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    const auto restore = qScopeGuard([&previous] {
        previous.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", previous);
    });
    const auto write = [&data](const QString &path) {
        QFile file(data.filePath(path));
        REQUIRE(file.open(QIODevice::WriteOnly));
    };
    REQUIRE(QDir(data.path()).mkpath(QStringLiteral("Trash/info")));
    REQUIRE(QDir(data.path()).mkpath(QStringLiteral("Trash/files")));

    // A leftover record without its file is not a trashed item.
    write(QStringLiteral("Trash/info/gone.trashinfo"));
    {
        TrashManager trash;
        trash.setActive(true);
        CHECK(trash.isEmpty());
        CHECK(trash.iconName() == QStringLiteral("user-trash"));

        QSignalSpy changed(&trash, &TrashManager::emptyChanged);
        write(QStringLiteral("Trash/files/note.txt"));
        write(QStringLiteral("Trash/info/note.txt.trashinfo"));
        REQUIRE((changed.count() == 1 || changed.wait(5000)));
        CHECK_FALSE(trash.isEmpty());
    }
    // A full trash is known at once, without waiting for KIO.
    TrashManager trash;
    trash.setActive(true);
    CHECK_FALSE(trash.isEmpty());
}

namespace
{
void createFile(const QString &path)
{
    REQUIRE(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
}
} // namespace

TEST_CASE("Only existing local entries outside the trash can be trashed", "[trash]")
{
    const QTemporaryDir root;
    REQUIRE(root.isValid());
    const QByteArray previous = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", root.path().toLocal8Bit());
    const auto restore = qScopeGuard([&previous] {
        previous.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", previous);
    });
    const TrashManager trash;
    const auto path = [&root](const char *name) {
        return root.filePath(QString::fromUtf8(name));
    };
    for (const char *name :
         {"보고서 100%#1?.txt", "dir/a.txt", "Trashcan/a.txt", "Trash/files/a.txt", "usb/.Trash-1000/files/a.txt", "usb/.Trash/1000/files/a.txt"}) {
        createFile(path(name));
    }
    REQUIRE(QFile::link(path("dir/a.txt"), path("link.txt")));
    REQUIRE(QFile::link(path("dir"), path("linkdir")));
    REQUIRE(QFile::link(path("gone"), path("broken")));
    REQUIRE(QFile::link(path("Trash/files"), path("stored")));
    REQUIRE(QFile::link(path("usb/.Trash-1000/files"), path("usbstored")));

    const QUrl file = QUrl::fromLocalFile(path("보고서 100%#1?.txt"));
    CHECK(trash.canTrash({file, QUrl::fromLocalFile(path("dir/")), QUrl::fromLocalFile(path("linkdir/a.txt")), QUrl::fromLocalFile(path("Trashcan/a.txt"))}));
    CHECK_FALSE(trash.canTrash({}));

    QUrl otherHost = file;
    otherHost.setHost(QStringLiteral("other-host"));
    QUrl query = file;
    query.setQuery(QStringLiteral("x"));
    QUrl remote = otherHost;
    remote.setScheme(QStringLiteral("sftp"));
    for (const QUrl &refused : {otherHost,
                                query,
                                remote,
                                QUrl(QStringLiteral("file:///")),
                                QUrl(QStringLiteral("file:relative.txt")),
                                QUrl(QStringLiteral("trash:/0-a.txt")),
                                QUrl::fromLocalFile(path("missing.txt")),
                                QUrl::fromLocalFile(path("link.txt")),
                                QUrl::fromLocalFile(path("linkdir")),
                                QUrl::fromLocalFile(path("linkdir/")),
                                QUrl::fromLocalFile(path("broken")),
                                QUrl::fromLocalFile(path("linkdir/../dir/a.txt")),
                                QUrl::fromLocalFile(path("Trash/files/a.txt")),
                                QUrl::fromLocalFile(path("stored/a.txt")),
                                QUrl::fromLocalFile(path("usbstored/a.txt")),
                                QUrl::fromLocalFile(path("usb/.Trash-1000/files/a.txt")),
                                QUrl::fromLocalFile(path("usb/.Trash/1000/files/a.txt"))}) {
        INFO(refused.toString().toStdString());
        CHECK_FALSE(trash.canTrash({refused}));
        // Never a part of a drop.
        CHECK_FALSE(trash.canTrash({file, refused}));
    }
}

TEST_CASE("An old empty listing does not hide a new trashed file", "[trash]")
{
    guiApplication();
    const QTemporaryDir data;
    REQUIRE(data.isValid());
    const QByteArray previous = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
    const auto restore = qScopeGuard([&previous] {
        previous.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", previous);
    });
    REQUIRE(QDir(data.path()).mkpath(QStringLiteral("Trash/info")));
    REQUIRE(QDir(data.path()).mkpath(QStringLiteral("Trash/files")));
    TrashManager trash;
    trash.setActive(true); // Empty home trash: lists the other volumes.
    for (const QString &path : {QStringLiteral("Trash/files/a"), QStringLiteral("Trash/info/a.trashinfo")}) {
        QFile file(data.filePath(path));
        REQUIRE(file.open(QIODevice::WriteOnly));
    }
    // Seen before the listing, which has not run yet, can answer.
    QMetaObject::invokeMethod(&trash, "refresh", Qt::DirectConnection);
    REQUIRE_FALSE(trash.isEmpty());
    QSignalSpy changed(&trash, &TrashManager::emptyChanged);
    CHECK_FALSE(changed.wait(1500));
    CHECK_FALSE(trash.isEmpty());
}
