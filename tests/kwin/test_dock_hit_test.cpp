// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Pointer hit testing of dock icons on every screen edge.
//
// main.qml maps the pointer to (primary = along the dock, secondary = depth)
// and updateHoveredItem() picks the icon whose zoomed bounds contain it. The
// secondary-axis bounds used to be hard-coded for a bottom dock, so on left
// and right docks only the first icon could be hovered or clicked, and on a
// top dock the zoomed part of an icon did not react.
//
// Drives the real MultiDockManager against a KWin virtual compositor and
// feeds synthetic pointer events into the dock window, so the whole QML path
// (MouseArea -> updateHoveredItem -> onClicked -> DockActions) is exercised.
//
// Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY, a private
// session bus and throwaway XDG directories.

#include "fakepointer.h"
#include "krema.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"

#include <KAboutData>
#include <LayerShellQt/Window>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMouseEvent>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QThread>
#include <QtQml>

#include <algorithm>
#include <memory>
#include <utility>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

using Edge = krema::DockPlatform::Edge;

constexpr int kTimeoutMs = 15000;
constexpr int kLauncherCount = 5;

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

QString launcherName(int i)
{
    return QStringLiteral("Krema Hit %1").arg(QChar(u'A' + i));
}

// Pins kLauncherCount launchers whose activation is harmless and observable
// only through DockActions::taskLaunching.
void pinLaunchers()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications");
    REQUIRE(QDir().mkpath(dir));
    QStringList urls;
    for (int i = 0; i < kLauncherCount; ++i) {
        QFile desktop(dir + QStringLiteral("/krema-hit-%1.desktop").arg(i));
        REQUIRE(desktop.open(QIODevice::WriteOnly | QIODevice::Truncate));
        desktop.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=true\nStartupNotify=false\nIcon=utilities-terminal\n")
                          .arg(launcherName(i))
                          .toUtf8());
        desktop.close();
        urls.append(QUrl::fromLocalFile(desktop.fileName()).toString());
    }
    QProcess::execute(QStringLiteral("kbuildsycoca6"), {});
    app().settings->setPinnedLaunchers(urls);
    app().model->setPinnedLaunchers(urls);
}

void collectDelegates(QQuickItem *item, QList<QQuickItem *> &out)
{
    for (auto *child : item->childItems()) {
        if (child->property("itemCenterX").isValid() && child->property("displayName").isValid()) {
            out.append(child);
        }
        collectDelegates(child, out);
    }
}

// Dock icon delegates in dock order (along the primary axis).
QList<QQuickItem *> delegates(krema::DockView *view)
{
    QList<QQuickItem *> items;
    if (view->rootObject()) {
        collectDelegates(view->rootObject(), items);
    }
    std::sort(items.begin(), items.end(), [](QQuickItem *a, QQuickItem *b) {
        return a->property("itemCenterX").toReal() < b->property("itemCenterX").toReal();
    });
    return items;
}

// Unscaled icon rectangle in window coordinates (the Scale transform is
// applied on top of the item's own geometry, so map the parent's rect).
QRectF baseRect(QQuickItem *item)
{
    return item->parentItem()->mapRectToScene(QRectF(item->position(), item->size()));
}

// A point inside the zoomed icon but outside its unscaled rect: past the
// icon's inner side (away from the screen edge), where the zoom grows.
QPointF zoomedExtensionPoint(const QRectF &r, Edge edge, qreal scale)
{
    const QPointF c = r.center();
    switch (edge) {
    case Edge::Top:
        return {c.x(), r.bottom() + r.height() * (scale - 1.0) / 2.0};
    case Edge::Bottom:
        return {c.x(), r.top() - r.height() * (scale - 1.0) / 2.0};
    case Edge::Left:
        return {r.right() + r.width() * (scale - 1.0) / 2.0, c.y()};
    case Edge::Right:
        return {r.left() - r.width() * (scale - 1.0) / 2.0, c.y()};
    }
    return c;
}

