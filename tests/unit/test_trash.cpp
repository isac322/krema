// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "models/dockitemsmodel.h"
#include "models/trashmanager.h"
#include "platform/waylanddragoffer.h"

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

TEST_CASE("Only local files outside the trash can be trashed", "[trash]")
{
    const TrashManager trash;
    const QString home = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QUrl file(QStringLiteral("file:///tmp/a.txt"));
    CHECK(trash.canTrash({file, QUrl::fromLocalFile(home + QStringLiteral("/Trashcan/a.txt"))}));
    CHECK_FALSE(trash.canTrash({}));
    for (const QUrl &refused : {QUrl(QStringLiteral("https://example.org/a.txt")),
                                QUrl(QStringLiteral("file://other-host/home/user/report")),
                                QUrl(QStringLiteral("file://localhost/tmp/a.txt")),
                                QUrl(QStringLiteral("sftp://host/a.txt")),
                                QUrl(QStringLiteral("applications:org.kde.dolphin.desktop")),
                                QUrl(QStringLiteral("trash:/0-a.txt")),
                                QUrl::fromLocalFile(home + QStringLiteral("/Trash/files/a.txt")),
                                QUrl(QStringLiteral("file:///mnt/usb/.Trash-1000/files/a.txt")),
                                QUrl(QStringLiteral("file:///mnt/usb/.Trash/1000/files/a.txt"))}) {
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

TEST_CASE("The portal's files must be the ones the source names", "[trash]")
{
    const QTemporaryDir root;
    REQUIRE(root.isValid());
    const QDir dir(root.path());
    REQUIRE(dir.mkpath(QStringLiteral("real")));
    for (const auto &name : {QStringLiteral("real/a b.txt"), QStringLiteral("real/c.txt")}) {
        QFile file(dir.filePath(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
    }
    REQUIRE(QFile::link(dir.filePath(QStringLiteral("real/c.txt")), dir.filePath(QStringLiteral("real/link.txt"))));
    REQUIRE(QFile::link(dir.filePath(QStringLiteral("real")), dir.filePath(QStringLiteral("home"))));
    const auto url = [&dir](const char *name) {
        return QUrl::fromLocalFile(dir.filePath(QString::fromLatin1(name)));
    };
    const auto list = [](const QList<QUrl> &urls) {
        QByteArray data;
        for (const QUrl &url : urls) {
            data += url.toEncoded() + "\r\n";
        }
        return data;
    };
    const QUrl a = url("real/a b.txt");
    const QUrl c = url("real/c.txt");
    using krema::dragoffer::namesFiles;

    CHECK(namesFiles("# comment\r\n" + list({a, c}), {c, a}));
    CHECK(namesFiles(list({url("real/")}), {url("real")}));
    // The portal resolves a linked directory, e.g. /home -> /var/home.
    CHECK(namesFiles(list({url("home/c.txt")}), {c}));
    // It also resolves a dragged link, whose target was not dragged.
    CHECK_FALSE(namesFiles(list({url("real/link.txt")}), {c}));
    CHECK_FALSE(namesFiles(list({url("home")}), {url("real")}));
    CHECK_FALSE(namesFiles(list({a}), {a, c}));
    CHECK_FALSE(namesFiles(list({a, c}), {a}));
    CHECK_FALSE(namesFiles(list({QUrl(QStringLiteral("https://example.org/c.txt"))}), {c}));
    CHECK_FALSE(namesFiles({}, {a}));
    CHECK_FALSE(namesFiles({}, {}));
}
