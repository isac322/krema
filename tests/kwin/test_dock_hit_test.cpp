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

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "config/decorations.h"
#include "fakepointer.h"
#include "krema.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/taskbackend.h"
#include "platform/waylanddockplatform.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"

#include <KAboutData>
#include <LayerShellQt/Window>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QAbstractEventDispatcher>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMenu>
#include <QMouseEvent>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QtQml>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <utility>

#include <linux/input-event-codes.h>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

using Edge = krema::DockPlatform::Edge;

using krema::test::kTimeoutMs;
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
                kTimeoutMs);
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
            kTimeoutMs));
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
            kTimeoutMs);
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
            kTimeoutMs);
        const int alongHovered = root->property("hoveredIndex").toInt();
        qInfo("HIT edge=%s icon=%d where=along-dock at=(%d,%d) hovered=%d expect=%d", edgeName(edge), i, along.x(), along.y(), alongHovered, neighborIndex);
        CHECK(alongHovered == neighborIndex);
    }
}

/// Real input through KWin. A context menu that no real input has opened is
/// dismissed at once.
krema::test::FakePointer *g_pointer = nullptr;

/// The popup of the app menu; it exists once the menu was opened.
QQuickItem *findItem(QQuickItem *root, const std::function<bool(const QQuickItem *)> &matches)
{
    if (matches(root)) {
        return root;
    }
    const auto children = root->childItems();
    for (auto *child : children) {
        if (auto *found = findItem(child, matches)) {
            return found;
        }
    }
    return nullptr;
}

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
            // On a busy machine Qt takes a window for hidden while KWin is late
            // with a frame, and one that is not exposed hides at once.
            return view->rootObject()->property("hoveredIndex").toInt() == 0 && view->isExposed();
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
        kTimeoutMs));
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
    // It moves the text cursor. On a busy machine it can come so late that it
    // would do so between the letters typed below.
    struct : QObject {
        bool released = false;
        bool eventFilter(QObject *, QEvent *event) override
        {
            released = released || event->type() == QEvent::MouseButtonRelease;
            return false;
        }
    } click;
    menu->installEventFilter(&click);
    g_pointer->click();
    REQUIRE(QTest::qWaitFor(
        [&click] {
            return click.released;
        },
        kTimeoutMs));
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
        REQUIRE(QTest::qWaitFor(
            [&] {
                return menu->isActive();
            },
            kTimeoutMs));
        REQUIRE(menu->isVisible());

        // The menu still takes keys: one Escape clears the search, no more.
        QTest::keyClick(menu, Qt::Key_Escape);
        CHECK(QTest::qWaitFor(
            [&] {
                return !isSearching();
            },
            kTimeoutMs));
        QTest::qWait(300);
        REQUIRE(menu->isVisible());
    }
}

namespace
{

// A dock whose context menu is requested at the moment the app menu goes off
// the screen and its focus with it: the press closes the app menu, and the
// release asks for the menu. It has to wait then for the focus loss to arrive.
class MenuDuringFocusLoss : public QObject
{
public:
    explicit MenuDuringFocusLoss(krema::DockShell *shell)
        : m_shell(shell)
    {
        qApp->installEventFilter(this);
        app().settings->setAppMenuEnabled(true);
        QTest::qWait(500); // the button moves in
        REQUIRE(g_pointer->isValid());
        auto *contextMenu = m_shell->contextMenu();
        QObject::connect(contextMenu, &krema::DockContextMenu::openChanged, this, [this, contextMenu] {
            states.append(contextMenu->isOpen());
            const auto *focus = QGuiApplication::focusWindow();
            if (!contextMenu->isOpen() || !m_armed || !focus || focus->isVisible()) {
                return;
            }
            m_armed = false;
            QMetaObject::invokeMethod(
                this,
                [this, contextMenu] {
                    waited = contextMenu->isOpen() && !QApplication::activePopupWidget();
                    if (waited && m_whileWaiting) {
                        m_racing = true;
                        m_whileWaiting();
                    }
                },
                Qt::QueuedConnection);
        });
    }

    ~MenuDuringFocusLoss() override
    {
        if (auto *popup = QApplication::activePopupWidget()) {
            popup->close();
        }
        g_pointer->moveTo(m_shell->view()->screen()->geometry().topLeft());
        app().settings->setAppMenuEnabled(false);
    }