const char *edgeName(Edge edge)
{
    switch (edge) {
    case Edge::Top:
        return "top";
    case Edge::Bottom:
        return "bottom";
    case Edge::Left:
        return "left";
    case Edge::Right:
        return "right";
    }
    return "?";
}

/// A dock with all launchers laid out and at rest.
std::unique_ptr<krema::MultiDockManager> settledDock()
{
    // Like Application::run(): create shells only once the Plasma output
    // order is known, otherwise the shell is recreated underneath the test.
    REQUIRE(QTest::qWaitFor(
        [] {
            return krema::OutputOrderMonitor::instance()->orderReady();
        },
        kTimeoutMs));
    auto manager = std::make_unique<krema::MultiDockManager>(app().settings.get(), app().model.get(), app().tracker.get());
    manager->initialize();
    auto *shell = manager->primaryShell();
    REQUIRE(shell);
    auto *view = shell->view();
    REQUIRE(QTest::qWaitForWindowExposed(view, kTimeoutMs));
    REQUIRE(manager->primaryShell() == shell);

    // Wait until all launchers are laid out and the slide-in and add/move
    // transitions have settled (geometry unchanged for 500 ms).
    QList<QRectF> previous;
    QElapsedTimer unchanged;
    unchanged.start();
    REQUIRE(QTest::qWaitFor(
        [&] {
            const auto items = delegates(view);
            QList<QRectF> now;
            for (auto *item : items) {
                now.append(baseRect(item));
            }
            if (items.size() != kLauncherCount || now != previous) {
                previous = now;
                unchanged.restart();
                return false;
            }
            return unchanged.elapsed() >= 500;
        },
        kTimeoutMs));
    return manager;
}

void runEdge(Edge edge)
{
    INFO("edge " << edgeName(edge));
    pinLaunchers();
    app().settings->setEdge(static_cast<int>(edge));
    const auto restore = qScopeGuard([] {
        app().settings->setEdge(static_cast<int>(Edge::Bottom));
    });

    const auto manager = settledDock();
    auto *shell = manager->primaryShell();
    auto *view = shell->view();

    const qreal maxZoom = app().settings->maxZoomFactor();
    REQUIRE(maxZoom > 1.2);

    QSignalSpy launching(shell->actions(), &krema::DockActions::taskLaunching);
    QObject *root = view->rootObject();

    for (int i : {0, kLauncherCount / 2, kLauncherCount - 1}) {
        INFO("icon " << i);
        auto items = delegates(view);
        REQUIRE(items.size() == kLauncherCount);
        QQuickItem *icon = items.at(i);
        REQUIRE(icon->property("displayName").toString() == launcherName(i));
        const QRectF r = baseRect(icon);

        // hoveredIndex once it equals i, or its value after a short wait.
        auto hoveredAfterWait = [&] {
            // Timing out is fine: the caller checks the returned value.
            (void)QTest::qWaitFor(
                [&] {
                    return root->property("hoveredIndex").toInt() == i;
                },
                2000);
            return root->property("hoveredIndex").toInt();
        };

        // Icon center selects the icon.
        QTest::mouseMove(view, r.center().toPoint());
        const int centerHovered = hoveredAfterWait();
        qInfo("HIT edge=%s icon=%d where=center at=(%d,%d) hovered=%d", edgeName(edge), i, r.center().toPoint().x(), r.center().toPoint().y(), centerHovered);
        CHECK(centerHovered == i);

        // Let the zoom grow, then hover the zoomed part of the icon.
        CHECK(QTest::qWaitFor(
            [&] {
                return icon->property("currentScale").toReal() > maxZoom - 0.05;
            },
            2000));
        const QPoint ext = zoomedExtensionPoint(r, edge, maxZoom).toPoint();
        QTest::mouseMove(view, ext);
        const int extHovered = hoveredAfterWait();
        qInfo("HIT edge=%s icon=%d where=zoomed at=(%d,%d) scale=%.2f hovered=%d",
              edgeName(edge),
              i,
              ext.x(),
              ext.y(),
              icon->property("currentScale").toReal(),
              extHovered);
        CHECK(extHovered == i);

        // Clicking there activates exactly this launcher.
        launching.clear();
        QTest::mouseClick(view, Qt::LeftButton, {}, ext);
        (void)QTest::qWaitFor(
            [&] {
                return !launching.isEmpty();
            },
            2000);
        const int activated = launching.isEmpty() ? -1 : launching.first().first().toInt();
        qInfo("HIT edge=%s icon=%d where=click at=(%d,%d) activated=%d", edgeName(edge), i, ext.x(), ext.y(), activated);
        CHECK(activated == i);

        // Along the dock an icon is claimed only up to half its scaled
        // along-dock extent, widened by 25% hysteresis for the hovered one
        // (updateHoveredItem). One pixel past that boundary the point is
        // inside the next icon's rect, or past the last icon on the dock.
        // On vertical docks that extent is item.height, not item.width.
        const bool vertical = (edge == Edge::Left || edge == Edge::Right);
        const qreal depthPos = vertical ? r.center().x() : r.center().y();
        QQuickItem *next = i + 1 < items.size() ? items.at(i + 1) : nullptr;
        const qreal extent = vertical ? icon->height() : icon->width();
        const qreal scale = icon->property("currentScale").toReal();
        const qreal centerPos = vertical ? r.center().y() : r.center().x();
        const qreal alongPos = centerPos + extent * scale / 2.0 * 1.25 + 1.0;
        const QPoint along =
            vertical ? QPoint(static_cast<int>(depthPos), static_cast<int>(alongPos)) : QPoint(static_cast<int>(alongPos), static_cast<int>(depthPos));
        const int neighborIndex = next ? i + 1 : -1;
        QTest::mouseMove(view, along);
        (void)QTest::qWaitFor(
            [&] {
                return root->property("hoveredIndex").toInt() != i;
            },
            2000);
        const int alongHovered = root->property("hoveredIndex").toInt();
        qInfo("HIT edge=%s icon=%d where=along-dock at=(%d,%d) hovered=%d expect=%d", edgeName(edge), i, along.x(), along.y(), alongHovered, neighborIndex);
        CHECK(alongHovered == neighborIndex);
    }
}

