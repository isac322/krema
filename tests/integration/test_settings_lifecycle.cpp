// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Settings dialog lifecycle across dock shell rebuilds (issue #16).
//
// Drives the real settings QML (SettingsDialog.qml and its pages under
// qml/settings/) and the real MultiDockManager against a KWin virtual
// compositor. Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY,
// a private session bus and throwaway XDG directories.

#include "krema.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/previewcontroller.h"
#include "shell/edgetrigger.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"

#include "config/screensettings.h"
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <KAboutData>

#include <QAccessible>
#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QPointer>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>

// Static library resources must be initialized from the global namespace.
static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

using krema::DockShell;
using krema::MultiDockManager;

constexpr int kTimeoutMs = 10000;
constexpr int kHideDelayMs = 50;

// QML runtime errors (TypeError, ReferenceError, ...) raised by Krema's own
// QML.
QStringList g_qmlErrors;
// Every warning raised by the settings window's QML (load errors, binding
// loops, unknown properties, ...).
QStringList g_settingsQmlWarnings;
QtMessageHandler g_previousHandler = nullptr;

void messageHandler(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    if (type != QtDebugMsg && type != QtInfoMsg && message.startsWith(QLatin1String("qrc:/qml/")) && message.contains(QLatin1String("Error"))) {
        g_qmlErrors.append(message);
    }
    if (type != QtDebugMsg && type != QtInfoMsg
        && (message.contains(QLatin1String("qrc:/qml/settings/")) || message.contains(QLatin1String("qrc:/qml/SettingsDialog.qml")))) {
        g_settingsQmlWarnings.append(message);
    }
    g_previousHandler(type, context, message);
}

// Mirrors the object graph and wiring Application::run() builds.
struct App {
    std::unique_ptr<KremaSettings> settings;
    std::unique_ptr<krema::DockModel> model;
    std::unique_ptr<krema::NotificationTracker> tracker;
    std::unique_ptr<krema::LauncherEntryTracker> launcherEntries;
    std::unique_ptr<MultiDockManager> manager;
};

