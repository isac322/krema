// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Left-click and wheel actions on grouped and launcher dock items.
//
// Drives the real DockModel/DockActions against a KWin virtual compositor.
// The app windows come from a child process (this binary started with
// --child) so they are ordinary xdg toplevels that libtaskmanager groups under
// one task, exactly like a real app with two windows. A second child
// (--other) is a one-window app used to move focus away from the group.
//
// Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY, a private
// session bus and throwaway XDG directories.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "config/menulayout.h"
#include "krema.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/windowactions.h"

#include <KService>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QWidget>

#include <algorithm>
#include <memory>

namespace
{

using krema::test::kTimeoutMs;
const QString kWindowA = QStringLiteral("krema-group-A");
const QString kWindowB = QStringLiteral("krema-group-B");
const QString kOtherWindow = QStringLiteral("krema-other");

krema::DockModel &model()
{
    static auto *instance = new krema::DockModel;
    return *instance;
}

QString childTitle(const QModelIndex &parent, int row)
{
    return parent.model()->index(row, 0, parent).data(Qt::DisplayRole).toString();
}

// Row of the grouped task holding both child-process windows, or -1.
int groupRow()
{
    auto *tasks = model().tasksModel();
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex idx = tasks->index(row, 0);
        if (tasks->rowCount(idx) != 2) {
            continue;
        }
        const QSet<QString> titles{childTitle(idx, 0), childTitle(idx, 1)};
        if (titles == QSet<QString>{kWindowA, kWindowB}) {
            return row;
        }
    }
    return -1;
}

// One line per task row and child, for failure messages.
std::string describeTasks()
{
    auto *tasks = model().tasksModel();
    QString out;
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex idx = tasks->index(row, 0);
        out += QStringLiteral("row %1 '%2' appId=%3 children=%4 active=%5 minimized=%6\n")
                   .arg(row)
                   .arg(idx.data(Qt::DisplayRole).toString(), idx.data(krema::tasks::roles().AppId).toString())
                   .arg(tasks->rowCount(idx))
                   .arg(idx.data(krema::tasks::roles().IsActive).toBool())
                   .arg(idx.data(krema::tasks::roles().IsMinimized).toBool());
        for (int i = 0; i < tasks->rowCount(idx); ++i) {
            const QModelIndex child = tasks->index(i, 0, idx);
            out += QStringLiteral(
                       "  child %1 '%2' active=%3 minimized=%4 "
                       "lastActivated=%5 stacking=%6\n")
                       .arg(i)
                       .arg(childTitle(idx, i))
                       .arg(child.data(krema::tasks::roles().IsActive).toBool())
                       .arg(child.data(krema::tasks::roles().IsMinimized).toBool())
                       .arg(child.data(krema::tasks::roles().LastActivated).toDateTime().toString(Qt::ISODateWithMs))
                       .arg(child.data(krema::tasks::roles().StackingOrder).toInt());
        }
    }
    return out.toStdString();
}

// Title of the active window inside the group, or empty when none is active.
QString activeGroupWindow()
{
    auto *tasks = model().tasksModel();
    const int row = groupRow();
    if (row < 0) {
        return {};
    }
    const QModelIndex idx = tasks->index(row, 0);
    for (int i = 0; i < tasks->rowCount(idx); ++i) {
        const QModelIndex child = tasks->index(i, 0, idx);
        if (child.data(krema::tasks::roles().IsActive).toBool()) {
            return child.data(Qt::DisplayRole).toString();
        }
    }
    return {};
}

// libtaskmanager may rewrite a pinned file URL to an applications: URL once
// KSycoca knows the entry, so match by desktop file id as well as by URL.
int launcherRow(const QUrl &url)
{
    const QString fileName = url.fileName();
    const QString appId = fileName.chopped(qstrlen(".desktop"));
    auto *tasks = model().tasksModel();
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex idx = tasks->index(row, 0);
        const QUrl rowUrl = idx.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl();
        if (rowUrl == url || rowUrl.fileName() == fileName || rowUrl.path() == fileName || idx.data(krema::tasks::roles().AppId).toString() == appId) {
            return row;
        }
    }
    return -1;
}
QString nextLauncherFixtureId() {
  static int serial = 0;
  return QStringLiteral("krema-drop-test-%1-%2")
      .arg(QCoreApplication::applicationPid())
      .arg(++serial);
}

QUrl applicationsUrl(const QString &appId) {
  return QUrl(QStringLiteral("applications:") + appId +
              QStringLiteral(".desktop"));
}

int launcherRowForAppId(const QString &appId) {
  auto *tasks = model().tasksModel();
  const QUrl expectedUrl = applicationsUrl(appId);
  for (int row = 0; row < tasks->rowCount(); ++row) {
    const QModelIndex idx = tasks->index(row, 0);
    if (idx.data(krema::tasks::roles().IsLauncher).toBool() && idx.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl() == expectedUrl) {
        return row;
    }
  }
  return -1;
}

void writeDesktopEntry(const QString &path, const QString &name) {
  QFile desktop(path);
  REQUIRE(desktop.open(QIODevice::WriteOnly));
  desktop.write(QStringLiteral("[Desktop "
                               "Entry]\nType=Application\nName=%1\nExec="
                               "true\nIcon=application-x-executable\n")
                    .arg(name)
                    .toUtf8());
  desktop.close();
}

void removeLauncherForAppId(const QString &appId) {
  auto *tasks = model().tasksModel();
  const int row = launcherRowForAppId(appId);
  if (row >= 0) {
      model().tasks().requestRemoveLauncher(tasks->index(row, 0).data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl());
  }
}

// Resolve fresh indices after focus, minimization, or grouping changes.
QModelIndex windowIndex(const QString &title)
{
    auto *tasks = model().tasksModel();
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex parent = tasks->index(row, 0);
        if (tasks->rowCount(parent) == 0 && parent.data(Qt::DisplayRole).toString() == title) {
            return parent;
        }
        for (int child = 0; child < tasks->rowCount(parent); ++child) {
            const QModelIndex index = model().tasks().makeModelIndex(row, child);
            if (index.data(Qt::DisplayRole).toString() == title) {
                return index;
            }
        }
    }
    return {};
}