    // Right-clicks @p position of the dock and runs @p whileWaiting before the
    // menu is shown.
    void request(const QPoint &position, const std::function<void()> &whileWaiting = {})
    {
        m_shell->toggleAppMenu();
        if (!m_appMenu) {
            m_appMenu = appMenuView();
            REQUIRE(m_appMenu);
            QObject::connect(m_appMenu, &QWindow::visibleChanged, this, [this](bool visible) {
                if (!visible && std::exchange(m_pressed, false)) {
                    g_pointer->release(krema::test::kBtnRight);
                }
            });
        }
        REQUIRE(QTest::qWaitFor(
            [&] {
                return m_appMenu->isActive();
            },
            kTimeoutMs));
        QTest::qWait(300); // the opening animation
        states.clear();
        shownMenus.clear();
        waited = false;
        m_racing = false;
        m_whileWaiting = whileWaiting;
        m_armed = true;
        g_pointer->moveTo(onScreen(m_shell, position));
        QTest::qWait(100);
        m_pressed = true;
        g_pointer->press(krema::test::kBtnRight);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return !m_pressed;
            },
            kTimeoutMs));
        // Until the menu is shown or dropped, and what follows from that.
        REQUIRE(QTest::qWaitFor(
            [&] {
                return !states.isEmpty() && (QApplication::activePopupWidget() || !m_shell->contextMenu()->isOpen());
            },
            kTimeoutMs));
        QTest::qWait(500);
        m_armed = false;
        REQUIRE(waited); // else the focus loss came first, and nothing was tested
    }

    // request() with a real press while the menu waits. The press takes its way
    // through KWin, and on a busy machine the menu can be shown before it
    // arrives. Nothing was left to cancel then, so ask again. A menu shown
    // after the press has arrived is what the callers check for.
    void requestAndPress(const QPoint &position, const std::function<void()> &press)
    {
        repeatUntilInTime([&] {
            request(position, press);
        });
    }

    // Runs @p attempt, which calls request(), again as long as the menu was
    // shown before the dock knew of what should cancel it: before the press
    // arrived or, if given, @p known returned true.
    void repeatUntilInTime(const std::function<void()> &attempt, const std::function<bool()> &known = {})
    {
        m_known = known;
        for (int i = 0; i < 20; ++i) {
            m_shownTooEarly = false;
            attempt();
            if (!m_shownTooEarly) {
                return;
            }
            if (auto *popup = QApplication::activePopupWidget()) {
                popup->close();
            }
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return !m_shell->contextMenu()->isOpen() && !m_appMenu->isVisible();
                },
                kTimeoutMs));
        }
        FAIL("the menu was always shown before the dock knew of what should cancel it");
    }

    // The dock surface spans the bottom edge of its screen.
    static QPoint onScreen(krema::DockShell *shell, const QPoint &position)
    {
        const QRect screen = shell->view()->screen()->geometry();
        return QPoint(screen.left(), screen.bottom() + 1 - shell->view()->height()) + position;
    }

    static QPoint icon(krema::DockShell *shell, int index)
    {
        const auto items = delegates(shell->view()); // the app menu button is one, too
        const auto item = std::ranges::find_if(items, [index](const QQuickItem *candidate) {
            return candidate->property("index").isValid() && candidate->property("index").toInt() == index;
        });
        REQUIRE(item != items.end());
        return baseRect(*item).center().toPoint();
    }

    QPoint button() const
    {
        const auto *item = m_shell->view()->rootObject()->property("appMenuButton").value<QQuickItem *>();
        REQUIRE(item);
        return item->mapToScene(item->boundingRect().center()).toPoint();
    }

    // The request was dropped: nothing shows, and nothing is held any more.
    void checkCancelled() const
    {
        CHECK(shownMenus.isEmpty());
        CHECK(states == QList<bool>{true, false});
        CHECK_FALSE(m_shell->contextMenu()->isOpen());
    }

    // Also sees a menu that closes again at once.
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (const auto *menu = qobject_cast<QMenu *>(watched); menu && event->type() == QEvent::Show) {
            shownMenus.append(menu->actions().constFirst()->text());
            m_shownTooEarly = m_shownTooEarly || (m_racing && !(m_known && m_known()));
            m_racing = false;
        } else if (event->type() == QEvent::MouseButtonPress && watched->isWindowType()) {
            m_racing = false;
        }
        return false;
    }

    QList<bool> states; // what openChanged() told since the request
    QStringList shownMenus; // their first entries
    bool waited = false;