App &app()
{
    static App *instance = [] {
        auto *a = new App;
        a->settings = std::make_unique<KremaSettings>();
        a->settings->load();
        // Auto-hide with a short delay: a dock whose settings-dialog interaction
        // lock is missing hides almost immediately, which makes the lock
        // observable.
        a->settings->setVisibilityMode(1);
        a->settings->setShowDelay(0);
        a->settings->setHideDelay(kHideDelayMs);
        a->settings->setMonitorMode(MultiDockManager::PrimaryOnly);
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

// Creates the dock shells the way Application::run() does, if not running.
void startDocks()
{
    auto &a = app();
    if (a.manager) {
        return;
    }
    a.manager = std::make_unique<MultiDockManager>(a.settings.get(), a.model.get(), a.tracker.get());

    // As in Application::run(): the first docks are created only once the
    // Plasma output order is known. Created earlier, they would be rebuilt
    // when the primary output resolves, which production never does.
    auto *outputOrder = krema::OutputOrderMonitor::instance();
    REQUIRE(QTest::qWaitFor(
        [outputOrder] {
            return outputOrder->orderReady();
        },
        kTimeoutMs));
    a.manager->initialize();

    // Same connection as Application::run(): the settings dialog writes
    // DockSettings.monitorMode and the manager rebuilds its shells.
    QObject::connect(a.settings.get(), &KremaSettings::MonitorModeChanged, a.manager.get(), [&a]() {
        a.manager->setMonitorMode(static_cast<MultiDockManager::MonitorMode>(a.settings->monitorMode()));
    });

    // As in Application::run(): only the dock surfaces are layer-shell surfaces.
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
}

QQuickItem *findItem(QQuickItem *item, const std::function<bool(QQuickItem *)> &match)
{
    if (!item) {
        return nullptr;
    }
    if (match(item)) {
        return item;
    }
    const auto children = item->childItems();
    for (auto *child : children) {
        if (auto *found = findItem(child, match)) {
            return found;
        }
    }
    return nullptr;
}

QList<QQuickWindow *> visibleSettingsWindows()
{
    QList<QQuickWindow *> result;
    const auto windows = QGuiApplication::topLevelWindows();
    for (auto *window : windows) {
        auto *quickWindow = qobject_cast<QQuickWindow *>(window);
        if (quickWindow && quickWindow->isVisible() && quickWindow->title() == QLatin1String("Settings")) {
            result.append(quickWindow);
        }
    }
    return result;
}

QQuickWindow *settingsWindow()
{
    const auto windows = visibleSettingsWindows();
    return windows.size() == 1 ? windows.first() : nullptr;
}

// Every Settings window object, shown or hidden: a closed window that was
// never destroyed still counts.
int settingsWindowObjectCount()
{
    const auto windows = QGuiApplication::topLevelWindows();
    return static_cast<int>(std::count_if(windows.begin(), windows.end(), [](QWindow *window) {
        return qobject_cast<QQuickWindow *>(window) && window->title() == QLatin1String("Settings");
    }));
}

// Item in the open settings dialog whose text is @p text and, when @p signal
// is given, that exposes it (a sidebar entry's clicked(), a choice card's
// chosen(), a switch's toggled(), ...). @p extra narrows the match further.
// Items outside the window's item tree are found through its QObject tree.
QQuickItem *findInSettings(const QString &text, const char *signal, bool mustBeVisible, const std::function<bool(QQuickItem *)> &extra = {})
{
    auto *window = settingsWindow();
    if (!window) {
        return nullptr;
    }
    const auto match = [&](QQuickItem *item) {
        return (!mustBeVisible || item->isVisible()) && item->property("text").toString() == text && (!signal || item->metaObject()->indexOfSignal(signal) >= 0)
            && (!extra || extra(item));
    };
    if (auto *item = findItem(window->contentItem(), match)) {
        return item;
    }
    const auto items = window->findChildren<QQuickItem *>();
    const auto it = std::find_if(items.begin(), items.end(), match);
    return it != items.end() ? *it : nullptr;
}

// A visible ChoiceCard (qml/settings/ChoiceCard.qml) labelled @p text.
QQuickItem *findCard(const QString &text)
{
    return findInSettings(text, "chosen()", true);
}

void openSettingsFrom(DockShell *shell)
{
    REQUIRE(shell);
    Q_EMIT shell->contextMenu()->settingsRequested();
    REQUIRE(QTest::qWaitFor(
        [] {
            return settingsWindow() != nullptr;
        },
        kTimeoutMs));
}

// Selects a sidebar page the way a click does and waits until the page shows
// the item labelled @p expectedControl.
void showPage(const QString &moduleText, const QString &expectedControl)
{
    // The sidebar creates its entries a few frames after the window maps.
    QQuickItem *entry = nullptr;
    REQUIRE(QTest::qWaitFor(
        [&] {
            entry = findInSettings(moduleText, "clicked()", false);
            return entry != nullptr;
        },
        kTimeoutMs));
    QMetaObject::invokeMethod(entry, "clicked");
    REQUIRE(QTest::qWaitFor(
        [&] {
            return findInSettings(expectedControl, nullptr, true) != nullptr;
        },
        kTimeoutMs));
}

// Selects a choice card the way a user selection does: the card's chosen()
// signal runs the page's onChosen handler, which writes the setting.
void chooseCard(const QString &text)
{
    auto *card = findCard(text);
    REQUIRE(card);
    REQUIRE(card->property("available").toBool());
    QPointer<QQuickItem> guard(card);
    QMetaObject::invokeMethod(card, "chosen");
    // The control the user just used must survive its own handler.
    REQUIRE(guard);
}

// Monitor mode card labels on the "Monitors & Desktops" page
// (MonitorsPage.qml monitorModeNames), indexed by
// MultiDockManager::MonitorMode.
QString monitorModeCard(MultiDockManager::MonitorMode mode)
{
    switch (mode) {
    case MultiDockManager::PrimaryOnly:
        return QStringLiteral("Primary monitor only");
    case MultiDockManager::AllScreens:
        return QStringLiteral("All monitors");
    case MultiDockManager::FollowActive:
        return QStringLiteral("Follow active screen");
    case MultiDockManager::SelectedScreens:
        return QStringLiteral("Selected monitors");
    }
    return {};
}

void showMonitorsPage()
{
    showPage(QStringLiteral("Monitors & Desktops"), monitorModeCard(MultiDockManager::PrimaryOnly));
}

void chooseMonitorMode(MultiDockManager::MonitorMode mode)
{
    chooseCard(monitorModeCard(mode));
}

// Screen edge zone labels on the "Layout & Position" page (LayoutPage.qml
// edgeNames), indexed by the kcfg Edge enum.
QString edgeZoneText(int edge)
{
    static const QStringList names{QStringLiteral("Top"), QStringLiteral("Bottom"), QStringLiteral("Left"), QStringLiteral("Right")};
    return names.at(edge);
}

// Picks a screen edge the way a click on the monitor schematic does: the edge
// zone's clicked() runs its onClicked handler, which writes DockSettings.edge.
void chooseEdge(int edge)
{
    auto *zone = findInSettings(edgeZoneText(edge), "clicked()", true, [](QQuickItem *item) {
        return item->property("edgeIdx").isValid();
    });
    REQUIRE(zone);
    QPointer<QQuickItem> guard(zone);
    QMetaObject::invokeMethod(zone, "clicked");
    REQUIRE(guard);
}

void closeSettings()
{
    if (auto *window = settingsWindow()) {
        window->close();
    }
    REQUIRE(QTest::qWaitFor(
        [] {
            return visibleSettingsWindows().isEmpty();
        },
        kTimeoutMs));
}

bool allDocksVisible()
{
    const auto shells = app().manager->shells();
    return std::all_of(shells.begin(), shells.end(), [](DockShell *shell) {
        return shell->view()->visibilityController()->isDockVisible();
    });
}

bool allDocksHidden()
{
    const auto shells = app().manager->shells();
    return std::all_of(shells.begin(), shells.end(), [](DockShell *shell) {
        return !shell->view()->visibilityController()->isDockVisible();
    });
}

void resetTo(MultiDockManager::MonitorMode mode)
{
    if (!visibleSettingsWindows().isEmpty()) {
        closeSettings();
    }
    app().settings->setMonitorMode(mode);
    app().settings->setSelectedOutputs({});
    startDocks();
    const int expected = mode == MultiDockManager::PrimaryOnly || mode == MultiDockManager::SelectedScreens ? 1 : QGuiApplication::screens().size();
    REQUIRE(app().manager->shells().size() == expected);
    g_qmlErrors.clear();
}

void setOutputSelected(const QString &name, bool selected)
{
    QQuickItem *control = nullptr;
    REQUIRE(QTest::qWaitFor(
        [&] {
            control = findInSettings(name, "toggled()", true);
            return control != nullptr;
        },
        kTimeoutMs));
    REQUIRE(control->setProperty("checked", selected));
    REQUIRE(QMetaObject::invokeMethod(control, "toggled"));
}

DockShell *shellForOutput(const QString &name)
{
    for (auto *shell : app().manager->shells()) {
        if (shell->view()->screen() && shell->view()->screen()->name() == name) {
            return shell;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE(
    "Changing monitor mode from the settings dialog keeps Krema and the "
    "dialog alive",
    "[settings][monitor-mode]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    REQUIRE(QGuiApplication::screens().size() == 2);

    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    showMonitorsPage();

    // QA-01, QA-03: PrimaryOnly -> AllScreens from the dialog's own mode cards
    chooseMonitorMode(MultiDockManager::AllScreens);
    CHECK(app().settings->monitorMode() == MultiDockManager::AllScreens);
    CHECK(app().manager->shells().size() == 2);

    // QA-02: the very same dialog stays open
    CHECK(dialog);
    CHECK(dialog == settingsWindow());

    // QA-08: further changes from the same dialog keep working
    chooseMonitorMode(MultiDockManager::FollowActive);
    CHECK(app().manager->shells().size() == 2);
    chooseMonitorMode(MultiDockManager::PrimaryOnly);
    CHECK(app().manager->shells().size() == 1);
    CHECK(dialog == settingsWindow());
    CHECK(g_qmlErrors.isEmpty());
}

TEST_CASE("Selected output changes before initialization do not create docks", "[settings][selected-output][initialization]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    app().manager.reset();
    auto &a = app();
    REQUIRE(QGuiApplication::screens().size() == 2);
    const auto selected = QGuiApplication::screens().last()->name();
    a.settings->setMonitorMode(MultiDockManager::SelectedScreens);
    auto manager = std::make_unique<MultiDockManager>(a.settings.get(), a.model.get(), a.tracker.get());
    manager->setMonitorMode(MultiDockManager::SelectedScreens);

    a.settings->setSelectedOutputs({selected});
    QCoreApplication::processEvents();
    CHECK(manager->shells().isEmpty());

    manager->initialize();
    REQUIRE(manager->shells().size() == 1);
    CHECK(manager->shells().first()->view()->screen()->name() == selected);
}

TEST_CASE("Selected output changes leave other monitor modes unchanged", "[settings][selected-output][control]")
{
    REQUIRE(QGuiApplication::screens().size() == 2);
    for (const auto mode : {MultiDockManager::PrimaryOnly, MultiDockManager::AllScreens, MultiDockManager::FollowActive}) {
        resetTo(mode);
        QList<QPointer<DockShell>> retained;
        for (auto *shell : app().manager->shells()) {
            retained.append(shell);
        }
        const auto active = app().manager->activeShell();
        app().settings->setSelectedOutputs({QGuiApplication::screens().last()->name(), QStringLiteral("disconnected-control")});
        QCoreApplication::processEvents();
        CHECK(app().manager->shells().size() == retained.size());
        CHECK(app().manager->activeShell() == active);
        for (const auto &shell : retained) {
            CHECK(shell);
        }
    }
    resetTo(MultiDockManager::PrimaryOnly);
}

TEST_CASE(
    "Selected-output switches preserve the focused settings window and "
    "retained docks",
    "[settings][selected-output][lifetime]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    REQUIRE(QGuiApplication::screens().size() == 2);
    const auto primary = krema::OutputOrderMonitor::instance()->primaryScreen()->name();
    QString other;
    for (auto *screen : QGuiApplication::screens()) {
        if (screen->name() != primary) {
            other = screen->name();
        }
    }
    REQUIRE_FALSE(other.isEmpty());
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    showMonitorsPage();
    chooseMonitorMode(MultiDockManager::SelectedScreens);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return dialog->isActive();
        },
        kTimeoutMs));

    // Selecting the fallback's own output adopts the existing shell; adding a
    // second output must preserve it while the new dock inherits the dialog's
    // interaction lock.
    QPointer<DockShell> origin = shellForOutput(primary);
    REQUIRE(origin);
    setOutputSelected(primary, true);
    REQUIRE(shellForOutput(primary) == origin);
    setOutputSelected(other, true);
    REQUIRE(app().manager->shells().size() == 2);
    QPointer<DockShell> retained = shellForOutput(other);
    REQUIRE(retained);
    CHECK(shellForOutput(primary) == origin);
    CHECK(allDocksVisible());
    CHECK(origin->view()->visibilityController()->isInteracting());
    CHECK(retained->view()->visibilityController()->isInteracting());
    CHECK(dialog == settingsWindow());
    CHECK(dialog->isActive());

    // This signal handler removes the dock on the output from which settings
    // was opened. Its screen overlay must die with it, while the global dialog
    // and the retained dock remain alive and focused.
    QPointer<krema::ScreenSettings> originSettings = origin->findChild<krema::ScreenSettings *>();
    REQUIRE(originSettings);
    setOutputSelected(primary, false);
    CHECK_FALSE(origin);
    CHECK_FALSE(originSettings);
    REQUIRE(app().manager->shells().size() == 1);
    CHECK(shellForOutput(other) == retained);
    CHECK(app().settings->selectedOutputs() == QStringList{other});
    CHECK(dialog == settingsWindow());
    CHECK(dialog->isActive());
    CHECK(retained->view()->visibilityController()->isInteracting());

    setOutputSelected(primary, true);
    REQUIRE(app().manager->shells().size() == 2);
    CHECK(shellForOutput(other) == retained);
    CHECK(allDocksVisible());
    CHECK(shellForOutput(primary)->view()->visibilityController()->isInteracting());
    CHECK(dialog == settingsWindow());
    CHECK(dialog->isActive());
    closeSettings();
    CHECK(QTest::qWaitFor(allDocksHidden, kTimeoutMs));
    for (auto *shell : app().manager->shells()) {
        CHECK_FALSE(shell->view()->visibilityController()->isInteracting());
    }
    CHECK(g_qmlErrors.isEmpty());
    resetTo(MultiDockManager::PrimaryOnly);
}

TEST_CASE(
    "Docks rebuilt while the settings dialog is open stay shown until it "
    "closes",
    "[settings][visibility]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    openSettingsFrom(app().manager->primaryShell());
    showMonitorsPage();

    // QA-04: new shells created by the mode change inherit the open dialog's
    // lock (an unlocked auto-hide dock is hidden as soon as it is set up)
    chooseMonitorMode(MultiDockManager::AllScreens);
    REQUIRE(app().manager->shells().size() == 2);
    CHECK(allDocksVisible());

    // ... and the lock is released exactly once when the dialog closes
    closeSettings();
    CHECK(QTest::qWaitFor(allDocksHidden, kTimeoutMs));
}

TEST_CASE("Opening settings does not switch the Follow Active dock", "[settings][follow-active]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const int trigger = app().settings->followActiveTrigger();
    app().settings->setFollowActiveTrigger(0); // mouse
    resetTo(MultiDockManager::FollowActive);

    const auto shownDocks = [] {
        QList<DockShell *> shown;
        for (auto *shell : app().manager->shells()) {
            if (shell->view()->isVisible()) {
                shown.append(shell);
            }
        }
        return shown;
    };
    REQUIRE(shownDocks().size() == 1);
    auto *active = shownDocks().first();
    const QScreen *activeScreen = active->view()->screen();

    // QA-17: the dialog's lock also keeps the hidden docks' controllers shown;
    // that is not pointer activity and must not move the dock to another
    // screen (the Follow Active switch is debounced by 300 ms).
    openSettingsFrom(active);
    QTest::qWait(1200);
    const auto shown = shownDocks();
    REQUIRE(shown.size() == 1);
    CHECK(shown.first()->view()->screen() == activeScreen);

    closeSettings();

    // Control: the pointer entering the other screen's edge strip still
    // switches screens. The hidden dock itself is unmapped and gets no pointer
    // events; the mapped edge strip on its screen stands in for it.
    DockShell *other = nullptr;
    for (auto *shell : app().manager->shells()) {
        if (shell != shown.first()) {
            other = shell;
        }
    }
    REQUIRE(other);
    auto *otherController = other->view()->visibilityController();
    krema::EdgeTrigger *edgeTrigger = nullptr;
    for (auto *window : QGuiApplication::allWindows()) {
        if (auto *candidate = qobject_cast<krema::EdgeTrigger *>(window); candidate && candidate->screen() == other->view()->screen()) {
            edgeTrigger = candidate;
        }
    }
    REQUIRE(edgeTrigger);
    CHECK(edgeTrigger->isVisible());
    // An open dialog holds the dock where it is; closing it releases that.
    REQUIRE(!shown.first()->view()->visibilityController()->isInteracting());
    QEnterEvent enter(QPointF(1, 1), QPointF(1, 1), QPointF(1, 1));
    QCoreApplication::sendEvent(edgeTrigger, &enter);
    CHECK(QTest::qWaitFor(
        [&] {
            const auto docks = shownDocks();
            return docks.size() == 1 && docks.first() == other;
        },
        kTimeoutMs));
    // The strip of the now active screen is unmapped, the old screen's mapped.
    CHECK(!edgeTrigger->isVisible());

    // QA-18: global shortcuts route to the visible Follow Active dock. Both
    // paths (focus-dock, toggle-dock, Meta+N) go through shellAtCursor() /
    // activeShell(); before the fix they returned the hidden primary-screen
    // shell, so toggling it only changed that dock's controller.
    CHECK(app().manager->shellAtCursor() == other);
    const bool wasVisible = otherController->isDockVisible();
    app().manager->shellAtCursor()->view()->visibilityController()->toggleVisibility();
    CHECK(otherController->isDockVisible() != wasVisible);

    app().settings->setFollowActiveTrigger(trigger);
    resetTo(MultiDockManager::PrimaryOnly);
}

TEST_CASE("Settings requested from a rebuilt dock reuses the open dialog", "[settings][single-dialog]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    showMonitorsPage();
    chooseMonitorMode(MultiDockManager::AllScreens);

    // QA-05: every shell, including the rebuilt ones, opens the same single
    // dialog, from both the "Settings..." and the "About" menu entries
    const auto shells = app().manager->shells();
    for (auto *shell : shells) {
        Q_EMIT shell->contextMenu()->settingsRequested();
        QCoreApplication::processEvents();
        CHECK(visibleSettingsWindows().size() == 1);
        CHECK(dialog == settingsWindow());
        Q_EMIT shell->contextMenu()->aboutRequested();
        QCoreApplication::processEvents();
        CHECK(visibleSettingsWindows().size() == 1);
        CHECK(dialog == settingsWindow());
    }
    CHECK(allDocksVisible());

    // Closing it releases every dock's lock, including the shells that
    // re-requested the already open dialog.
    closeSettings();
    CHECK(QTest::qWaitFor(allDocksHidden, kTimeoutMs));
}

// Issue #24: repeated requests must reuse the one open window, whatever
// created it.
TEST_CASE("Opening settings twice keeps one tracked window", "[settings][single-window]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const auto shell = [] {
        return app().manager->primaryShell();
    };
    REQUIRE(QTest::qWaitFor(allDocksHidden, kTimeoutMs));

    openSettingsFrom(shell());
    QPointer<QQuickWindow> dialog = settingsWindow();

    // QA-01, QA-02: asking again, from either menu entry, raises the same
    // window instead of opening another one
    Q_EMIT shell()->contextMenu()->settingsRequested();
    QCoreApplication::processEvents();
    CHECK(visibleSettingsWindows().size() == 1);
    CHECK(dialog == settingsWindow());
    Q_EMIT shell()->contextMenu()->aboutRequested();
    QCoreApplication::processEvents();
    CHECK(visibleSettingsWindows().size() == 1);
    CHECK(dialog == settingsWindow());

    // QA-03: the auto-hide dock is shown and stays shown past its hide delay
    // while the dialog is open
    REQUIRE(QTest::qWaitFor(allDocksVisible, kTimeoutMs));
    QTest::qWait(kHideDelayMs * 10);
    CHECK(allDocksVisible());

    // QA-04: closing that window releases the lock, so the tracked window is
    // the Settings window and not another Krema surface
    closeSettings();
    CHECK(QTest::qWaitFor(allDocksHidden, kTimeoutMs));
    CHECK(g_qmlErrors.isEmpty());
}

TEST_CASE("Settings reopen cleanly after being closed", "[settings][reopen-after-close]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const auto shell = [] {
        return app().manager->primaryShell();
    };

    openSettingsFrom(shell());
    showMonitorsPage();

    // QA-06: Escape closes the dialog, releases the lock and destroys the
    // window instead of leaving a hidden one behind
    REQUIRE(QTest::qWaitFor(
        [] {
            auto *dialog = settingsWindow();
            return dialog && dialog->isActive();
        },
        kTimeoutMs));
    QTest::keyClick(settingsWindow(), Qt::Key_Escape);
    CHECK(QTest::qWaitFor(allDocksHidden, kTimeoutMs));
    CHECK(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));

    // QA-05: reopening tracks the new window: one Settings window exists, the
    // lock is taken again, and a second request still reuses it
    openSettingsFrom(shell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    CHECK(settingsWindowObjectCount() == 1);
    REQUIRE(QTest::qWaitFor(allDocksVisible, kTimeoutMs));
    QTest::qWait(kHideDelayMs * 10);
    CHECK(allDocksVisible());
    Q_EMIT shell()->contextMenu()->settingsRequested();
    QCoreApplication::processEvents();
    CHECK(dialog == settingsWindow());

    closeSettings();
    CHECK(QTest::qWaitFor(allDocksHidden, kTimeoutMs));
    CHECK(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));
    CHECK(g_qmlErrors.isEmpty());
}