int childMain(int argc, char *argv[])
{
    QApplication::setDesktopFileName(QStringLiteral("krema-grouptest"));
    QApplication app(argc, argv);
    QWidget a;
    QWidget b;
    a.setWindowTitle(kWindowA);
    b.setWindowTitle(kWindowB);
    a.resize(200, 200);
    b.resize(200, 200);
    const QString mode = QString::fromLocal8Bit(argv[1]);
    if (mode != QLatin1String("--single-b")) {
        a.show();
    }
    if (mode != QLatin1String("--single")) {
        b.show();
    }
    return app.exec();
}

// A single window of a different app, used to take focus away from the group.
int otherMain(int argc, char *argv[])
{
    QApplication::setDesktopFileName(QStringLiteral("krema-othertest"));
    QApplication app(argc, argv);
    QWidget other;
    other.setWindowTitle(kOtherWindow);
    other.resize(200, 200);
    other.show();
    return app.exec();
}

QModelIndex otherWindowIndex()
{
    return windowIndex(kOtherWindow);
}

// Path of the executable for @p mode. Without a desktop entry for their app
// ids, libtaskmanager identifies both children by their executable, which
// would put the --other window into the --child group. So --other runs from
// a copy of this binary under another name, in run-with-kwin.sh's scratch
// runtime directory.
QString childExecutable(const QString &mode)
{
    const QString self = QCoreApplication::applicationFilePath();
    if (mode != QLatin1String("--other")) {
        return self;
    }
    static const QString copy = [&self] {
        const QString path = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/krema-other-app");
        QFile::remove(path);
        QFile::copy(self, path);
        return path;
    }();
    return copy;
}

// Starts this binary in @p mode; the returned guard kills it.
auto startChild(QProcess &process, const QString &mode)
{
    process.start(childExecutable(mode), {mode});
    return qScopeGuard([&process] {
        process.kill();
        process.waitForFinished();
    });
}

// Windows of the children killed by an earlier test or section can linger in
// the model for a moment; wait them out so the rows a test finds are its own.
bool noStaleTestWindows()
{
    return QTest::qWaitFor(
        [] {
            return !windowIndex(kWindowA).isValid() && !windowIndex(kWindowB).isValid() && !otherWindowIndex().isValid();
        },
        kTimeoutMs);
}

QString wheelDesktopPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/applications/krema-wheeltest.desktop");
}

QByteArray wheelDesktopContents(const QString &marker)
{
    return QStringLiteral("[Desktop Entry]\nType=Application\nName=Krema Wheel Test\nExec=sh "
                          "-c \"echo x >> %1\"\nIcon=application-x-executable\n")
        .arg(marker)
        .toUtf8();
}

QString pinDesktopPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/applications/krema-pintest.desktop");
}

QByteArray pinDesktopContents()
{
    return QByteArrayLiteral("[Desktop Entry]\nType=Application\nName=Krema Pin Test\nExec=true\nIcon=application-x-executable\n");
}

void refreshServiceCache()
{
    (void)QProcess::execute(QStringLiteral("kbuildsycoca6"), {QStringLiteral("--noincremental")});
}

bool serviceRegistered(const QString &desktopPath)
{
    return QTest::qWaitFor(
        [&] {
            return KService::serviceByDesktopPath(desktopPath) != nullptr;
        },
        kTimeoutMs);
}

bool prepareLauncherFixtures()
{
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (!QDir().mkpath(dataHome + QStringLiteral("/applications"))) {
        return false;
    }

    const QString marker = dataHome + QStringLiteral("/krema-launch-marker");
    const auto write = [](const QString &path, const QByteArray &contents) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        return file.write(contents) == contents.size();
    };
    if (!write(wheelDesktopPath(), wheelDesktopContents(marker))) {
        return false;
    }
    if (!write(pinDesktopPath(), pinDesktopContents())) {
        return false;
    }
    if (QProcess::execute(QStringLiteral("kbuildsycoca6"), {QStringLiteral("--noincremental")}) != 0) {
        return false;
    }
    return serviceRegistered(wheelDesktopPath()) && serviceRegistered(pinDesktopPath());
}

} // namespace

TEST_CASE("Left-click on a grouped app cycles through its windows", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    QProcess child;
    const auto stopChild = startChild(child, QStringLiteral("--child"));
    REQUIRE(child.waitForStarted(kTimeoutMs));

    const bool grouped = QTest::qWaitFor(
        [] {
            return groupRow() >= 0;
        },
        kTimeoutMs);
    INFO("tasks:\n" << describeTasks());
    REQUIRE(grouped);
    // KWin focuses newly mapped windows; let that settle so the first click
    // starts from a stable state instead of racing the initial activation.
    (void)QTest::qWaitFor(
        [] {
            return !activeGroupWindow().isEmpty();
        },
        kTimeoutMs);

    krema::DockActions actions(&model());
    QSignalSpy launching(&actions, &krema::DockActions::taskLaunching);

    // Each click must move focus to the other window of the group: A→B→A.
    QStringList sequence{activeGroupWindow()};
    for (int click = 0; click < 3; ++click) {
        const QString before = sequence.last();
        actions.activate(groupRow());
        INFO("click " << click + 1 << ", active before: " << before.toStdString());
        REQUIRE(QTest::qWaitFor(
            [&] {
                const QString now = activeGroupWindow();
                return !now.isEmpty() && now != before;
            },
            kTimeoutMs));
        sequence.append(activeGroupWindow());
    }

    CHECK(sequence[2].toStdString() != sequence[1].toStdString());
    CHECK(sequence[3].toStdString() == sequence[1].toStdString());
    // Clicking a running group activates windows; it never launches the app.
    CHECK(launching.isEmpty());
    CHECK(model().tasksModel()->rowCount(model().tasksModel()->index(groupRow(), 0)) == 2);
}