private:
    krema::DockShell *m_shell;
    QQuickView *m_appMenu = nullptr;
    std::function<void()> m_whileWaiting;
    bool m_armed = false;
    bool m_pressed = false;
    std::function<bool()> m_known;
    bool m_racing = false; // what should cancel the menu is on its way
    bool m_shownTooEarly = false;
};

} // namespace

TEST_CASE("A right click on the app menu button replaces the app menu by the dock's menu", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    auto *shell = manager->primaryShell();
    MenuDuringFocusLoss menu(shell);
    for (int i = 0; i < 5; ++i) {
        INFO("round " << i);
        menu.request(menu.button());
        auto *popup = QApplication::activePopupWidget();
        REQUIRE(popup);
        CHECK(popup->isVisible());
        CHECK(shell->contextMenu()->isOpen());
        popup->close();
        CHECK(menu.states == QList<bool>{true, false});
        QTest::qWait(200);
    }
}

TEST_CASE("A press cancels a context menu that is not shown yet", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    auto *shell = manager->primaryShell();
    MenuDuringFocusLoss menu(shell);
    constexpr int kOther = kLauncherCount - 1;

    SECTION("a left click activates the item under the pointer")
    {
        QSignalSpy launching(shell->actions(), &krema::DockActions::taskLaunching);
        const QPoint other = menu.onScreen(shell, menu.icon(shell, kOther));
        menu.requestAndPress(menu.icon(shell, 0), [other, &launching] {
            launching.clear();
            g_pointer->moveTo(other);
            g_pointer->click();
        });
        menu.checkCancelled();
        CHECK_FALSE(shell->view()->visibilityController()->isInteracting());
        REQUIRE(QTest::qWaitFor(
            [&] {
                return !launching.isEmpty();
            },
            kTimeoutMs));
        REQUIRE(launching.size() == 1);
        CHECK(launching.first().first().toInt() == kOther);
    }
    SECTION("a right click opens only the menu of the item under the pointer")
    {
        const QPoint other = menu.onScreen(shell, menu.icon(shell, kOther));
        menu.requestAndPress(menu.icon(shell, 0), [other] {
            g_pointer->moveTo(other);
            g_pointer->press(krema::test::kBtnRight);
            g_pointer->release(krema::test::kBtnRight);
        });
        // A busy machine shows the second menu later than request() waits.
        CHECK(QTest::qWaitFor(
            [&] {
                return menu.states.size() >= 3 && QApplication::activePopupWidget();
            },
            kTimeoutMs));
        CHECK(menu.shownMenus == QStringList{launcherName(kOther)});
        CHECK(menu.states == QList<bool>{true, false, true});
        CHECK(QApplication::activePopupWidget());
    }
    SECTION("the global shortcut of the app menu")
    {
        menu.request(menu.icon(shell, 0), [shell] {
            shell->toggleAppMenu();
        });
        menu.checkCancelled();
        CHECK(appMenuView()->isVisible());
        shell->toggleAppMenu();
    }
}

TEST_CASE("A press on the dock of another screen cancels a context menu that is not shown yet", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    manager->setMonitorMode(krema::MultiDockManager::AllScreens);
    REQUIRE(manager->shells().size() == 2);
    auto *shell = manager->primaryShell();
    auto *second = manager->shells().constFirst() == shell ? manager->shells().constLast() : manager->shells().constFirst();
    REQUIRE(QTest::qWaitForWindowExposed(second->view(), kTimeoutMs));
    QTest::qWait(1000); // the icons move in
    MenuDuringFocusLoss menu(shell);
    constexpr int kOther = kLauncherCount - 1;
    QSignalSpy launching(second->actions(), &krema::DockActions::taskLaunching);
    const QPoint other = menu.onScreen(second, menu.icon(second, kOther));
    menu.requestAndPress(menu.icon(shell, 0), [other, &launching] {
        launching.clear();
        g_pointer->moveTo(other);
        g_pointer->click();
    });
    menu.checkCancelled();
    CHECK_FALSE(shell->view()->visibilityController()->isInteracting());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !launching.isEmpty();
        },
        kTimeoutMs));
    REQUIRE(launching.size() == 1);
    CHECK(launching.first().first().toInt() == kOther);
}