TEST_CASE("Background style cards report style availability", "[settings][panel-style]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    openSettingsFrom(app().manager->primaryShell());
    // Rebuild the shells first so the dialog outlives the dock it was opened
    // from.
    showMonitorsPage();
    chooseMonitorMode(MultiDockManager::AllScreens);
    showPage(QStringLiteral("Panel Style"), QStringLiteral("Panel Inherit"));

    // QA-06: every style is available on this system, so none of the four
    // style cards is marked unavailable
    static const QStringList styles{QStringLiteral("Panel Inherit"), QStringLiteral("Transparent"), QStringLiteral("Tinted"), QStringLiteral("Acrylic")};
    for (const auto &style : styles) {
        INFO("style " << style.toStdString());
        auto *card = findCard(style);
        REQUIRE(card);
        CHECK(card->property("available").toBool());
    }
    CHECK(g_qmlErrors.isEmpty());
}

TEST_CASE("Rebuilding docks releases every dock surface", "[settings][teardown]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    QCoreApplication::processEvents();
    const auto baseline = QGuiApplication::topLevelWindows().size();

    auto *oldShell = app().manager->primaryShell();
    REQUIRE(oldShell);
    QPointer<QObject> dockRoot = oldShell->view()->rootObject();
    QPointer<krema::PreviewController> previewController = oldShell->previewController();
    REQUIRE(dockRoot);
    REQUIRE(previewController);
    bool previewDestroyedAfterRoot = false;
    QObject::connect(previewController, &QObject::destroyed, oldShell->view(), [&] {
        previewDestroyedAfterRoot = dockRoot.isNull();
    }, Qt::DirectConnection);
    // QA-07: synchronously rebuilding the manager destroys the dock root before
    // its PreviewController and leaves no QML errors behind.
    app().manager.reset();
    startDocks();
    CHECK(previewDestroyedAfterRoot);
    CHECK(dockRoot.isNull());
    CHECK(previewController.isNull());
    CHECK(QGuiApplication::topLevelWindows().size() == baseline);
    CHECK(g_qmlErrors.isEmpty());

    // The remaining mode round trip keeps the existing surface-leak coverage.
    app().settings->setMonitorMode(MultiDockManager::AllScreens);
    app().settings->setMonitorMode(MultiDockManager::PrimaryOnly);
    app().settings->setMonitorMode(MultiDockManager::FollowActive);
    app().settings->setMonitorMode(MultiDockManager::PrimaryOnly);

    CHECK(QTest::qWaitFor(
        [baseline] {
            return QGuiApplication::topLevelWindows().size() == baseline;
        },
        kTimeoutMs));
    CHECK(g_qmlErrors.isEmpty());
}