namespace
{

void trigger(const QMenu *menu, const QString &text)
{
    const auto actions = menu->actions();
    const auto it = std::ranges::find(actions, text, &QAction::text);
    INFO(text.toStdString());
    REQUIRE(it != actions.end());
    (*it)->trigger();
}

QVariantList desktopIds()
{
    return model().virtualDesktopInfo()->property("desktopIds").toList();
}

} // namespace

TEST_CASE("The menu entries of a group reach the chosen window or all of them", "[grouped-activation][context-menu]")
{
    REQUIRE(noStaleTestWindows());
    QProcess child;
    const auto stopChild = startChild(child, QStringLiteral("--child"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));

    QMenu menu;
    const QVariantList windows = krema::itemWindowIds(&model(), groupRow());
    krema::addWindowList(&menu, &model(), windows);
    krema::addWindowAction(&menu, &model(), windows, QStringLiteral("minimize"));
    for (const QString &title : {kWindowA, kWindowB, kWindowA}) {
        trigger(&menu, title);
        INFO("tasks:\n" << describeTasks());
        REQUIRE(QTest::qWaitFor(
            [&title] {
                return activeGroupWindow() == title;
            },
            kTimeoutMs));
    }

    // Commands of the user get the process of the first window, while it is open.
    const QVariantList first = krema::firstWindow(&model(), windows);
    CHECK(krema::windowProcess(&model(), first) == child.processId());

    trigger(&menu, QStringLiteral("Mi&nimize"));
    REQUIRE(QTest::qWaitFor(
        [] {
            const auto &isMinimized = krema::tasks::roles().IsMinimized;
            return windowIndex(kWindowA).data(isMinimized).toBool() && windowIndex(kWindowB).data(isMinimized).toBool();
        },
        kTimeoutMs));

    child.kill();
    REQUIRE(QTest::qWaitFor(
        [&first] {
            return krema::windowProcess(&model(), first) == 0;
        },
        kTimeoutMs));
}

TEST_CASE("A menu leaves windows alone that opened after it", "[grouped-activation][context-menu]")
{
    REQUIRE(noStaleTestWindows());
    QProcess first;
    const auto stopFirst = startChild(first, QStringLiteral("--single"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).isValid();
        },
        kTimeoutMs));
    QMenu menu;
    const QVariantList windows = krema::itemWindowIds(&model(), windowIndex(kWindowA).row());
    krema::addWindowAction(&menu, &model(), windows, QStringLiteral("minimize"));

    QProcess second;
    const auto stopSecond = startChild(second, QStringLiteral("--single-b"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0;
        },
        kTimeoutMs));

    trigger(&menu, QStringLiteral("Mi&nimize"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));
    QTest::qWait(300);
    CHECK_FALSE(windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool());

    krema::closeWindows(&model(), windows);
    REQUIRE(QTest::qWaitFor(
        [] {
            return !windowIndex(kWindowA).isValid();
        },
        kTimeoutMs));
    QTest::qWait(300);
    CHECK(windowIndex(kWindowB).isValid());
}

TEST_CASE("A group moves to one new desktop", "[grouped-activation][context-menu]")
{
    REQUIRE(noStaleTestWindows());
    QProcess child;
    const auto stopChild = startChild(child, QStringLiteral("--child"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0;
        },
        kTimeoutMs));

    // The menu offers desktops once there are two.
    auto create = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                 QStringLiteral("/VirtualDesktopManager"),
                                                 QStringLiteral("org.kde.KWin.VirtualDesktopManager"),
                                                 QStringLiteral("createDesktop"));
    create << 1U << QStringLiteral("Second");
    REQUIRE(QDBusConnection::sessionBus().call(create).type() == QDBusMessage::ReplyMessage);
    REQUIRE(QTest::qWaitFor(
        [] {
            return desktopIds().size() == 2;
        },
        kTimeoutMs));
    const QVariantList before = desktopIds();

    QMenu menu;
    krema::addDesktopMenu(&menu, &model(), krema::itemWindowIds(&model(), groupRow()));
    REQUIRE(menu.actions().size() == 1);
    trigger(menu.actions().constFirst()->menu(), QStringLiteral("&New Desktop"));

    const auto isMoved = [&before](const QString &title) {
        const QVariantList on = windowIndex(title).data(krema::tasks::roles().VirtualDesktops).toList();
        return on.size() == 1 && !before.contains(on.constFirst());
    };
    const bool moved = QTest::qWaitFor(
        [&] {
            return isMoved(kWindowA) && isMoved(kWindowB);
        },
        kTimeoutMs);
    INFO("desktops: " << desktopIds().size());
    CHECK(moved);
    QTest::qWait(300);
    CHECK(desktopIds().size() == 3);
}

TEST_CASE("Wheel over a non-running pinned launcher does not launch it", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString marker = dataHome + QStringLiteral("/krema-launch-marker");
    QFile::remove(marker);
    REQUIRE(QFile::exists(wheelDesktopPath()));

    const QUrl url = QUrl::fromLocalFile(wheelDesktopPath());
    auto *tasks = model().tasksModel();
    model().tasks().requestAddLauncher(url);
    const auto unpin = qScopeGuard([&] {
        const int row = launcherRow(url);
        if (row >= 0) {
            model().tasks().requestRemoveLauncher(tasks->index(row, 0).data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl());
        }
    });
    const bool pinned = QTest::qWaitFor(
        [&] {
            return launcherRow(url) >= 0;
        },
        kTimeoutMs);
    if (!pinned) {
        for (int row = 0; row < tasks->rowCount(); ++row) {
            const QModelIndex idx = tasks->index(row, 0);
            WARN("row " << row << " appId=" << idx.data(krema::tasks::roles().AppId).toString().toStdString()
                        << " url=" << idx.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl().toString().toStdString());
        }
    }
    REQUIRE(pinned);
    const QModelIndex idx = tasks->index(launcherRow(url), 0);
    REQUIRE(idx.data(krema::tasks::roles().IsLauncher).toBool());
    REQUIRE_FALSE(idx.data(krema::tasks::roles().IsWindow).toBool());

    krema::DockActions actions(&model());
    for (int tick = 0; tick < 3; ++tick) {
        actions.cycleWindows(launcherRow(url), tick % 2 == 0);
    }
    // A launch writes the marker within a second; give it ample time.
    QTest::qWait(3000);
    CHECK_FALSE(QFile::exists(marker));

    // Control: a left-click on the same launcher does launch, so the
    // assertion above is not vacuous.
    actions.activate(launcherRow(url));
    CHECK(QTest::qWaitFor(
        [&] {
            return QFile::exists(marker);
        },
        kTimeoutMs));
}

