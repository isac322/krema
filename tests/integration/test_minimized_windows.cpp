// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
//
// Which minimized windows have an item in the dock, and for how long.
//
// Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY for Plasma's
// task manager module (task model roles).

#include "../isolatedsession.h"

#include "models/dockitemsmodel.h"
#include "models/minimizedwindows.h"
#include "models/taskbackend.h"
#include "models/trashmanager.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QAbstractItemModelTester>
#include <QApplication>
#include <QConcatenateTablesProxyModel>
#include <QIcon>
#include <QImage>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QStringListModel>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;
using krema::MinimizedWindows;

namespace
{

constexpr int kFlight = 60;

struct Fixture {
    Fixture()
    {
        items.addSource(&minimized);
        tester = std::make_unique<QAbstractItemModelTester>(&items, QAbstractItemModelTester::FailureReportingMode::Fatal);
        for (const QString &name : {u"a"_s, u"b"_s, u"c"_s, u"d"_s}) {
            auto *item = new QStandardItem(name);
            item->setData(QVariantList{name}, krema::tasks::roles().WinIdList);
            item->setData(QRect(0, 0, 800, 400), krema::tasks::roles().Geometry);
            windows.appendRow(item);
        }
        setDock();
        minimized.setWindows(&windows);
    }

    ~Fixture()
    {
        minimized.setWindows(nullptr);
    }

    void setDock(bool holds = false, int capacity = 10, int pixels = 100)
    {
        minimized.setDock(&dock, capacity, pixels, kFlight, holds);
        QCoreApplication::processEvents();
    }

    void set(const QString &window, bool isMinimized)
    {
        windows.findItems(window).constFirst()->setData(isMinimized, krema::tasks::roles().IsMinimized);
        QCoreApplication::processEvents();
    }

    /// Titles in order; "-" for an empty place.
    QString shown() const
    {
        QString result;
        for (int row = 0; row < minimized.rowCount(); ++row) {
            const QModelIndex index = minimized.index(row);
            result += index.data(MinimizedWindows::LeavingRole).toBool() ? u"-"_s : index.data().toString();
        }
        return result;
    }

    QObject dock;
    QStandardItemModel windows;
    krema::TrashManager trash;
    QStringListModel tasks{{u"T"_s}};
    QStringListModel background;
    MinimizedWindows minimized;
    krema::DockItemsModel items{&tasks, &background, &trash};
    std::unique_ptr<QAbstractItemModelTester> tester;
};

} // namespace

TEST_CASE("Items follow the order of minimizing", "[minimized-windows]")
{
    Fixture f;
    CHECK(f.shown().isEmpty());
    f.set(u"c"_s, true);
    f.set(u"a"_s, true);
    CHECK(f.shown() == u"ca"_s);
    CHECK(f.items.rowCount() == 3);

    SECTION("a restored window leaves an empty place, then none")
    {
        f.set(u"c"_s, false);
        CHECK(f.shown() == u"-a"_s);
        CHECK(f.minimized.hasPlace(u"c"_s));
        CHECK_FALSE(f.minimized.isShown(u"c"_s));
        CHECK(f.minimized.index(0).data().toString().isEmpty());
        CHECK(QTest::qWaitFor([&] {
            return f.shown() == u"a"_s;
        }));
    }
    SECTION("minimized again at once, it returns to its place")
    {
        f.set(u"c"_s, false);
        f.set(u"c"_s, true);
        CHECK(f.shown() == u"ca"_s);
        QTest::qWait(3 * kFlight);
        CHECK(f.shown() == u"ca"_s);
    }
    SECTION("a closed window goes as well")
    {
        f.windows.removeRow(0);
        QCoreApplication::processEvents();
        CHECK(f.shown() == u"c-"_s);
        CHECK(QTest::qWaitFor([&] {
            return f.shown() == u"c"_s;
        }));
    }
    SECTION("nothing moves while the pointer is on a dock")
    {
        f.setDock(true);
        f.set(u"c"_s, false);
        QTest::qWait(3 * kFlight);
        CHECK(f.shown() == u"-a"_s);
        f.setDock(false);
        CHECK(f.shown() == u"a"_s);
    }
    SECTION("a dock that goes away holds nothing")
    {
        auto second = std::make_unique<QObject>();
        f.minimized.setDock(second.get(), 10, 100, kFlight, true);
        f.set(u"c"_s, false);
        QTest::qWait(3 * kFlight);
        CHECK(f.shown() == u"-a"_s);
        second.reset();
        QCoreApplication::processEvents();
        CHECK(f.shown() == u"a"_s);
    }
    SECTION("switched off, all go at once")
    {
        f.minimized.setWindows(nullptr);
        CHECK(f.minimized.rowCount() == 0);
        CHECK_FALSE(f.minimized.hasRoom());
        CHECK(f.minimized.captureWindow().isEmpty());
    }
}