/// Real input through KWin. A context menu that no real input has opened is
/// dismissed at once.
krema::test::FakePointer *g_pointer = nullptr;

/// The popup of the app menu; it exists once the menu was opened.
QQuickView *appMenuView()
{
    const auto windows = QGuiApplication::topLevelWindows();
    for (auto *window : windows) {
        auto *view = qobject_cast<QQuickView *>(window);
        if (view && view->source().fileName() == QLatin1String("AppMenuPopup.qml")) {
            return view;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("Hovering and clicking selects the icon under the pointer on every edge", "[hit-test]")
{
    SECTION("bottom")
    {
        runEdge(Edge::Bottom);
    }
    SECTION("top")
    {
        runEdge(Edge::Top);
    }
    SECTION("left")
    {
        runEdge(Edge::Left);
    }
    SECTION("right")
    {
        runEdge(Edge::Right);
    }
}

TEST_CASE("A dock that is about to hide does not react to clicks", "[hit-test]")
{
    pinLaunchers();
    const auto manager = settledDock();
    auto *shell = manager->primaryShell();
    auto *view = shell->view();
    const QPointF position = baseRect(delegates(view).first()).center();
    // A move to where the pointer already is sends no event, in the next test
    // case either.
    const auto movePointerAway = [view] {
        QTest::mouseMove(view, QPoint(1, 1));
    };
    movePointerAway();
    const auto leave = qScopeGuard(movePointerAway);
    QTest::mouseMove(view, position.toPoint());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->rootObject()->property("hoveredIndex").toInt() == 0;
        },
        kTimeoutMs));

    // Sent directly: QTest would run the event loop, and with it the hide.
    const auto send = [&](QEvent::Type type) {
        const auto buttons = type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton;
        QMouseEvent event(type, position, view->mapToGlobal(position), Qt::LeftButton, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &event);
    };
    QSignalSpy launching(shell->actions(), &krema::DockActions::taskLaunching);

    SECTION("a click after the request")
    {
        view->setShown(false);
        REQUIRE(view->isVisible());
        send(QEvent::MouseButtonPress);
        send(QEvent::MouseButtonRelease);
        CHECK(launching.isEmpty());
    }
    SECTION("a click that began before the request")
    {
        send(QEvent::MouseButtonPress);
        view->setShown(false);
        REQUIRE(view->isVisible());
        send(QEvent::MouseButtonRelease);
        CHECK(launching.isEmpty());
    }

    // Shown again before the hide came through, it works as before.
    view->setShown(true);
    QTest::qWait(100);
    REQUIRE(view->isVisible());
    CHECK(launching.isEmpty());
    QTest::mouseClick(view, Qt::LeftButton, {}, position.toPoint());
    CHECK(QTest::qWaitFor(
        [&] {
            return launching.size() == 1;
        },
        2000));
}