TEST_CASE("A launcher pinned by file URL counts as pinned and is unpinned by its row", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    REQUIRE(QFile::exists(pinDesktopPath()));

    // A pinned-launcher list loaded from settings keeps the file URL string,
    // while the row reports an applications: URL, so a string lookup in
    // launcherList() misses it.
    const QUrl url = QUrl::fromLocalFile(pinDesktopPath());
    auto *tasks = model().tasksModel();
    const QStringList saved = model().pinnedLaunchers();
    model().setPinnedLaunchers(saved + QStringList{url.toString()});
    const auto restore = qScopeGuard([&] {
        model().setPinnedLaunchers(saved);
    });
    INFO("launchers " << model().tasks().launcherList().join(u'|').toStdString());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return launcherRow(url) >= 0;
        },
        kTimeoutMs));
    INFO("row url " << tasks->index(launcherRow(url), 0).data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl().toString().toStdString());
    CHECK(model().isPinned(launcherRow(url)));

    krema::DockActions actions(&model());
    CHECK(actions.removeLauncher(model().launcherUrl(launcherRow(url))));
    CHECK(model().tasks().launcherPosition(url) == -1);
    CHECK(QTest::qWaitFor(
        [&] {
            return launcherRow(url) < 0;
        },
        kTimeoutMs));
}

TEST_CASE("Rejecting unresolved desktop drops preserves launcher state",
          "[grouped-activation][launcher-drop]") {
  const QString dataHome =
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  const QString runtimeHome =
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  const QString appId = nextLauncherFixtureId();
  const QString applicationsDir = dataHome + QStringLiteral("/applications");
  const QString fixtureDir = runtimeHome + QLatin1Char('/') + appId;
  REQUIRE(QDir().mkpath(applicationsDir));
  REQUIRE(QDir().mkpath(fixtureDir));

  const QString installedPath =
      applicationsDir + QLatin1Char('/') + appId + QStringLiteral(".desktop");
  const QString sameBasenameCopyPath =
      fixtureDir + QLatin1Char('/') + appId + QStringLiteral(".desktop");
  const QString repeatedSuffixPath = fixtureDir + QLatin1Char('/') + appId +
                                     QStringLiteral(".desktop.desktop");
  const QString unknownPath = fixtureDir + QStringLiteral("/unknown.desktop");
  const QString unknownSymlinkPath =
      fixtureDir + QStringLiteral("/unknown-target.desktop");
  const QString danglingSymlinkPath =
      fixtureDir + QStringLiteral("/dangling.desktop");
  const QString missingPath = fixtureDir + QStringLiteral("/missing.desktop");
  writeDesktopEntry(installedPath, appId);
  REQUIRE(QFile::copy(installedPath, sameBasenameCopyPath));
  REQUIRE(QFile::copy(installedPath, repeatedSuffixPath));
  writeDesktopEntry(unknownPath, QStringLiteral("unknown"));
  REQUIRE(QFile::link(unknownPath, unknownSymlinkPath));
  REQUIRE(QFile::link(missingPath, danglingSymlinkPath));
  REQUIRE(QProcess::execute(QStringLiteral("kbuildsycoca6"),
                            {QStringLiteral("--noincremental")}) == 0);
  REQUIRE(serviceRegistered(installedPath));

  const QStringList launchersBefore = model().tasks().launcherList();
  krema::DockActions actions(&model());
  const auto cleanup = qScopeGuard([&] {
    removeLauncherForAppId(appId);
    QFile::remove(installedPath);
    QDir(fixtureDir).removeRecursively();
    refreshServiceCache();
  });

  // This harness cannot create a real unpinned task whose upstream metadata
  // exposes an unknown local .desktop URL. Manual QA must cover pinning
  // for that path; this test covers the shared addLauncher() validator.
  const QList<QUrl> rejectedUrls{
      QUrl::fromLocalFile(sameBasenameCopyPath),
      QUrl::fromLocalFile(repeatedSuffixPath),
      QUrl::fromLocalFile(unknownPath),
      QUrl::fromLocalFile(unknownSymlinkPath),
      QUrl::fromLocalFile(missingPath),
      QUrl::fromLocalFile(danglingSymlinkPath),
      QUrl(QStringLiteral("https://example.com/unknown.desktop")),
      applicationsUrl(appId + QStringLiteral("-unknown")),
      QUrl(),
  };
  for (const QUrl &url : rejectedUrls) {
    CAPTURE(url);
    QSignalSpy pinnedChanged(&actions,
                             &krema::DockActions::pinnedLaunchersChanged);
    CHECK_FALSE(actions.addLauncher(url));
    QApplication::processEvents();
    CHECK(model().tasks().launcherList() == launchersBefore);
    CHECK(launcherRowForAppId(appId) < 0);
    CHECK(pinnedChanged.isEmpty());
  }
}

