// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include <catch2/catch_test_macros.hpp>

#include "models/recentappsmodel.h"
#include "models/sectionitemsmodel.h"
#include "models/taskbackend.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QStandardItemModel>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace
{
void ensureApplication()
{
    if (QCoreApplication::instance()) {
        return;
    }
    static int argc = 1;
    static char appName[] = "krema-unit-tests";
    static char *argv[] = {appName, nullptr};
    qputenv("QT_QPA_PLATFORM", "offscreen");
    new QGuiApplication(argc, argv);
}

QUrl makeDesktopFile(const QDir &dir, const QString &fileName, const QString &appName, const QString &iconName)
{
    const QString path = dir.filePath(fileName);
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QString contents = QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nIcon=%2\nExec=/bin/true\n").arg(appName, iconName);
    file.write(contents.toUtf8());
    file.close();
    return QUrl::fromLocalFile(path);
}

class FakeTasksModel : public QStandardItemModel
{
    Q_OBJECT

public:
    explicit FakeTasksModel(QObject *parent = nullptr)
        : QStandardItemModel(parent)
    {
    }

    Q_INVOKABLE int launcherPosition(const QUrl &url) const
    {
        return static_cast<int>(m_launchers.indexOf(url));
    }

    void setLaunchers(const QList<QUrl> &launchers)
    {
        m_launchers = launchers;
        Q_EMIT launcherListChanged();
    }

    QStandardItem *appendTask(const QString &title, const QUrl &launcherUrl, bool isWindow = true)
    {
        const auto &r = krema::tasks::roles();
        auto *item = new QStandardItem(title);
        item->setData(isWindow, r.IsWindow);
        item->setData(launcherUrl, r.LauncherUrlWithoutIcon);
        appendRow(item);
        return item;
    }

Q_SIGNALS:
    void launcherListChanged();

private:
    QList<QUrl> m_launchers;
};
} // namespace

TEST_CASE("RecentAppsModel tracks closed apps, order, limits and actions", "[recents]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());

    const QUrl appA = makeDesktopFile(dir, u"a.desktop"_s, u"App A"_s, u"icon-a"_s);
    const QUrl appB = makeDesktopFile(dir, u"b.desktop"_s, u"App B"_s, u"icon-b"_s);
    const QUrl appC = makeDesktopFile(dir, u"c.desktop"_s, u"App C"_s, u"icon-c"_s);
    const QUrl appD = makeDesktopFile(dir, u"d.desktop"_s, u"App D"_s, u"icon-d"_s);

    FakeTasksModel tasks;
    krema::RecentAppsModel recents(&tasks);

    // Disabled by default: hides closed entries while retaining the stored list (older -> newer).
    recents.recordClosed(appA);
    recents.recordClosed(appB);
    REQUIRE(recents.rowCount() == 0);
    REQUIRE(recents.closedApps() == QStringList{appA.toString(), appB.toString()});

    // Enabling exposes older->newer rows for the top `maximum` entries.
    recents.setMaximum(3);
    recents.setEnabled(true);
    REQUIRE(recents.rowCount() == 2);
    REQUIRE(recents.data(recents.index(0, 0), Qt::DisplayRole).toString() == u"App A"_s);
    REQUIRE(recents.data(recents.index(0, 0), krema::SectionItemsModel::ItemKindRole).toInt() == krema::SectionItemsModel::RecentApp);
    REQUIRE(recents.data(recents.index(0, 0), krema::SectionItemsModel::SectionIconRole).toString() == u"icon-a"_s);
    REQUIRE(recents.data(recents.index(0, 0), krema::SectionItemsModel::SectionUrlRole).toUrl() == appA);

    // Strictly capped at `maximum` (3): no hidden backlog beyond `maximum`.
    recents.recordClosed(appA);
    recents.recordClosed(appC);
    recents.recordClosed(appD);
    REQUIRE(recents.rowCount() == 3);
    REQUIRE(recents.launcherUrl(0) == appA);
    REQUIRE(recents.launcherUrl(1) == appC);
    REQUIRE(recents.launcherUrl(2) == appD);

    // Context menu entries and trigger actions ("keep" pins & forgets; "remove" forgets without backfilling).
    const QVariantList menu = recents.menuEntries(1);
    REQUIRE(menu.size() == 5);
    REQUIRE(menu.at(0).toMap().value(u"header"_s).toString() == u"App C"_s);

    QList<QUrl> pinnedUrls;
    QObject::connect(&recents, &krema::RecentAppsModel::pinRequested, &recents, [&pinnedUrls](const QUrl &url) {
        pinnedUrls.append(url);
    });
    recents.triggerMenuEntry(1, u"keep"_s);
    REQUIRE(pinnedUrls == QList<QUrl>{appC});
    REQUIRE(recents.rowCount() == 2);
    REQUIRE(recents.launcherUrl(0) == appA);
    REQUIRE(recents.launcherUrl(1) == appD);

    recents.triggerMenuEntry(1, u"remove"_s);
    REQUIRE(recents.rowCount() == 1);
    REQUIRE_FALSE(recents.closedApps().contains(appD.toString()));

    // Lowering `maximum` trims oldest entries from the front so only `maximum` remain.
    recents.setMaximum(4);
    recents.setClosedApps({appA.toString(), appB.toString(), appC.toString(), appD.toString()});
    recents.setMaximum(3);
    REQUIRE(recents.closedApps() == QStringList{appB.toString(), appC.toString(), appD.toString()});
}

