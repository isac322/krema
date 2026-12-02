// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include <catch2/catch_test_macros.hpp>

#include "models/dockitemsmodel.h"
#include "models/recentappsmodel.h"
#include "models/sectionitemsmodel.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QStandardItemModel>
#include <QTemporaryDir>

#include <functional>

namespace
{
constexpr int kTaskRole = Qt::UserRole + 1;

QStandardItem *taskItem(const QString &name)
{
    auto *item = new QStandardItem(name);
    item->setData(QString(name + QStringLiteral("-role")), kTaskRole);
    return item;
}

struct Fixture {
    QStandardItemModel tasks;
    QStandardItemModel sections;
    krema::DockItemsModel dock{&tasks, nullptr, &sections};

    Fixture()
    {
        tasks.setItemRoleNames({{Qt::DisplayRole, "display"}, {kTaskRole, "TaskRole"}});
        sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});
    }

    void addSection(const QString &name, int kind)
    {
        auto *item = new QStandardItem(name);
        item->setData(kind, krema::SectionItemsModel::ItemKindRole);
        sections.appendRow(item);
    }

    [[nodiscard]] QString display(int row) const
    {
        return dock.data(dock.index(row, 0), Qt::DisplayRole).toString();
    }
};
} // namespace

TEST_CASE("DockItems lists task rows before section rows", "[dockitems]")
{
    Fixture f;
    f.tasks.appendRow(taskItem(QStringLiteral("a")));
    f.tasks.appendRow(taskItem(QStringLiteral("b")));
    f.addSection(QStringLiteral("Trash"), krema::SectionItemsModel::Trash);

    REQUIRE(f.dock.rowCount() == 3);
    REQUIRE(f.dock.taskCount() == 2);
    REQUIRE(f.dock.sectionCount() == 1);
    REQUIRE(f.display(0) == QStringLiteral("a"));
    REQUIRE(f.display(1) == QStringLiteral("b"));
    REQUIRE(f.display(2) == QStringLiteral("Trash"));

    REQUIRE_FALSE(f.dock.isSectionRow(1));
    REQUIRE(f.dock.isSectionRow(2));
    REQUIRE(f.dock.sectionRow(1) == -1);
    REQUIRE(f.dock.sectionRow(2) == 0);

    // Task roles pass through; section rows report their kind.
    REQUIRE(f.dock.data(f.dock.index(0, 0), kTaskRole).toString() == QStringLiteral("a-role"));
    REQUIRE(f.dock.data(f.dock.index(2, 0), krema::SectionItemsModel::ItemKindRole).toInt() == krema::SectionItemsModel::Trash);
    REQUIRE_FALSE(f.dock.data(f.dock.index(0, 0), krema::SectionItemsModel::ItemKindRole).isValid());

    const auto names = f.dock.roleNames();
    REQUIRE(names.value(kTaskRole) == QByteArray("TaskRole"));
    REQUIRE(names.value(krema::SectionItemsModel::ItemKindRole) == QByteArray("ItemKind"));
}

TEST_CASE("DockItems offsets section changes by the task count", "[dockitems]")
{
    Fixture f;
    f.tasks.appendRow(taskItem(QStringLiteral("a")));
    f.tasks.appendRow(taskItem(QStringLiteral("b")));

    int insertedFirst = -1;
    int insertedLast = -1;
    QObject::connect(&f.dock, &QAbstractItemModel::rowsInserted, [&](const QModelIndex &, int first, int last) {
        insertedFirst = first;
        insertedLast = last;
    });
    f.addSection(QStringLiteral("Trash"), krema::SectionItemsModel::Trash);
    REQUIRE(insertedFirst == 2);
    REQUIRE(insertedLast == 2);

    // A task inserted at the end lands before the section rows.
    f.tasks.appendRow(taskItem(QStringLiteral("c")));
    REQUIRE(insertedFirst == 2);
    REQUIRE(f.display(2) == QStringLiteral("c"));
    REQUIRE(f.display(3) == QStringLiteral("Trash"));
    REQUIRE(f.dock.sectionRow(3) == 0);

    int changedRow = -1;
    QObject::connect(&f.dock, &QAbstractItemModel::dataChanged, [&](const QModelIndex &topLeft) {
        changedRow = topLeft.row();
    });
    f.sections.item(0)->setText(QStringLiteral("Trash (full)"));
    REQUIRE(changedRow == 3);
    f.tasks.item(1)->setText(QStringLiteral("b2"));
    REQUIRE(changedRow == 1);

    int removedFirst = -1;
    QObject::connect(&f.dock, &QAbstractItemModel::rowsRemoved, [&](const QModelIndex &, int first) {
        removedFirst = first;
    });
    f.tasks.removeRow(0);
    REQUIRE(removedFirst == 0);
    REQUIRE(f.dock.rowCount() == 3);
    REQUIRE(f.display(2) == QStringLiteral("Trash (full)"));
    f.sections.removeRow(0);
    REQUIRE(removedFirst == 2);
    REQUIRE(f.dock.rowCount() == 2);
}

