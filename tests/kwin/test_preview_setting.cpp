// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// With "Enable window preview" off, a task row appearing while a window task
// is hovered must not open the preview popup. The dock re-checks the hovered
// item whenever TasksModel inserts a row (so a launcher that just gained its
// window switches to the preview); that path once skipped the setting, so a
// preview flashed after clicking a launcher even with previews disabled.
//
// Drives the real MultiDockManager against a KWin virtual compositor. The
// windows come from child processes (this binary started with --child or
// --other) so they are ordinary xdg toplevels of two different apps.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "config/decorations.h"
#include "fakepointer.h"
#include "krema.h"
#include "models/appmedia.h"
#include "models/backgroundapps.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"
#include "shell/previewcontroller.h"

#include <KAboutData>
#include <LayerShellQt/Window>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QAction>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTest>
#include <QWidget>
#include <QtQml>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

using krema::test::kTimeoutMs;
const QString kHoveredTitle = QStringLiteral("krema-preview-hovered");
const QString kOtherTitle = QStringLiteral("krema-preview-other");
const QString kManyApp = QStringLiteral("krema-testmany");

struct App {
    std::unique_ptr<KremaSettings> settings;
    std::unique_ptr<krema::DockModel> model;
    std::unique_ptr<krema::NotificationTracker> tracker;
    std::unique_ptr<krema::LauncherEntryTracker> launcherEntries;
};

// Mirrors the QML singletons Application::run() registers.
App &app()
{
    static App *instance = [] {
        auto *a = new App;
        a->settings = std::make_unique<KremaSettings>();
        a->settings->load();
        a->settings->setMonitorMode(krema::MultiDockManager::PrimaryOnly);
        a->model = std::make_unique<krema::DockModel>();
        a->tracker = std::make_unique<krema::NotificationTracker>();
        a->launcherEntries = std::make_unique<krema::LauncherEntryTracker>();

        auto *model = a->model.get();
        qmlRegisterSingletonType<krema::DockModel>("com.bhyoo.krema", 1, 0, "DockModel", [model](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(model, QQmlEngine::CppOwnership);
            return model;
        });
        auto *settings = a->settings.get();
        qmlRegisterSingletonType<KremaSettings>("com.bhyoo.krema", 1, 0, "DockSettings", [settings](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(settings, QQmlEngine::CppOwnership);
            return settings;
        });
        krema::registerDecorations(settings);
        auto *tracker = a->tracker.get();
        qmlRegisterSingletonType<krema::NotificationTracker>("com.bhyoo.krema", 1, 0, "NotificationTracker", [tracker](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(tracker, QQmlEngine::CppOwnership);
            return tracker;
        });
        auto *launcherEntries = a->launcherEntries.get();
        qmlRegisterSingletonType<krema::LauncherEntryTracker>("com.bhyoo.krema",
                                                              1,
                                                              0,
                                                              "LauncherEntryTracker",
                                                              [launcherEntries](QQmlEngine *, QJSEngine *) -> QObject * {
                                                                  QQmlEngine::setObjectOwnership(launcherEntries, QQmlEngine::CppOwnership);
                                                                  return launcherEntries;
                                                              });
        return a;
    }();
    return *instance;
}

int windowMain(int argc, char *argv[], const QString &desktopFileName, const QString &title)
{
    QApplication::setDesktopFileName(desktopFileName);
    QApplication application(argc, argv);
    QWidget window;
    window.setWindowTitle(title);
    window.resize(200, 200);
    window.show();
    return application.exec();
}

/// An app with three windows.
int windowsMain(int argc, char *argv[])
{
    QApplication::setDesktopFileName(kManyApp);
    QApplication application(argc, argv);
    std::array<QWidget, 3> windows;
    for (QWidget &window : windows) {
        window.setWindowTitle(kManyApp);
        window.resize(320, 200);
        window.show();
    }
    return application.exec();
}

const QString kPlayerApp = QStringLiteral("krema-testplayer");
const QString kSecondPlayerApp = QStringLiteral("krema-testplayer2");
const QString kPinnedApp = QStringLiteral("krema-testpin");
const QString kPlayerTitle = QStringLiteral("krema-preview-player");

/// Answers for a media player that plays until told otherwise.
class Player : public QDBusVirtualObject
{
public:
    [[nodiscard]] QString introspect(const QString &) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() == QLatin1String("GetAll")) {
            return connection.send(message.createReply(QVariantMap{{QStringLiteral("PlaybackStatus"), status},
                                                                   {QStringLiteral("CanControl"), true},
                                                                   {QStringLiteral("CanPlay"), true},
                                                                   {QStringLiteral("CanPause"), true}}));
        }
        return connection.send(message.createReply());
    }
    void setStatus(const QString &value)
    {
        status = value;
        auto signal = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"),
                                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                                 QStringLiteral("PropertiesChanged"));
        signal << QStringLiteral("org.mpris.MediaPlayer2.Player") << QVariantMap{{QStringLiteral("PlaybackStatus"), value}} << QStringList{};
        QDBusConnection::sessionBus().send(signal);
    }
    QString status = QStringLiteral("Playing");
};