TEST_CASE("RecentAppsModel tracks launched apps, preserves order on close, and caps strictly at maximum", "[recents]")
{
    ensureApplication();
    if (!krema::tasks::Backend::instance().ensureLoaded()) {
        SKIP("org.kde.taskmanager QML plugin not installed in this environment");
    }

    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());

    const QUrl pinned = makeDesktopFile(dir, u"pinned.desktop"_s, u"Pinned"_s, u"icon-p"_s);
    const QUrl running = makeDesktopFile(dir, u"running.desktop"_s, u"Running"_s, u"icon-r"_s);
    const QUrl closed1 = makeDesktopFile(dir, u"c1.desktop"_s, u"Closed 1"_s, u"icon-1"_s);
    const QUrl closed2 = makeDesktopFile(dir, u"c2.desktop"_s, u"Closed 2"_s, u"icon-2"_s);
    const QUrl closed3 = makeDesktopFile(dir, u"c3.desktop"_s, u"Closed 3"_s, u"icon-3"_s);

    FakeTasksModel tasks;
    tasks.setLaunchers({pinned});
    tasks.appendTask(u"Pinned"_s, pinned);
    tasks.appendTask(u"Running"_s, running);

    krema::RecentAppsModel recents(&tasks);
    recents.setMaximum(3);
    recents.setEnabled(true);
    recents.setClosedApps({closed3.toString(), closed2.toString(), closed1.toString()});

    // With 1 running app and 3 saved recents at maximum=3, leftmost closed3 is trimmed to keep total at 3.
    REQUIRE(recents.rowCount() == 2);
    REQUIRE(recents.launcherUrl(0) == closed2);
    REQUIRE(recents.launcherUrl(1) == closed1);

    // Closing `running` while Section 2 has 3 entries (<= cap 3) keeps `running` in place as closed.
    tasks.removeRow(1);
    REQUIRE(recents.rowCount() == 3);
    REQUIRE(recents.launcherUrl(0) == closed2);
    REQUIRE(recents.launcherUrl(1) == closed1);
    REQUIRE(recents.launcherUrl(2) == running);

    // Re-opening closed1 keeps closed2 and running in recents in place.
    tasks.appendTask(u"Closed 1"_s, closed1);
    REQUIRE(recents.rowCount() == 2);
    REQUIRE(recents.launcherUrl(0) == closed2);
    REQUIRE(recents.launcherUrl(1) == running);

    // Opening a brand-new unpinned app (fresh) at >= maximum pushes out leftmost closed (closed2).
    const QUrl fresh = makeDesktopFile(dir, u"fresh.desktop"_s, u"Fresh"_s, u"icon-f"_s);
    tasks.appendTask(u"Fresh"_s, fresh);
    REQUIRE(recents.rowCount() == 1);
    REQUIRE(recents.launcherUrl(0) == running);

    // Opening another brand-new app (fresh2) skips running closed1 and pushes out running(C).
    const QUrl fresh2 = makeDesktopFile(dir, u"fresh2.desktop"_s, u"Fresh 2"_s, u"icon-f2"_s);
    tasks.appendTask(u"Fresh 2"_s, fresh2);
    REQUIRE(recents.rowCount() == 0);

    // Opening a 4th running app (fresh3) when no closed apps remain grows Section 2 beyond 3.
    const QUrl fresh3 = makeDesktopFile(dir, u"fresh3.desktop"_s, u"Fresh 3"_s, u"icon-f3"_s);
    tasks.appendTask(u"Fresh 3"_s, fresh3);
    REQUIRE(recents.rowCount() == 0);

    // Closing closed1 while total == 4 (> cap 3) removes closed1 completely instead of keeping it closed.
    tasks.removeRow(1); // remove closed1; section now [fresh(R), fresh2(R), fresh3(R)]
    REQUIRE(recents.rowCount() == 0);

    // Closing fresh while total == 3 (<= cap 3) keeps fresh in place as closed.
    tasks.removeRow(1); // remove fresh
    REQUIRE(recents.rowCount() == 1);
    REQUIRE(recents.launcherUrl(0) == fresh);
}