TEST_CASE("DockItems ignores window-group children", "[dockitems]")
{
    Fixture f;
    auto *group = taskItem(QStringLiteral("group"));
    f.tasks.appendRow(group);
    f.addSection(QStringLiteral("Trash"), krema::SectionItemsModel::Trash);

    int inserts = 0;
    QObject::connect(&f.dock, &QAbstractItemModel::rowsInserted, [&]() {
        ++inserts;
    });
    group->appendRow(taskItem(QStringLiteral("window")));
    REQUIRE(inserts == 0);
    REQUIRE(f.dock.rowCount() == 2);
    REQUIRE(f.display(1) == QStringLiteral("Trash"));
}

namespace
{
class EnabledRecentsModel : public QStandardItemModel
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)

public:
    explicit EnabledRecentsModel(QObject *parent = nullptr)
        : QStandardItemModel(parent)
    {
    }
    [[nodiscard]] bool enabled() const
    {
        return m_enabled;
    }
    void setEnabled(bool enabled)
    {
        m_enabled = enabled;
        Q_EMIT enabledChanged();
    }

Q_SIGNALS:
    void enabledChanged();

private:
    bool m_enabled = true;
};

class SyncingRecentsModel : public EnabledRecentsModel
{
    Q_OBJECT
public:
    using EnabledRecentsModel::EnabledRecentsModel;
    std::function<void()> onSync;
    Q_INVOKABLE void syncFromTasks()
    {
        if (onSync) {
            onSync();
        }
    }
};

class ExcludingRecentsModel : public EnabledRecentsModel
{
    Q_OBJECT
public:
    using EnabledRecentsModel::EnabledRecentsModel;
    Q_INVOKABLE bool isExcluded(const QUrl &url) const
    {
        return url.toString().contains(QStringLiteral("com.bhyoo.krema"));
    }
    Q_INVOKABLE bool isExcludedAppId(const QString &appId) const
    {
        return appId == QLatin1String("com.bhyoo.krema");
    }
};

constexpr int kUrlRole = Qt::UserRole + 10;
constexpr int kLauncherRole = Qt::UserRole + 11;
constexpr int kAppIdRole = Qt::UserRole + 12;
constexpr int kIsWindowRole = Qt::UserRole + 13;

class TraceTasksModel : public QStandardItemModel
{
    Q_OBJECT
public:
    using QStandardItemModel::QStandardItemModel;
    Q_INVOKABLE int launcherPosition(const QUrl &url) const
    {
        return static_cast<int>(m_launchers.indexOf(url));
    }
    QList<QUrl> m_launchers;
};

QStandardItem *unifiedTask(const QString &name, const QUrl &url, bool pinned)
{
    auto *item = new QStandardItem(name);
    item->setData(url, kUrlRole);
    item->setData(pinned, kLauncherRole);
    return item;
}

QStandardItem *unifiedRecent(const QString &name, const QUrl &url)
{
    auto *item = new QStandardItem(name);
    item->setData(url, krema::SectionItemsModel::SectionUrlRole);
    item->setData(krema::SectionItemsModel::RecentApp, krema::SectionItemsModel::ItemKindRole);
    return item;
}
} // namespace