// The dock takes the keyboard for a drag, so that Escape can cancel it. In a busy
// dock the next drag starts before KWin has given the focus back after the last.
TEST_CASE("The icon under the pointer stays while a window is minimized into the dock", "[hit-test]")
{
    pinLaunchers();
    int count = kLauncherCount;
    Edge edge = Edge::Bottom;
    SECTION("among others")
    {
    }
    // Its panel has the smallest length and moves to one side.
    SECTION("the only one")
    {
        count = 1;
    }
    SECTION("the only one, on a side")
    {
        count = 1;
        edge = Edge::Left;
    }
    app().settings->setEdge(static_cast<int>(edge));
    app().model->setMinimizedWindowsShown(true);
    REQUIRE(g_pointer->isValid());
    const QRect screen = QGuiApplication::primaryScreen()->geometry();
    g_pointer->moveTo(screen.center());
    QProcess process;
    const auto cleanUp = qScopeGuard([&] {
        process.kill();
        process.waitForFinished();
        // A dock keeps the empty place of a window that goes away under the
        // pointer, so the next dock must not see this one any more.
        (void)QTest::qWaitFor(
            [] {
                return app().model->windowIds(0).isEmpty();
            },
            kTimeoutMs);
        app().model->setMinimizedWindowsShown(false);
        app().settings->setEdge(static_cast<int>(Edge::Bottom));
    });
    const auto manager = settledDock();
    auto *view = manager->primaryShell()->view();

    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    process.setProcessEnvironment(env);
    process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--window")});
    krema::tasks::TasksModel tasks(app().model->tasksModel());
    REQUIRE(QTest::qWaitFor(
        [&tasks] {
            return tasks.activeTask().isValid();
        },
        kTimeoutMs));
    if (count == 1) {
        app().model->setPinnedLaunchers({});
    }

    // Nothing has moved for longer than the dock takes to look at a resting
    // pointer again and to glide to it. On a busy machine that time can pass
    // before an animation takes its first step, so frames have to come as well.
    const auto settled = [&](int items) {
        QList<QVariant> last;
        QElapsedTimer unchanged;
        int frames = 0;
        QObject counting;
        QObject::connect(view, &QQuickWindow::afterAnimating, &counting, [&frames] {
            ++frames;
        });
        return QTest::qWaitFor(
            [&] {
                view->update();
                const auto icons = delegates(view);
                if (icons.size() != items) {
                    return false;
                }
                const auto *panel = icons.first()->parentItem()->parentItem();
                QList<QVariant> now{panel->position(), panel->size(), panel->property("zoomCursor")};
                for (const auto *item : icons) {
                    now << item->property("itemCenterX") << item->property("currentScale") << item->property("currentOffset");
                }
                if (now != last) {
                    last = now;
                    unchanged.start();
                    frames = 0;
                }
                return unchanged.elapsed() >= 500 && frames >= 10;
            },
            kTimeoutMs);
    };
    REQUIRE(settled(count));
    auto *icon = delegates(view).at(count == 1 ? 0 : 1);
    const QPoint surface(screen.left(), edge == Edge::Bottom ? screen.bottom() + 1 - view->height() : screen.top());
    g_pointer->moveTo(surface + baseRect(icon).center().toPoint());
    REQUIRE(QTest::qWaitFor(
        [view, icon] {
            return view->rootObject()->property("hoveredItem").value<QQuickItem *>() == icon;
        },
        kTimeoutMs));
    REQUIRE(settled(count));
    REQUIRE(icon->property("currentScale").toReal() > app().settings->maxZoomFactor() - 0.001);

    const auto place = [icon, edge] {
        const QPointF centre = icon->mapToScene(QPointF(icon->width() / 2, icon->height() / 2));
        return edge == Edge::Bottom ? centre.x() : centre.y();
    };
    const qreal before = place();
    qreal farthest = 0;
    QObject context;
    QObject::connect(view, &QQuickWindow::afterAnimating, &context, [&] {
        farthest = std::max(farthest, std::abs(place() - before));
    });
    tasks.requestToggleMinimized(tasks.activeTask());
    REQUIRE(settled(count + 1));
    CHECK(farthest < 1);
}

