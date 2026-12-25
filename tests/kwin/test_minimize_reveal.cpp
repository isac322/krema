// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// With "Show the dock when a window is minimized", a hidden dock comes out as
// a window minimizes and hides again by itself; without it the dock stays
// hidden. Restoring the window never shows the dock.
//
// Drives the real MultiDockManager against a KWin virtual compositor with an
// ordinary window from a child process. Must run under run-with-kwin.sh.

#include "krema.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/taskbackend.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"

#include <KAboutData>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QPainter>
#include <QProcess>
#include <QQuickStyle>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QTest>
#include <QtQml>

#include <memory>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

constexpr int kTimeoutMs = 15000;
constexpr auto kControlArg = "--control-window";
constexpr auto kControlAppId = "krema-minimize-control";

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

// A normal application window (xdg toplevel) in a child process.
int runControlWindow(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setDesktopFileName(QLatin1String(kControlAppId));
    class Window : public QRasterWindow
    {
    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter(this).fillRect(QRect(QPoint(), size()), Qt::darkCyan);
        }
    } window;
    window.setTitle(QLatin1String(kControlAppId));
    window.resize(320, 240);
    window.show();
    return application.exec();
}

} // namespace

TEST_CASE("Minimizing a window shows the hidden dock for a moment", "[minimize-reveal]")
{
    QProcess control;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    control.setProcessEnvironment(env);
    control.start(QCoreApplication::applicationFilePath(), {QLatin1String(kControlArg)});
    REQUIRE(control.waitForStarted(kTimeoutMs));
    const auto stopControl = qScopeGuard([&] {
        control.kill();
        control.waitForFinished(kTimeoutMs);
    });

    auto *settings = app().settings.get();
    // 1 = Auto hide
    settings->setVisibilityMode(1);
    settings->setRevealOnMinimize(false);
    krema::MultiDockManager manager(settings, app().model.get(), app().tracker.get());
    manager.initialize();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager.primaryShell();
            return shell && shell->view()->isExposed();
        },
        kTimeoutMs));
    // Looked up every time: the shell is replaced when the output order arrives.
    const auto visibility = [&] {
        return manager.primaryShell()->view()->visibilityController();
    };

    QObject owner;
    const krema::tasks::TasksModel tasks(krema::tasks::Backend::instance().createTasksModel("groupMode: TasksModel.GroupDisabled", {}, &owner));
    const auto controlTask = [&] {
        for (int row = 0; row < tasks.rowCount(); ++row) {
            const QModelIndex task = tasks.index(row);
            // By title: the app id depends on how the test itself was started.
            if (task.data(Qt::DisplayRole).toString().contains(QLatin1String(kControlAppId))) {
                return task;
            }
        }
        return QModelIndex();
    };
    const auto isMinimized = [&] {
        return controlTask().data(krema::tasks::roles().IsMinimized).toBool();
    };
    const auto setMinimized = [&](bool minimized) {
        REQUIRE(isMinimized() != minimized);
        tasks.requestToggleMinimized(controlTask());
        REQUIRE(QTest::qWaitFor(
            [&] {
                return isMinimized() == minimized;
            },
            kTimeoutMs));
    };
    const auto shown = [&] {
        return visibility()->isDockVisible();
    };
    const auto hidden = [&] {
        return !visibility()->isDockVisible();
    };

    REQUIRE(QTest::qWaitFor(
        [&] {
            return controlTask().isValid();
        },
        kTimeoutMs));
    REQUIRE(QTest::qWaitFor(hidden, kTimeoutMs));

    // Off (the default): the dock stays hidden.
    setMinimized(true);
    CHECK_FALSE(QTest::qWaitFor(shown, 700));
    setMinimized(false);

    // On: it comes out at once, and hides again.
    settings->setRevealOnMinimize(true);
    QTest::qWait(300);
    CHECK(hidden());
    setMinimized(true);
    CHECK(QTest::qWaitFor(shown, 250));
    QTest::qWait(700);
    CHECK(shown());
    CHECK(QTest::qWaitFor(hidden, 3000));

    // Restoring the window is no reason to show the dock.
    setMinimized(false);
    CHECK_FALSE(QTest::qWaitFor(shown, 700));

    // Hiding the dock by hand wins over the reveal.
    setMinimized(true);
    REQUIRE(QTest::qWaitFor(shown, 250));
    visibility()->toggleVisibility();
    CHECK(hidden());
    CHECK_FALSE(QTest::qWaitFor(shown, 700));
    setMinimized(false);

    // Switching the setting off ends a running reveal.
    setMinimized(true);
    REQUIRE(QTest::qWaitFor(shown, 250));
    settings->setRevealOnMinimize(false);
    CHECK(QTest::qWaitFor(hidden, 300));
}

int main(int argc, char *argv[])
{
    if (argc > 1 && qstrcmp(argv[1], kControlArg) == 0) {
        return runControlWindow(argc, argv);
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
