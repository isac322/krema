// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The app menu's keyboard focus against a KWin virtual compositor.
// This binary started with --window is another application.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"
#include "fakepointer.h"

#include "config/decorations.h"
#include "krema.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "shell/appmenucontroller.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"

#include <KAboutData>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QQuickStyle>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QStandardPaths>
#include <QTest>
#include <QtQml>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <array>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{
using krema::test::kTimeoutMs;

krema::test::FakePointer *g_input = nullptr;

struct App {
    std::unique_ptr<KremaSettings> settings;
    std::unique_ptr<krema::DockModel> model;
    std::unique_ptr<krema::NotificationTracker> tracker;
    std::unique_ptr<krema::LauncherEntryTracker> launcherEntries;
};

template<typename T>
void registerSingleton(const char *name, T *object)
{
    qmlRegisterSingletonType<T>("com.bhyoo.krema", 1, 0, name, [object](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(object, QQmlEngine::CppOwnership);
        return object;
    });
}

// Mirrors the QML singletons Application::run() registers.
App &app()
{
    static App *instance = [] {
        auto *a = new App;
        a->settings = std::make_unique<KremaSettings>();
        a->settings->load();
        a->settings->setMonitorMode(krema::MultiDockManager::PrimaryOnly);
        a->settings->setAppMenuEnabled(true);
        a->model = std::make_unique<krema::DockModel>();
        a->tracker = std::make_unique<krema::NotificationTracker>();
        a->launcherEntries = std::make_unique<krema::LauncherEntryTracker>();
        registerSingleton("DockModel", a->model.get());
        registerSingleton("DockSettings", a->settings.get());
        krema::registerDecorations(a->settings.get());
        registerSingleton("NotificationTracker", a->tracker.get());
        registerSingleton("LauncherEntryTracker", a->launcherEntries.get());
        return a;
    }();
    return *instance;
}

void installApplication()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications");
    REQUIRE(QDir().mkpath(dir));
    QFile desktop(dir + QStringLiteral("/krema-app-menu-test.desktop"));
    REQUIRE(desktop.open(QIODevice::WriteOnly));
    desktop.write("[Desktop Entry]\nType=Application\nName=Krema App Menu Test\nExec=true\nIcon=application-x-executable\n");
    desktop.close();
    QProcess::execute(QStringLiteral("kbuildsycoca6"), {});
}

/// Whether KWin gave the keyboard to @p window, handled by Qt or not.
bool hasKeyboard(const QWindow *window)
{
    return window->handle() && window->handle()->isActive();
}

/// Reads from KWin until @p condition, like a GUI thread that is too busy to
/// handle the window system events in between.
template<typename Condition>
bool readUntil(QtWaylandClient::QWaylandDisplay *display, Condition condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.hasExpired(kTimeoutMs)) {
            return false;
        }
        display->forceRoundTrip();
    }
    return true;
}

/// Calls @p action once after the first frame of @p watched.
class AfterFirstPaint : public QObject
{
public:
    AfterFirstPaint(QObject *watched, std::function<void()> action)
        : QObject(watched)
        , m_action(std::move(action))
    {
        watched->installEventFilter(this);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Paint) {
            watched->removeEventFilter(this);
            // Queued on the application: the action deletes the menu.
            QMetaObject::invokeMethod(qApp, m_action, Qt::QueuedConnection);
        }
        return false;
    }

private:
    std::function<void()> m_action;
};

/// A dock whose app menu is open and has the keyboard.
class OpenAppMenu
{
public:
    OpenAppMenu()
    {
        installApplication();
        // Else the dock is replaced once the output order is known.
        REQUIRE(QTest::qWaitFor(
            [] {
                return krema::OutputOrderMonitor::instance()->orderReady();
            },
            kTimeoutMs));
        m_manager = std::make_unique<krema::MultiDockManager>(app().settings.get(), app().model.get(), app().tracker.get());
        m_manager->initialize();
        REQUIRE(QTest::qWaitFor(
            [this] {
                auto *shell = m_manager->primaryShell();
                return shell && shell->view()->isExposed();
            },
            kTimeoutMs));
        auto *dock = m_manager->primaryShell()->view();
        menu = dock->engine()->singletonInstance<krema::AppMenuController *>("com.bhyoo.krema", "AppMenu");
        REQUIRE(menu);
        menu->toggle(100);
        REQUIRE(QTest::qWaitFor(
            [this, dock] {
                window = QGuiApplication::focusWindow();
                return menu->isRevealed() && window && window != dock && !menu->mayMissSearch();
            },
            kTimeoutMs));
        QObject::connect(qGuiApp, &QGuiApplication::focusWindowChanged, &m_context, [this](const QWindow *focus) {
            m_focusMoved = m_focusMoved || focus != window;
        });
    }

    /// What Qt will hear of once it handles events again.
    struct Order {
        const char *name;
        bool focusQueued = false; ///< QtWayland has told Qt that the context menu has the focus
        bool deletedLate = false; ///< the closed context menu outlives the wait for the focus
    };

    /// Opens and closes the context menu while Qt handles no events, then runs
    /// @p then. KWin has given the keyboard back to the app menu by then, but
    /// QtWayland did not tell Qt: for Qt, the app menu has never lost it.
    void useContextMenuWhileBusy(const Order &order, const std::function<void()> &then = {})
    {
        QElapsedTimer timer;
        timer.start();
        // On a slow machine, Qt can handle the focus of the context menu before
        // it is closed. Then the order was another one.
        while (!tryContextMenuWhileBusy(order, then)) {
            REQUIRE_FALSE(timer.hasExpired(kTimeoutMs));
        }
    }