TEST_CASE("Accepted desktop drops resolve to the installed launcher",
          "[grouped-activation][launcher-drop]") {
  const QString dataHome =
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  const QString runtimeHome =
      QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  const QString appId = nextLauncherFixtureId();
  const QString applicationsDir = dataHome + QStringLiteral("/applications");
  const QString fixtureDir = runtimeHome + QLatin1Char('/') + appId;
  REQUIRE(QDir().mkpath(applicationsDir));
  REQUIRE(QDir().mkpath(fixtureDir));

  const QString installedPath =
      applicationsDir + QLatin1Char('/') + appId + QStringLiteral(".desktop");
  const QString symlinkPath =
      fixtureDir + QStringLiteral("/menu-target.desktop");
  const QString sameBasenameSymlinkPath =
      fixtureDir + QLatin1Char('/') + appId + QStringLiteral(".desktop");
  const QString repeatedSuffixSymlinkPath = fixtureDir + QStringLiteral("/") +
                                            appId +
                                            QStringLiteral(".desktop.desktop");
  writeDesktopEntry(installedPath, appId);
  REQUIRE(QFile::link(installedPath, symlinkPath));
  REQUIRE(QFile::link(installedPath, sameBasenameSymlinkPath));
  REQUIRE(QFile::link(installedPath, repeatedSuffixSymlinkPath));
  REQUIRE(QProcess::execute(QStringLiteral("kbuildsycoca6"),
                            {QStringLiteral("--noincremental")}) == 0);
  REQUIRE(serviceRegistered(installedPath));

  auto *tasks = model().tasksModel();
  krema::DockActions actions(&model());
  const auto cleanup = qScopeGuard([&] {
    removeLauncherForAppId(appId);
    QFile::remove(installedPath);
    QDir(fixtureDir).removeRecursively();
    refreshServiceCache();
  });
  const QUrl expectedUrl = applicationsUrl(appId);
  const auto verifyAccepted = [&](const QString &caseName, const QUrl &input) {
    INFO(caseName.toStdString());
    QSignalSpy pinnedChanged(&actions,
                             &krema::DockActions::pinnedLaunchersChanged);
    REQUIRE(actions.addLauncher(input));
    REQUIRE(QTest::qWaitFor([&] { return launcherRowForAppId(appId) >= 0; },
                            kTimeoutMs));
    REQUIRE(pinnedChanged.count() == 1);

    const int row = launcherRowForAppId(appId);
    const QUrl resolved = tasks->index(row, 0).data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl();
    CHECK(resolved == expectedUrl);

    removeLauncherForAppId(appId);
    REQUIRE(QTest::qWaitFor([&] { return launcherRowForAppId(appId) < 0; },
                            kTimeoutMs));
  };

  verifyAccepted(QStringLiteral("installed local desktop file"),
                 QUrl::fromLocalFile(installedPath));
  verifyAccepted(QStringLiteral("known applications URL"), expectedUrl);
  verifyAccepted(QStringLiteral("symlink to installed desktop file"),
                 QUrl::fromLocalFile(symlinkPath));
  verifyAccepted(QStringLiteral("same-basename symlink alias"),
                 QUrl::fromLocalFile(sameBasenameSymlinkPath));
  verifyAccepted(QStringLiteral("repeated-suffix symlink alias"),
                 QUrl::fromLocalFile(repeatedSuffixSymlinkPath));
}