TEST_CASE("Drags in quick succession give the focus back to the window that had it", "[hit-test]")
{
    pinLaunchers();
    const auto manager = settledDock();
    auto *shell = manager->primaryShell();
    auto *view = shell->view();
    REQUIRE(g_pointer->isValid());

    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    QProcess process;
    process.setProcessEnvironment(env);
    const auto kill = qScopeGuard([&] {
        g_pointer->release();
        process.kill();
        process.waitForFinished();
    });
    const krema::tasks::TasksModel tasks(app().model->tasksModel());
    const auto windowIsActive = [&tasks] {
        return tasks.activeTask().isValid();
    };
    process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--window")});
    REQUIRE(QTest::qWaitFor(windowIsActive, kTimeoutMs));
    QTest::qWait(500);

    const QPoint icon = MenuDuringFocusLoss::onScreen(shell, MenuDuringFocusLoss::icon(shell, 2));
    const auto startDrag = [&icon] {
        g_pointer->moveTo(icon);
        g_pointer->press();
        for (int y = 6; y <= 30; y += 6) {
            g_pointer->moveTo(icon - QPoint(0, y));
        }
    };
    QObject context;
    QList<bool> drags;
    krema::tasks::connectNotify(view->rootObject(), "_dragActive", &context, [&] {
        drags.append(view->rootObject()->property("_dragActive").toBool());
        // KWin has to see that the dock lets go of the keyboard and takes it again.
        // These are the frames that happen to come at the right time.
        krema::commitSurfaceNow(view);
    });
    // Turns true once KWin has answered everything until now.
    const auto askKWin = [&context] {
        const auto answered = std::make_shared<bool>(false);
        krema::afterCompositorCaughtUp(&context, [answered] {
            *answered = true;
        });
        return answered;
    };

    // KWin's answer can come between the press and the motion. The dock loses the
    // focus then, Qt Quick drops the press, and no second drag begins: try again.
    bool overlapped = false;
    for (int i = 0; i < 10 && !overlapped; ++i) {
        INFO("attempt " << i);
        drags.clear();
        startDrag();
        REQUIRE(QTest::qWaitFor(
            [&] {
                return view->isActive() && !windowIsActive();
            },
            kTimeoutMs));
        REQUIRE(drags == QList<bool>{true});

        // Without the event loop, as in a busy dock: the end of this drag and the
        // whole start of the next are there when it goes on.
        g_pointer->release();
        startDrag();
        const auto answered = askKWin();
        REQUIRE(QTest::qWaitFor(
            [&] {
                return drags.size() > 2 || *answered;
            },
            kTimeoutMs));
        overlapped = drags.size() > 2;
        g_pointer->release();
        REQUIRE(QTest::qWaitFor(
            [&] {
                return !drags.constLast();
            },
            kTimeoutMs));
        // The window can look active from the first return before the dock takes
        // the focus for the second drag.
        const auto settled = askKWin();
        REQUIRE(QTest::qWaitFor(
            [&settled] {
                return *settled;
            },
            kTimeoutMs));
        QTest::qWait(500);
        REQUIRE(QTest::qWaitFor(windowIsActive, kTimeoutMs));
    }
    CHECK(overlapped);
}

TEST_CASE("A context menu is not shown for a dock or an item that went away", "[app-menu]")
{
    pinLaunchers();
    const auto manager = settledDock();
    auto *shell = manager->primaryShell();
    MenuDuringFocusLoss menu(shell);

    SECTION("the dock is hidden")
    {
        menu.request(menu.button(), [shell] {
            shell->view()->setShown(false);
        });
        menu.checkCancelled();
    }
    SECTION("the item is gone")
    {
        menu.request(menu.icon(shell, 0), [] {
            app().model->setPinnedLaunchers(app().model->pinnedLaunchers().mid(1));
        });
        menu.checkCancelled();
        CHECK_FALSE(shell->view()->visibilityController()->isInteracting());
    }
    SECTION("the window of a pinned app is closed")
    {
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
        QProcess process;
        process.setProcessEnvironment(env);
        const auto kill = qScopeGuard([&] {
            process.kill();
            process.waitForFinished();
        });
        const auto hasWindow = [] {
            return !app().model->windowIds(0).isEmpty();
        };
        const auto windowGone = [&] {
            return !hasWindow();
        };
        // On a busy machine KWin can report the closed window after the menu is
        // shown. The app is still pinned, so that menu is right.
        menu.repeatUntilInTime(
            [&] {
                REQUIRE(QTest::qWaitFor(windowGone, kTimeoutMs)); // that of the last attempt
                process.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--window")});
                REQUIRE(QTest::qWaitFor(hasWindow, kTimeoutMs));
                QTest::qWait(500);
                menu.request(menu.icon(shell, 0), [&] {
                    process.kill();
                    process.waitForFinished();
                    // KWin usually reports the closed window before it answers
                    // the dock again.
                    for (int i = 0; i < 5; ++i) {
                        QThread::msleep(50);
                        g_pointer->moveTo(menu.onScreen(shell, menu.icon(shell, 0)));
                    }
                });
            },
            windowGone);
        CHECK_FALSE(hasWindow());
        CHECK(app().model->items()->rowCount() == kLauncherCount);
        menu.checkCancelled();
    }
}