/// A media player with a window. Lines on standard input: "hide", "pause".
int playerMain(int argc, char *argv[], const QString &desktopFileName)
{
    QApplication::setDesktopFileName(desktopFileName);
    QApplication application(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    Player player;
    auto bus = QDBusConnection::sessionBus();
    bus.registerVirtualObject(QStringLiteral("/org/mpris/MediaPlayer2"), &player);
    bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.") + QString(desktopFileName).remove(QLatin1Char('-')));
    QWidget window;
    window.setWindowTitle(desktopFileName == kPlayerApp ? kPlayerTitle : desktopFileName);
    window.show();
    QSocketNotifier input(0, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &application, [&] {
        std::string line;
        if (!std::getline(std::cin, line)) {
            QApplication::quit();
        } else if (line == "hide") {
            window.hide();
        } else if (line == "pause") {
            player.setStatus(QStringLiteral("Paused"));
        }
    });
    return application.exec();
}

// Path of the executable for @p mode. Without a desktop entry for their app
// ids, libtaskmanager identifies both children by their executable, which
// would group them as one app. So --other runs from a copy of this binary
// under another name, in run-with-kwin.sh's scratch runtime directory.
QString childExecutable(const QString &mode)
{
    const QString self = QCoreApplication::applicationFilePath();
    if (mode != QLatin1String("--other")) {
        return self;
    }
    static const QString copy = [&self] {
        const QString path = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/krema-preview-other-app");
        QFile::remove(path);
        QFile::copy(self, path);
        return path;
    }();
    return copy;
}

// Starts this binary in @p mode as an ordinary xdg-shell app; the returned
// guard kills it.
auto startChild(QProcess &process, const QString &mode)
{
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    process.setProcessEnvironment(env);
    process.start(childExecutable(mode), {mode});
    return qScopeGuard([&process] {
        process.kill();
        process.waitForFinished();
    });
}

// Row of the window task titled @p title, or -1.
int windowRow(const QString &title)
{
    auto *tasks = app().model->tasksModel();
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex idx = tasks->index(row, 0);
        if (idx.data(krema::tasks::roles().IsWindow).toBool() && idx.data(Qt::DisplayRole).toString() == title) {
            return row;
        }
    }
    return -1;
}

} // namespace

TEST_CASE(
    "A task row appearing while a window is hovered respects the preview "
    "setting",
    "[preview]")
{
    const bool previewEnabled = GENERATE(false, true);
    INFO("previewEnabled " << previewEnabled);
    app().settings->setPreviewEnabled(previewEnabled);
    // Keep the hover timer out of the way: only the row-insertion path may
    // open the preview in this test.
    const int hoverDelay = app().settings->previewHoverDelay();
    app().settings->setPreviewHoverDelay(10 * kTimeoutMs);
    const auto restore = qScopeGuard([hoverDelay] {
        app().settings->setPreviewEnabled(true);
        app().settings->setPreviewHoverDelay(hoverDelay);
    });

    // Windows of children killed by the previous run can linger for a moment.
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) < 0 && windowRow(kOtherTitle) < 0;
        },
        kTimeoutMs));

    // Match Application::run(): wait for the compositor's final output order
    // before creating the shell, so a later primary-output update cannot
    // destroy the QML root while this scenario is driving task insertion.
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));

    krema::MultiDockManager manager(app().settings.get(), app().model.get(), app().tracker.get());
    manager.initialize();

    QProcess hoveredApp;
    const auto stopHovered = startChild(hoveredApp, QStringLiteral("--child"));
    REQUIRE(hoveredApp.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) >= 0;
        },
        kTimeoutMs));
    const int hoveredRow = windowRow(kHoveredTitle);

    // Hover the window task the way the mouse does (hoveredIndex change). The
    // manager may still replace the shell while it adopts the output order,
    // so every poll looks the dock up again and re-hovers a new one; the
    // shell must also stay the same for a moment before the test goes on.
    krema::DockShell *shell = nullptr;
    QQuickItem *root = nullptr;
    int stablePolls = 0;
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *current = manager.primaryShell();
            auto *view = current ? current->view() : nullptr;
            QQuickItem *currentRoot = view && view->isExposed() ? view->rootObject() : nullptr;
            if (!currentRoot) {
                stablePolls = 0;
                return false;
            }
            if (current != shell || currentRoot != root) {
                shell = current;
                root = currentRoot;
                stablePolls = 0;
            }
            if (root->property("hoveredIndex").toInt() != hoveredRow) {
                root->setProperty("hoveredName", kHoveredTitle);
                root->setProperty("hoveredIndex", hoveredRow);
            }
            return ++stablePolls > 20;
        },
        kTimeoutMs));
    krema::PreviewController *preview = shell->previewController();
    REQUIRE_FALSE(preview->isVisible());
    QSignalSpy shown(preview, &krema::PreviewController::visibleChanged);

    // Another app opens a window: TasksModel inserts a row.
    QProcess otherApp;
    const auto stopOther = startChild(otherApp, QStringLiteral("--other"));
    REQUIRE(otherApp.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kOtherTitle) >= 0;
        },
        kTimeoutMs));
    REQUIRE(root->property("hoveredIndex").toInt() == windowRow(kHoveredTitle));

    if (previewEnabled) {
        // Healthy control: the insertion opens the hovered window's preview.
        CHECK(QTest::qWaitFor(
            [&] {
                return preview->isVisible();
            },
            kTimeoutMs));
    } else {
        // Let queued work settle; the popup must never open, not even briefly.
        QTest::qWait(1000);
        CHECK_FALSE(preview->isVisible());
        CHECK(shown.isEmpty());
    }
}