TEST_CASE("Clicking a group returns to its most recently used window", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    const bool grouped = QTest::qWaitFor(
        [] {
            return groupRow() >= 0;
        },
        kTimeoutMs);
    INFO("tasks:\n" << describeTasks());
    REQUIRE(grouped);

    auto *tasks = model().tasksModel();
    krema::DockActions actions(&model());

    // KWin focuses the group's windows as they map; let that settle so it
    // cannot override the activation below.
    (void)QTest::qWaitFor(
        [] {
            return !activeGroupWindow().isEmpty();
        },
        kTimeoutMs);
    QTest::qWait(500);

    // Use the group's second child (model order) as the last-used window:
    // entering at the first child, the old behavior, cannot pass by accident.
    const QString lastUsed = childTitle(tasks->index(groupRow(), 0), 1);
    INFO("last used window: " << lastUsed.toStdString());
    // Activate the first child, then the last-used one, each after the
    // previous activation lands: KWin's initial focus changes can share a
    // millisecond timestamp, which would leave LastActivated tied.
    for (int child : {0, 1}) {
        const QString title = childTitle(tasks->index(groupRow(), 0), child);
        model().tasks().requestActivate(model().tasks().makeModelIndex(groupRow(), child));
        REQUIRE(QTest::qWaitFor(
            [&] {
                return activeGroupWindow() == title;
            },
            kTimeoutMs));
        QTest::qWait(10);
    }

    // Leave the group by opening another app: KWin focuses its new window.
    QProcess other;
    const auto stopOther = startChild(other, QStringLiteral("--other"));
    REQUIRE(other.waitForStarted(kTimeoutMs));
    const bool left = QTest::qWaitFor(
        [] {
            return activeGroupWindow().isEmpty() && otherWindowIndex().data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs);
    INFO("after opening the other app:\n" << describeTasks());
    REQUIRE(left);

    SECTION("left-click")
    {
        actions.activate(groupRow());
    }
    SECTION("wheel up (backward) enters at the same window")
    {
        actions.cycleWindows(groupRow(), false);
    }
    SECTION("wheel down (forward) enters at the same window")
    {
        actions.cycleWindows(groupRow(), true);
    }

    REQUIRE(QTest::qWaitFor(
        [] {
            return !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));
    // Compare std::string: Catch2 prints a QString as {?}, which would hide
    // the entered window on failure.
    INFO("after entering the group:\n" << describeTasks());
    CHECK(activeGroupWindow().toStdString() == lastUsed.toStdString());
}

TEST_CASE("Single-window minimize clicks honor actual focus and minimized state", "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));

    QProcess other;
    const auto stopOther = startChild(other, QStringLiteral("--other"));
    REQUIRE(other.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return otherWindowIndex().data(krema::tasks::roles().IsActive).toBool() && !otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));
    REQUIRE(otherWindowIndex().data(krema::tasks::roles().IsWindow).toBool());
    REQUIRE(otherWindowIndex().data(krema::tasks::roles().IsMinimizable).toBool());
    REQUIRE_FALSE(otherWindowIndex().data(krema::tasks::roles().IsGroupParent).toBool());

    krema::DockActions actions(&model());
    SECTION("active single minimizes")
    {
        actions.activateOrMinimize(otherWindowIndex().row());
        REQUIRE(QTest::qWaitFor(
            [] {
                return otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool() && !otherWindowIndex().data(krema::tasks::roles().IsActive).toBool();
            },
            kTimeoutMs));
    }
    SECTION("background single activates without minimizing")
    {
        model().tasks().requestActivate(windowIndex(kWindowA));
        REQUIRE(QTest::qWaitFor(
            [] {
                return activeGroupWindow() == kWindowA && !otherWindowIndex().data(krema::tasks::roles().IsActive).toBool();
            },
            kTimeoutMs));
        actions.activateOrMinimize(otherWindowIndex().row());
        REQUIRE(QTest::qWaitFor(
            [] {
                return otherWindowIndex().data(krema::tasks::roles().IsActive).toBool() && !otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool();
            },
            kTimeoutMs));
    }
    SECTION("minimized single restores and takes focus")
    {
        model().tasks().requestToggleMinimized(otherWindowIndex());
        REQUIRE(QTest::qWaitFor(
            [] {
                return otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool() && !otherWindowIndex().data(krema::tasks::roles().IsActive).toBool();
            },
            kTimeoutMs));
        model().tasks().requestActivate(windowIndex(kWindowA));
        REQUIRE(QTest::qWaitFor(
            [] {
                return activeGroupWindow() == kWindowA;
            },
            kTimeoutMs));
        actions.activateOrMinimize(otherWindowIndex().row());
        REQUIRE(QTest::qWaitFor(
            [] {
                return otherWindowIndex().data(krema::tasks::roles().IsActive).toBool() && !otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool();
            },
            kTimeoutMs));
    }

    INFO("after the single-window click:\n" << describeTasks());
    REQUIRE(windowIndex(kWindowA).isValid());
    REQUIRE(windowIndex(kWindowB).isValid());
    CHECK_FALSE(windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool());
    CHECK_FALSE(windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool());
}

TEST_CASE("Default activation keeps an active single window focused and unminimized", "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));

    QProcess other;
    const auto stopOther = startChild(other, QStringLiteral("--other"));
    REQUIRE(other.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return otherWindowIndex().data(krema::tasks::roles().IsActive).toBool() && !otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));

    krema::DockActions actions(&model());
    actions.activate(otherWindowIndex().row());
    // Observe a subsequent compositor state change instead of checking before
    // an erroneous asynchronous minimize request could have reached KWin.
    model().tasks().requestToggleMinimized(windowIndex(kWindowA));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));

    INFO("after default activation:\n" << describeTasks());
    CHECK(otherWindowIndex().data(krema::tasks::roles().IsActive).toBool());
    CHECK_FALSE(otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool());
    REQUIRE(windowIndex(kWindowB).isValid());
    CHECK_FALSE(windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool());
}

TEST_CASE("Active grouped-window clicks minimize only the current child", "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));

    auto *tasks = model().tasksModel();
    REQUIRE(tasks->index(groupRow(), 0).data(krema::tasks::roles().IsGroupParent).toBool());
    bool otherMinimized = false;
    SECTION("another unminimized child stays unminimized")
    {
        REQUIRE_FALSE(windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool());
    }
    SECTION("another already minimized child stays minimized")
    {
        model().tasks().requestToggleMinimized(windowIndex(kWindowB));
        REQUIRE(QTest::qWaitFor(
            [] {
                return windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool();
            },
            kTimeoutMs));
        otherMinimized = true;
    }
    model().tasks().requestActivate(windowIndex(kWindowA));
    REQUIRE(QTest::qWaitFor(
        [] {
            return activeGroupWindow() == kWindowA && !windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));
    REQUIRE(windowIndex(kWindowA).data(krema::tasks::roles().IsWindow).toBool());
    REQUIRE(windowIndex(kWindowA).data(krema::tasks::roles().IsMinimizable).toBool());

    krema::DockActions actions(&model());
    actions.activateOrMinimize(groupRow());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));

    INFO("after minimizing the active child:\n" << describeTasks());
    REQUIRE(windowIndex(kWindowB).isValid());
    CHECK(windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool() == otherMinimized);
}

TEST_CASE("A minimized window with its own item is left out of the group's clicks", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    model().setMinimizedWindowsShown(true);
    const auto switchOff = qScopeGuard([] {
        model().setMinimizedWindowsShown(false);
    });
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));
    const auto minimized = [](const QString &title) {
        return windowIndex(title).data(krema::tasks::roles().IsMinimized).toBool();
    };
    const auto *items = model().minimizedWindows();
    krema::DockActions actions(&model());

    model().tasks().requestToggleMinimized(windowIndex(kWindowB));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return minimized(kWindowB) && items->rowCount() == 1 && activeGroupWindow() == kWindowA;
        },
        kTimeoutMs));
    for (int click = 0; click < 3; ++click) {
        actions.activate(groupRow());
        QTest::qWait(150);
        CHECK(activeGroupWindow() == kWindowA);
        CHECK(minimized(kWindowB));
    }

    // With all windows minimized the click restores one.
    model().tasks().requestToggleMinimized(windowIndex(kWindowA));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return minimized(kWindowA) && items->rowCount() == 2;
        },
        kTimeoutMs));
    actions.activate(groupRow());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return minimized(kWindowA) != minimized(kWindowB) && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));
}

