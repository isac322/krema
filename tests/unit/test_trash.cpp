// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "models/dockitemsmodel.h"
#include "models/trashmanager.h"

#include <catch2/catch_test_macros.hpp>

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QStringListModel>
#include <QTemporaryDir>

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

// Task rows A, B, C... shown through DockItemsModel; Trash reads as "*".
struct Fixture {
    explicit Fixture(const QStringList &names)
        : tasks(names)
        , items(&tasks, &trash)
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

QString uriList(const QList<QUrl> &urls)
{
    QByteArray data;
    for (const QUrl &url : urls) {
        data += url.toEncoded() + "\r\n";
    }
    return QString::fromUtf8(data);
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

TEST_CASE("A drop trashes exactly the entries the source names", "[trash]")
{
    const QTemporaryDir root;
    REQUIRE(root.isValid());
    const TrashManager trash;
    const auto url = [&root](const char *name) {
        return QUrl::fromLocalFile(root.filePath(QString::fromUtf8(name)));
    };
    const QUrl a = url("real/한 글%20.txt");
    const QUrl c = url("real/c.txt");
    createFile(a.toLocalFile());
    createFile(c.toLocalFile());
    REQUIRE(QDir(root.path()).mkpath(QStringLiteral("links")));
    REQUIRE(QFile::link(c.toLocalFile(), url("links/other.txt").toLocalFile()));
    REQUIRE(QFile::link(c.toLocalFile(), url("links/c.txt").toLocalFile()));
    REQUIRE(QFile::link(root.filePath(QStringLiteral("real")), root.filePath(QStringLiteral("home"))));
    const QList<QUrl> both{a, c};

    SECTION("without the portal, the list is the source's own")
    {
        CHECK(trash.draggedFiles(QStringLiteral("# comment\r\n") + uriList(both), {}, false) == both);
        CHECK(trash.draggedFiles(uriList({a, url("links/c.txt")}), {}, false).isEmpty());
        CHECK(trash.draggedFiles(uriList({a, QUrl(QStringLiteral("https://example.org/"))}), {}, false).isEmpty());
        CHECK(trash.draggedFiles(QStringLiteral("some text"), {}, false).isEmpty());
        CHECK(trash.draggedFiles({}, {}, false).isEmpty());
    }

    SECTION("the portal must confirm the source's list")
    {
        CHECK(trash.draggedFiles(uriList(both), uriList({c, a}), true) == both);
        CHECK(trash.draggedFiles(uriList(both), a.toLocalFile() + QLatin1Char('\n') + c.toLocalFile(), true) == both);
        // It resolves links in the directory, e.g. /home -> /var/home.
        CHECK(trash.draggedFiles(uriList({c}), uriList({url("home/c.txt")}), true) == QList<QUrl>{c});
        CHECK(trash.draggedFiles(uriList({url("real")}), uriList({url("real/")}), true) == QList<QUrl>{url("real")});

        QUrl otherHost = c;
        otherHost.setHost(QStringLiteral("other-host"));
        for (const QList<QUrl> &named : {QList<QUrl>{url("links/other.txt")}, {url("links/c.txt")}, {a}, {a, c}, {c, c}, {otherHost}, {}}) {
            INFO(uriList(named).toStdString());
            CHECK(trash.draggedFiles(uriList({c}), uriList(named), true).isEmpty());
        }
        CHECK(trash.draggedFiles(uriList({url("real")}), uriList({url("home")}), true).isEmpty());
        // Qt's answer when the portal does not know the key.
        CHECK(trash.draggedFiles(QStringLiteral("expired_key"), uriList({c}), true).isEmpty());
    }

    SECTION("files on Plasma's desktop")
    {
        const QString desktop = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        const QString name = QStringLiteral("krema trash test %1.txt").arg(QCoreApplication::applicationPid());
        createFile(desktop + QLatin1Char('/') + name);
        const auto remove = qScopeGuard([&] {
            QFile::remove(desktop + QLatin1Char('/') + name);
        });
        const QUrl file = QUrl::fromLocalFile(desktop + QLatin1Char('/') + name);
        QUrl named;
        named.setScheme(QStringLiteral("desktop"));
        named.setPath(QLatin1Char('/') + name);
        CHECK(trash.draggedFiles(uriList({file}), uriList({named}), true) == QList<QUrl>{file});
    }

    SECTION("a file replaced during the drag")
    {
        REQUIRE(QFile::remove(c.toLocalFile()));
        REQUIRE(QFile::link(a.toLocalFile(), c.toLocalFile()));
        CHECK(trash.draggedFiles(uriList({c}), {}, false).isEmpty());
        CHECK(trash.draggedFiles(uriList({a}), uriList({c}), true).isEmpty());
    }
}