TEST_CASE("RecentAppsModel excludes configured system and alert apps while keeping regular apps", "[recents]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());

    const QUrl appKdialog = makeDesktopFile(dir, u"org.kde.kdialog.desktop"_s, u"KDialog"_s, u"dialog-information"_s);
    const QUrl appKrema = makeDesktopFile(dir, u"com.bhyoo.krema.desktop"_s, u"Krema"_s, u"krema"_s);
    const QUrl appKcm = makeDesktopFile(dir, u"kcm_krunnersettings.desktop"_s, u"Plasma Search"_s, u"preferences-system"_s);
    const QUrl appMonitor = makeDesktopFile(dir, u"org.kde.plasma-systemmonitor.desktop"_s, u"System Monitor"_s, u"utilities-system-monitor"_s);
    const QUrl appDolphin = makeDesktopFile(dir, u"org.kde.dolphin.desktop"_s, u"Dolphin"_s, u"org.kde.dolphin"_s);

    FakeTasksModel tasks;
    krema::RecentAppsModel recents(&tasks);
    recents.setMaximum(5);
    recents.setExcludedApps(krema::RecentAppsModel::defaultExcludedApps());
    recents.setEnabled(true);

    REQUIRE(recents.isExcluded(appKdialog));
    REQUIRE(recents.isExcluded(appKrema));
    REQUIRE(recents.isExcluded(appKcm));
    REQUIRE_FALSE(recents.isExcluded(appMonitor));
    REQUIRE_FALSE(recents.isExcluded(appDolphin));

    recents.recordClosed(appKdialog);
    recents.recordClosed(appKrema);
    recents.recordClosed(appKcm);
    recents.recordClosed(appMonitor);
    recents.recordClosed(appDolphin);

    REQUIRE(recents.rowCount() == 2);
    REQUIRE(recents.launcherUrl(0) == appMonitor);
    REQUIRE(recents.launcherUrl(1) == appDolphin);
}

TEST_CASE("RecentAppsModel trims excess saved recents on startup even at default maximum", "[recents]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());

    const QUrl appA = makeDesktopFile(dir, u"a.desktop"_s, u"App A"_s, u"icon-a"_s);
    const QUrl appB = makeDesktopFile(dir, u"b.desktop"_s, u"App B"_s, u"icon-b"_s);
    const QUrl appC = makeDesktopFile(dir, u"c.desktop"_s, u"App C"_s, u"icon-c"_s);
    const QUrl appD = makeDesktopFile(dir, u"d.desktop"_s, u"App D"_s, u"icon-d"_s);

    FakeTasksModel tasks;
    krema::RecentAppsModel recents(&tasks);
    // Mimic Application startup: setClosedApps before setMaximum(3) (which equals default 3) before setEnabled(true).
    recents.setClosedApps({appA.toString(), appB.toString(), appC.toString(), appD.toString()});
    recents.setMaximum(3);
    recents.setEnabled(true);

    REQUIRE(recents.closedApps() == QStringList{appB.toString(), appC.toString(), appD.toString()});
    REQUIRE(recents.rowCount() == 3);
    REQUIRE(recents.launcherUrl(0) == appB);
    REQUIRE(recents.launcherUrl(1) == appC);
    REQUIRE(recents.launcherUrl(2) == appD);
}

#include "test_recent_apps_model.moc"
