// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
//
// Which closed applications keep a dock item, for the rows of a task model.
//
// Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY for Plasma's
// task manager module (task model roles).

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "models/dockitemsource.h"
#include "models/recentapps.h"
#include "models/taskbackend.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <KSycoca>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTest>

using namespace Qt::StringLiterals;

namespace
{
using krema::test::kTimeoutMs;

QString launcher(const QString &app)
{
    return "applications:"_L1 + app + ".desktop"_L1;
}

QString entryPath(const QString &app)
{
    return QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation) + u'/' + app + ".desktop"_L1;
}

bool install(const QString &app, const QByteArray &extra = {})
{
    QFile file(entryPath(app));
    return QDir().mkpath(QFileInfo(file).path()) && file.open(QIODevice::WriteOnly)
        && file.write("[Desktop Entry]\nType=Application\nName=" + app.toUpper().toUtf8() + "\nExec=true\n"
                      + (extra.contains("Icon=") ? extra : "Icon=" + app.toUtf8() + '\n' + extra))
        > 0;
}

/// What RecentApps asks of a TasksModel.
class Tasks : public QStandardItemModel
{
    Q_OBJECT

public:
    Q_INVOKABLE int launcherPosition(const QUrl &url) const
    {
        return static_cast<int>(pinned.indexOf(url.toString()));
    }

    void add(const QString &app, const QVariantList &windows, const QString &appId = {})
    {
        const auto &roles = krema::tasks::roles();
        auto *item = new QStandardItem;
        item->setData(app.contains(u':') ? QUrl(app) : QUrl(launcher(app)), roles.LauncherUrlWithoutIcon);
        item->setData(appId.isEmpty() ? app : appId, roles.AppId);
        item->setData(!windows.isEmpty(), roles.IsWindow);
        item->setData(windows, roles.WinIdList);
        appendRow(item);
    }

    void addStartup(const QString &app)
    {
        auto *item = new QStandardItem;
        item->setData(QUrl(launcher(app)), krema::tasks::roles().LauncherUrlWithoutIcon);
        item->setData(true, krema::tasks::roles().IsStartup);
        appendRow(item);
    }

    QStringList pinned;
};

/// Applications that play without a window, by launcher.
class Background : public krema::DockItemSource
{
public:
    void set(const QStringList &apps)
    {
        while (!m_apps.isEmpty()) {
            beginRemoveRows({}, 0, 0);
            m_apps.removeFirst();
            endRemoveRows();
        }
        for (const QString &app : apps) {
            beginInsertRows({}, rowCount(), rowCount());
            m_apps.append(app);
            endInsertRows();
        }
    }
    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_apps.size());
    }
    QVariant data(const QModelIndex &, int) const override
    {
        return {};
    }
    QString kind() const override
    {
        return u"background"_s;
    }
    Section section() const override
    {
        return Section::Running;
    }
    QString key(int row) const override
    {
        return m_apps.at(row);
    }
    QString iconName(int) const override
    {
        return {};
    }
    QUrl launcherUrl(int row) const override
    {
        return QUrl(m_apps.at(row));
    }
    bool open(int) override
    {
        return false;
    }

private:
    QStringList m_apps;
};

/// Opens and closes a window of each app.
struct Fixture {
    Fixture()
    {
        recent.setEnabled(true);
    }

    void open(const QString &app)
    {
        tasks.add(app, {++lastWindow});
        settle();
    }

    void close(int row = 0)
    {
        tasks.removeRow(row);
    }

    void openAndClose(const QStringList &apps)
    {
        for (const QString &app : apps) {
            open(app);
            close(tasks.rowCount() - 1);
        }
    }

    // As DockModel does once a task is there.
    void settle()
    {
        for (int row = 0; row < tasks.rowCount(); ++row) {
            if (const int item = recent.rowForTask(tasks.index(row, 0)); item >= 0) {
                recent.release(item, tasks.item(row)->data(krema::tasks::roles().IsStartup).toBool());
            }
        }
        recent.update();
    }

    QStringList names() const
    {
        QStringList names;
        for (int row = 0; row < recent.rowCount(); ++row) {
            names.append(recent.index(row).data().toString());
        }
        return names;
    }

    Tasks tasks;
    Background background;
    krema::RecentApps recent{&tasks, &background};
    int lastWindow = 0;
};

} // namespace

TEST_CASE("A closed app keeps an item until it runs again", "[recent]")
{
    Fixture f;
    f.open(u"a"_s);
    f.open(u"b"_s);
    CHECK(f.names().isEmpty());
    f.close(0);
    CHECK(f.names() == QStringList{u"A"_s});
    CHECK(f.recent.appId(0) == u"a"_s);
    CHECK(f.recent.iconName(0) == u"a"_s);
    CHECK(f.recent.apps() == QStringList{launcher(u"a"_s)});

    // The item waits for the dock to put the task in its place.
    f.tasks.add(u"a"_s, {9});
    CHECK(f.names() == QStringList{u"A"_s});
    CHECK(f.recent.rowForTask(f.tasks.index(0, 0)) == -1);
    CHECK(f.recent.rowForTask(f.tasks.index(1, 0)) == 0);
    f.settle();
    CHECK(f.names().isEmpty());
    CHECK(f.recent.apps().isEmpty());
}