TEST_CASE("An open preview follows its app when Trash appears in front of it", "[preview][trash]")
{
    app().model->setTrashSlot(0);
    const auto restore = qScopeGuard([] {
        app().model->setTrashVisible(false);
        app().model->setTrashSlot(-1);
    });
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) < 0 && windowRow(kOtherTitle) < 0;
        },
        kTimeoutMs));
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    krema::MultiDockManager manager(app().settings.get(), app().model.get(), app().tracker.get());
    manager.initialize();
    QProcess first;
    const auto stopFirst = startChild(first, QStringLiteral("--child"));
    QProcess second;
    const auto stopSecond = startChild(second, QStringLiteral("--other"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) >= 0 && windowRow(kOtherTitle) >= 0;
        },
        kTimeoutMs));
    QTest::qWait(500);

    krema::PreviewController *preview = manager.primaryShell()->previewController();
    const auto previewed = [preview] {
        return preview->rootModelIndex().data(Qt::DisplayRole).toString();
    };
    preview->showPreview(app().model->itemIndex(windowRow(kOtherTitle)), 0, 48);
    REQUIRE(preview->isVisible());
    REQUIRE(previewed() == kOtherTitle);
    const int before = preview->parentIndex();

    app().model->setTrashVisible(true);
    CHECK(preview->parentIndex() == before + 1);
    CHECK(previewed() == kOtherTitle);
    app().model->setTrashVisible(false);
    CHECK(preview->parentIndex() == before);
    CHECK(previewed() == kOtherTitle);

    // Without its app the preview has nothing to act on.
    second.kill();
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kOtherTitle) < 0;
        },
        kTimeoutMs));
    CHECK_FALSE(preview->isVisible());
    CHECK(preview->parentIndex() == -1);
}

TEST_CASE("An open preview stays with its task when dock items move", "[preview]")
{
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) < 0 && windowRow(kOtherTitle) < 0;
        },
        kTimeoutMs));
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    krema::MultiDockManager manager(app().settings.get(), app().model.get(), app().tracker.get());
    manager.initialize();

    QProcess previewedApp;
    const auto stopPreviewed = startChild(previewedApp, QStringLiteral("--child"));
    QProcess otherApp;
    const auto stopOther = startChild(otherApp, QStringLiteral("--other"));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) >= 0 && windowRow(kOtherTitle) >= 0;
        },
        kTimeoutMs));

    krema::PreviewController *preview = manager.primaryShell()->previewController();
    const int row = windowRow(kHoveredTitle);
    preview->showPreview(row, 100, 48);
    REQUIRE(preview->isVisible());

    // Dragging the other item past the previewed one shifts its row.
    REQUIRE(app().model->moveTask(windowRow(kOtherTitle), row));
    REQUIRE(windowRow(kHoveredTitle) != row);
    CHECK(preview->isVisible());
    CHECK(preview->parentIndex() == windowRow(kHoveredTitle));

    // Its window closes: no other task may take over the popup.
    previewedApp.kill();
    CHECK(QTest::qWaitFor(
        [&] {
            return !preview->isVisible();
        },
        kTimeoutMs));
}

TEST_CASE("A player without a window gets an item behind the real tasks", "[preview][background]")
{
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) < 0 && windowRow(kOtherTitle) < 0;
        },
        kTimeoutMs));
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    auto *model = app().model.get();
    auto *apps = model->backgroundApps();
    const QString pin = QStringLiteral("applications:%1.desktop").arg(kPinnedApp);
    model->setPinnedLaunchers({pin});
    model->setSeparateLaunchers(true);
    app().settings->setSeparateLaunchers(true);
    app().settings->setMonitorMode(krema::MultiDockManager::AllScreens);
    model->media()->setPlayersEnabled(true);
    apps->setEnabled(true);
    const auto restore = qScopeGuard([model, apps] {
        apps->setEnabled(false);
        model->media()->setPlayersEnabled(false);
        app().settings->setMonitorMode(krema::MultiDockManager::PrimaryOnly);
        app().settings->setSeparateLaunchers(false);
        model->setSeparateLaunchers(false);
        model->setPinnedLaunchers({});
    });
    krema::MultiDockManager manager(app().settings.get(), model, app().tracker.get());
    manager.initialize();
    REQUIRE(QTest::qWaitFor(
        [&manager] {
            return manager.shells().size() == 2;
        },
        kTimeoutMs));

    QProcess player;
    const auto stopPlayer = startChild(player, QStringLiteral("--player"));
    REQUIRE(QTest::qWaitFor(
        [model] {
            const int row = windowRow(kPlayerTitle);
            return row >= 0 && !model->media()->players(model->windowIds(row), {}).isEmpty();
        },
        kTimeoutMs));
    auto *separator = manager.primaryShell()->view()->rootObject()->findChild<QQuickItem *>(QStringLiteral("taskZonesSeparator"));
    REQUIRE(separator);
    REQUIRE(QTest::qWaitFor(
        [separator] {
            return separator->property("boundary").toInt() == 1;
        },
        kTimeoutMs));

    player.write("hide\n");
    REQUIRE(QTest::qWaitFor(
        [apps] {
            return apps->rowCount() == 1;
        },
        kTimeoutMs));
    // The task model knows nothing of it; the dock shows it last.
    CHECK(model->tasksModel()->rowCount() == 1);
    REQUIRE(model->items()->rowCount() == 2);
    CHECK(model->launcherUrl(0) == QUrl(pin));
    CHECK(model->appId(1) == kPlayerApp);
    CHECK(model->windowIds(1).isEmpty());
    CHECK(separator->property("boundary").toInt() == 1);
    CHECK_FALSE(model->moveTask(1, 0));
    CHECK_FALSE(model->moveTask(0, 1));
    CHECK(model->pinnedLaunchers() == QStringList{pin});

    // With Trash: the player is no place for a task, and Trash passes it.
    model->setTrashVisible(true);
    const auto hideTrash = qScopeGuard([model] {
        model->setTrashVisible(false);
        model->setTrashSlot(-1);
    });
    CHECK(model->trashIndex() == 2);
    CHECK(model->itemIndex(1) == 1);
    CHECK(model->itemIndex(2) == 3); // Meta+3 must not open Trash
    CHECK_FALSE(model->moveTask(0, 1));
    CHECK_FALSE(model->moveTask(1, 2));
    REQUIRE(model->moveTask(2, 0));
    CHECK(model->trashIndex() == 0);
    CHECK(model->trashSlot() == 0);
    CHECK(model->launcherUrl(1) == QUrl(pin));
    CHECK(model->appId(2) == kPlayerApp);
    REQUIRE(model->moveTask(1, 0)); // the task in front of Trash: Trash is last again
    CHECK(model->trashIndex() == 2);
    CHECK(model->trashSlot() == -1);
    REQUIRE(model->moveTask(0, 2)); // and behind it
    CHECK(model->trashIndex() == 0);
    CHECK(model->appId(2) == kPlayerApp);
    REQUIRE(model->moveTask(0, 2));
    CHECK(model->trashIndex() == 2);
    model->setTrashVisible(false);

    // A popup on each screen, and the player pauses for longer than its stay.
    auto *first = manager.shells().at(0)->previewController();
    auto *second = manager.shells().at(1)->previewController();
    first->showPreview(1, 100, 48);
    second->showPreview(1, 100, 48);
    CHECK(first->media()->hasMedia());
    player.write("pause\n");
    REQUIRE(QTest::qWaitFor(
        [second] {
            return !second->media()->isPlaying();
        },
        kTimeoutMs));
    manager.primaryShell()->previewController()->hidePreview();
    QTest::qWait(krema::BackgroundApps::pausedStay + 500);
    CHECK(apps->rowCount() == 1);
    // The menu of an item whose time is up takes over from its preview.
    auto *shell = manager.primaryShell();
    shell->previewController()->showPreview(1, 100, 48);
    auto *others = first == shell->previewController() ? second : first;
    others->hidePreview();
    REQUIRE(apps->rowCount() == 1);
    shell->contextMenu()->showForTask(1);
    REQUIRE_FALSE(shell->previewController()->isVisible());
    CHECK(apps->rowCount() == 1);
    REQUIRE(QTest::qWaitFor(
        [] {
            return QApplication::activePopupWidget() != nullptr;
        },
        kTimeoutMs));
    others->showPreview(1, 100, 48);
    QApplication::activePopupWidget()->close();
    CHECK(apps->rowCount() == 1);
    // The screen with the other popup goes away without closing it.
    manager.setMonitorMode(krema::MultiDockManager::PrimaryOnly);
    CHECK(QTest::qWaitFor(
        [apps] {
            return apps->rowCount() == 0;
        },
        kTimeoutMs));
    CHECK(model->pinnedLaunchers() == QStringList{pin});
}