TEST_CASE("Windows minimized in quick succession keep their order", "[minimized-windows]")
{
    Fixture f;
    // Both before the dock gets to look, as on a busy system.
    for (const QString &window : {u"c"_s, u"a"_s}) {
        f.windows.findItems(window).constFirst()->setData(true, krema::tasks::roles().IsMinimized);
    }
    QCoreApplication::processEvents();
    CHECK(f.shown() == u"ca"_s);
}

TEST_CASE("A full dock keeps later windows at the icon of their app", "[minimized-windows]")
{
    Fixture f;
    // Room for three, one of them a task.
    f.minimized.setOtherItems(1);
    f.setDock(false, 3);
    CHECK(f.minimized.hasRoom());
    for (const QString &window : {u"a"_s, u"b"_s, u"c"_s}) {
        f.set(window, true);
    }
    CHECK(f.shown() == u"ab"_s);
    CHECK_FALSE(f.minimized.hasRoom());
    CHECK_FALSE(f.minimized.hasPlace(u"c"_s));

    SECTION("the smallest dock decides")
    {
        QObject small;
        f.minimized.setDock(&small, 2, 100, 0, false);
        QCoreApplication::processEvents();
        f.minimized.removeDock(&small);
        CHECK(f.shown() == u"a-"_s);
    }
    SECTION("the next one moves up")
    {
        f.set(u"a"_s, false);
        CHECK(f.shown() == u"-b"_s);
        CHECK_FALSE(f.minimized.hasRoom());
        CHECK(QTest::qWaitFor([&] {
            return f.shown() == u"bc"_s;
        }));
    }
    SECTION("but not while the pointer keeps the empty places")
    {
        f.setDock(true, 3);
        f.set(u"a"_s, false);
        f.set(u"b"_s, false);
        QTest::qWait(3 * kFlight);
        CHECK(f.shown() == u"--"_s);
        CHECK_FALSE(f.minimized.hasRoom());
        CHECK_FALSE(f.minimized.hasPlace(u"c"_s));
        // Back in its own place, before one that waits longer.
        f.set(u"b"_s, true);
        CHECK(f.shown() == u"-b"_s);
        f.setDock(false, 3);
        CHECK(f.shown() == u"bc"_s);
        CHECK_FALSE(f.minimized.hasRoom());
    }
    SECTION("more room")
    {
        f.setDock(false, 9);
        CHECK(f.shown() == u"abc"_s);
        CHECK(f.minimized.hasRoom());
    }
}