TEST_CASE("DockItems keeps middle-section order when a running app closes", "[dockitems]")
{
    QStandardItemModel tasks;
    SyncingRecentsModel recents;
    QStandardItemModel sections;
    tasks.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {kUrlRole, "LauncherUrlWithoutIcon"},
        {kLauncherRole, "IsLauncher"},
    });
    recents.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {krema::SectionItemsModel::SectionUrlRole, "SectionUrl"},
        {krema::SectionItemsModel::ItemKindRole, "ItemKind"},
    });
    sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});

    const QUrl urlP(QStringLiteral("applications:pinned.desktop"));
    const QUrl urlA(QStringLiteral("applications:a.desktop"));
    const QUrl urlB(QStringLiteral("applications:b.desktop"));
    const QUrl urlC(QStringLiteral("applications:c.desktop"));

    tasks.appendRow(unifiedTask(QStringLiteral("Pinned"), urlP, true));
    tasks.appendRow(unifiedTask(QStringLiteral("App C"), urlC, false));
    recents.appendRow(unifiedRecent(QStringLiteral("App A"), urlA));
    recents.appendRow(unifiedRecent(QStringLiteral("App B"), urlB));
    recents.onSync = [&]() {
        if (tasks.rowCount() == 1 && recents.rowCount() == 2) {
            recents.insertRow(0, unifiedRecent(QStringLiteral("App C"), urlC));
        }
    };

    krema::DockItemsModel dock(&tasks, &recents, &sections);
    REQUIRE(dock.rowCount() == 4);
    REQUIRE(dock.data(dock.index(0, 0), Qt::DisplayRole).toString() == QStringLiteral("Pinned"));
    REQUIRE(dock.data(dock.index(1, 0), Qt::DisplayRole).toString() == QStringLiteral("App C"));
    REQUIRE(dock.data(dock.index(2, 0), Qt::DisplayRole).toString() == QStringLiteral("App A"));
    REQUIRE(dock.data(dock.index(3, 0), Qt::DisplayRole).toString() == QStringLiteral("App B"));
    REQUIRE(dock.taskRow(1) == 1);
    REQUIRE(dock.dockRowForTask(1) == 1);
    REQUIRE(dock.recentRow(2) == 0);

    // App C closes and transitions synchronously into recents via syncFromTasks():
    // it stays in slot 1 instead of jumping or pushing A/B around.
    tasks.removeRow(1);

    REQUIRE(dock.rowCount() == 4);
    REQUIRE(dock.data(dock.index(1, 0), Qt::DisplayRole).toString() == QStringLiteral("App C"));
    REQUIRE(dock.data(dock.index(2, 0), Qt::DisplayRole).toString() == QStringLiteral("App A"));
    REQUIRE(dock.data(dock.index(3, 0), Qt::DisplayRole).toString() == QStringLiteral("App B"));
    REQUIRE(dock.isRecentRow(1));
    REQUIRE(dock.recentRow(1) == 0);
}