TEST_CASE("Two players that leave together close the preview of one of them", "[preview][background]")
{
    REQUIRE(QTest::qWaitFor(
        [] {
            return app().model->tasksModel()->rowCount() == 0;
        },
        kTimeoutMs));
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    auto *model = app().model.get();
    auto *apps = model->backgroundApps();
    model->media()->setPlayersEnabled(true);
    apps->setEnabled(true);
    const auto restore = qScopeGuard([model, apps] {
        apps->setEnabled(false);
        model->media()->setPlayersEnabled(false);
        model->setPinnedLaunchers({});
    });
    krema::MultiDockManager manager(app().settings.get(), model, app().tracker.get());
    manager.initialize();

    QProcess first;
    const auto stopFirst = startChild(first, QStringLiteral("--player"));
    QProcess second;
    const auto stopSecond = startChild(second, QStringLiteral("--player2"));
    REQUIRE(QTest::qWaitFor(
        [model] {
            const int one = windowRow(kPlayerTitle);
            const int two = windowRow(kSecondPlayerApp);
            return one >= 0 && two >= 0 && !model->media()->players(model->windowIds(one), {}).isEmpty()
                && !model->media()->players(model->windowIds(two), {}).isEmpty();
        },
        kTimeoutMs));
    first.write("hide\n");
    second.write("hide\n");
    REQUIRE(QTest::qWaitFor(
        [apps] {
            return apps->rowCount() == 2;
        },
        kTimeoutMs));

    auto *preview = manager.primaryShell()->previewController();
    preview->showPreview(0, 100, 48);
    REQUIRE(preview->isVisible());
    // The popup closes during the first removal; the second one has to wait.
    int removing = 0;
    int deepest = 0;
    QObject::connect(apps, &QAbstractItemModel::rowsAboutToBeRemoved, preview, [&] {
        deepest = std::max(deepest, ++removing);
    });
    QObject::connect(apps, &QAbstractItemModel::rowsRemoved, preview, [&] {
        --removing;
    });
    apps->setEnabled(false);
    CHECK(apps->rowCount() == 0);
    CHECK_FALSE(preview->isVisible());
    CHECK(deepest == 1);
}