TEST_CASE("All monitors mode puts one dock on every screen", "[monitor-mode][placement]")
{
    resetTo(MultiDockManager::PrimaryOnly);

    // QA-15: each dock is placed on its own screen, not all on the primary one
    app().settings->setMonitorMode(MultiDockManager::AllScreens);
    QSet<QScreen *> docked;
    const auto shells = app().manager->shells();
    for (auto *shell : shells) {
        auto *view = shell->view();
        REQUIRE(view->screen());
        CHECK(view->screen()->geometry().contains(view->geometry().center()));
        docked.insert(view->screen());
    }
    const auto screens = QGuiApplication::screens();
    CHECK(docked == QSet<QScreen *>(screens.begin(), screens.end()));
}

TEST_CASE("Settings reopen after a monitor mode round trip", "[settings][monitor-mode][reopen]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    openSettingsFrom(app().manager->primaryShell());
    showMonitorsPage();
    chooseMonitorMode(MultiDockManager::AllScreens);
    chooseMonitorMode(MultiDockManager::PrimaryOnly);
    closeSettings();

    // QA-16: the docks torn down by the round trip leave nothing behind that
    // the compositor can still address when the next window is mapped
    openSettingsFrom(app().manager->primaryShell());
    showMonitorsPage();
    CHECK(app().settings->monitorMode() == MultiDockManager::PrimaryOnly);
    closeSettings();
}