TEST_CASE("Pictures are taken one at a time and once", "[minimized-windows]")
{
    Fixture f;
    QImage red(100, 50, QImage::Format_RGB32);
    red.fill(Qt::red);
    f.set(u"a"_s, true);
    f.set(u"b"_s, true);
    CHECK(f.minimized.captureDock() == &f.dock);
    CHECK(f.minimized.pictureSize() == 100);
    REQUIRE(f.minimized.captureWindow() == u"a"_s);

    f.minimized.setPicture(f.minimized.captureSerial(), red);
    const QString url = f.minimized.index(0).data(MinimizedWindows::PictureRole).toString();
    REQUIRE(url.startsWith(u"image://window/"_s));
    krema::WindowPictureProvider provider(&f.minimized);
    const QImage picture = provider.requestImage(url.section(u'/', -1), nullptr, {});
    CHECK(picture.size() == red.size());
    CHECK(picture.pixelColor(50, 25) == QColor(Qt::red));
    CHECK(picture.pixelColor(0, 0).alpha() < 128); // rounded

    // A window that cannot be captured is not asked for again.
    REQUIRE(f.minimized.captureWindow() == u"b"_s);
    f.minimized.skipPicture(f.minimized.captureSerial());
    CHECK(f.minimized.captureWindow().isEmpty());
    CHECK(f.minimized.index(1).data(MinimizedWindows::PictureRole).toString().isEmpty());

    SECTION("a new one for each time it is minimized, never the old one")
    {
        f.set(u"a"_s, false);
        CHECK(f.minimized.captureWindow().isEmpty());
        CHECK(f.minimized.index(0).data(MinimizedWindows::PictureRole).toString() == url); // fades out
        f.set(u"a"_s, true);
        CHECK(f.minimized.captureWindow() == u"a"_s);
        CHECK(f.minimized.index(0).data(MinimizedWindows::PictureRole).toString().isEmpty());
    }
    SECTION("an empty place under the pointer keeps none")
    {
        f.setDock(true);
        f.set(u"a"_s, false);
        CHECK(QTest::qWaitFor([&] {
            return f.minimized.index(0).data(MinimizedWindows::PictureRole).toString().isEmpty();
        }));
        CHECK(f.shown() == u"-b"_s);
        CHECK(provider.requestImage(url.section(u'/', -1), nullptr, {}).isNull());
    }
    SECTION("sharper ones that cannot be taken leave the icon")
    {
        f.setDock(false, 10, 200);
        REQUIRE(f.minimized.captureWindow() == u"a"_s);
        QSignalSpy changed(&f.minimized, &MinimizedWindows::dataChanged);
        f.minimized.skipPicture(f.minimized.captureSerial());
        CHECK(f.minimized.index(0).data(MinimizedWindows::PictureRole).toString().isEmpty());
        REQUIRE(changed.size() == 1);
        CHECK(changed.constFirst().at(2).value<QList<int>>() == QList<int>{MinimizedWindows::PictureRole});
    }
    SECTION("sharper ones for larger icons only")
    {
        f.setDock(false, 10, 80);
        CHECK(f.minimized.captureWindow().isEmpty());
        f.setDock(false, 10, 200);
        CHECK(f.minimized.captureWindow() == u"a"_s);
    }
    SECTION("none without a dock")
    {
        f.set(u"c"_s, true);
        f.minimized.removeDock(&f.dock);
        CHECK(f.minimized.captureDock() == nullptr);
    }
    SECTION("an answer that comes too late is dropped")
    {
        f.set(u"c"_s, true);
        REQUIRE(f.minimized.captureWindow() == u"c"_s);
        const int late = f.minimized.captureSerial();
        f.set(u"c"_s, false);
        f.set(u"c"_s, true);
        REQUIRE(f.minimized.captureWindow() == u"c"_s);
        f.minimized.setPicture(late, red);
        f.minimized.skipPicture(late);
        CHECK(f.minimized.index(2).data(MinimizedWindows::PictureRole).toString().isEmpty());
        CHECK(f.minimized.captureWindow() == u"c"_s);
        f.minimized.setPicture(f.minimized.captureSerial(), red);
        CHECK_FALSE(f.minimized.index(2).data(MinimizedWindows::PictureRole).toString().isEmpty());
    }
}