TEST_CASE("The menu of a minimized window leaves it alone once it is open again", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    auto *items = model().minimizedWindows();
    QObject dock;
    const auto switchOff = qScopeGuard([items, &dock] {
        items->removeDock(&dock);
        model().setMinimizedWindowsShown(false);
    });
    model().setMinimizedWindowsShown(true);
    // The pointer is on the dock: places stay.
    items->setDock(&dock, 9, 64, 0, true);
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));
    model().tasks().requestToggleMinimized(windowIndex(kWindowB));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return items->rowCount() == 1;
        },
        kTimeoutMs));
    const int item = model().items()->rowCount() - 1;
    REQUIRE(model().extraAt(item).source == items);

    // Open the menu, restore the window by other means, then choose Close.
    QMenu menu;
    items->addActions(&menu, 0);
    REQUIRE(menu.actions().size() == 2);
    REQUIRE(items->open(0) == false);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool() && !items->isShown(items->key(0));
        },
        kTimeoutMs));
    REQUIRE(items->rowCount() == 1);
    menu.actions().constLast()->trigger();
    QTest::qWait(300);
    CHECK(windowIndex(kWindowB).isValid());

    // The empty place has the menu of the dock.
    krema::DockActions actions(&model());
    KremaSettings settings;
    krema::DockContextMenu contextMenu(&model(), &actions, nullptr, krema::MenuLayout::of(&settings));
    contextMenu.showForTask(item);
    REQUIRE(QTest::qWaitFor(
        [] {
            return QApplication::activePopupWidget() != nullptr;
        },
        kTimeoutMs));
    auto *open = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    REQUIRE(open);
    CHECK(open->actions().constFirst()->text() == QStringLiteral("Settings..."));
    open->close();
}

TEST_CASE("Group clicks skip a minimized window that a full dock has no item for", "[grouped-activation]")
{
    REQUIRE(noStaleTestWindows());
    auto *items = model().minimizedWindows();
    QObject dock;
    const auto switchOff = qScopeGuard([items, &dock] {
        items->removeDock(&dock);
        model().setMinimizedWindowsShown(false);
    });
    model().setMinimizedWindowsShown(true);
    items->setDock(&dock, 0, 64, 0, false);
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));
    const auto minimized = [](const QString &title) {
        return windowIndex(title).data(krema::tasks::roles().IsMinimized).toBool();
    };
    krema::DockActions actions(&model());

    model().tasks().requestToggleMinimized(windowIndex(kWindowB));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return minimized(kWindowB) && activeGroupWindow() == kWindowA;
        },
        kTimeoutMs));
    for (int click = 0; click < 3; ++click) {
        actions.activate(groupRow());
        QTest::qWait(150);
        CHECK(activeGroupWindow() == kWindowA);
        CHECK(minimized(kWindowB));
    }
    CHECK(items->rowCount() == 0);
}

TEST_CASE(
    "Background grouped-window minimize clicks enter only the most "
    "recently used child",
    "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));

    auto *tasks = model().tasksModel();
    const QString firstUsed = childTitle(tasks->index(groupRow(), 0), 0);
    const QString lastUsed = childTitle(tasks->index(groupRow(), 0), 1);
    model().tasks().requestActivate(windowIndex(firstUsed));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return activeGroupWindow() == firstUsed && windowIndex(firstUsed).data(krema::tasks::roles().LastActivated).toDateTime().isValid();
        },
        kTimeoutMs));
    const QDateTime firstActivation = windowIndex(firstUsed).data(krema::tasks::roles().LastActivated).toDateTime();
    // Establish distinct MRU timestamps without a fixed sleep.
    REQUIRE(QTest::qWaitFor(
        [&] {
            return QDateTime::currentDateTime() > firstActivation;
        },
        kTimeoutMs));
    model().tasks().requestActivate(windowIndex(lastUsed));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return activeGroupWindow() == lastUsed && windowIndex(lastUsed).data(krema::tasks::roles().LastActivated).toDateTime() > firstActivation;
        },
        kTimeoutMs));

    QProcess other;
    const auto stopOther = startChild(other, QStringLiteral("--other"));
    REQUIRE(other.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return activeGroupWindow().isEmpty() && otherWindowIndex().data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));

    bool firstMinimized = false;
    SECTION("no children are minimized")
    {
        REQUIRE_FALSE(windowIndex(firstUsed).data(krema::tasks::roles().IsMinimized).toBool());
        REQUIRE_FALSE(windowIndex(lastUsed).data(krema::tasks::roles().IsMinimized).toBool());
    }
    SECTION("the non-MRU child is already minimized")
    {
        model().tasks().requestToggleMinimized(windowIndex(firstUsed));
        REQUIRE(QTest::qWaitFor(
            [&] {
                return windowIndex(firstUsed).data(krema::tasks::roles().IsMinimized).toBool();
            },
            kTimeoutMs));
        firstMinimized = true;
    }
    SECTION("all children are minimized")
    {
        for (const QString &title : {firstUsed, lastUsed}) {
            model().tasks().requestToggleMinimized(windowIndex(title));
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return windowIndex(title).data(krema::tasks::roles().IsMinimized).toBool();
                },
                kTimeoutMs));
        }
        firstMinimized = true;
    }
    REQUIRE(activeGroupWindow().isEmpty());
    REQUIRE(otherWindowIndex().data(krema::tasks::roles().IsActive).toBool());

    krema::DockActions actions(&model());
    actions.activateOrMinimize(groupRow());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return activeGroupWindow() == lastUsed && !windowIndex(lastUsed).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));

    INFO("after entering the background group:\n" << describeTasks());
    REQUIRE(windowIndex(firstUsed).isValid());
    CHECK(windowIndex(firstUsed).data(krema::tasks::roles().IsMinimized).toBool() == firstMinimized);
    CHECK_FALSE(otherWindowIndex().data(krema::tasks::roles().IsActive).toBool());
    CHECK_FALSE(otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool());
}