TEST_CASE("The Menu key in the app menu opens the application's menu, not the search field's", "[app-menu]")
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
    REQUIRE(g_pointer->isValid());
    // Qt takes the Menu key for a request at the pointer.
    const QMargins margins = LayerShellQt::Window::get(menu)->margins();
    const QRect screen = menu->screen()->geometry();
    const QPoint origin(screen.left() + margins.left(), screen.bottom() + 1 - margins.bottom() - menu->height());
    const auto *field = menu->activeFocusItem();
    g_pointer->moveTo(origin + field->mapToScene(field->boundingRect().center()).toPoint());
    const auto leave = qScopeGuard([&] {
        g_pointer->moveTo(screen.topLeft());
    });
    for (const uint32_t key : {KEY_H, KEY_I, KEY_T, KEY_SPACE, KEY_C}) {
        g_pointer->type(key);
    }
    QTest::qWait(200);
    for (int i = 0; i < 5; ++i) {
        INFO("round " << i);
        g_pointer->type(KEY_COMPOSE);
        REQUIRE(QTest::qWaitFor(
            [] {
                return QApplication::activePopupWidget() != nullptr;
            },
            kTimeoutMs));
        const auto *popup = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        REQUIRE(popup);
        CHECK(popup->actions().constFirst()->text() == launcherName(2));
        QApplication::activePopupWidget()->close();
        QTest::qWait(300);
        CHECK(menu->activeFocusItem() == field); // the field's own menu would take it
    }
    shell->toggleAppMenu();
    QTest::qWait(300);
}