TEST_CASE("DockItems syncs Recents synchronously on close and removes out-of-window apps without reordering", "[dockitems]")
{
    QStandardItemModel tasks;
    SyncingRecentsModel recents;
    QStandardItemModel sections;
    tasks.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {kUrlRole, "LauncherUrlWithoutIcon"},
        {kLauncherRole, "IsLauncher"},
    });
    recents.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {krema::SectionItemsModel::SectionUrlRole, "SectionUrl"},
        {krema::SectionItemsModel::ItemKindRole, "ItemKind"},
    });
    sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});

    const QUrl urlA(QStringLiteral("applications:a.desktop"));
    const QUrl urlB(QStringLiteral("applications:b.desktop"));
    const QUrl urlC(QStringLiteral("applications:c.desktop"));
    const QUrl urlExtra(QStringLiteral("applications:extra.desktop"));

    tasks.appendRow(unifiedTask(QStringLiteral("App A"), urlA, false));
    tasks.appendRow(unifiedTask(QStringLiteral("App B"), urlB, false));
    tasks.appendRow(unifiedTask(QStringLiteral("App C"), urlC, false));
    tasks.appendRow(unifiedTask(QStringLiteral("App Extra"), urlExtra, false));

    bool keepBInRecentsOnClose = true;
    recents.onSync = [&]() {
        if (keepBInRecentsOnClose && tasks.rowCount() == 3 && recents.rowCount() == 0) {
            recents.insertRow(0, unifiedRecent(QStringLiteral("App B"), urlB));
        }
    };

    krema::DockItemsModel dock(&tasks, &recents, &sections);
    REQUIRE(dock.rowCount() == 4);

    // Closing slot #2 (App B) keeps it in place synchronously via syncFromTasks().
    tasks.removeRow(1);
    REQUIRE(dock.rowCount() == 4);
    REQUIRE(dock.data(dock.index(0, 0), Qt::DisplayRole).toString() == QStringLiteral("App A"));
    REQUIRE(dock.data(dock.index(1, 0), Qt::DisplayRole).toString() == QStringLiteral("App B"));
    REQUIRE(dock.data(dock.index(2, 0), Qt::DisplayRole).toString() == QStringLiteral("App C"));
    REQUIRE(dock.data(dock.index(3, 0), Qt::DisplayRole).toString() == QStringLiteral("App Extra"));
    REQUIRE(dock.isRecentRow(1));

    // Closing an out-of-window app (App Extra) removes ONLY that exact row; nothing else changes.
    tasks.removeRow(2);
    REQUIRE(dock.rowCount() == 3);
    REQUIRE(dock.data(dock.index(0, 0), Qt::DisplayRole).toString() == QStringLiteral("App A"));
    REQUIRE(dock.data(dock.index(1, 0), Qt::DisplayRole).toString() == QStringLiteral("App B"));
    REQUIRE(dock.data(dock.index(2, 0), Qt::DisplayRole).toString() == QStringLiteral("App C"));
    REQUIRE(dock.isRecentRow(1));
}

TEST_CASE("DockItems counts omit excluded unpinned tasks so folders stay in the 3rd section", "[dockitems]")
{
    QStandardItemModel tasks;
    ExcludingRecentsModel recents;
    QStandardItemModel sections;
    tasks.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {kUrlRole, "LauncherUrlWithoutIcon"},
        {kLauncherRole, "IsLauncher"},
        {kAppIdRole, "AppId"},
    });
    recents.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {krema::SectionItemsModel::SectionUrlRole, "SectionUrl"},
        {krema::SectionItemsModel::ItemKindRole, "ItemKind"},
    });
    sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});

    tasks.appendRow(unifiedTask(QStringLiteral("Pinned"), QUrl(QStringLiteral("applications:pinned.desktop")), true));
    tasks.appendRow(unifiedTask(QStringLiteral("Krema Settings"), QUrl(QStringLiteral("applications:com.bhyoo.krema.desktop")), false));
    auto *lateExcluded = unifiedTask(QStringLiteral("Late Krema Window"), QUrl::fromLocalFile(QStringLiteral("/work/build/bin/krema")), false);
    tasks.appendRow(lateExcluded);
    tasks.appendRow(unifiedTask(QStringLiteral("App A"), QUrl(QStringLiteral("applications:a.desktop")), false));

    auto *folder = new QStandardItem(QStringLiteral("Downloads"));
    folder->setData(krema::SectionItemsModel::Folder, krema::SectionItemsModel::ItemKindRole);
    sections.appendRow(folder);
    auto *trash = new QStandardItem(QStringLiteral("Trash"));
    trash->setData(krema::SectionItemsModel::Trash, krema::SectionItemsModel::ItemKindRole);
    sections.appendRow(trash);

    krema::DockItemsModel dock(&tasks, &recents, &sections);
    REQUIRE(dock.rowCount() == 5);
    // Late AppId resolution via dataChanged removes the excluded task and updates counts.
    lateExcluded->setData(QStringLiteral("com.bhyoo.krema"), kAppIdRole);
    REQUIRE(dock.rowCount() == 4);
    REQUIRE(dock.taskCount() == 2);
    REQUIRE(dock.recentCount() == 0);
    REQUIRE(dock.sectionCount() == 2);
    const int sectionStart = dock.taskCount() + dock.recentCount();
    REQUIRE(sectionStart == 2);
    REQUIRE(dock.isSectionRow(sectionStart));
    REQUIRE(dock.data(dock.index(sectionStart, 0), Qt::DisplayRole).toString() == QStringLiteral("Downloads"));
}