TEST_CASE("Windows that must not be seen have no picture", "[minimized-windows]")
{
    const auto &roles = krema::tasks::roles();
    const int hiddenRole = roles.IsExcludedFromCapture;
    if (hiddenRole < 0) {
        SKIP("Plasma before 6.6 cannot hide windows from screencasts");
    }
    Fixture f;
    QImage red(100, 50, QImage::Format_RGB32);
    red.fill(Qt::red);
    const auto pictured = [&f](int row) {
        return !f.minimized.index(row).data(MinimizedWindows::PictureRole).toString().isEmpty();
    };
    f.minimized.setCurrentActivity(u"home"_s);

    SECTION("hidden from screencasts before it is minimized")
    {
        f.windows.item(0)->setData(true, hiddenRole);
        f.set(u"a"_s, true);
        CHECK(f.shown() == u"a"_s);
        CHECK(f.minimized.captureWindow().isEmpty());
        f.setDock(false, 10, 200);
        CHECK(f.minimized.captureWindow().isEmpty());
        f.windows.item(0)->setData(false, hiddenRole);
        CHECK(f.minimized.captureWindow() == u"a"_s);
    }
    SECTION("hidden from screencasts later, at once")
    {
        f.set(u"a"_s, true);
        f.minimized.setPicture(f.minimized.captureSerial(), red);
        REQUIRE(pictured(0));
        f.windows.item(0)->setData(true, hiddenRole);
        CHECK_FALSE(pictured(0));
        CHECK(f.minimized.captureWindow().isEmpty());
    }
    SECTION("hidden from screencasts while its picture is taken")
    {
        f.set(u"a"_s, true);
        const int capture = f.minimized.captureSerial();
        f.windows.item(0)->setData(true, hiddenRole);
        CHECK(f.minimized.captureWindow().isEmpty());
        f.minimized.setPicture(capture, red);
        CHECK_FALSE(pictured(0));
    }
    SECTION("of another activity")
    {
        f.windows.item(0)->setData(QStringList{u"work"_s}, roles.Activities);
        f.windows.item(1)->setData(QStringList{u"work"_s, u"home"_s}, roles.Activities);
        f.set(u"a"_s, true);
        f.set(u"b"_s, true);
        CHECK(f.shown() == u"ab"_s);
        REQUIRE(f.minimized.captureWindow() == u"b"_s);
        f.minimized.setPicture(f.minimized.captureSerial(), red);
        CHECK(f.minimized.captureWindow().isEmpty());

        f.minimized.setCurrentActivity(u"work"_s);
        CHECK(pictured(1));
        REQUIRE(f.minimized.captureWindow() == u"a"_s);
        f.minimized.setPicture(f.minimized.captureSerial(), red);
        CHECK(pictured(0));
        f.minimized.setCurrentActivity(u"home"_s);
        CHECK_FALSE(pictured(0));
        CHECK(pictured(1));

        f.windows.item(1)->setData(QStringList{u"work"_s}, roles.Activities);
        CHECK_FALSE(pictured(1));
    }
}

TEST_CASE("A window that was away shows only what it may now", "[minimized-windows]")
{
    Fixture f;
    QImage red(100, 50, QImage::Format_RGB32);
    red.fill(Qt::red);
    const auto pictured = [&f] {
        return !f.minimized.index(0).data(MinimizedWindows::PictureRole).toString().isEmpty();
    };
    f.minimized.setCurrentActivity(u"home"_s);
    f.windows.item(0)->setData(QStringList{u"home"_s}, krema::tasks::roles().Activities);
    f.setDock(true); // the pointer keeps the empty place
    f.set(u"a"_s, true);
    f.minimized.setPicture(f.minimized.captureSerial(), red);
    REQUIRE(pictured());

    // Another desktop, where the windows of this one are filtered out.
    const bool seen = GENERATE(true, false); // whether the dock hears of it in between
    const auto settle = [seen] {
        if (seen) {
            QCoreApplication::processEvents();
        }
    };
    QList<QStandardItem *> window = f.windows.takeRow(0);
    settle();
    f.minimized.setCurrentActivity(u"work"_s);
    f.windows.insertRow(0, window);
    QCoreApplication::processEvents();
    CHECK(f.shown() == u"a"_s);
    CHECK_FALSE(pictured());
    CHECK(f.minimized.captureWindow().isEmpty());

    window = f.windows.takeRow(0);
    settle();
    f.minimized.setCurrentActivity(u"home"_s);
    f.windows.insertRow(0, window);
    QCoreApplication::processEvents();
    CHECK(f.shown() == u"a"_s);
    CHECK(f.minimized.captureWindow() == u"a"_s);
}