TEST_CASE("The app menu takes the keys typed as soon as KWin has activated it", "[app-menu]")
{
    // The first application of the menu. It tells when it was started.
    const QString started = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/krema-first-started");
    const QString firstName = QStringLiteral("0 Krema First");
    const QString applications = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications");
    REQUIRE(QDir().mkpath(applications));
    QFile first(applications + QStringLiteral("/krema-first.desktop"));
    REQUIRE(first.open(QIODevice::WriteOnly | QIODevice::Truncate));
    first.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=touch %2\nStartupNotify=false\n").arg(firstName, started).toUtf8());
    first.close();
    pinLaunchers();
    const auto manager = settledDock();
    app().settings->setAppMenuEnabled(true);
    const auto restore = qScopeGuard([] {
        if (auto *popup = QApplication::activePopupWidget()) {
            popup->close();
        }
        app().settings->setAppMenuEnabled(false);
    });
    auto *shell = manager->primaryShell();
    QTest::qWait(500); // the button moves in
    REQUIRE(g_pointer->isValid());
    const auto type = [](std::initializer_list<uint32_t> keys) {
        for (const uint32_t key : keys) {
            g_pointer->type(key);
        }
    };
    const auto focusDock = [shell] {
        shell->focusDock();
        REQUIRE(QTest::qWaitFor(
            [&] {
                return QGuiApplication::focusWindow() == shell->view();
            },
            kTimeoutMs));
    };
    // Krema is busy with the first frame while KWin activates the menu. The
    // focus and the keys are all there when it goes on.
    const auto openWhileBusy = [&](bool fromDock, const std::function<void()> &act) {
        // Now and then the focus is there before the frame is reported.
        for (int attempt = 0; attempt < 10; ++attempt) {
            if (fromDock) {
                focusDock();
            }
            shell->toggleAppMenu();
            auto *menu = appMenuView();
            REQUIRE(menu);
            QObject context;
            bool swapped = false;
            bool acted = false;
            QObject::connect(menu, &QQuickWindow::frameSwapped, &context, [&] {
                if (std::exchange(swapped, true) || QGuiApplication::focusWindow() == menu) {
                    return;
                }
                QThread::msleep(300);
                act();
                acted = true;
            });
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return swapped && (acted || (menu->isActive() && menu->activeFocusItem()));
                },
                kTimeoutMs));
            QTest::qWait(500);
            if (acted) {
                return menu;
            }
            shell->toggleAppMenu();
            QTest::qWait(500);
        }
        FAIL("the menu always had the focus with its first frame");
        return appMenuView();
    };
    const auto openAndTypeWhileBusy = [&](bool fromDock, std::initializer_list<uint32_t> keys) {
        return openWhileBusy(fromDock, [&] {
            type(keys);
        });
    };
    const auto finds = [](const QString &search) {
        return QTest::qWaitFor(
            [&search] {
                const auto *field = appMenuView()->activeFocusItem();
                return field && field->property("text").toString() == search;
            },
            kTimeoutMs);
    };
    const auto contextMenu = [] {
        const bool shown = QTest::qWaitFor(
            [] {
                return QApplication::activePopupWidget() != nullptr;
            },
            kTimeoutMs);
        return shown ? qobject_cast<QMenu *>(QApplication::activePopupWidget()) : nullptr;
    };
    const auto closes = [] {
        return QTest::qWaitFor(
            [] {
                return !appMenuView()->isVisible();
            },
            kTimeoutMs);
    };

    SECTION("after the dock's keyboard navigation")
    {
        openAndTypeWhileBusy(true, {KEY_K, KEY_R, KEY_E, KEY_M, KEY_A});
        CHECK(finds(QLatin1String("krema")));
        type({KEY_S});
        CHECK(finds(QLatin1String("kremas")));
    }
    SECTION("after another application")
    {
        openAndTypeWhileBusy(false, {KEY_K, KEY_R, KEY_E, KEY_M, KEY_A});
        CHECK(finds(QLatin1String("krema")));
    }
    SECTION("a shortcut acts on what was typed before it")
    {
        openAndTypeWhileBusy(true, {KEY_H, KEY_I, KEY_T, KEY_SPACE, KEY_C, KEY_COMPOSE});
        const auto *popup = contextMenu();
        REQUIRE(popup);
        CHECK(popup->actions().constFirst()->text() == launcherName(2));
    }
    // An input method may have sent text that Qt discarded.
    SECTION("the context menu does not open without a search yet")
    {
        openAndTypeWhileBusy(true, {KEY_COMPOSE});
        CHECK_FALSE(QApplication::activePopupWidget());
        type({KEY_COMPOSE});
        CHECK(contextMenu());
    }
    // Escape always closes the menu, whatever may have been lost before it.
    SECTION("Escape while Krema is busy, after the dock's keyboard navigation")
    {
        openAndTypeWhileBusy(true, {KEY_ESC});
        CHECK(closes());
    }
    SECTION("Escape while Krema is busy, after another application")
    {
        openAndTypeWhileBusy(false, {KEY_ESC});
        CHECK(closes());
    }
    SECTION("Escape while the dock still has the keyboard")
    {
        focusDock();
        shell->toggleAppMenu();
        type({KEY_ESC});
        auto *menu = appMenuView();
        REQUIRE(menu);
        REQUIRE(menu->isVisible());
        // KWin sends Escape to the dock until it has the menu's first frame,
        // which takes seconds on a busy machine. The menu closes after that.
        REQUIRE(QTest::qWaitFor(
            [menu] {
                return menu->isActive() || !menu->isVisible();
            },
            kTimeoutMs));
        CHECK(QTest::qWaitFor(
            [menu] {
                return !menu->isVisible() && !QGuiApplication::focusWindow();
            },
            kTimeoutMs));
    }
    SECTION("Escape that Qt delivers to the dock after the focus has moved on")
    {
        focusDock();
        shell->toggleAppMenu();
        auto *menu = appMenuView();
        REQUIRE(menu);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return menu->isActive() && !shell->view()->activeFocusItem();
            },
            kTimeoutMs));
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QCoreApplication::sendEvent(shell->view(), &escape);
        CHECK(QTest::qWaitFor(
            [&] {
                return !menu->isVisible();
            },
            kTimeoutMs));
    }
    SECTION("opened again while it closes, after the dock's keyboard navigation")
    {
        // The dock gets the focus and opens the menu again before that has
        // faded out, and Krema is busy while KWin activates the menu.
        bool typed = false;
        for (int attempt = 0; attempt < 20 && !typed; ++attempt) {
            shell->toggleAppMenu();
            auto *menu = appMenuView();
            REQUIRE(menu);
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return menu->isActive();
                },
                kTimeoutMs));
            QTest::qWait(500);
            shell->toggleAppMenu();
            focusDock();
            if (menu->isVisible()) {
                shell->toggleAppMenu();
                // On the render thread: that frame asks KWin for the keyboard.
                std::atomic<bool> swapped = false;
                const auto connection = QObject::connect(
                    menu,
                    &QQuickWindow::frameSwapped,
                    menu,
                    [&swapped] {
                        swapped = true;
                        QCoreApplication::eventDispatcher()->wakeUp();
                    },
                    Qt::DirectConnection);
                // Not with qWaitFor(): it sleeps between two looks, and the
                // focus arrives in that time.
                QTimer limit;
                limit.setSingleShot(true);
                limit.start(1000);
                while (!swapped && limit.isActive()) {
                    QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
                }
                QObject::disconnect(connection);
                if (swapped && QGuiApplication::focusWindow() != menu) {
                    QThread::msleep(300);
                    type({KEY_K, KEY_R, KEY_E, KEY_M, KEY_A});
                    typed = true;
                }
            }
            QTest::qWait(500);
            if (!typed && menu->isVisible()) {
                shell->toggleAppMenu();
                QTest::qWait(500);
            }
        }
        REQUIRE(typed);
        CHECK(finds(QLatin1String("krema")));
    }
    SECTION("opened again before a frame has told KWin that it closed")
    {
        struct FrameHolder : QObject {
            bool eventFilter(QObject *, QEvent *event) override
            {
                return event->type() == QEvent::UpdateRequest;
            }
        };
        bool reopened = false;
        for (int attempt = 0; attempt < 10 && !reopened; ++attempt) {
            shell->toggleAppMenu();
            auto *menu = appMenuView();
            REQUIRE(menu);
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return menu->isActive();
                },
                kTimeoutMs));
            QTest::qWait(500);
            {
                FrameHolder holder;
                menu->installEventFilter(&holder);
                shell->toggleAppMenu();
                focusDock();
                reopened = menu->isVisible(); // else it has faded out already
                if (reopened) {
                    shell->toggleAppMenu();
                }
            }
            menu->update();
            if (!reopened) {
                QTest::qWait(500);
            }
        }
        REQUIRE(reopened);
        CHECK(QTest::qWaitFor(
            [] {
                return appMenuView()->isActive() && appMenuView()->activeFocusItem();
            },
            kTimeoutMs));
        type({KEY_K});
        CHECK(finds(QLatin1String("k")));
    }
    SECTION("a click acts at once")
    {
        // Where the first application is.
        shell->toggleAppMenu();
        auto *menu = appMenuView();
        REQUIRE(menu);
        QTest::qWait(1000);
        const auto *item = findItem(menu->contentItem(), [&](const QQuickItem *candidate) {
            return candidate->property("display").toString() == firstName;
        });
        REQUIRE(item);
        const QMargins margins = LayerShellQt::Window::get(menu)->margins();
        const QRect screen = menu->screen()->geometry();
        const QPoint origin(screen.left() + margins.left(), screen.bottom() + 1 - margins.bottom() - menu->height());
        const QPoint position = origin + item->mapToScene(item->boundingRect().center()).toPoint();
        const auto leave = qScopeGuard([&] {
            g_pointer->moveTo(screen.topLeft());
        });
        shell->toggleAppMenu();
        QTest::qWait(500);
        const auto click = [&](uint32_t button) {
            openWhileBusy(true, [&] {
                g_pointer->moveTo(position);
                g_pointer->press(button);
                g_pointer->release(button);
            });
            g_pointer->moveTo(screen.topLeft());
        };

        click(krema::test::kBtnRight);
        auto *popup = contextMenu();
        REQUIRE(popup);
        CHECK(popup->actions().constFirst()->text() == firstName);
        popup->close();
        QTest::qWait(300);
        shell->toggleAppMenu();
        QTest::qWait(500);

        QFile::remove(started);
        click(krema::test::kBtnLeft);
        CHECK(closes());
        CHECK(QTest::qWaitFor(
            [&] {
                return QFile::exists(started);
            },
            kTimeoutMs));
    }
    SECTION("closed before it got the focus")
    {
        focusDock();
        shell->toggleAppMenu();
        shell->toggleAppMenu();
        auto *menu = appMenuView();
        REQUIRE(menu);
        QTest::qWait(1000);
        CHECK_FALSE(menu->isVisible());
        CHECK(QGuiApplication::focusWindow() != menu);
        openAndTypeWhileBusy(false, {KEY_K});
        CHECK(finds(QLatin1String("k")));
    }
    // Catch2 comes here without a section after the last one has failed.
    if (const auto *menu = appMenuView(); menu && menu->isVisible()) {
        shell->toggleAppMenu();
        QTest::qWait(300);
    }
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    if (argc > 1 && qstrcmp(argv[1], "--window") == 0) {
        QGuiApplication application(argc, argv);
        QGuiApplication::setDesktopFileName(QStringLiteral("krema-hit-0"));
        QRasterWindow window;
        window.resize(200, 100);
        window.show();
        return application.exec();
    }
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