TEST_CASE("DockItems places newly opened unpinned app beside most-recent closed app without replacing it", "[dockitems]")
{
    QStandardItemModel tasks;
    EnabledRecentsModel recents;
    QStandardItemModel sections;
    tasks.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {kUrlRole, "LauncherUrlWithoutIcon"},
        {kLauncherRole, "IsLauncher"},
    });
    recents.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {krema::SectionItemsModel::SectionUrlRole, "SectionUrl"},
        {krema::SectionItemsModel::ItemKindRole, "ItemKind"},
    });
    sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});

    const QUrl urlC1(QStringLiteral("applications:c1.desktop"));
    const QUrl urlC2(QStringLiteral("applications:c2.desktop"));
    const QUrl urlC3(QStringLiteral("applications:c3.desktop"));
    const QUrl urlNew(QStringLiteral("applications:newapp.desktop"));

    recents.appendRow(unifiedRecent(QStringLiteral("Closed 1"), urlC1));
    recents.appendRow(unifiedRecent(QStringLiteral("Closed 2"), urlC2));
    recents.appendRow(unifiedRecent(QStringLiteral("Closed 3"), urlC3));

    krema::DockItemsModel dock(&tasks, &recents, &sections);
    REQUIRE(dock.rowCount() == 3);

    tasks.appendRow(unifiedTask(QStringLiteral("New App"), urlNew, false));
    REQUIRE(dock.rowCount() == 4);
    REQUIRE(dock.data(dock.index(0, 0), Qt::DisplayRole).toString() == QStringLiteral("Closed 1"));
    REQUIRE(dock.data(dock.index(1, 0), Qt::DisplayRole).toString() == QStringLiteral("Closed 2"));
    REQUIRE(dock.data(dock.index(2, 0), Qt::DisplayRole).toString() == QStringLiteral("Closed 3"));
    REQUIRE(dock.data(dock.index(3, 0), Qt::DisplayRole).toString() == QStringLiteral("New App"));
}