    /// The app menu has the focus again, after Qt has heard of the change.
    bool hasFocusBack() const
    {
        return m_focusMoved && QGuiApplication::focusWindow() == window;
    }

    std::string describe() const
    {
        QString text;
        QDebug(&text) << "open:" << menu->isOpen() << "focus moved:" << m_focusMoved << "focus window:" << QGuiApplication::focusWindow()
                      << "app menu:" << window << "has the keyboard:" << hasKeyboard(window);
        return text.toStdString();
    }

    krema::AppMenuController *menu = nullptr;
    QWindow *window = nullptr;

private:
    bool tryContextMenuWhileBusy(const Order &order, const std::function<void()> &then)
    {
        REQUIRE(QTest::qWaitFor(
            [this] {
                return QGuiApplication::focusWindow() == window;
            },
            kTimeoutMs));
        menu->showContextMenu(0, 50, 50);
        auto *contextMenu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        REQUIRE(contextMenu);
        if (order.deletedLate) {
            contextMenu->setAttribute(Qt::WA_DeleteOnClose, false);
            m_closedMenu.reset(contextMenu);
        }
        bool done = false;
        bool read = false;
        bool inOrder = false;
        new AfterFirstPaint(contextMenu, [&] {
            auto *display = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle())->display();
            read = readUntil(display, [&] {
                return hasKeyboard(contextMenu->windowHandle());
            });
            // QtWayland tells Qt after one more answer of KWin.
            if (order.focusQueued) {
                display->forceRoundTrip();
                display->forceRoundTrip();
            }
            contextMenu->close();
            read = read && readUntil(display, [&] {
                       return hasKeyboard(window);
                   });
            display->forceRoundTrip();
            display->forceRoundTrip();
            inOrder = QGuiApplication::focusWindow() == window;
            m_focusMoved = false;
            if (inOrder && then) {
                then();
            }
            done = true;
        });
        REQUIRE(QTest::qWaitFor(
            [&] {
                return done;
            },
            kTimeoutMs));
        REQUIRE(read);
        return inOrder;
    }

    std::unique_ptr<krema::MultiDockManager> m_manager;
    std::unique_ptr<QMenu> m_closedMenu;
    bool m_focusMoved = false;
    QObject m_context;
};

constexpr std::array kOrders{
    OpenAppMenu::Order{.name = "Qt hears only that the focus is gone"},
    OpenAppMenu::Order{.name = "Qt hears only of the context menu", .focusQueued = true},
    OpenAppMenu::Order{.name = "Qt hears only of the context menu, which still exists", .focusQueued = true, .deletedLate = true},
};
} // namespace

TEST_CASE("The app menu keeps the keyboard when its context menu closes before Qt handled the focus", "[app-menu]")
{
    const auto order = GENERATE(from_range(kOrders));
    INFO(order.name);
    OpenAppMenu open;
    open.useContextMenuWhileBusy(order);

    // Qt now hears that the focus moved. The menu gets it back, or closes.
    const bool settled = QTest::qWaitFor(
        [&] {
            return !open.menu->isOpen() || open.hasFocusBack();
        },
        kTimeoutMs);
    INFO(open.describe());
    CHECK(settled);
    CHECK(open.menu->isOpen());
}

TEST_CASE("The app menu closes for another window although Qt missed that it had the keyboard", "[app-menu]")
{
    const auto order = GENERATE(from_range(kOrders));
    INFO(order.name);
    QProcess other;
    const auto quit = qScopeGuard([&other] {
        other.kill();
        other.waitForFinished();
    });
    other.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--window")});
    REQUIRE(QTest::qWaitFor(
        [&other] {
            return other.bytesAvailable() > 0;
        },
        kTimeoutMs));

    OpenAppMenu open;
    open.useContextMenuWhileBusy(order, [&open] {
        // The other window fills the screen; the menu is at the bottom left.
        const QRect screen = open.window->screen()->geometry();
        g_input->moveTo(screen.topRight() + QPoint(-20, 100));
        g_input->click();
    });
    CHECK(QTest::qWaitFor(
        [&] {
            return !open.menu->isOpen();
        },
        kTimeoutMs));
}

/// A maximized window that writes a line once it is on the screen.
int runOtherWindow(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    struct Window : QRasterWindow {
        void exposeEvent(QExposeEvent *event) override
        {
            QRasterWindow::exposeEvent(event);
            if (isExposed()) {
                puts("exposed");
                fflush(stdout);
            }
        }
    } window;
    window.showMaximized();
    return QGuiApplication::exec();
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();
    if (argc > 1 && qstrcmp(argv[1], "--window") == 0) {
        return runOtherWindow(argc, argv);
    }
    // The seat has a keyboard only while there is a device. Before the
    // application, which looks for one when it connects.
    krema::test::FakePointer input("krema_app_menu_tests", "keyboard focus and clicks");
    g_input = &input;
    // Without QT_WAYLAND_SHELL_INTEGRATION, as in Krema once the docks exist:
    // the context menu has to be an xdg popup.
    QApplication application(argc, argv);
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();
    return Catch::Session().run(argc, argv);
}