TEST_CASE("The app menu stays open when it is toggled right after it was mapped again", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    app().settings->setAppMenuEnabled(true);
    const auto restore = qScopeGuard([] {
        app().settings->setAppMenuEnabled(false);
    });
    auto *shell = manager->primaryShell();
    QTest::qWait(500); // the button moves in
    shell->toggleAppMenu();
    auto *menu = appMenuView();
    REQUIRE(menu);

    // Open it again as soon as it is hidden, while the focus events of its last
    // surface are still on their way. Close and open it once more at the moment
    // it is mapped: nothing Qt has yet to report may count as a focus loss.
    bool armed = false;
    QObject::connect(menu, &QWindow::visibleChanged, shell, [&](bool visible) {
        if (!armed) {
            return;
        }
        if (visible) {
            armed = false;
            shell->toggleAppMenu();
            shell->toggleAppMenu();
        } else {
            QMetaObject::invokeMethod(shell, &krema::DockShell::toggleAppMenu, Qt::QueuedConnection);
        }
    });
    for (int i = 0; i < 20; ++i) {
        INFO("cycle " << i);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return menu->isActive();
            },
            kTimeoutMs));
        armed = true;
        shell->toggleAppMenu();
        REQUIRE(QTest::qWaitFor(
            [&] {
                return !armed;
            },
            kTimeoutMs));
        QTest::qWait(300); // longer than the closing animation
        REQUIRE(menu->isVisible());
    }
}

TEST_CASE("The app menu stays open after its context menu was used", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    app().settings->setAppMenuEnabled(true);
    const auto restore = qScopeGuard([] {
        app().settings->setAppMenuEnabled(false);
    });
    auto *shell = manager->primaryShell();
    QTest::qWait(500); // the button moves in
    shell->toggleAppMenu();
    auto *menu = appMenuView();
    REQUIRE(menu);

    REQUIRE(QTest::qWaitFor(
        [&] {
            return menu->isActive() && menu->activeFocusItem();
        },
        kTimeoutMs));
    QTest::qWait(300); // the opening animation
    // Click into the search field. The menu is anchored to the bottom left.
    const QMargins margins = LayerShellQt::Window::get(menu)->margins();
    const QRect screen = menu->screen()->geometry();
    const QPoint origin(screen.left() + margins.left(), screen.bottom() + 1 - margins.bottom() - menu->height());
    const auto *field = menu->activeFocusItem();
    REQUIRE(g_pointer->isValid());
    g_pointer->moveTo(origin + field->mapToScene(field->boundingRect().center()).toPoint());
    g_pointer->click();
    QTest::qWait(100);
    REQUIRE(menu->isVisible());

    // The chosen action runs before the focus can come back. On a slow machine
    // it takes long.
    QObject::connect(shell->contextMenu(), &krema::DockContextMenu::openChanged, menu, [shell]() {
        if (!shell->contextMenu()->isOpen()) {
            QThread::msleep(300);
        }
    });
    const auto isSearching = [menu] {
        return menu->rootObject()->property("searching").toBool();
    };
    for (int i = 0; i < 4; ++i) {
        INFO("round " << i);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return menu->isActive();
            },
            kTimeoutMs));
        for (const char key : {'k', 'r', 'e', 'm', 'a'}) {
            QTest::keyClick(menu, key);
        }
        REQUIRE(QTest::qWaitFor(isSearching, kTimeoutMs));
        QTest::keyClick(menu, Qt::Key_Menu);
        // Once it has the focus, the app menu can only get it back from KWin.
        REQUIRE(QTest::qWaitFor(
            [] {
                const auto *popup = QApplication::activePopupWidget();
                return popup && popup->windowHandle() == QGuiApplication::focusWindow();
            },
            kTimeoutMs));
        // The last entry pins or unpins the application.
        QTest::keyClick(QApplication::activePopupWidget(), Qt::Key_Up);
        QTest::keyClick(QApplication::activePopupWidget(), Qt::Key_Return);
        CHECK_FALSE(shell->contextMenu()->isOpen());
        QTest::qWait(500);
        REQUIRE(menu->isVisible());
        REQUIRE(menu->isActive());

        // The menu still takes keys: one Escape clears the search, no more.
        QTest::keyClick(menu, Qt::Key_Escape);
        CHECK(QTest::qWaitFor(
            [&] {
                return !isSearching();
            },
            2000));
        QTest::qWait(300);
        REQUIRE(menu->isVisible());
    }
}