TEST_CASE("DockItems + RecentAppsModel match 1:1 macOS Section 2 open/close sequence", "[dockitems][recents]")
{
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());

    const auto makeDesktop = [&](const QString &letter) -> QUrl {
        const QString path = dir.filePath(letter + QStringLiteral(".desktop"));
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nIcon=icon-%1\nExec=/bin/true\n").arg(letter).toUtf8());
        file.close();
        return QUrl::fromLocalFile(path);
    };

    const QUrl urlA = makeDesktop(QStringLiteral("A"));
    const QUrl urlB = makeDesktop(QStringLiteral("B"));
    const QUrl urlC = makeDesktop(QStringLiteral("C"));
    const QUrl urlD = makeDesktop(QStringLiteral("D"));
    const QUrl urlE = makeDesktop(QStringLiteral("E"));
    const QUrl urlF = makeDesktop(QStringLiteral("F"));
    const QUrl urlG = makeDesktop(QStringLiteral("G"));
    const QUrl urlH = makeDesktop(QStringLiteral("H"));

    TraceTasksModel tasks;
    tasks.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {kUrlRole, "LauncherUrlWithoutIcon"},
        {kLauncherRole, "IsLauncher"},
        {kIsWindowRole, "IsWindow"},
    });

    const auto openApp = [&](const QString &name, const QUrl &url) {
        auto *item = new QStandardItem(name);
        item->setData(url, kUrlRole);
        item->setData(false, kLauncherRole);
        item->setData(true, kIsWindowRole);
        tasks.appendRow(item);
    };
    const auto closeApp = [&](const QString &name) {
        for (int r = 0; r < tasks.rowCount(); ++r) {
            if (tasks.item(r)->text() == name) {
                tasks.removeRow(r);
                return;
            }
        }
        FAIL("App not found in tasks");
    };

    krema::RecentAppsModel recents(&tasks);
    recents.setMaximum(3);
    recents.setEnabled(true);
    recents.setClosedApps({urlA.toString(), urlB.toString(), urlC.toString()});
    QStandardItemModel sections;
    sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});
    krema::DockItemsModel dock(&tasks, &recents, &sections);

    const auto state = [&]() -> QStringList {
        QStringList out;
        for (int r = 0; r < dock.rowCount(); ++r) {
            const QString name = dock.data(dock.index(r, 0), Qt::DisplayRole).toString();
            const QString tag = dock.isRecentRow(r) ? QStringLiteral("(C)") : QStringLiteral("(R)");
            out.append(name + tag);
        }
        return out;
    };

    QList<std::pair<int, QString>> pushedOut;
    QObject::connect(&dock, &krema::DockItemsModel::itemPushedOut, &dock, [&](int row, const QString &iconName) {
        pushedOut.append({row, iconName});
    });

    // Situation 1: A(C) B(C) C(C) -> launch D -> B(C) C(C) D(R) -> launch E -> C(C) D(R) E(R) -> launch F -> D(R) E(R) F(R)
    REQUIRE(state() == QStringList{QStringLiteral("A(C)"), QStringLiteral("B(C)"), QStringLiteral("C(C)")});

    openApp(QStringLiteral("D"), urlD);
    REQUIRE(state() == QStringList{QStringLiteral("B(C)"), QStringLiteral("C(C)"), QStringLiteral("D(R)")});
    REQUIRE(pushedOut == QList<std::pair<int, QString>>{{0, QStringLiteral("icon-A")}});
    pushedOut.clear();

    openApp(QStringLiteral("E"), urlE);
    REQUIRE(state() == QStringList{QStringLiteral("C(C)"), QStringLiteral("D(R)"), QStringLiteral("E(R)")});
    REQUIRE(pushedOut == QList<std::pair<int, QString>>{{0, QStringLiteral("icon-B")}});
    pushedOut.clear();

    openApp(QStringLiteral("F"), urlF);
    REQUIRE(state() == QStringList{QStringLiteral("D(R)"), QStringLiteral("E(R)"), QStringLiteral("F(R)")});
    REQUIRE(pushedOut == QList<std::pair<int, QString>>{{0, QStringLiteral("icon-C")}});
    pushedOut.clear();

    // Opening G when all 3 are running pushes nothing out and grows Section 2 to 4.
    openApp(QStringLiteral("G"), urlG);
    REQUIRE(state() == QStringList{QStringLiteral("D(R)"), QStringLiteral("E(R)"), QStringLiteral("F(R)"), QStringLiteral("G(R)")});
    REQUIRE(pushedOut.isEmpty());

    // Closing D when total == 4 (> 3) removes D; closing E when total == 3 (<= 3) keeps E closed in place.
    closeApp(QStringLiteral("D"));
    REQUIRE(state() == QStringList{QStringLiteral("E(R)"), QStringLiteral("F(R)"), QStringLiteral("G(R)")});
    closeApp(QStringLiteral("E"));
    REQUIRE(state() == QStringList{QStringLiteral("E(C)"), QStringLiteral("F(R)"), QStringLiteral("G(R)")});
    closeApp(QStringLiteral("G"));
    REQUIRE(state() == QStringList{QStringLiteral("E(C)"), QStringLiteral("F(R)"), QStringLiteral("G(C)")});

    // Situation 2: E(C) F(R) G(C) -> launch H -> F(R) G(C) H(R) -> launch A -> F(R) H(R) A(R)
    openApp(QStringLiteral("H"), urlH);
    REQUIRE(state() == QStringList{QStringLiteral("F(R)"), QStringLiteral("G(C)"), QStringLiteral("H(R)")});
    REQUIRE(pushedOut == QList<std::pair<int, QString>>{{0, QStringLiteral("icon-E")}});
    pushedOut.clear();

    openApp(QStringLiteral("A"), urlA);
    REQUIRE(state() == QStringList{QStringLiteral("F(R)"), QStringLiteral("H(R)"), QStringLiteral("A(R)")});
    REQUIRE(pushedOut == QList<std::pair<int, QString>>{{1, QStringLiteral("icon-G")}});
    pushedOut.clear();

    // Closing down to all closed keeps all 3 in place; re-opening an existing closed app keeps its slot.
    closeApp(QStringLiteral("F"));
    closeApp(QStringLiteral("H"));
    closeApp(QStringLiteral("A"));
    REQUIRE(state() == QStringList{QStringLiteral("F(C)"), QStringLiteral("H(C)"), QStringLiteral("A(C)")});
    openApp(QStringLiteral("H"), urlH);
    REQUIRE(state() == QStringList{QStringLiteral("F(C)"), QStringLiteral("H(R)"), QStringLiteral("A(C)")});
    REQUIRE(pushedOut.isEmpty());

    // Only Remove from Dock or Pinning can shrink Section 2 below 3.
    closeApp(QStringLiteral("H"));
    REQUIRE(state() == QStringList{QStringLiteral("F(C)"), QStringLiteral("H(C)"), QStringLiteral("A(C)")});
    recents.forget(urlH); // Remove from Dock -> F(C) A(C)
    REQUIRE(state() == QStringList{QStringLiteral("F(C)"), QStringLiteral("A(C)")});

    // Pinning A removes it from Section 2 and leaves F(C).
    auto *pinnedA = new QStandardItem(QStringLiteral("A"));
    pinnedA->setData(urlA, kUrlRole);
    pinnedA->setData(true, kLauncherRole);
    pinnedA->setData(false, kIsWindowRole);
    tasks.m_launchers.append(urlA);
    tasks.insertRow(0, pinnedA);
    REQUIRE(state() == QStringList{QStringLiteral("A(R)"), QStringLiteral("F(C)")});

    // Removing the last recent leaves Section 2 empty so only 1 separator (before Section 3) applies.
    auto *trash = new QStandardItem(QStringLiteral("Trash"));
    trash->setData(krema::SectionItemsModel::Trash, krema::SectionItemsModel::ItemKindRole);
    sections.appendRow(trash);
    recents.forget(urlF);
    REQUIRE(dock.taskCount() == 1);
    REQUIRE(dock.recentCount() == 0);
    REQUIRE(dock.sectionCount() == 1);
}