TEST_CASE("Control: non-topology settings change from the dialog", "[settings][control]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    showPage(QStringLiteral("Layout & Position"), edgeZoneText(0));

    // QA-09: changing the edge (Top) is applied without rebuilding the dock
    chooseEdge(0);
    CHECK(app().settings->edge() == 0);
    CHECK(app().manager->primaryShell()->view()->edge() == 0);
    CHECK(dialog == settingsWindow());
    chooseEdge(1);
    closeSettings();
}

namespace
{

// Issue #27: SettingsWindow must destroy the window it opened itself. Left to
// the QML engine's teardown, the still-open (or still loading) window crashed
// Krema on Debian 13. A fresh dock graph means a fresh settings engine, so the
// window's QML is loaded from scratch, as when Krema starts.
void restartDocks()
{
    if (!visibleSettingsWindows().isEmpty()) {
        closeSettings();
    }
    app().manager.reset();
    QCoreApplication::processEvents();
    startDocks();
    g_qmlErrors.clear();
}

// The Settings window object, shown or hidden.
QQuickWindow *settingsWindowObject()
{
    const auto windows = QGuiApplication::topLevelWindows();
    for (auto *window : windows) {
        auto *quickWindow = qobject_cast<QQuickWindow *>(window);
        if (quickWindow && quickWindow->title() == QLatin1String("Settings")) {
            return quickWindow;
        }
    }
    return nullptr;
}

// The dock graph is gone: no Settings window object is left, and Krema's own
// QML raised no errors while it was torn down.
void checkSettingsTornDown(const QPointer<QQuickWindow> &window)
{
    QCoreApplication::processEvents();
    CHECK_FALSE(window);
    CHECK(settingsWindowObjectCount() == 0);
    CHECK(g_qmlErrors.isEmpty());
}

} // namespace

TEST_CASE("Every settings page loads without QML warnings", "[settings][pages]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    g_settingsQmlWarnings.clear();
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);

    const auto modules = dialog->property("modules").toList();
    REQUIRE(modules.size() == 10);
    for (const auto &entry : modules) {
        const QString moduleId = entry.toMap().value(QStringLiteral("moduleId")).toString();
        INFO("module " << moduleId.toStdString());
        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, moduleId));
        CHECK(dialog->property("currentModule").toString() == moduleId);
        REQUIRE(QTest::qWaitFor(
            [loader] {
                return loader->property("status").toInt() == 1 /* Loader.Ready */ && loader->property("item").value<QQuickItem *>();
            },
            kTimeoutMs));
        QTest::qWait(300);
        CHECK(g_settingsQmlWarnings.isEmpty());
        if (!g_settingsQmlWarnings.isEmpty()) {
            UNSCOPED_INFO(g_settingsQmlWarnings.join(QLatin1Char('\n')).toStdString());
            g_settingsQmlWarnings.clear();
        }
    }
    closeSettings();
    CHECK(g_settingsQmlWarnings.isEmpty());
}