TEST_CASE("A right click on the app menu button replaces the app menu by the dock's menu", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    app().settings->setAppMenuEnabled(true);
    const auto restore = qScopeGuard([] {
        app().settings->setAppMenuEnabled(false);
    });
    auto *shell = manager->primaryShell();
    auto *view = shell->view();
    QTest::qWait(500); // the button moves in
    const auto *button = view->rootObject()->property("appMenuButton").value<QQuickItem *>();
    REQUIRE(button);
    // The dock surface spans the bottom edge of the screen.
    const QRect screen = view->screen()->geometry();
    const QPoint origin(screen.left(), screen.bottom() + 1 - view->height());
    REQUIRE(g_pointer->isValid());
    g_pointer->moveTo(origin + button->mapToScene(button->boundingRect().center()).toPoint());
    const auto leave = qScopeGuard([&] {
        g_pointer->moveTo(screen.topLeft());
    });

    // The press closes the app menu, the release opens the dock's menu. Release
    // at the moment the app menu goes off the screen and its focus with it.
    bool pressed = false;
    QQuickView *menu = nullptr;
    for (int i = 0; i < 5; ++i) {
        INFO("round " << i);
        shell->toggleAppMenu();
        if (!menu) {
            menu = appMenuView();
            REQUIRE(menu);
            QObject::connect(menu, &QWindow::visibleChanged, shell, [&pressed](bool visible) {
                if (!visible && std::exchange(pressed, false)) {
                    g_pointer->release(krema::test::kBtnRight);
                }
            });
        }
        REQUIRE(QTest::qWaitFor(
            [&] {
                return menu->isActive();
            },
            kTimeoutMs));
        QTest::qWait(300); // the opening animation
        pressed = true;
        g_pointer->press(krema::test::kBtnRight);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return !pressed;
            },
            kTimeoutMs));
        QTest::qWait(500);
        auto *popup = QApplication::activePopupWidget();
        REQUIRE(popup);
        CHECK(popup->isVisible());
        CHECK(shell->contextMenu()->isOpen());
        popup->close();
        CHECK_FALSE(shell->contextMenu()->isOpen());
        QTest::qWait(200);
    }
}

int main(int argc, char *argv[])
{
    // Before the application, which looks for a pointer when it connects.
    krema::test::FakePointer pointer("krema tests", "real clicks");
    g_pointer = &pointer;

    QApplication application(argc, argv);
    // Opt into the layer-shell platform plugin, like Application::run(). Set any
    // earlier, it makes context menus layer surfaces as well. KWin activates
    // those, and nothing gets the focus back when they close.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();

    return Catch::Session().run(argc, argv);
}