TEST_CASE("DockItems refreshes a pinned app when its window takes the launcher's row", "[dockitems]")
{
    QStandardItemModel tasks;
    EnabledRecentsModel recents;
    QStandardItemModel sections;
    tasks.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {kUrlRole, "LauncherUrlWithoutIcon"},
        {kLauncherRole, "IsLauncher"},
        {kIsWindowRole, "IsWindow"},
    });
    recents.setItemRoleNames({
        {Qt::DisplayRole, "display"},
        {krema::SectionItemsModel::SectionUrlRole, "SectionUrl"},
        {krema::SectionItemsModel::ItemKindRole, "ItemKind"},
    });
    sections.setItemRoleNames({{Qt::DisplayRole, "display"}, {krema::SectionItemsModel::ItemKindRole, "ItemKind"}});

    const QUrl url(QStringLiteral("applications:org.kde.dolphin.desktop"));
    tasks.appendRow(unifiedTask(QStringLiteral("Dolphin"), url, true));

    krema::DockItemsModel dock(&tasks, &recents, &sections);
    REQUIRE(dock.rowCount() == 1);
    REQUIRE_FALSE(dock.data(dock.index(0, 0), kIsWindowRole).toBool());

    QList<int> changedRows;
    QObject::connect(&dock, &QAbstractItemModel::dataChanged, [&changedRows](const QModelIndex &topLeft, const QModelIndex &bottomRight) {
        for (int row = topLeft.row(); row <= bottomRight.row(); ++row) {
            changedRows.append(row);
        }
    });

    // As libtaskmanager does when a pinned app opens (launch in place): its
    // window row comes in, then the launcher row leaves, so the window ends
    // up in the launcher's row under the same entry key.
    auto *window = unifiedTask(QStringLiteral("Dolphin"), url, true);
    window->setData(true, kIsWindowRole);
    tasks.appendRow(window);
    changedRows.clear();
    tasks.removeRow(0);

    REQUIRE(dock.rowCount() == 1);
    REQUIRE(dock.data(dock.index(0, 0), kIsWindowRole).toBool());
    // The delegate is told, so it shows the running dot.
    REQUIRE(changedRows.contains(0));
}

#include "test_dock_items_model.moc"