TEST_CASE("The menu of a task that quit does not act on the item in its place", "[background][menu]")
{
    REQUIRE(QTest::qWaitFor(
        [] {
            return app().model->tasksModel()->rowCount() == 0;
        },
        kTimeoutMs));
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    auto *model = app().model.get();
    auto *apps = model->backgroundApps();
    model->media()->setPlayersEnabled(true);
    apps->setEnabled(true);
    const auto restore = qScopeGuard([model, apps] {
        apps->setEnabled(false);
        model->media()->setPlayersEnabled(false);
        model->setPinnedLaunchers({});
    });
    krema::MultiDockManager manager(app().settings.get(), model, app().tracker.get());
    manager.initialize();

    QProcess player;
    const auto stopPlayer = startChild(player, QStringLiteral("--player"));
    REQUIRE(QTest::qWaitFor(
        [model] {
            const int row = windowRow(kPlayerTitle);
            return row >= 0 && !model->media()->players(model->windowIds(row), {}).isEmpty();
        },
        kTimeoutMs));
    player.write("hide\n");
    QProcess task;
    const auto stopTask = startChild(task, QStringLiteral("--other"));
    REQUIRE(QTest::qWaitFor(
        [apps] {
            return apps->rowCount() == 1 && windowRow(kOtherTitle) == 0;
        },
        kTimeoutMs));

    auto *shell = manager.primaryShell();
    shell->contextMenu()->showForTask(0);
    REQUIRE(QTest::qWaitFor(
        [] {
            return QApplication::activePopupWidget() != nullptr;
        },
        kTimeoutMs));
    auto *menu = QApplication::activePopupWidget();
    const auto closeMenu = qScopeGuard([menu] {
        menu->close();
    });
    task.kill();
    REQUIRE(QTest::qWaitFor(
        [model] {
            return model->items()->rowCount() == 1;
        },
        kTimeoutMs));
    REQUIRE(model->appId(0) == kPlayerApp);

    QSignalSpy launching(shell->actions(), &krema::DockActions::taskLaunching);
    int triggered = 0;
    const auto actions = menu->actions();
    for (QAction *action : actions) {
        if (action->text() == QLatin1String("Pin to Dock") || action->text() == QLatin1String("&Close")) {
            action->trigger();
            ++triggered;
        }
    }
    // Without a desktop entry there is no "Open New Window".
    CHECK(triggered == 2);
    CHECK(launching.isEmpty());
    CHECK(model->pinnedLaunchers().isEmpty());
    CHECK(apps->rowCount() == 1);
}

TEST_CASE("Preview margins follow the visible panel gap and animation reserve on every edge", "[preview][shadow]")
{
    const int edge = GENERATE(0, 1, 2, 3);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings,
                                      oldEdge = settings->edge(),
                                      visibility = settings->visibilityMode(),
                                      reserve = settings->reserveScreenSpace(),
                                      floating = settings->floating(),
                                      shadow = settings->shadowEnabled(),
                                      lightX = settings->shadowLightX(),
                                      lightY = settings->shadowLightY(),
                                      lightZ = settings->shadowLightZ(),
                                      elevation = settings->shadowElevation(),
                                      radius = settings->shadowLightRadius()] {
        settings->setEdge(oldEdge);
        settings->setVisibilityMode(visibility);
        settings->setReserveScreenSpace(reserve);
        settings->setFloating(floating);
        settings->setShadowEnabled(shadow);
        settings->setShadowLightX(lightX);
        settings->setShadowLightY(lightY);
        settings->setShadowLightZ(lightZ);
        settings->setShadowElevation(elevation);
        settings->setShadowLightRadius(radius);
    });
    settings->setEdge(edge);
    settings->setVisibilityMode(0);
    settings->setReserveScreenSpace(false);
    settings->setFloating(false);
    settings->setShadowEnabled(false);
    settings->setShadowLightX(-150);
    settings->setShadowLightY(-150);
    settings->setShadowLightZ(100);
    settings->setShadowElevation(15);
    settings->setShadowLightRadius(5.0);

    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    krema::MultiDockManager manager(settings, app().model.get(), app().tracker.get());
    manager.initialize();
    auto *shell = manager.primaryShell();
    REQUIRE(shell);
    auto *dock = shell->view();
    REQUIRE(QTest::qWaitFor(
        [dock] {
            return dock->isExposed() && dock->rootObject();
        },
        kTimeoutMs));

    QQuickView *preview = nullptr;
    for (auto *window : QGuiApplication::topLevelWindows()) {
        auto *view = qobject_cast<QQuickView *>(window);
        if (view && view->source() == QUrl(QStringLiteral("qrc:/qml/PreviewPopup.qml"))) {
            preview = view;
            break;
        }
    }
    REQUIRE(preview);
    auto *layer = LayerShellQt::Window::get(preview);
    REQUIRE(layer);
    const auto margin = [&] {
        const auto margins = layer->margins();
        switch (edge) {
        case 0:
            return margins.top();
        case 1:
            return margins.bottom();
        case 2:
            return margins.left();
        default:
            return margins.right();
        }
    };
    // The visible gap is the requested panel inset. The native preview margin
    // follows the visible panel depth plus animation extent, without a
    // shadow-only dead-band.
    for (const bool shadow : {false, true, false}) {
        settings->setShadowEnabled(shadow);
        int depth = 0;
        int gap = 0;
        int expectedGap = 0;
        int expectedMargin = 0;
        const bool followsPanel = QTest::qWaitFor(
            [&] {
                const QRect panel = dock->visibilityController()->panelRect();
                if (panel.isEmpty()) {
                    return false;
                }
                switch (edge) {
                case 0:
                    depth = panel.y() + panel.height();
                    gap = panel.y();
                    break;
                case 1:
                    depth = dock->height() - panel.y();
                    gap = dock->height() - panel.y() - panel.height();
                    break;
                case 2:
                    depth = panel.x() + panel.width();
                    gap = panel.x();
                    break;
                default:
                    depth = dock->width() - panel.x();
                    gap = dock->width() - panel.x() - panel.width();
                    break;
                }
                expectedGap = dock->floatingPadding();
                // The surface starts nearer: it has room for the popup's shadow.
                expectedMargin = depth + dock->animationOverflowHeight() - 20;
                // QML publishes its panel rectangle asynchronously. Do not accept
                // the previous rectangle and margin immediately after a toggle.
                if (gap != expectedGap) {
                    return false;
                }
                // QML's visible background omits the 4 px indicator gap.
                return margin() >= expectedMargin && margin() <= expectedMargin + 4;
            },
            kTimeoutMs);
        CAPTURE(edge, shadow, depth, gap, expectedGap, margin(), expectedMargin, dock->shadowOverflow(), dock->animationOverflowHeight());
        REQUIRE(followsPanel);
    }
}