namespace
{

bool hasAccessibleNamed(QAccessibleInterface *iface, const QString &name, bool requireVisible)
{
    if (!iface || !iface->isValid()) {
        return false;
    }
    if (iface->text(QAccessible::Name) == name && (!requireVisible || !iface->state().invisible)) {
        return true;
    }
    const int count = iface->childCount();
    for (int i = 0; i < count; ++i) {
        if (hasAccessibleNamed(iface->child(i), name, requireVisible)) {
            return true;
        }
    }
    return false;
}

bool settingsExposesAccessible(QQuickWindow *dialog, const QString &name)
{
    return dialog && hasAccessibleNamed(QAccessible::queryAccessibleInterface(dialog), name, false);
}

bool settingsShowsAccessible(QQuickWindow *dialog, const QString &name)
{
    return dialog && hasAccessibleNamed(QAccessible::queryAccessibleInterface(dialog), name, true);
}

} // namespace

// Regression for Settings Shadow 3D stage teardown UAF: unloading a QtQuick3D
// View3D through a QQuickLoader while the QQuickWindow stays open clears
// window() before ~QQuick3DViewport(), scheduling evaluateEol() on the GUI
// thread and freeing backend material/root nodes while QSGRenderThread still
// renders the sub-scenegraph. Under MALLOC_PERTURB_=85 this crashes
// deterministically unless the 3D scene stays window-bound until close.
TEST_CASE("Shadow 3D stage survives page switches, shadow toggles, and window reopens", "[settings][shadow][lifecycle]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const bool oldShadow = app().settings->shadowEnabled();
    const auto restoreShadow = qScopeGuard([oldShadow] {
        app().settings->setShadowEnabled(oldShadow);
    });
    app().settings->setShadowEnabled(false);
    g_settingsQmlWarnings.clear();
    g_qmlErrors.clear();

    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);

    auto waitPageReady = [&loader] {
        REQUIRE(QTest::qWaitFor(
            [&loader] {
                return loader && loader->property("status").toInt() == 1 /* Loader.Ready */ && loader->property("item").value<QQuickItem *>() != nullptr;
            },
            kTimeoutMs));
    };

    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
    waitPageReady();
    // ShadowPage also has a collapsed "Advanced settings" Panel elevation
    // slider (invisible while shadow is off); neither stage handle may be
    // shown, and the 3D-only Light position handle must not exist at all.
    CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Light position")));
    CHECK_FALSE(settingsShowsAccessible(dialog, QStringLiteral("Panel elevation")));

    app().settings->setShadowEnabled(true);
    REQUIRE(QTest::qWaitFor(
        [&dialog] {
            return settingsShowsAccessible(dialog, QStringLiteral("Light position"))
                && settingsShowsAccessible(dialog, QStringLiteral("Panel elevation"));
        },
        kTimeoutMs));
    QTest::qWait(80);

    for (int i = 0; i < 12; ++i) {
        // Unload via stageLoader while staying on the Shadow page.
        app().settings->setShadowEnabled(false);
        QTest::qWait(45);
        CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Light position")));
        CHECK_FALSE(settingsShowsAccessible(dialog, QStringLiteral("Panel elevation")));

        // Reload stageLoader, then unload ShadowPage via contentLoader.
        app().settings->setShadowEnabled(true);
        REQUIRE(QTest::qWaitFor(
            [&dialog] {
                return settingsExposesAccessible(dialog, QStringLiteral("Light position"));
            },
            kTimeoutMs));
        QTest::qWait(45);

        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("layout")));
        waitPageReady();
        QTest::qWait(45);
        CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Light position")));
        CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Panel elevation")));

        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
        waitPageReady();
        REQUIRE(QTest::qWaitFor(
            [&dialog] {
            return settingsShowsAccessible(dialog, QStringLiteral("Light position"))
                && settingsShowsAccessible(dialog, QStringLiteral("Panel elevation"));
            },
            kTimeoutMs));
        QTest::qWait(45);
    }

    CHECK(g_settingsQmlWarnings.isEmpty());
    CHECK(g_qmlErrors.isEmpty());

    closeSettings();
    REQUIRE(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));

    // Reopen directly with shadow enabled, disable it, and close cleanly.
    openSettingsFrom(app().manager->primaryShell());
    dialog = settingsWindow();
    REQUIRE(dialog);
    loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
    waitPageReady();
    REQUIRE(QTest::qWaitFor(
        [&dialog] {
            return settingsExposesAccessible(dialog, QStringLiteral("Light position"));
        },
        kTimeoutMs));
    QTest::qWait(60);
    app().settings->setShadowEnabled(false);
    QTest::qWait(60);
    closeSettings();
    REQUIRE(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));
    CHECK(g_settingsQmlWarnings.isEmpty());
    CHECK(g_qmlErrors.isEmpty());
}