TEST_CASE("The oldest closed app leaves for a new one", "[recent]")
{
    Fixture f;
    f.recent.setLimit(2);
    f.openAndClose({u"a"_s, u"b"_s, u"c"_s});
    CHECK(f.names() == QStringList{u"B"_s, u"C"_s});
    // Closed again, it is the newest.
    f.openAndClose({u"b"_s, u"d"_s});
    CHECK(f.names() == QStringList{u"B"_s, u"D"_s});

    // Trying other limits loses nothing.
    f.recent.setLimit(1);
    CHECK(f.names() == QStringList{u"D"_s});
    f.recent.setLimit(3);
    CHECK(f.names().size() == 2);
}

TEST_CASE("Switching off and excluding forget the apps", "[recent]")
{
    Fixture f;
    f.openAndClose({u"a"_s, u"b"_s});
    QSignalSpy changes(&f.recent, &krema::RecentApps::appsChanged);
    f.recent.setExcluded({launcher(u"a"_s)});
    CHECK(changes.count() == 1);
    CHECK(f.recent.apps() == QStringList{launcher(u"b"_s)});
    f.recent.setExcluded({});
    CHECK(f.names() == QStringList{u"B"_s});

    f.recent.setEnabled(false);
    CHECK(changes.count() == 2);
    CHECK(f.names().isEmpty());
    CHECK(f.recent.apps().isEmpty());
    f.recent.setEnabled(true);
    CHECK(f.names().isEmpty());
    f.openAndClose({u"c"_s});
    CHECK(f.names() == QStringList{u"C"_s});
}

TEST_CASE("Only the last window closes an app", "[recent]")
{
    Fixture f;
    f.tasks.add(u"a"_s, {1});
    f.tasks.add(u"a"_s, {2});
    f.close();
    CHECK(f.names().isEmpty());

    // The window turns out to belong to another app.
    f.tasks.item(0)->setData(QUrl(launcher(u"b"_s)), krema::tasks::roles().LauncherUrlWithoutIcon);
    f.tasks.item(0)->setData(u"b"_s, krema::tasks::roles().AppId);
    CHECK(f.names().isEmpty());
    f.close();
    CHECK(f.names() == QStringList{u"B"_s});
}

TEST_CASE("A window's launcher that no menu shows is not its app", "[recent]")
{
    // Gwenview's window is taken for that of its importer.
    Fixture f;
    f.tasks.add(u"a_importer"_s, {1});
    f.close();
    CHECK(f.recent.apps() == QStringList{launcher(u"a"_s)});
    f.tasks.add(u"a_importer"_s, {2});
    CHECK(f.recent.rowForTask(f.tasks.index(0, 0)) == 0);
    f.settle();
    CHECK(f.names().isEmpty());
}

TEST_CASE("Windows of other desktops are running", "[recent]")
{
    Fixture f;
    Tasks all;
    for (Tasks *tasks : {&all, &f.tasks}) {
        tasks->add(u"a"_s, {1});
        tasks->add(u"b"_s, {2});
    }
    f.recent.setAllTasks(&all);
    // Another desktop is shown.
    f.close();
    CHECK(f.names().isEmpty());
    // Closed over there.
    all.removeRow(0);
    CHECK(f.names() == QStringList{u"A"_s});
    // Opened over there.
    all.add(u"a"_s, {3});
    CHECK(f.names().isEmpty());
    f.recent.setAllTasks(nullptr);
}

TEST_CASE("Some apps leave nothing behind", "[recent]")
{
    Fixture f;
    SECTION("pinned")
    {
        f.tasks.pinned = {launcher(u"a"_s)};
    }
    SECTION("excluded")
    {
        f.recent.setExcluded({launcher(u"a"_s)});
    }
    SECTION("switched off")
    {
        f.recent.setEnabled(false);
    }
    f.openAndClose({u"a"_s, u"hidden"_s, u"missing"_s, u"com.bhyoo.krema"_s, u"file:///usr/bin/true"_s});
    CHECK(f.names().isEmpty());
    CHECK(f.recent.apps().isEmpty());
}

TEST_CASE("A closed app has no second item", "[recent]")
{
    Fixture f;
    f.openAndClose({u"a"_s});
    REQUIRE(f.names().size() == 1);
    SECTION("pinned under another name")
    {
        f.tasks.add(u"preferred://browser"_s, {}, u"a"_s);
        f.settle();
        CHECK(f.names().isEmpty());
        CHECK(f.recent.apps().isEmpty());
    }
    SECTION("a window whose launcher is known by another name")
    {
        f.tasks.add(u"file:///opt/a"_s, {5}, u"a"_s);
        f.settle();
        CHECK(f.names().isEmpty());
        f.close();
        CHECK(f.names() == QStringList{u"A"_s});
    }
    SECTION("playing without a window")
    {
        f.background.set({launcher(u"a"_s)});
        CHECK(f.names().isEmpty());
        f.background.set({});
        CHECK(f.names() == QStringList{u"A"_s});
    }
    SECTION("excluded later")
    {
        f.recent.setExcluded({launcher(u"a"_s)});
        CHECK(f.names().isEmpty());
    }
}