TEST_CASE("Visible preview input follows shadow and native surface resizes", "[preview][shadow-input]")
{
    const int edge = GENERATE(1, 3);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings,
                                      oldEdge = settings->edge(),
                                      visibility = settings->visibilityMode(),
                                      reserve = settings->reserveScreenSpace(),
                                      floating = settings->floating(),
                                      shadow = settings->shadowEnabled(),
                                      lightX = settings->shadowLightX(),
                                      lightY = settings->shadowLightY(),
                                      lightZ = settings->shadowLightZ(),
                                      elevation = settings->shadowElevation(),
                                      radius = settings->shadowLightRadius(),
                                      iconSize = settings->iconSize(),
                                      zoom = settings->maxZoomFactor(),
                                      hoverDelay = settings->previewHoverDelay()] {
        settings->setEdge(oldEdge);
        settings->setVisibilityMode(visibility);
        settings->setReserveScreenSpace(reserve);
        settings->setFloating(floating);
        settings->setShadowEnabled(shadow);
        settings->setShadowLightX(lightX);
        settings->setShadowLightY(lightY);
        settings->setShadowLightZ(lightZ);
        settings->setShadowElevation(elevation);
        settings->setShadowLightRadius(radius);
        settings->setIconSize(iconSize);
        settings->setMaxZoomFactor(zoom);
        settings->setPreviewHoverDelay(hoverDelay);
    });
    settings->setEdge(edge);
    settings->setVisibilityMode(0);
    settings->setReserveScreenSpace(false);
    settings->setFloating(false);
    settings->setShadowEnabled(true);
    settings->setShadowLightX(200);
    settings->setShadowLightY(200);
    settings->setShadowLightZ(100);
    settings->setShadowElevation(50);
    // Keep a fixed-size popup smaller than the remaining depth on the
    // wrapper's 1024x768 output, while both edges exercise a depth clamp.
    settings->setIconSize(edge == 1 ? 48 : 96);
    settings->setMaxZoomFactor(edge == 1 ? 1.6 : 2.0);
    settings->setShadowLightRadius(edge == 1 ? 5.0 : 20.0);
    settings->setPreviewHoverDelay(10 * kTimeoutMs);
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) < 0;
        },
        kTimeoutMs));
    krema::MultiDockManager manager(settings, app().model.get(), app().tracker.get());
    manager.initialize();
    auto *shell = manager.primaryShell();
    REQUIRE(shell);
    auto *dock = shell->view();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return dock->isExposed() && dock->rootObject();
        },
        kTimeoutMs));
    QProcess child;
    const auto stopChild = startChild(child, QStringLiteral("--child"));
    REQUIRE(child.waitForStarted(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRow(kHoveredTitle) >= 0;
        },
        kTimeoutMs));
    auto *controller = shell->previewController();
    controller->showPreview(windowRow(kHoveredTitle), edge == 1 ? dock->x() + dock->width() / 2 : dock->y() + dock->height() / 2, 48);
    controller->setPreviewHovered(true);
    REQUIRE(controller->isVisible());
    QQuickView *preview = nullptr;
    for (auto *window : QGuiApplication::topLevelWindows()) {
        auto *view = qobject_cast<QQuickView *>(window);
        if (view && view->source() == QUrl(QStringLiteral("qrc:/qml/PreviewPopup.qml"))) {
            preview = view;
            break;
        }
    }
    REQUIRE(preview);
    QQuickItem *popup = nullptr;
    REQUIRE(QTest::qWaitFor(
        [&] {
            for (auto *item : preview->rootObject()->childItems()) {
                if (item->isVisible() && item->width() == controller->contentWidth() && item->height() == controller->contentHeight()) {
                    popup = item;
                    return true;
                }
            }
            return false;
        },
        kTimeoutMs));
    const auto popupRegion = [&] {
        return QRegion(popup->mapRectToScene(QRectF(0, 0, popup->width(), popup->height())).toAlignedRect().intersected(QRect(QPoint(0, 0), preview->size())));
    };
    QSizeF observedSize;
    int stablePolls = 0;
    REQUIRE(QTest::qWaitFor(
        [&] {
            const QSizeF size(popup->width(), popup->height());
            if (size != observedSize || size.width() < 100 || size.height() < 100) {
                observedSize = size;
                stablePolls = 0;
                return false;
            }
            return ++stablePolls > 20 && preview->mask() == popupRegion();
        },
        kTimeoutMs));
    const QSizeF contentSize(popup->width(), popup->height());
    const QRegion oldMask = preview->mask();
    const int oldDepth = edge == 1 ? preview->height() : preview->width();
    if (edge == 1) {
        settings->setShadowLightY(250);
    } else {
        settings->setShadowLightX(250);
    }
    int unchangedPolls = 0;
    REQUIRE(QTest::qWaitFor(
        [&] {
            const int depth = edge == 1 ? preview->height() : preview->width();
            const bool unchanged = depth == oldDepth && preview->mask() == oldMask && QSizeF(popup->width(), popup->height()) == contentSize;
            unchangedPolls = unchanged ? unchangedPolls + 1 : 0;
            return unchangedPolls > 20;
        },
        kTimeoutMs));
    REQUIRE(controller->isVisible());
    REQUIRE((edge == 1 ? preview->height() : preview->width()) == oldDepth);
    REQUIRE(preview->mask() == oldMask);
    REQUIRE(QSizeF(popup->width(), popup->height()) == contentSize);

    // A layer-shell configure can change size without calling updateEdge.
    // The mask must follow that native event too, with content unchanged.
    const QSize oldSize = preview->size();
    const QSize nativeSize = oldSize - (edge == 1 ? QSize(0, 20) : QSize(20, 0));