// The settings miniatures lay out Parabolic zoom with the dock's own
// computeDockZoom, which splits the growth between both ends: with the
// pointer in the middle of the row the panel background stays put. Pinning
// the hovered icon to the pointer instead shifts the whole row by about a
// pixel back and forth for every icon crossed (the shake #43 removed).
TEST_CASE("Parabolic zoom in a settings preview keeps the panel still under a moving pointer", "[settings][preview-zoom]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    app().settings->setZoomStyle(0);
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
    REQUIRE(QTest::qWaitFor(
        [loader] {
            return loader->property("status").toInt() == 1 /* Loader.Ready */ && loader->property("item").value<QQuickItem *>();
        },
        kTimeoutMs));
    QTest::qWait(300);

    // The page's hero miniature: the largest visible MiniDock in the page's
    // visual tree.
    QQuickItem *dock = nullptr;
    QList<QQuickItem *> items{loader->property("item").value<QQuickItem *>()};
    for (qsizetype i = 0; i < items.size(); ++i) {
        auto *item = items.at(i);
        items.append(item->childItems());
        if (item->metaObject()->indexOfProperty("panelItem") >= 0 && item->metaObject()->indexOfProperty("restStart") >= 0 && item->isVisible()
            && (!dock || item->width() * item->height() > dock->width() * dock->height())) {
            dock = item;
        }
    }
    REQUIRE(dock);
    auto *panel = dock->property("panelItem").value<QQuickItem *>();
    REQUIRE(panel);
    const qreal pitch = dock->property("pitch").toReal();
    // Rest panel length (the page may already show the preview zoomed).
    const qreal restLength = dock->property("length").toReal();
    REQUIRE(pitch > 0);

    // Sweep one icon pitch across the middle of the row in 1 px steps.
    const QPointF centre = dock->mapToScene(QPointF(dock->width() / 2, dock->height() / 2));
    const int from = qRound(centre.x() - pitch / 2);
    const int to = qRound(centre.x() + pitch / 2);
    const int y = qRound(centre.y());
    QTest::mouseMove(dialog, QPoint(from, y));
    REQUIRE(QTest::qWaitFor(
        [dock] {
            return dock->property("hovered").toBool() && dock->property("zoomAmount").toReal() == 1.0;
        },
        kTimeoutMs));
    // Engaged: the background grew around the zoomed icons.
    CHECK(panel->width() > restLength + pitch / 4);

    qreal minLeft = std::numeric_limits<qreal>::max();
    qreal maxLeft = std::numeric_limits<qreal>::lowest();
    for (int x = from; x <= to; ++x) {
        QTest::mouseMove(dialog, QPoint(x, y));
        QCoreApplication::processEvents();
        const qreal left = panel->mapToScene(QPointF(0, 0)).x();
        minLeft = std::min(minLeft, left);
        maxLeft = std::max(maxLeft, left);
    }
    INFO("panel left edge moved by " << maxLeft - minLeft << " px over a " << pitch << " px sweep");
    CHECK(maxLeft - minLeft < 0.5);
    closeSettings();
}

TEST_CASE("Shutting down with the settings dialog open", "[settings][shutdown]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    restartDocks();
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();

    // QA-10: destroying the dock graph with the dialog open neither crashes
    // nor leaves the dialog behind — and teardown emits no QML errors
    // (a SettingsWindow destroyed while its engine is still alive logs
    // TypeErrors like "Cannot read property 'isStyleAvailable' of null").
    app().manager.reset();
    checkSettingsTornDown(dialog);
}

TEST_CASE("Shutting down in the same turn as opening settings", "[settings][shutdown-while-opening]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    restartDocks();

    // #27 QA-01: Quit right after "Settings...": the window exists but its
    // pages are still being created when the dock graph goes away
    Q_EMIT app().manager->primaryShell()->contextMenu()->settingsRequested();
    QPointer<QQuickWindow> dialog = settingsWindowObject();
    REQUIRE(dialog);
    app().manager.reset();
    checkSettingsTornDown(dialog);
}

TEST_CASE("Shutting down right after closing settings", "[settings][shutdown-after-close]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    restartDocks();
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();

    // #27 QA-03: the closed window's deferred deletion has not run yet when
    // the dock graph goes away
    dialog->close();
    app().manager.reset();
    checkSettingsTornDown(dialog);
}

TEST_CASE("Shutting down right after reopening settings", "[settings][shutdown-after-reopen]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    restartDocks();
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> closed = settingsWindow();

    // #27 QA-09: close and reopen with no event loop turn in between, so the
    // closed window still exists next to the new one when the dock graph goes
    // away (on kirigami-addons < 1.8 every open() creates a new window)
    closed->close();
    Q_EMIT app().manager->primaryShell()->contextMenu()->settingsRequested();
    QPointer<QQuickWindow> reopened = settingsWindow();
    REQUIRE(reopened);
    app().manager.reset();
    CHECK_FALSE(closed);
    checkSettingsTornDown(reopened);
}

TEST_CASE("Dock-wide actions are only available from empty dock space", "[context-menu]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    QFile desktop(directory.filePath(QStringLiteral("krema-context-test.desktop")));
    REQUIRE(desktop.open(QIODevice::WriteOnly));
    REQUIRE(desktop.write("[Desktop Entry]\nType=Application\nName=Context Menu Test\nExec=true\nIcon=application-x-executable\n") > 0);
    desktop.close();
    const auto oldLaunchers = app().model->pinnedLaunchers();
    const auto oldVisibility = app().settings->visibilityMode();
    const auto oldZoom = app().settings->maxZoomFactor();
    const auto restore = qScopeGuard([&] {
        app().model->setPinnedLaunchers(oldLaunchers);
        app().settings->setVisibilityMode(oldVisibility);
        app().settings->setMaxZoomFactor(oldZoom);
    });
    app().settings->setVisibilityMode(0);
    app().settings->setMaxZoomFactor(1.0);
    app().model->setPinnedLaunchers({QUrl::fromLocalFile(desktop.fileName()).toString()});
    restartDocks();
    auto *shell = app().manager->primaryShell();
    auto *view = shell->view();
    REQUIRE(QTest::qWaitForWindowExposed(view));
    auto *item = findItem(view->contentItem(), [](QQuickItem *candidate) {
        return candidate->property("displayName").isValid() && candidate->property("index").toInt() == 0;
    });
    REQUIRE(item);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return item->width() > 0 && item->height() > 0;
        },
        kTimeoutMs));

    // QtTest exercises QML routing but supplies no compositor input serial
    // for a Wayland popup grab. Inspect native labels before popup() instead.
    QStringList labels;
    bool interactionHeld = false;
    const auto connection = QObject::connect(shell->contextMenu(), &krema::DockContextMenu::openChanged, view, [&] {
        if (!shell->contextMenu()->isOpen()) {
            return;
        }
        interactionHeld = view->visibilityController()->isInteracting();
        labels.clear();
        for (auto *widget : QApplication::topLevelWidgets()) {
            if (auto *menu = qobject_cast<QMenu *>(widget); menu && !menu->isVisible()) {
                for (auto *action : menu->actions()) {
                    if (!action->isSeparator()) {
                        labels.append(action->text());
                    }
                }
            }
        }
    });
    const auto disconnect = qScopeGuard([&] {
        QObject::disconnect(connection);
    });
    QTest::mouseClick(view, Qt::RightButton, Qt::NoModifier, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    CHECK(labels.contains(QStringLiteral("Unpin from Dock")));
    CHECK_FALSE(labels.contains(QStringLiteral("Quit")));
    CHECK_FALSE(labels.contains(QStringLiteral("Quit Krema")));
    CHECK_FALSE(labels.contains(QStringLiteral("Settings...")));
    CHECK_FALSE(labels.contains(QStringLiteral("About Krema")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    auto *panel = findItem(view->contentItem(), [](QQuickItem *candidate) {
        return candidate->property("restEdgePos").isValid();
    });
    REQUIRE(panel);
    QTest::mouseClick(view, Qt::RightButton, Qt::NoModifier, panel->mapToScene(QPointF(2, 2)).toPoint());
    CHECK(labels == QStringList{QStringLiteral("Settings..."), QStringLiteral("About Krema"), QStringLiteral("Quit Krema")});
    CHECK(interactionHeld);
}

TEST_CASE("An idle empty dock receives compositor keyboard focus", "[context-menu][keyboard]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const auto oldLaunchers = app().model->pinnedLaunchers();
    const auto oldVisibility = app().settings->visibilityMode();
    const auto restore = qScopeGuard([&] {
        app().model->setPinnedLaunchers(oldLaunchers);
        app().settings->setVisibilityMode(oldVisibility);
    });
    app().model->setPinnedLaunchers({});
    app().settings->setVisibilityMode(0);
    restartDocks();
    auto *shell = app().manager->primaryShell();
    auto *view = shell->view();
    REQUIRE(QTest::qWaitForWindowExposed(view));
    // Let startup rendering settle: no icon animation may commit focus for us.
    QTest::qWait(200);
    shell->focusDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->isActive();
        },
        kTimeoutMs));
    REQUIRE(view->rootObject()->property("keyboardNavigating").toBool());
    REQUIRE(view->rootObject()->hasActiveFocus());
    QTest::keyClick(view, Qt::Key_Escape);
}