TEST_CASE("A start without a window brings the item back", "[recent]")
{
    Fixture f;
    f.openAndClose({u"a"_s});
    f.tasks.addStartup(u"a"_s);
    f.settle();
    CHECK(f.names().isEmpty());
    f.close();
    CHECK(f.names() == QStringList{u"A"_s});
    // Of an app that was not there it leaves none.
    f.tasks.addStartup(u"b"_s);
    f.settle();
    f.close();
    CHECK(f.names() == QStringList{u"A"_s});
}

TEST_CASE("The item holds the place between the startup notification and the window", "[recent]")
{
    Fixture f;
    f.openAndClose({u"a"_s});
    f.tasks.addStartup(u"a"_s);
    f.settle();
    f.tasks.add(u"a"_s, {7});
    CHECK(f.names().isEmpty());
    f.close();
    CHECK(f.names() == QStringList{u"A"_s});
    CHECK(f.recent.rowForTask(f.tasks.index(0, 0)) == 0);
    f.settle();
    CHECK(f.names().isEmpty());
    CHECK(f.recent.apps().isEmpty());
}

TEST_CASE("Switched off during a start, no item appears beside the window later", "[recent]")
{
    Fixture f;
    f.openAndClose({u"a"_s});
    f.tasks.addStartup(u"a"_s);
    f.settle();
    f.recent.setEnabled(false);
    f.tasks.add(u"a"_s, {7});
    f.close();
    f.settle();
    f.recent.setEnabled(true);
    CHECK(f.names().isEmpty());
}

TEST_CASE("The list survives a restart", "[recent]")
{
    QStringList saved;
    {
        Fixture f;
        f.openAndClose({u"a"_s, u"b"_s});
        saved = f.recent.apps();
    }
    Tasks tasks;
    tasks.add(u"a"_s, {1});
    krema::RecentApps recent(&tasks, nullptr);
    recent.setApps(saved);
    CHECK(recent.rowCount() == 0);
    recent.setEnabled(true);
    REQUIRE(recent.rowCount() == 1);
    CHECK(recent.key(0) == launcher(u"b"_s));
}

TEST_CASE("The menu removes and excludes an app", "[recent]")
{
    Fixture f;
    f.openAndClose({u"a"_s, u"b"_s});
    QSignalSpy excluded(&f.recent, &krema::RecentApps::excludeRequested);
    QMenu menu;
    f.recent.addAction(&menu, 1, u"remove-recent"_s);
    f.recent.addAction(&menu, 1, u"never-keep"_s);
    // Rows change while the menu is open.
    f.recent.remove(0);
    REQUIRE(f.names() == QStringList{u"B"_s});
    menu.actions().constLast()->trigger();
    REQUIRE(excluded.count() == 1);
    CHECK(excluded.constFirst().constFirst().toString() == launcher(u"b"_s));
    menu.actions().constFirst()->trigger();
    CHECK(f.names().isEmpty());
    CHECK(f.recent.apps().isEmpty());
}

TEST_CASE("An uninstalled app has no item until it is back", "[recent]")
{
    Fixture f;
    f.openAndClose({u"gone"_s, u"a"_s});
    REQUIRE(f.names().size() == 2);
    const auto rebuild = [] {
        REQUIRE(QProcess::execute(u"kbuildsycoca6"_s, {}) == 0);
        KSycoca::self()->ensureCacheValid();
    };
    REQUIRE(QFile::remove(entryPath(u"gone"_s)));
    rebuild();
    CHECK(QTest::qWaitFor(
        [&] {
            return f.names() == QStringList{u"A"_s};
        },
        kTimeoutMs));
    REQUIRE(install(u"gone"_s));
    rebuild();
    CHECK(QTest::qWaitFor(
        [&] {
            return f.names().size() == 2;
        },
        kTimeoutMs));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    for (const char *app : {"a", "b", "c", "d", "gone", "com.bhyoo.krema"}) {
        if (!install(QLatin1StringView(app))) {
            return 1;
        }
    }
    if (!install(u"hidden"_s, "NoDisplay=true\n") || !install(u"a_importer"_s, "NoDisplay=true\nIcon=a\n") || QProcess::execute(u"kbuildsycoca6"_s, {}) != 0) {
        return 1;
    }
    QGuiApplication::setDesktopFileName(u"com.bhyoo.krema"_s);
    QApplication app(argc, argv);
    if (!krema::tasks::Backend::instance().ensureLoaded()) {
        return 1;
    }
    return Catch::Session().run(argc, argv);
}

#include "test_recent_apps.moc"