TEST_CASE(
    "Grouped minimize clicks follow current KWin focus rather than the "
    "previous target",
    "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));

    model().tasks().requestActivate(windowIndex(kWindowA));
    REQUIRE(QTest::qWaitFor(
        [] {
            return activeGroupWindow() == kWindowA;
        },
        kTimeoutMs));
    krema::DockActions actions(&model());
    actions.activateOrMinimize(groupRow());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));

    // Explicitly observe B becoming active; never assume KWin's focus fallback.
    model().tasks().requestActivate(windowIndex(kWindowB));
    REQUIRE(QTest::qWaitFor(
        [] {
            return activeGroupWindow() == kWindowB && !windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));
    REQUIRE(windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool());
    actions.activateOrMinimize(groupRow());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool()
                && !windowIndex(kWindowB).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));

    INFO("after clicking the newly focused child:\n" << describeTasks());
    REQUIRE(windowIndex(kWindowA).isValid());
    CHECK(windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool());
    CHECK(activeGroupWindow().isEmpty());
}

TEST_CASE(
    "Invalid minimize-click indices preserve unrelated focus and "
    "minimized windows",
    "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess group;
    const auto stopGroup = startChild(group, QStringLiteral("--child"));
    REQUIRE(group.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && !activeGroupWindow().isEmpty();
        },
        kTimeoutMs));
    QProcess other;
    const auto stopOther = startChild(other, QStringLiteral("--other"));
    REQUIRE(other.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return otherWindowIndex().data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));
    auto *tasks = model().tasksModel();
    model().tasks().requestToggleMinimized(windowIndex(kWindowB));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));
    REQUIRE_FALSE(otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool());
    REQUIRE_FALSE(windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool());

    int invalidIndex = -1;
    SECTION("negative index")
    {
        invalidIndex = -1;
    }
    SECTION("past-the-end index")
    {
        invalidIndex = tasks->rowCount();
    }
    CAPTURE(invalidIndex);
    // Record consumer state through real model notifications so an accidental
    // focus change cannot be hidden by KWin's later focus fallback.
    bool protectedStatePreserved = true;
    const auto observed = QObject::connect(tasks, &QAbstractItemModel::dataChanged, tasks, [&] {
        protectedStatePreserved = protectedStatePreserved && otherWindowIndex().data(krema::tasks::roles().IsActive).toBool()
            && !otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool() && windowIndex(kWindowB).isValid()
            && windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool();
    });
    const auto disconnect = qScopeGuard([&] {
        QObject::disconnect(observed);
    });

    krema::DockActions actions(&model());
    actions.activateOrMinimize(invalidIndex);
    // A subsequent valid request gives the compositor a positive observed
    // boundary; the two protected windows must remain unchanged throughout.
    model().tasks().requestToggleMinimized(windowIndex(kWindowA));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));

    INFO("after the invalid click:\n" << describeTasks());
    CHECK(protectedStatePreserved);
    CHECK(otherWindowIndex().data(krema::tasks::roles().IsActive).toBool());
    CHECK_FALSE(otherWindowIndex().data(krema::tasks::roles().IsMinimized).toBool());
    CHECK(windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool());
}

TEST_CASE("Minimize-click targeting tracks single-group-single window membership", "[grouped-activation][click-minimize]")
{
    REQUIRE(noStaleTestWindows());
    QProcess first;
    const auto stopFirst = startChild(first, QStringLiteral("--single"));
    REQUIRE(first.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));
    REQUIRE_FALSE(windowIndex(kWindowA).data(krema::tasks::roles().IsGroupParent).toBool());

    krema::DockActions actions(&model());
    actions.activateOrMinimize(windowIndex(kWindowA).row());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));
    actions.activateOrMinimize(windowIndex(kWindowA).row());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));

    QProcess second;
    const auto stopSecond = startChild(second, QStringLiteral("--single-b"));
    REQUIRE(second.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return groupRow() >= 0 && activeGroupWindow() == kWindowB;
        },
        kTimeoutMs));
    auto *tasks = model().tasksModel();
    REQUIRE(tasks->index(groupRow(), 0).data(krema::tasks::roles().IsGroupParent).toBool());
    actions.activateOrMinimize(groupRow());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowB).data(krema::tasks::roles().IsMinimized).toBool()
                && !windowIndex(kWindowB).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));
    CHECK_FALSE(windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool());

    model().tasks().requestClose(windowIndex(kWindowB));
    REQUIRE(QTest::qWaitFor(
        [] {
            return !windowIndex(kWindowB).isValid() && windowIndex(kWindowA).isValid()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsGroupParent).toBool() && groupRow() < 0;
        },
        kTimeoutMs));
    model().tasks().requestActivate(windowIndex(kWindowA));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool();
        },
        kTimeoutMs));
    actions.activateOrMinimize(windowIndex(kWindowA).row());
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowIndex(kWindowA).data(krema::tasks::roles().IsMinimized).toBool()
                && !windowIndex(kWindowA).data(krema::tasks::roles().IsActive).toBool();
        },
        kTimeoutMs));
    INFO("after returning to a single window:\n" << describeTasks());
    CHECK_FALSE(windowIndex(kWindowA).data(krema::tasks::roles().IsGroupParent).toBool());
    CHECK_FALSE(windowIndex(kWindowB).isValid());
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    if (argc > 1 && (qstrcmp(argv[1], "--child") == 0 || qstrcmp(argv[1], "--single") == 0 || qstrcmp(argv[1], "--single-b") == 0)) {
        return childMain(argc, argv);
    }
    if (argc > 1 && qstrcmp(argv[1], "--other") == 0) {
        return otherMain(argc, argv);
    }
    QApplication application(argc, argv);
    if (!prepareLauncherFixtures()) {
        return 1;
    }
    return Catch::Session().run(argc, argv);
}