TEST_CASE("Settings combo dialogs support keyboard navigation and Escape, and search suppresses its Ctrl+F tooltip", "[settings][keyboard]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const int oldSingleClick = app().settings->singleWindowClickAction();
    const auto restore = qScopeGuard([&] {
        app().settings->setSingleWindowClickAction(oldSingleClick);
        if (auto *win = settingsWindow()) {
            win->close();
            (void)QTest::qWaitFor(
                [] {
                    return settingsWindow() == nullptr;
                },
                kTimeoutMs);
        }
    });

    app().settings->setSingleWindowClickAction(0);
    openSettingsFrom(app().manager->primaryShell());
    auto *window = settingsWindow();
    REQUIRE(window);
    REQUIRE(QTest::qWaitForWindowExposed(window));

    // U1: SearchField suppresses ActionTextField's floating "Ctrl+F" tooltip
    // when hovered while preserving Ctrl+F focus.
    auto *searchField = findItem(window->contentItem(), [](QQuickItem *item) {
        return item->objectName() == QLatin1String("settingsSearchField");
    });
    REQUIRE(searchField);
    window->requestActivate();
    REQUIRE(QTest::qWaitForWindowActive(window, kTimeoutMs));
    const QPointF searchCenter = searchField->mapToScene(QPointF(searchField->width() / 2.0, searchField->height() / 2.0));
    QTest::mouseMove(window, searchCenter.toPoint());
    QTest::qWait(800);
    for (QObject *child : searchField->findChildren<QObject *>()) {
        if (child->metaObject()->indexOfProperty("visible") >= 0 && QString::fromLatin1(child->metaObject()->className()).contains(QLatin1String("ToolTip"))) {
            CHECK_FALSE(child->property("visible").toBool());
        }
    }
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return searchField->hasActiveFocus();
        },
        kTimeoutMs));

    // B1: Open Behavior → Single window click action dialog and drive with keyboard.
    showPage(QStringLiteral("Behavior"), QStringLiteral("Single window click action"));
    auto *comboRow = findInSettings(QStringLiteral("Single window click action"), "activated(int)", true);
    REQUIRE(comboRow);

    const auto findSelectionList = [&] {
        return findItem(window->contentItem(), [](QQuickItem *item) {
            return item->objectName() == QLatin1String("selectionList");
        });
    };

    QMetaObject::invokeMethod(comboRow, "clicked");
    QQuickItem *selectionList = nullptr;
    REQUIRE(QTest::qWaitFor(
        [&] {
            selectionList = findSelectionList();
            return selectionList && selectionList->isVisible() && selectionList->hasActiveFocus();
        },
        kTimeoutMs));
    CHECK(selectionList->property("currentIndex").toInt() == 0);

    // Down + Return selects "Minimize active window" (index 1) and closes dialog.
    QTest::keyClick(window, Qt::Key_Down);
    CHECK(selectionList->property("currentIndex").toInt() == 1);
    QTest::keyClick(window, Qt::Key_Return);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return app().settings->singleWindowClickAction() == 1 && findSelectionList() == nullptr;
        },
        kTimeoutMs));
    // Closing the combo dialog must keep Settings open.
    CHECK(settingsWindow() == window);

    // Reopen, move Up, then Escape: closes only the dialog without changing the setting.
    QMetaObject::invokeMethod(comboRow, "clicked");
    REQUIRE(QTest::qWaitFor(
        [&] {
            selectionList = findSelectionList();
            return selectionList && selectionList->isVisible() && selectionList->hasActiveFocus();
        },
        kTimeoutMs));
    QTest::keyClick(window, Qt::Key_Up);
    CHECK(selectionList->property("currentIndex").toInt() == 0);
    QTest::keyClick(window, Qt::Key_Escape);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return findSelectionList() == nullptr;
        },
        kTimeoutMs));
    CHECK(settingsWindow() == window);
    CHECK(app().settings->singleWindowClickAction() == 1);
    CHECK(g_settingsQmlWarnings.isEmpty());
}

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();
    // As in Application::run(): opt into the layer-shell platform plugin
    // (what the deprecated LayerShellQt::Shell::useLayerShell() did).
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    g_previousHandler = qInstallMessageHandler(messageHandler);

    return Catch::Session().run(argc, argv);
}