#ifdef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
    preview->resize(nativeSize);
#else
    LayerShellQt::Window::get(preview)->setDesiredSize(nativeSize);
    preview->update();
#endif
    REQUIRE(QTest::qWaitFor(
        [&] {
            return preview->size() == nativeSize;
        },
        kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return preview->mask() == popupRegion();
        },
        kTimeoutMs));
    REQUIRE(QSizeF(popup->width(), popup->height()) == contentSize);
    controller->hidePreview();
    REQUIRE(preview->mask() == QRegion(0, 0, 1, 1));
}

// KWin sends no enter for an input region that appears under a resting pointer,
// and the preview then closes although the pointer is on it (#55). So KWin has to
// know the region before the popup is drawn, however long that takes.
TEST_CASE("The pointer can enter the preview before its first frame", "[preview][pointer]")
{
    auto *settings = app().settings.get();
    const auto restore =
        qScopeGuard([settings, visibility = settings->visibilityMode(), reserve = settings->reserveScreenSpace(), hoverDelay = settings->previewHoverDelay()] {
            settings->setVisibilityMode(visibility);
            settings->setReserveScreenSpace(reserve);
            settings->setPreviewHoverDelay(hoverDelay);
        });
    settings->setVisibilityMode(0);
    // Otherwise KWin moves the preview up by the reserved space.
    settings->setReserveScreenSpace(false);
    settings->setPreviewHoverDelay(10 * kTimeoutMs);

    krema::test::FakePointer pointer("krema_preview_tests", "enter the preview");
    REQUIRE(pointer.isValid());
    const QRect screen = QGuiApplication::primaryScreen()->geometry();
    const QPoint away = screen.topLeft() + QPoint(10, 10);
    pointer.moveTo(away);

    REQUIRE(QTest::qWaitFor(
        [] {
            return krema::OutputOrderMonitor::instance()->orderReady() && windowRow(kHoveredTitle) < 0;
        },
        kTimeoutMs));
    krema::MultiDockManager manager(settings, app().model.get(), app().tracker.get());
    manager.initialize();
    QProcess child;
    const auto stopChild = startChild(child, QStringLiteral("--child"));
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager.primaryShell();
            return windowRow(kHoveredTitle) >= 0 && shell && shell->view()->isExposed() && shell->view()->rootObject();
        },
        kTimeoutMs));
    auto *dock = manager.primaryShell()->view();
    auto *controller = manager.primaryShell()->previewController();
    const auto windows = QGuiApplication::topLevelWindows();
    const auto found = std::ranges::find_if(windows, [](QWindow *window) {
        auto *view = qobject_cast<QQuickView *>(window);
        return view && view->source() == QUrl(QStringLiteral("qrc:/qml/PreviewPopup.qml"));
    });
    REQUIRE(found != windows.end());
    QWindow *preview = *found;

    struct Watcher : QObject {
        bool holdsFrames = false;
        bool entered = false;
        bool eventFilter(QObject *, QEvent *event) override
        {
            entered = entered || event->type() == QEvent::Enter;
            return holdsFrames && event->type() == QEvent::UpdateRequest;
        }
    } watcher;
    preview->installEventFilter(&watcher);

    // Returns the center of the popup in the preview's surface.
    const auto show = [&] {
        controller->showPreview(windowRow(kHoveredTitle), dock->x() + dock->width() / 2, 48);
        QRegion region;
        int stablePolls = 0;
        REQUIRE(QTest::qWaitFor(
            [&] {
                stablePolls = preview->mask() == region && region.boundingRect().height() >= 100 ? stablePolls + 1 : 0;
                region = preview->mask();
                return stablePolls > 20;
            },
            kTimeoutMs));
        return region.boundingRect().center();
    };
    // Once with its frames, for the layout of the popup.
    show();
    controller->hidePreview();
    REQUIRE(preview->mask() == QRegion(0, 0, 1, 1));
    QTest::qWait(500);
    REQUIRE_FALSE(watcher.entered);

    watcher.holdsFrames = true;
    const QPoint center = show();
    const int bottom = screen.bottom() + 1 - LayerShellQt::Window::get(preview)->margins().bottom();
    pointer.moveTo(QPoint(screen.x(), bottom - preview->height()) + center);
    CHECK(QTest::qWaitFor(
        [&] {
            return watcher.entered;
        },
        kTimeoutMs));

    watcher.holdsFrames = false;
    preview->requestUpdate();
    pointer.moveTo(away);
    controller->hidePreview();
}