TEST_CASE("A window tells when it moves to another desktop", "[minimized-windows]")
{
    const auto &roles = krema::tasks::roles();
    Fixture f;
    f.set(u"a"_s, true);
    QSignalSpy changed(&f.items, &QAbstractItemModel::dataChanged);
    for (const int role : {roles.VirtualDesktops, roles.IsOnAllVirtualDesktops}) {
        changed.clear();
        f.windows.item(0)->setData(role == roles.VirtualDesktops ? QVariant(QVariantList{u"two"_s}) : QVariant(true), role);
        REQUIRE(changed.count() == 1);
        CHECK(changed.first().at(0).toModelIndex().row() == 1);
        CHECK(changed.first().at(2).value<QList<int>>().contains(role));
    }
}

TEST_CASE("Items are read while the windows have yet to hear of a closed one", "[minimized-windows]")
{
    // All task models of Plasma share the list of windows and hear of a change
    // one after the other: here the reader does before the windows.
    const auto &roles = krema::tasks::roles();
    Fixture f;
    f.minimized.setWindows(nullptr);
    QStringList read;
    QObject::connect(&f.windows, &QAbstractItemModel::rowsRemoved, &f.dock, [&] {
        const QModelIndex item = f.items.index(1, 0);
        read.append(item.data().toString());
        read.append(item.data(MinimizedWindows::AppIconRole).toString());
        read.append(item.data(roles.VirtualDesktops).toStringList());
    });
    QStandardItem *next = f.windows.item(1);
    next->setData(QIcon::fromTheme(u"folder"_s), Qt::DecorationRole);
    next->setData(QStringList{u"two"_s}, roles.VirtualDesktops);
    QConcatenateTablesProxyModel all;
    all.addSourceModel(&f.windows);
    QSortFilterProxyModel windows;
    windows.setSourceModel(&all);
    f.minimized.setWindows(&windows);
    f.set(u"b"_s, true);
    REQUIRE(f.shown() == u"b"_s);
    const QString icon = f.items.index(1, 0).data(MinimizedWindows::AppIconRole).toString();

    f.windows.removeRow(0);
    CHECK(read == QStringList{u"b"_s, icon, u"two"_s});
    f.minimized.setWindows(nullptr);
}

TEST_CASE("A window that was away comes back with its new title", "[minimized-windows]")
{
    Fixture f;
    f.setDock(true);
    f.set(u"a"_s, true);
    QSignalSpy changed(&f.minimized, &MinimizedWindows::dataChanged);
    // Away and back before the dock gets to look, as when switching desktops.
    const QList<QStandardItem *> window = f.windows.takeRow(0);
    window.constFirst()->setText(u"A"_s);
    f.windows.insertRow(0, window);
    QCoreApplication::processEvents();
    CHECK(f.shown() == u"A"_s);
    CHECK(changed.size() == 1);
}

TEST_CASE("Targets are published again only for new proportions", "[minimized-windows]")
{
    Fixture f;
    QSignalSpy outdated(&f.minimized, &MinimizedWindows::targetsOutdated);
    const auto resize = [&f](const QRect &geometry) {
        f.windows.item(0)->setData(geometry, krema::tasks::roles().Geometry);
    };
    f.minimized.setPublished(u"a"_s, 2);
    resize({50, 50, 800, 400});
    CHECK(outdated.isEmpty());
    resize({50, 50, 400, 800});
    CHECK(outdated.size() == 1);
}

TEST_CASE("Pictures stand in the icon square", "[minimized-windows]")
{
    const QRectF icon(10, 20, 100, 100);
    for (const qreal aspect : {0.0, 0.1, 0.5, 1.0, 1.6, 9.0}) {
        const QRectF frame = MinimizedWindows::frame(icon, aspect);
        CHECK(icon.contains(frame));
        CHECK(frame.center() == icon.center());
        CHECK(std::min(frame.width(), frame.height()) >= 30);
    }
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();
    QApplication app(argc, argv);
    if (!krema::tasks::Backend::instance().ensureLoaded()) {
        return 1;
    }
    return Catch::Session().run(argc, argv);
}