TEST_CASE("The preview stays open under the pointer while its windows are closed", "[preview][pointer]")
{
    const bool last = GENERATE(false, true);
    INFO("closing the last window " << last);
    auto *settings = app().settings.get();
    const auto restore =
        qScopeGuard([settings, visibility = settings->visibilityMode(), reserve = settings->reserveScreenSpace(), hoverDelay = settings->previewHoverDelay()] {
            settings->setVisibilityMode(visibility);
            settings->setReserveScreenSpace(reserve);
            settings->setPreviewHoverDelay(hoverDelay);
        });
    settings->setVisibilityMode(0);
    settings->setReserveScreenSpace(false);
    settings->setPreviewHoverDelay(10 * kTimeoutMs);

    krema::test::FakePointer pointer("krema_preview_tests", "rest on the preview");
    REQUIRE(pointer.isValid());
    const QRect screen = QGuiApplication::primaryScreen()->geometry();
    const QPoint away = screen.topLeft() + QPoint(10, 10);
    pointer.moveTo(away);

    auto *model = app().model.get();
    // Row of the app if it has that many windows.
    const auto rowWith = [model](int windows) {
        for (int row = 0; row < model->tasksModel()->rowCount(); ++row) {
            if (model->windowIds(row).size() == windows && model->childCount(row) == (windows > 1 ? windows : 0)) {
                return row;
            }
        }
        return -1;
    };
    REQUIRE(QTest::qWaitFor(
        [&] {
            return krema::OutputOrderMonitor::instance()->orderReady() && rowWith(1) < 0 && rowWith(2) < 0 && rowWith(3) < 0;
        },
        kTimeoutMs));
    krema::MultiDockManager manager(settings, model, app().tracker.get());
    manager.initialize();
    QProcess child;
    const auto stopChild = startChild(child, QStringLiteral("--many"));
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager.primaryShell();
            return rowWith(3) >= 0 && shell && shell->view()->isExposed() && shell->view()->rootObject();
        },
        kTimeoutMs));
    auto *dock = manager.primaryShell()->view();
    auto *controller = manager.primaryShell()->previewController();
    const auto windows = QGuiApplication::topLevelWindows();
    const auto found = std::ranges::find_if(windows, [](QWindow *window) {
        auto *view = qobject_cast<QQuickView *>(window);
        return view && view->source() == QUrl(QStringLiteral("qrc:/qml/PreviewPopup.qml"));
    });
    REQUIRE(found != windows.end());
    QWindow *preview = *found;

    struct Watcher : QObject {
        int moves = 0;
        bool eventFilter(QObject *, QEvent *event) override
        {
            moves += event->type() == QEvent::MouseMove || event->type() == QEvent::HoverMove;
            return false;
        }
    } watcher;
    preview->installEventFilter(&watcher);

    controller->showPreview(rowWith(3), dock->x() + dock->width() / 2, 48);
    QRect popup;
    int stablePolls = 0;
    REQUIRE(QTest::qWaitFor(
        [&] {
            const QRect now = preview->mask().boundingRect();
            stablePolls = now == popup && now.width() > 300 ? stablePolls + 1 : 0;
            popup = now;
            return stablePolls > 20;
        },
        kTimeoutMs));
    QPoint spot;
    // Each move goes to another place, or KWin does not pass it on. On a slow
    // machine the popup can still get another size meanwhile.
    int step = 0;
    const bool rests = QTest::qWaitFor(
        [&] {
            if (watcher.moves > 2 && preview->mask().contains(spot)) {
                return true;
            }
            popup = preview->mask().boundingRect();
            spot = QPoint(last ? popup.right() - 20 : popup.left() + 20, popup.center().y());
            const int bottom = screen.bottom() + 1 - LayerShellQt::Window::get(preview)->margins().bottom();
            pointer.moveTo(QPoint(screen.x(), bottom - preview->height()) + spot + QPoint(0, ++step % 2));
            return false;
        },
        kTimeoutMs);
    INFO("moves " << watcher.moves << ", preview " << (controller->isVisible() ? "open" : "closed") << ", at " << popup.x() << " to " << popup.right());
    REQUIRE(rests);
    REQUIRE(controller->isVisible());

    const int hideDelay = settings->previewHideDelay();
    for (int left = 2; left > 0; --left) {
        const QModelIndex task = controller->rootModelIndex();
        model->tasks().requestClose(model->tasks().makeModelIndex(task.row(), last ? left : 0));
        REQUIRE(QTest::qWaitFor(
            [&] {
                return rowWith(left) >= 0;
            },
            kTimeoutMs));
        QTest::qWait(hideDelay + 500);
        INFO("windows left " << left);
        REQUIRE(controller->isVisible());
        CHECK(controller->contentWidth() < popup.width() * (left + 0.5) / 3);
        // Along the dock the remaining windows are where the closed one was.
        CHECK(controller->contentX() <= spot.x());
        CHECK(controller->contentX() + controller->contentWidth() >= spot.x());
        CHECK(preview->mask().contains(spot));
    }

    pointer.moveTo(away);
    CHECK(QTest::qWaitFor(
        [&] {
            return !controller->isVisible();
        },
        kTimeoutMs));
    CHECK(preview->mask() == QRegion(0, 0, 1, 1));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    if (argc > 1 && qstrcmp(argv[1], "--child") == 0) {
        return windowMain(argc, argv, QStringLiteral("krema-previewtest"), kHoveredTitle);
    }
    if (argc > 1 && qstrcmp(argv[1], "--many") == 0) {
        return windowsMain(argc, argv);
    }
    if (argc > 1 && qstrcmp(argv[1], "--player") == 0) {
        return playerMain(argc, argv, kPlayerApp);
    }
    if (argc > 1 && qstrcmp(argv[1], "--player2") == 0) {
        return playerMain(argc, argv, kSecondPlayerApp);
    }
    if (argc > 1 && qstrcmp(argv[1], "--other") == 0) {
        return windowMain(argc, argv, QStringLiteral("krema-previewother"), kOtherTitle);
    }

    // Installed applications, in the private data directory of run-with-kwin.sh.
    const QString applications = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    QDir().mkpath(applications);
    for (const QString &id : {kPlayerApp, kSecondPlayerApp, kPinnedApp, kManyApp}) {
        QFile entry(QStringLiteral("%1/%2.desktop").arg(applications, id));
        if (!entry.open(QIODevice::WriteOnly) || entry.write("[Desktop Entry]\nType=Application\nName=Test\nIcon=multimedia-player\nExec=true\n") < 0) {
            return 1;
        }
    }

    // Opt into the layer-shell platform plugin. Equivalent to the deprecated
    // LayerShellQt::Shell::useLayerShell(), which only sets this variable.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

    QApplication application(argc, argv);
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();

    return Catch::Session().run(argc, argv);
}
