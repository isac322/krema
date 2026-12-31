// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Settings dialog lifecycle across dock shell rebuilds (issue #16).
//
// Drives the real settings QML (SettingsDialog.qml and its pages under
// qml/settings/) and the real MultiDockManager against a KWin virtual
// compositor. Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY,
// a private session bus and throwaway XDG directories.

#include "../isolatedsession.h"
#include "../waitlimit.h"
#include "app/application.h"

#include "config/decorations.h"
#include "config/menulayout.h"
#include "krema.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/recentapps.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/edgetrigger.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"
#include "shell/previewcontroller.h"
#include "shell/settingshistory.h"
#include "shell/settingswindow.h"
#include "style/backgroundstyle.h"
#include "utils/surfacegeometry.h"

#include "config/screensettings.h"
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <KAboutData>
#include <KConfig>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KService>
#include <KSycoca>
#include <Kirigami/Platform/Units>

#include <QAccessible>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMenu>
#include <QPointer>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QSet>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QtQml>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include <sys/inotify.h>
#include <unistd.h>

// Static library resources must be initialized from the global namespace.
static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

using krema::DockShell;
using krema::MultiDockManager;

using krema::test::kTimeoutMs;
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

App *g_app = nullptr;

App &app()
{
    static App *instance = g_app = [] {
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
        krema::registerDecorations(settings);
        krema::registerMenuLayout(settings);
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

// Name a settings control goes by: the accessible name or output name it was
// given apart from its label, else its label.
QString controlName(const QQuickItem *item)
{
    for (const char *property : {"accessibleName", "outputName"}) {
        if (const QString name = item->property(property).toString(); !name.isEmpty()) {
            return name;
        }
    }
    return item->property("text").toString();
}

// Item in the open settings dialog named @p text (see controlName()) and, when
// @p signal is given, that exposes it (a sidebar entry's clicked(), a choice
// card's chosen(), a display's activated(), ...). @p extra narrows the match
// further.
// Items outside the window's item tree are found through its QObject tree.
QQuickItem *findInSettings(const QString &text, const char *signal, bool mustBeVisible, const std::function<bool(QQuickItem *)> &extra = {})
{
    auto *window = settingsWindow();
    if (!window) {
        return nullptr;
    }
    const auto match = [&](QQuickItem *item) {
        return (!mustBeVisible || item->isVisible()) && controlName(item) == text && (!signal || item->metaObject()->indexOfSignal(signal) >= 0)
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

// Accessible names of the monitor mode cards on the "Displays & Desktops" page
// (MonitorsPage.qml), indexed by MultiDockManager::MonitorMode.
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
    showPage(QStringLiteral("Displays & Desktops"), monitorModeCard(MultiDockManager::PrimaryOnly));
}

void chooseMonitorMode(MultiDockManager::MonitorMode mode)
{
    chooseCard(monitorModeCard(mode));
}

// Screen edge zone labels on the "Position" page (LayoutPage.qml
// edgeNames), indexed by the kcfg Edge enum.
QString edgeZoneText(int edge)
{
    static const QStringList names{QStringLiteral("Top"), QStringLiteral("Bottom"), QStringLiteral("Left"), QStringLiteral("Right")};
    return names.at(edge);
}

// Picks a screen edge the way a click on the miniature screen does: the edge
// zone's clicked() runs its onClicked handler, which writes DockSettings.edge.
void chooseEdge(int edge)
{
    auto *zone = findInSettings(edgeZoneText(edge), "clicked()", true, [](QQuickItem *item) {
        return item->property("isHorizontalEdge").isValid();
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

// The check box of output @p name: a display on the stage, or a saved output
// that is not connected.
QQuickItem *outputCheckBox(const QString &name)
{
    QQuickItem *control = nullptr;
    REQUIRE(QTest::qWaitFor(
        [&] {
            control = findInSettings(name, "activated()", true);
            return control != nullptr;
        },
        kTimeoutMs));
    return control;
}

bool hasVisibleAlert(QAccessibleInterface *iface)
{
    if (!iface || !iface->isValid()) {
        return false;
    }
    if (iface->role() == QAccessible::AlertMessage && !iface->state().invisible) {
        return true;
    }
    const int count = iface->childCount();
    for (int i = 0; i < count; ++i) {
        if (hasVisibleAlert(iface->child(i))) {
            return true;
        }
    }
    return false;
}

// Waits until the settings window shows an alert message, or none.
bool waitForAlert(QQuickWindow *dialog, bool shown)
{
    return QTest::qWaitFor(
        [&] {
            return hasVisibleAlert(QAccessible::queryAccessibleInterface(dialog)) == shown;
        },
        kTimeoutMs);
}

// Turns a display on or off the way a click on its check box on the stage does.
void setOutputSelected(const QString &name, bool selected)
{
    auto *control = outputCheckBox(name);
    REQUIRE(control->property("checked").toBool() != selected);
    QPointer<QQuickItem> guard(control);
    REQUIRE(QMetaObject::invokeMethod(control, "activated"));
    // The check box survives the docks it adds or removes, and shows the result.
    REQUIRE(guard);
    CHECK(control->property("checked").toBool() == selected);
}

// Waits until the items of @p window are laid out after what changed before the
// call. One turn of the event loop can take long on a busy machine.
bool laidOut(QQuickWindow *window)
{
    // Emitted on this thread, after the items are polished.
    QSignalSpy frame(window, &QQuickWindow::afterAnimating);
    window->update();
    return QTest::qWaitFor(
        [&frame] {
            return !frame.isEmpty();
        },
        kTimeoutMs);
}

// Waits until the page of the settings window @p dialog has its final place, so
// that a position read from it is still right when it is pressed.
void waitForPageAtRest(QQuickWindow *dialog)
{
    const auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);
    // KWin fits a new window to the screen, and activates it last.
    const bool active = QTest::qWaitForWindowActive(dialog, kTimeoutMs);
    const auto *focused = QGuiApplication::focusWindow();
    INFO("exposed: " << dialog->isExposed() << ", keyboard focus: " << (focused ? focused->title().toStdString() : "no window"));
    REQUIRE(active);
    // The page fades in while it slides to its place.
    REQUIRE(QTest::qWaitFor(
        [loader] {
            return loader->opacity() == 1.0;
        },
        kTimeoutMs));
    REQUIRE(laidOut(dialog));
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

    // The selection starts from the display that shows the dock, so nothing
    // moves.
    CHECK(app().settings->selectedOutputs() == QStringList{primary});
    REQUIRE(app().manager->shells().size() == 1);
    QPointer<DockShell> origin = shellForOutput(primary);
    REQUIRE(origin);

    // The last display showing the dock cannot be turned off: the click is
    // answered with a message that goes away again.
    CHECK(waitForAlert(dialog, false));
    auto *lastDisplay = outputCheckBox(primary);
    REQUIRE(QMetaObject::invokeMethod(lastDisplay, "activated"));
    CHECK(lastDisplay->property("checked").toBool());
    CHECK(app().settings->selectedOutputs() == QStringList{primary});
    REQUIRE(app().manager->shells().size() == 1);
    REQUIRE(shellForOutput(primary) == origin);
    CHECK(waitForAlert(dialog, true));
    CHECK(waitForAlert(dialog, false));

    // With only a disconnected output selected the same dock stays as the
    // fallback, with a warning, and selecting the fallback's own output adopts
    // the existing shell.
    const auto disconnected = QStringLiteral("disconnected-output");
    app().settings->setSelectedOutputs({disconnected});
    REQUIRE(app().manager->shells().size() == 1);
    REQUIRE(shellForOutput(primary) == origin);
    CHECK(waitForAlert(dialog, true));
    setOutputSelected(primary, true);
    REQUIRE(shellForOutput(primary) == origin);
    CHECK(app().settings->selectedOutputs() == QStringList{disconnected, primary});
    CHECK(waitForAlert(dialog, false));

    // The disconnected output can be removed from the selection.
    REQUIRE(QMetaObject::invokeMethod(outputCheckBox(disconnected), "activated"));
    CHECK(app().settings->selectedOutputs() == QStringList{primary});
    REQUIRE(shellForOutput(primary) == origin);

    // Adding a second output must preserve the first dock while the new one
    // inherits the dialog's interaction lock.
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

TEST_CASE("Recent colors survive closing settings", "[settings][recent-colors]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const auto settingsObject = [] {
        return qmlContext(settingsWindow())->contextProperty(QStringLiteral("SettingsWindow")).value<QObject *>();
    };
    const auto close = [] {
        closeSettings();
        REQUIRE(QTest::qWaitFor(
            [] {
                return settingsWindowObjectCount() == 0;
            },
            kTimeoutMs));
        // The QML engine goes in a queued call after the window.
        QTest::qWait(50);
    };

    openSettingsFrom(app().manager->primaryShell());
    for (const char *color : {"#000001", "#000002", "#000003", "#000004", "#000005", "#000006", "#000007", "#000003"}) {
        QMetaObject::invokeMethod(settingsObject(), "rememberColor", Q_ARG(QString, QString::fromLatin1(color)));
    }
    close();

    openSettingsFrom(app().manager->primaryShell());
    // Latest first, no duplicates, at most six.
    CHECK(settingsObject()->property("recentColors").toStringList()
          == QStringList{QStringLiteral("#000003"),
                         QStringLiteral("#000007"),
                         QStringLiteral("#000006"),
                         QStringLiteral("#000005"),
                         QStringLiteral("#000004"),
                         QStringLiteral("#000002")});
    close();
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
    showPage(QStringLiteral("Look"), QStringLiteral("Match Plasma"));

    // QA-06: every style is available on this system, so none of the five
    // style cards is marked unavailable. Liquid Glass needs KWin 6.6.
    static const QStringList styles{QStringLiteral("Match Plasma"),
                                    QStringLiteral("Transparent"),
                                    QStringLiteral("Tinted"),
                                    QStringLiteral("Acrylic"),
                                    QStringLiteral("Liquid Glass")};
    for (const auto &style : styles) {
        INFO("style " << style.toStdString());
        auto *card = findCard(style);
        REQUIRE(card);
        CHECK(card->property("available").toBool() == card->property("unmetKWin").toString().isEmpty());
    }
    CHECK(g_qmlErrors.isEmpty());
}

TEST_CASE("A style that needs a newer KWin says so and cannot be chosen", "[settings][panel-style]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const auto glass = static_cast<int>(krema::BackgroundStyleType::LiquidGlass);
    const auto acrylic = static_cast<int>(krema::BackgroundStyleType::Acrylic);
    app().settings->setBackgroundStyle(glass);
    openSettingsFrom(app().manager->primaryShell());
    showPage(QStringLiteral("Look"), QStringLiteral("Match Plasma"));

    auto *card = findCard(QStringLiteral("Liquid Glass"));
    REQUIRE(card);
    card->setProperty("minimumKWin", QStringLiteral("99.0"));
    REQUIRE(QTest::qWaitFor(
        [card] {
            return !card->property("available").toBool();
        },
        kTimeoutMs));
    const QString reason = card->property("unavailableReason").toString();
    INFO(reason.toStdString());
    CHECK(reason.startsWith(QStringLiteral("Needs KWin 99.0 or newer. This is KWin 6.")));
    // The choice from before stays.
    CHECK(card->property("checked").toBool());
    CHECK(app().settings->backgroundStyle() == glass);

    auto *other = findCard(QStringLiteral("Acrylic"));
    REQUIRE(other);
    const auto press = [](QQuickItem *item) {
        item->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(item->window(), Qt::Key_Space);
    };
    press(other);
    CHECK(app().settings->backgroundStyle() == acrylic);
    press(card);
    CHECK(app().settings->backgroundStyle() == acrylic);
    CHECK_FALSE(card->property("checked").toBool());
    CHECK(other->property("checked").toBool());
    app().settings->setBackgroundStyle(static_cast<int>(krema::BackgroundStyleType::PanelInherit));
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
    QObject::connect(
        previewController,
        &QObject::destroyed,
        oldShell->view(),
        [&] {
            previewDestroyedAfterRoot = dockRoot.isNull();
        },
        Qt::DirectConnection);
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
    showPage(QStringLiteral("Position"), edgeZoneText(0));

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
    REQUIRE(!modules.isEmpty());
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
        INFO(g_settingsQmlWarnings.join(QLatin1Char('\n')).toStdString());
        CHECK(g_settingsQmlWarnings.isEmpty());
        g_settingsQmlWarnings.clear();
    }

    // The former "About KDE" page is part of About.
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("aboutkde")));
    CHECK(dialog->property("currentModule").toString() == QLatin1String("about"));

    closeSettings();
    CHECK(g_settingsQmlWarnings.isEmpty());
}

TEST_CASE("Opening settings and visiting every page reads the wallpaper file once", "[settings][wallpaper]")
{
    resetTo(MultiDockManager::PrimaryOnly);

    // Larger than any stage and than the size Settings keeps.
    QTemporaryDir directory;
    REQUIRE(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("a wall%20paper #1.png"));
    QImage picture(4000, 2500, QImage::Format_RGB32);
    picture.fill(Qt::darkCyan);
    REQUIRE(picture.save(path));

    KConfig plasma(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"), KConfig::NoGlobals);
    auto containment = plasma.group(QStringLiteral("Containments")).group(QStringLiteral("1"));
    containment.writeEntry("plugin", "org.kde.plasma.folder");
    containment.writeEntry("lastScreen", 0);
    containment.writeEntry("wallpaperplugin", "org.kde.image");
    containment.group(QStringLiteral("Wallpaper"))
        .group(QStringLiteral("org.kde.image"))
        .group(QStringLiteral("General"))
        .writeEntry("Image", QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded));
    REQUIRE(plasma.sync());
    const auto restore = qScopeGuard([&] {
        plasma.deleteGroup(QStringLiteral("Containments"));
        plasma.sync();
    });

    const int watcher = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    REQUIRE(watcher >= 0);
    const auto closeWatcher = qScopeGuard([watcher] {
        close(watcher);
    });
    // With the closes in between: the kernel merges equal events in a row.
    REQUIRE(inotify_add_watch(watcher, QFile::encodeName(path).constData(), IN_OPEN | IN_CLOSE) >= 0);

    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);

    const auto wallpaperShown = [&dialog] {
        return findItem(dialog->contentItem(),
                        [](QQuickItem *item) {
                            return item->isVisible() && item->property("source").toUrl().toString().contains(QLatin1String("wall"))
                                && item->property("status").toInt() == 1 /* Image.Ready */;
                        })
            != nullptr;
    };
    for (const char *moduleId : {"items", "menu", "icons", "layout", "panelstyle", "shadow", "animations", "behavior", "monitors", "preview"}) {
        CAPTURE(moduleId);
        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QString::fromLatin1(moduleId)));
        CHECK(QTest::qWaitFor(wallpaperShown, kTimeoutMs));
        QTest::qWait(300);
    }
    // Neither a resize nor another stage size decodes it again.
    dialog->resize(dialog->size() + QSize(300, 200));
    QTest::qWait(500);
    closeSettings();

    // Events of a watched file carry no name, so all have the same size.
    int opened = 0;
    for (inotify_event event; read(watcher, &event, sizeof(event)) == sizeof(event);) {
        opened += (event.mask & IN_OPEN) != 0;
    }
    CHECK(opened == 1);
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

/// Whether every shown control called @p name can be used, or nothing if there is none.
std::optional<bool> accessibleEnabled(QAccessibleInterface *iface, const QString &name)
{
    if (!iface || !iface->isValid()) {
        return std::nullopt;
    }
    std::optional<bool> enabled;
    if (iface->text(QAccessible::Name) == name && !iface->state().invisible) {
        enabled = !iface->state().disabled;
    }
    for (int i = 0; i < iface->childCount(); ++i) {
        if (const auto below = accessibleEnabled(iface->child(i), name)) {
            enabled = enabled.value_or(true) && *below;
        }
    }
    return enabled;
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

TEST_CASE("Transparent disables the panel's height handle and keeps the height", "[settings][shadow]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([=, enabled = settings->shadowEnabled(), style = settings->backgroundStyle(), elevation = settings->shadowElevation()] {
        settings->setShadowEnabled(enabled);
        settings->setBackgroundStyle(style);
        settings->setShadowElevation(elevation);
    });
    settings->setShadowEnabled(true);
    settings->setShadowElevation(4);
    settings->setBackgroundStyle(2); // Tinted
    g_settingsQmlWarnings.clear();
    g_qmlErrors.clear();

    openSettingsFrom(app().manager->primaryShell());
    const QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
    const auto usable = [&dialog](const QString &name) {
        return dialog ? accessibleEnabled(QAccessible::queryAccessibleInterface(dialog), name) : std::nullopt;
    };
    const QString panel = QStringLiteral("Panel elevation");
    const QString icons = QStringLiteral("Icon elevation");
    REQUIRE(QTest::qWaitFor(
        [&] {
            return usable(panel) == true;
        },
        kTimeoutMs));

    settings->setBackgroundStyle(1); // Transparent
    CHECK(usable(panel) == false);
    CHECK(usable(icons) == true);
    CHECK(settings->shadowElevation() == 4);

    settings->setBackgroundStyle(2);
    CHECK(usable(panel) == true);
    CHECK(g_settingsQmlWarnings.isEmpty());
    CHECK(g_qmlErrors.isEmpty());

    closeSettings();
    REQUIRE(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));
}

TEST_CASE("A light mood lifts the icons of Transparent and keeps the panel's height", "[settings][shadow]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([=,
                                      enabled = settings->shadowEnabled(),
                                      style = settings->backgroundStyle(),
                                      panel = settings->shadowElevation(),
                                      icons = settings->shadowIconElevation(),
                                      x = settings->shadowLightX(),
                                      y = settings->shadowLightY(),
                                      z = settings->shadowLightZ(),
                                      radius = settings->shadowLightRadius(),
                                      intensity = settings->shadowIntensity()] {
        settings->setShadowEnabled(enabled);
        settings->setBackgroundStyle(style);
        settings->setShadowElevation(panel);
        settings->setShadowIconElevation(icons);
        settings->setShadowLightX(x);
        settings->setShadowLightY(y);
        settings->setShadowLightZ(z);
        settings->setShadowLightRadius(radius);
        settings->setShadowIntensity(intensity);
    });
    settings->setShadowEnabled(true);
    settings->setShadowElevation(4);
    settings->setShadowIconElevation(0);
    settings->setBackgroundStyle(1); // Transparent

    openSettingsFrom(app().manager->primaryShell());
    const QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
    QPointer<QQuickItem> evening;
    REQUIRE(QTest::qWaitFor(
        [&] {
            evening = findCard(QStringLiteral("Evening"));
            return !evening.isNull();
        },
        kTimeoutMs));

    QMetaObject::invokeMethod(evening, "chosen");
    CHECK(settings->shadowIconElevation() > 0);
    CHECK(settings->shadowElevation() == 4);
    CHECK(evening->property("checked").toBool());

    settings->setBackgroundStyle(2); // Tinted
    CHECK(settings->shadowElevation() == 4);

    closeSettings();
    REQUIRE(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));
}

TEST_CASE("The shadow of the light scene keeps its resolution during a drag", "[settings][shadow]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([=,
                                      enabled = settings->shadowEnabled(),
                                      style = settings->backgroundStyle(),
                                      panel = settings->shadowElevation(),
                                      icons = settings->shadowIconElevation(),
                                      x = settings->shadowLightX(),
                                      y = settings->shadowLightY(),
                                      z = settings->shadowLightZ()] {
        settings->setShadowEnabled(enabled);
        settings->setBackgroundStyle(style);
        settings->setShadowElevation(panel);
        settings->setShadowIconElevation(icons);
        settings->setShadowLightX(x);
        settings->setShadowLightY(y);
        settings->setShadowLightZ(z);
    });
    // Both layers high under the lowest lamp throw the longest shadows.
    settings->setShadowEnabled(true);
    settings->setBackgroundStyle(2); // Tinted
    settings->setShadowElevation(50);
    settings->setShadowIconElevation(30);
    settings->setShadowLightX(0);
    settings->setShadowLightY(-150);
    settings->setShadowLightZ(100);

    openSettingsFrom(app().manager->primaryShell());
    const QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
    QPointer<QQuickItem> scene;
    REQUIRE(QTest::qWaitFor(
        [&] {
            scene = findItem(dialog->contentItem(), [](QQuickItem *item) {
                return item->property("parked").isValid();
            });
            return scene && !scene->property("parked").toBool() && settingsShowsAccessible(dialog, QStringLiteral("Icon elevation"));
        },
        kTimeoutMs));
    // The grip moves with the window's size, farther than a press may miss it.
    waitForPageAtRest(dialog);
    const QPointer<QQuickItem> shadow = findItem(scene, [](QQuickItem *item) {
        return item->property("neededMargin").isValid();
    });
    REQUIRE(shadow);
    const auto margin = [&shadow] {
        return shadow->property("margin").toReal();
    };
    const qreal usual = shadow->property("panelMargin").toReal();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return margin() > usual && scene->property("power").toReal() == 1;
        },
        kTimeoutMs));
    const qreal large = margin();

    const auto grip = [&] {
        return scene->mapToScene(scene->property("iconGripCenter").toPointF()).toPoint();
    };
    // Down to flat icons: smaller only once the handle is let go.
    QPoint from = grip();
    QTest::mouseMove(dialog, from);
    QTest::mousePress(dialog, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(dialog, from + QPoint(0, 60));
    QTest::mouseMove(dialog, from + QPoint(0, 150));
    REQUIRE(scene->property("dragging").toBool());
    REQUIRE(settings->shadowIconElevation() == 0);
    CHECK(shadow->property("neededMargin").toReal() < large);
    CHECK(margin() == large);
    QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, from + QPoint(0, 150));
    CHECK(QTest::qWaitFor(
        [&] {
            return margin() == usual;
        },
        kTimeoutMs));

    // Up again: larger at once, so that no shadow is cut off.
    from = grip();
    QTest::mouseMove(dialog, from);
    QTest::mousePress(dialog, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(dialog, from - QPoint(0, 60));
    QTest::mouseMove(dialog, from - QPoint(0, 150));
    REQUIRE(settings->shadowIconElevation() == 30);
    CHECK(scene->property("dragging").toBool());
    CHECK(margin() == large);
    QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, from - QPoint(0, 150));

    closeSettings();
    REQUIRE(QTest::qWaitFor(
        [] {
            return settingsWindowObjectCount() == 0;
        },
        kTimeoutMs));
}

// Regression for Settings Shadow 3D stage teardown UAF: unloading a QtQuick3D
// View3D through a QQuickLoader while the QQuickWindow stays open clears
// window() before ~QQuick3DViewport(), scheduling evaluateEol() on the GUI
// thread and freeing backend material/root nodes while QSGRenderThread still
// renders the sub-scenegraph. Under MALLOC_PERTURB_=85 this crashes
// deterministically unless the 3D scene stays window-bound until close: it is
// mounted on the Light & Shadow page, also while the shadow is off, and parked
// in the window while another page is shown.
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
    // The scene is there with its lamp unlit: the lamp is a button and the
    // light's handles are gone.
    REQUIRE(QTest::qWaitFor(
        [&dialog] {
            return settingsShowsAccessible(dialog, QStringLiteral("Turn on the light"));
        },
        kTimeoutMs));
    const QPointer<QQuickItem> scene = findItem(dialog->contentItem(), [](QQuickItem *item) {
        return item->property("parked").isValid();
    });
    REQUIRE(scene);
    CHECK_FALSE(scene->property("parked").toBool());
    CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Light position")));
    CHECK_FALSE(settingsShowsAccessible(dialog, QStringLiteral("Panel elevation")));

    app().settings->setShadowEnabled(true);
    REQUIRE(QTest::qWaitFor(
        [&dialog] {
            return settingsShowsAccessible(dialog, QStringLiteral("Light position")) && settingsShowsAccessible(dialog, QStringLiteral("Panel elevation"));
        },
        kTimeoutMs));
    CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Turn on the light")));
    QTest::qWait(80);

    for (int i = 0; i < 12; ++i) {
        // Turning the shadow off keeps the scene mounted.
        app().settings->setShadowEnabled(false);
        QTest::qWait(45);
        REQUIRE(scene);
        CHECK_FALSE(scene->property("parked").toBool());
        CHECK(settingsShowsAccessible(dialog, QStringLiteral("Turn on the light")));
        CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Light position")));
        CHECK_FALSE(settingsShowsAccessible(dialog, QStringLiteral("Panel elevation")));

        // Light the lamp again, then unload ShadowPage via contentLoader.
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
        // The page is gone; its scene is parked, never leaving the window.
        REQUIRE(scene);
        CHECK(scene->property("parked").toBool());
        CHECK_FALSE(scene->isVisible());
        CHECK(scene->window() == dialog);
        CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Light position")));
        CHECK_FALSE(settingsExposesAccessible(dialog, QStringLiteral("Panel elevation")));

        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("shadow")));
        waitPageReady();
        REQUIRE(QTest::qWaitFor(
            [&dialog] {
                return settingsShowsAccessible(dialog, QStringLiteral("Light position")) && settingsShowsAccessible(dialog, QStringLiteral("Panel elevation"));
            },
            kTimeoutMs));
        // The very same scene is mounted again.
        REQUIRE(scene);
        CHECK_FALSE(scene->property("parked").toBool());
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
    // The dock on the Window Previews stage follows the pointer; the one on
    // Size & Zoom holds a pose.
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("preview")));
    REQUIRE(QTest::qWaitFor(
        [loader] {
            return loader->property("status").toInt() == 1 /* Loader.Ready */ && loader->property("item").value<QQuickItem *>();
        },
        kTimeoutMs));
    waitForPageAtRest(dialog);

    // The stage's miniature: the largest visible MiniDock in the page's
    // visual tree that zooms. The one on the "Background players" card does not.
    QQuickItem *dock = nullptr;
    QList<QQuickItem *> items{loader->property("item").value<QQuickItem *>()};
    for (qsizetype i = 0; i < items.size(); ++i) {
        auto *item = items.at(i);
        items.append(item->childItems());
        if (item->metaObject()->indexOfProperty("panelItem") >= 0 && item->metaObject()->indexOfProperty("restStart") >= 0 && item->isVisible()
            && item->property("maxZoomFactor").toReal() > 1.0 && (!dock || item->width() * item->height() > dock->width() * dock->height())) {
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
    // The zoom glides from the posed icon to the pointer first.
    const qreal pointer = dock->mapFromScene(QPointF(from, y)).x() - dock->property("restStart").toReal();
    REQUIRE(QTest::qWaitFor(
        [dock, pointer] {
            return dock->property("hovered").toBool() && dock->property("zoomAmount").toReal() == 1.0
                && qAbs(dock->property("cursor").toReal() - pointer) < 0.01;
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

// The largest visible MiniDock of the open settings page (its hero preview).
static QQuickItem *findPreviewDock()
{
    QQuickItem *dock = nullptr;
    auto *dialog = settingsWindow();
    QList<QQuickItem *> items{dialog ? dialog->contentItem() : nullptr};
    for (qsizetype i = 0; i < items.size(); ++i) {
        auto *item = items.at(i);
        if (!item) {
            continue;
        }
        items.append(item->childItems());
        if (item->metaObject()->indexOfProperty("panelItem") >= 0 && item->metaObject()->indexOfProperty("restStart") >= 0 && item->isVisible()
            && (!dock || item->width() * item->height() > dock->width() * dock->height())) {
            dock = item;
        }
    }
    return dock;
}

// The border color the hero preview draws.
static QColor previewBorderColor()
{
    auto *panel = findItem(findPreviewDock(), [](QQuickItem *item) {
        return item->metaObject()->indexOfProperty("fillColor") >= 0;
    });
    return panel ? panel->property("borderColor").value<QColor>() : QColor();
}

TEST_CASE("Panel colors follow the accent color once it is saved", "[settings][border]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    app().settings->setBorderEnabled(true);
    app().settings->setBorderColorSource(1);
    app().settings->setUseAccentColor(true);
    openSettingsFrom(app().manager->primaryShell());
    showPage(QStringLiteral("Look"), QStringLiteral("Match Plasma"));
    const auto *view = app().manager->primaryShell()->view();

    KConfig globals(QStringLiteral("kdeglobals"));
    KConfigGroup selection = globals.group(QStringLiteral("Colors:Selection"));
    // Set up by main(); the user's color scheme must stay untouched.
    REQUIRE(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation).startsWith(QDir::tempPath()));
    const bool hadEntry = selection.hasKey("BackgroundNormal");
    const QString previousEntry = selection.readEntry("BackgroundNormal", QString());
    const auto restore = qScopeGuard([&] {
        if (hadEntry) {
            selection.writeEntry("BackgroundNormal", previousEntry, KConfig::Notify);
        } else {
            selection.deleteEntry("BackgroundNormal", KConfig::Notify);
        }
        globals.sync();
        app().settings->setUseAccentColor(false);
        app().settings->setBorderEnabled(false);
    });

    // Only the config changes: no palette event, as when that event arrived
    // before kdeglobals was written.
    for (const QColor accent : {QColor(162, 29, 29), QColor(28, 141, 29)}) {
        INFO("accent " << accent.name().toStdString());
        selection.writeEntry("BackgroundNormal", accent, KConfig::Notify);
        REQUIRE(globals.sync());

        const auto dockFollows = [&] {
            const auto background = view->property("backgroundColor").value<QColor>();
            return view->rootObject() && view->borderColor() == accent && background.rgb() == accent.rgb();
        };
        CHECK(QTest::qWaitFor(dockFollows, kTimeoutMs));
        auto *dockPanel = findItem(view->rootObject(), [](QQuickItem *item) {
            return item->metaObject()->indexOfProperty("fillColor") >= 0;
        });
        REQUIRE(dockPanel);
        CHECK(QTest::qWaitFor(
            [&] {
                return dockPanel->property("borderColor").value<QColor>() == accent && previewBorderColor() == accent;
            },
            kTimeoutMs));
    }

    closeSettings();
    CHECK(g_qmlErrors.isEmpty());
}

// The panel keeps its place when only its border changes, but the blur behind
// it must not reach under the border.
TEST_CASE("A border change at rest renews the blur region", "[settings][border]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, width = settings->borderWidth()] {
        settings->setBorderWidth(width);
        settings->setBorderEnabled(false);
    });
    settings->setBorderEnabled(true);
    settings->setBorderWidth(1);
    QTest::qWait(500);
    QSignalSpy applied(app().manager->primaryShell()->view(), &krema::DockView::backgroundStyleTypeChanged);
    settings->setBorderWidth(6);
    CHECK(QTest::qWaitFor(
        [&] {
            return !applied.isEmpty();
        },
        kTimeoutMs));
    QTest::qWait(200);
    applied.clear();
    settings->setBorderEnabled(false);
    CHECK(QTest::qWaitFor(
        [&] {
            return !applied.isEmpty();
        },
        kTimeoutMs));
}

TEST_CASE("The preview falls back like the dock for an invalid border color", "[settings][border]")
{
    resetTo(MultiDockManager::PrimaryOnly);
    const QString defaultColor = app().settings->borderColor();
    app().settings->setBorderEnabled(true);
    app().settings->setBorderColorSource(2);
    openSettingsFrom(app().manager->primaryShell());
    showPage(QStringLiteral("Look"), QStringLiteral("Match Plasma"));
    const auto *view = app().manager->primaryShell()->view();

    for (const auto &value : {QStringLiteral("#40ff8000"), QStringLiteral("not a color"), QString()}) {
        INFO("BorderColor=" << value.toStdString());
        app().settings->setBorderColor(value);
        CHECK(view->borderColor().isValid());
        CHECK(previewBorderColor() == view->borderColor());
    }

    app().settings->setBorderColor(defaultColor);
    app().settings->setBorderColorSource(1);
    app().settings->setBorderEnabled(false);
    closeSettings();
    CHECK(g_qmlErrors.isEmpty());
}

// Waits until every miniature of @p page that poses with a magnified icon shows
// the zoom on that icon. The zoom glides there when another screen edge
// magnifies another icon.
static bool posesAtRest(QQuickItem *page)
{
    return QTest::qWaitFor(
        [page] {
            QList<QQuickItem *> items{page};
            for (qsizetype i = 0; i < items.size(); ++i) {
                const auto *item = items.at(i);
                items.append(item->childItems());
                if (item->metaObject()->indexOfProperty("cursorSlot") < 0 || item->property("hoveredIndex").toInt() < 0) {
                    continue;
                }
                if (item->property("cursorSlot").toReal() != item->property("focusIndex").toReal() || item->property("zoomAmount").toReal() != 1.0) {
                    return false;
                }
            }
            return true;
        },
        kTimeoutMs);
}

// The narrowest and widest spread at the smallest and highest zoom: the
// pictures fit their tiles, the hero dock and its handles fit the stage, the
// handles touch the dock as it is drawn and none covers another.
TEST_CASE("Size & Zoom pictures stay whole and their handles apart at the extremes", "[settings][preview-zoom]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings,
                                      size = settings->iconSize(),
                                      spacing = settings->iconSpacing(),
                                      zoom = settings->maxZoomFactor(),
                                      style = settings->zoomStyle(),
                                      spread = settings->zoomSpreadFactor(),
                                      shape = settings->zoomShape(),
                                      edge = settings->edge()] {
        settings->setIconSize(size);
        settings->setIconSpacing(spacing);
        settings->setMaxZoomFactor(zoom);
        settings->setZoomStyle(style);
        settings->setZoomSpreadFactor(spread);
        settings->setZoomShape(shape);
        settings->setZoomCurve({});
        settings->setEdge(edge);
    });

    resetTo(MultiDockManager::PrimaryOnly);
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
    settings->setZoomStyle(0);
    // Values of no preset unfold the pictures of the fine-tuning.
    settings->setZoomSpreadFactor(1.0);
    REQUIRE(QTest::qWaitFor(
        [loader] {
            QList<QQuickItem *> items{loader->property("item").value<QQuickItem *>()};
            for (qsizetype i = 0; i < items.size(); ++i) {
                const auto children = items.at(i)->childItems();
                if (items.at(i)->metaObject()->indexOfMethod("openAtOnce()") >= 0) {
                    return children.last()->isVisible() && children.last()->opacity() == 1.0;
                }
                items.append(children);
            }
            return false;
        },
        kTimeoutMs));

    const auto sceneRect = [](const QQuickItem *item) {
        return item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
    };
    for (int edge : {0, 1, 2, 3}) {
        for (const auto &[zoom, spread, shape, points] : {std::tuple{1.05, 0.6, 0, QList<int>{}},
                                                          std::tuple{8.0, 0.6, 0, QList<int>{}},
                                                          std::tuple{8.0, 2.4, 0, QList<int>{}},
                                                          std::tuple{8.0, 2.4, 1, QList<int>{}},
                                                          std::tuple{1.05, 0.6, 3, QList<int>{0, 0, 0, 0}},
                                                          std::tuple{8.0, 2.4, 3, QList<int>{100, 100, 100, 100}}}) {
            for (const auto &[iconSize, spacing] : {std::pair{24, 0}, std::pair{24, 64}, std::pair{96, 0}, std::pair{96, 64}}) {
                settings->setEdge(edge);
                settings->setMaxZoomFactor(zoom);
                settings->setZoomSpreadFactor(spread);
                settings->setZoomCurve(points);
                settings->setZoomShape(shape);
                settings->setIconSize(iconSize);
                settings->setIconSpacing(spacing);
                CAPTURE(edge, zoom, spread, shape, iconSize, spacing);

                auto *page = loader->property("item").value<QQuickItem *>();
                REQUIRE(laidOut(dialog));
                REQUIRE(posesAtRest(page));
                auto *stage = page->property("stageItem").value<QQuickItem *>();
                REQUIRE(stage);
                int tiles = 0;
                QQuickItem *hero = nullptr;
                QHash<QString, QQuickItem *> handles;
                QList<QQuickItem *> items{page};
                for (qsizetype i = 0; i < items.size(); ++i) {
                    auto *item = items.at(i);
                    items.append(item->childItems());
                    if (item->metaObject()->indexOfProperty("centerX") >= 0) {
                        handles.insert(item->property("settingName").toString(), item);
                    }
                    if (item->metaObject()->indexOfProperty("zoomSpreadFactor") < 0 || item->metaObject()->indexOfProperty("panelItem") < 0) {
                        continue;
                    }
                    if (!std::isnan(item->property("playedSlot").toReal())) {
                        continue; // plays on a zoom animation tile, which is no card tile
                    }
                    if (item->property("count").toInt() > 5) {
                        continue; // the full dock, which may leave its tile
                    }
                    // The stage, or the card tile that clips the miniature.
                    const bool onStage = stage->isAncestorOf(item);
                    auto *frame = onStage ? stage : item->parentItem();
                    while (frame && !onStage && frame->metaObject()->indexOfProperty("measureTarget") < 0) {
                        frame = frame->parentItem();
                    }
                    REQUIRE(frame);
                    if (onStage) {
                        hero = item;
                    } else {
                        ++tiles;
                    }
                    for (const char *part : {"panelItem", "focusIcon"}) {
                        CAPTURE(onStage, part);
                        auto *drawn = item->property(part).value<QQuickItem *>();
                        REQUIRE(drawn);
                        CHECK(sceneRect(frame).adjusted(-0.5, -0.5, 0.5, 0.5).contains(sceneRect(drawn)));
                    }
                }
                CHECK(tiles == 5); // three presets and two ways of making room
                REQUIRE(hero);

                const auto centreOf = [&](const char *name) {
                    auto *handle = handles.value(QString::fromLatin1(name));
                    REQUIRE(handle);
                    return handle->parentItem()->mapToScene(QPointF(handle->property("centerX").toReal(), handle->property("centerY").toReal()));
                };
                const auto panel = sceneRect(hero->property("panelItem").value<QQuickItem *>());
                const auto icon = sceneRect(hero->property("focusIcon").value<QQuickItem *>());
                const auto corner = centreOf("Icon size");
                const auto crown = centreOf("Zoom factor");
                const QPointF centres[] = {corner, crown, centreOf("Icon spacing"), centreOf("Zoom spread")};
                for (std::size_t i = 0; i < std::size(centres); ++i) {
                    CHECK(sceneRect(stage).contains(centres[i]));
                    for (std::size_t j = 0; j < i; ++j) {
                        CAPTURE(i, j);
                        const QPointF apart = centres[i] - centres[j];
                        CHECK(std::max(std::abs(apart.x()), std::abs(apart.y())) > 32);
                    }
                }
                if (edge < 2) {
                    CHECK(std::abs(corner.x() - panel.right()) < 0.5);
                    CHECK(std::abs(crown.x() - icon.center().x()) < 0.5);
                } else {
                    CHECK(std::abs(corner.y() - panel.top()) < 0.5);
                    CHECK(std::abs(crown.y() - icon.center().y()) < 0.5);
                }
            }
        }
    }
    closeSettings();
}

// The fine-tuning of the zoom is folded away until it matters.
TEST_CASE("The fine-tuning of the zoom unfolds when something in it matters", "[settings][zoom]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, style = settings->zoomStyle(), shape = settings->zoomShape(), spread = settings->zoomSpreadFactor()] {
        settings->setZoomStyle(style);
        settings->setZoomShape(shape);
        settings->setZoomSpreadFactor(spread);
    });
    resetTo(MultiDockManager::PrimaryOnly);
    settings->setZoomStyle(0);
    settings->setZoomShape(0);

    QPointer<QQuickWindow> dialog;
    const auto fineTuning = [&]() -> QQuickItem * {
        auto *loader = dialog ? dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader")) : nullptr;
        QList<QQuickItem *> items;
        if (auto *page = loader ? loader->property("item").value<QQuickItem *>() : nullptr) {
            items.append(page);
        }
        for (qsizetype i = 0; i < items.size(); ++i) {
            if (items.at(i)->metaObject()->indexOfMethod("openAtOnce()") >= 0) {
                return items.at(i);
            }
            items.append(items.at(i)->childItems());
        }
        return nullptr;
    };
    const auto open = [&](double spread) {
        settings->setZoomSpreadFactor(spread);
        openSettingsFrom(app().manager->primaryShell());
        dialog = settingsWindow();
        REQUIRE(dialog);
        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
        REQUIRE(QTest::qWaitFor(
            [&] {
                return fineTuning() != nullptr;
            },
            kTimeoutMs));
    };
    const auto isOpen = [&] {
        return fineTuning()->property("expanded").toBool();
    };

    // A spread that no preset has, from an earlier Krema.
    open(1.5);
    CHECK(isOpen());
    closeSettings();

    open(1.2);
    CHECK_FALSE(isOpen());
    // From preset to preset it stays folded, whatever the order of the values.
    settings->setZoomShape(1);
    settings->setZoomSpreadFactor(1.5);
    QCoreApplication::processEvents();
    CHECK_FALSE(isOpen());

    // A search leads to a setting inside.
    QMetaObject::invokeMethod(dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"))->property("item").value<QQuickItem *>(),
                              "highlightSetting",
                              Q_ARG(QVariant, QStringLiteral("Curve")));
    CHECK(isOpen());

    // Folded by hand, it opens again when undo changes something in it.
    settings->setZoomSpreadFactor(2.0);
    QCoreApplication::processEvents();
    fineTuning()->setProperty("expanded", false);
    QMetaObject::invokeMethod(dialog, "undoChange");
    CHECK(QTest::qWaitFor(isOpen, kTimeoutMs));
    closeSettings();
}

TEST_CASE("The page scrolls to a section that unfolds, also without animations", "[settings][zoom]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, style = settings->zoomStyle(), shape = settings->zoomShape(), spread = settings->zoomSpreadFactor()] {
        settings->setZoomStyle(style);
        settings->setZoomShape(shape);
        settings->setZoomSpreadFactor(spread);
    });
    // A preset, so that the section is folded.
    settings->setZoomStyle(0);
    settings->setZoomShape(0);
    settings->setZoomSpreadFactor(1.2);
    resetTo(MultiDockManager::PrimaryOnly);

    // Where the page is once the section is open.
    const auto unfold = [](bool animated) {
        openSettingsFrom(app().manager->primaryShell());
        QPointer<QQuickWindow> dialog = settingsWindow();
        REQUIRE(dialog);
        auto *units = qmlEngine(dialog)->singletonInstance<Kirigami::Platform::Units *>("org.kde.kirigami.platform", "Units");
        REQUIRE(units);
        const auto restoreUnits = qScopeGuard([units, duration = units->longDuration()] {
            units->setLongDuration(duration);
        });
        units->setLongDuration(animated ? 250 : 0);
        dialog->resize(1024, 700);
        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
        QQuickItem *section = nullptr;
        REQUIRE(QTest::qWaitFor(
            [&] {
                section = findItem(dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader")), [](QQuickItem *item) {
                    return item->metaObject()->indexOfMethod("openAtOnce()") >= 0;
                });
                return section != nullptr;
            },
            kTimeoutMs));
        waitForPageAtRest(dialog);
        auto *scrolled = section->parentItem();
        while (scrolled && !scrolled->property("contentY").isValid()) {
            scrolled = scrolled->parentItem();
        }
        REQUIRE(scrolled);
        REQUIRE(scrolled->property("contentY").toDouble() == 0.0);

        auto *content = section->childItems().last();
        QMetaObject::invokeMethod(section->childItems().first(), "clicked");
        REQUIRE(QTest::qWaitFor(
            [content] {
                return content->height() > 0 && content->opacity() == 1.0;
            },
            kTimeoutMs));
        // The page scrolls after the layout, which shows with the next frame.
        REQUIRE(laidOut(dialog));
        REQUIRE(laidOut(dialog));
        const double position = scrolled->property("contentY").toDouble();
        closeSettings();
        return position;
    };
    const double animated = unfold(true);
    CHECK(animated > 100);
    CHECK(unfold(false) == animated);
}

// Saving waits for the disk, so a drag does not save its steps. Nothing it
// leaves behind may stay unsaved.
TEST_CASE("Settings are saved at once, and after a drag however it ends", "[settings][drag]")
{
    auto *settings = app().settings.get();
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kremarc");
    const auto restore = qScopeGuard([settings, size = settings->iconSize()] {
        settings->setIconSize(size);
        settings->save();
    });
    const auto stored = [&path] {
        return KConfig(path, KConfig::SimpleConfig).group(QStringLiteral("General")).readEntry("IconSize", 48);
    };
    const auto isSaved = [&] {
        return QTest::qWaitFor(
            [&] {
                return stored() == settings->iconSize();
            },
            kTimeoutMs);
    };
    resetTo(MultiDockManager::PrimaryOnly);
    settings->setIconSize(50);
    auto context = std::make_unique<QObject>();
    krema::Application::connectSettingsAutoSave(settings, context.get());

    // Without a pointer: keyboard, exact values, any other code.
    settings->setIconSize(52);
    CHECK(stored() == 52);

    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    const auto startDrag = [&] {
        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
        auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
        REQUIRE(loader);
        QQuickItem *handle = nullptr;
        REQUIRE(QTest::qWaitFor(
            [&] {
                auto *page = loader->property("item").value<QQuickItem *>();
                handle = findItem(page, [](QQuickItem *item) {
                    return item->metaObject()->indexOfProperty("centerX") >= 0 && item->property("exactKey").toString() == QLatin1String("iconSize");
                });
                return handle != nullptr && laidOut(dialog);
            },
            kTimeoutMs));
        waitForPageAtRest(dialog);
        const QPoint from = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();
        const int before = settings->iconSize();
        QTest::mouseMove(dialog, from);
        QTest::mousePress(dialog, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(dialog, from + QPoint(30, -10));
        REQUIRE(QTest::qWaitFor(
            [&] {
                return settings->iconSize() != before;
            },
            kTimeoutMs));
        return from + QPoint(30, -10);
    };

    SECTION("a step of a drag is not saved, the release is")
    {
        const QPoint at = startDrag();
        const int before = stored();
        settings->setIconSize(settings->iconSize() + 1);
        CHECK(stored() == before);
        QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, at);
        CHECK(isSaved());
    }
    SECTION("Escape")
    {
        const QPoint at = startDrag();
        QTest::keyClick(dialog, Qt::Key_Escape);
        CHECK(settings->iconSize() == 52);
        CHECK(isSaved());
        QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, at);
    }
    SECTION("the page goes away")
    {
        const QPoint at = startDrag();
        QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("about")));
        CHECK(isSaved());
        QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, at);
    }
    SECTION("the window closes and the release never comes")
    {
        startDrag();
        closeSettings();
        CHECK(isSaved());
        CHECK(QGuiApplication::mouseButtons() == Qt::LeftButton);
        // Nor does a button that seems held forever block later changes.
        settings->setIconSize(70);
        CHECK(isSaved());
        QWindow window;
        QTest::mouseRelease(&window, Qt::LeftButton);
    }
    SECTION("Krema quits")
    {
        const QPoint at = startDrag();
        settings->setIconSize(settings->iconSize() + 1);
        context.reset(); // the application, and with it the saver
        CHECK(stored() == settings->iconSize());
        QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, at);
    }
    CHECK(QGuiApplication::mouseButtons() == Qt::NoButton);
    if (settingsWindow()) {
        closeSettings();
    }
}

TEST_CASE("Zoom choices and the grabbed curve on the Size & Zoom page", "[settings][zoom]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, style = settings->zoomStyle(), shape = settings->zoomShape(), spread = settings->zoomSpreadFactor()] {
        settings->setZoomStyle(style);
        settings->setZoomShape(shape);
        settings->setZoomSpreadFactor(spread);
    });
    resetTo(MultiDockManager::PrimaryOnly);
    settings->setZoomStyle(0);
    settings->setZoomShape(0);
    settings->setZoomSpreadFactor(1.2);
    openSettingsFrom(app().manager->primaryShell());
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
    auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);
    REQUIRE(QTest::qWaitFor(
        [loader] {
            return loader->property("status").toInt() == 1 /* Loader.Ready */;
        },
        kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return laidOut(dialog);
        },
        kTimeoutMs));
    auto *page = loader->property("item").value<QQuickItem *>();
    const auto preset = [page](int index) {
        return findItem(page, [index](QQuickItem *item) {
            const QVariant value = item->property("preset");
            return value.isValid() && value.toInt() == index;
        });
    };
    REQUIRE(preset(1));
    REQUIRE(preset(2));

    // As quick as two key presses: still two steps.
    QMetaObject::invokeMethod(preset(1), "chosen");
    QMetaObject::invokeMethod(preset(2), "chosen");
    CHECK(settings->zoomSpreadFactor() == 0.6);
    QMetaObject::invokeMethod(dialog, "undoChange");
    CHECK(settings->zoomShape() == 1);
    CHECK(settings->zoomSpreadFactor() == 1.5);
    QMetaObject::invokeMethod(dialog, "undoChange");
    CHECK(settings->zoomShape() == 0);
    CHECK(settings->zoomSpreadFactor() == 1.2);

    // Taking hold of the curve beside its handle and letting go.
    auto *stage = page->property("stageItem").value<QQuickItem *>();
    REQUIRE(stage);
    auto *hero = findItem(stage, [](QQuickItem *item) {
        return item->metaObject()->indexOfProperty("flankDepth") >= 0;
    });
    REQUIRE(hero);
    auto *handle = findItem(stage, [](QQuickItem *item) {
        return item->metaObject()->indexOfProperty("grabDepth") >= 0;
    });
    REQUIRE(handle);
    const double depth = hero->property("flankDepth").toDouble() * 1.3;
    QVariant point;
    REQUIRE(QMetaObject::invokeMethod(hero, "curvePoint", Q_RETURN_ARG(QVariant, point), Q_ARG(QVariant, depth), Q_ARG(QVariant, -1)));
    const QPoint at = hero->mapToScene(point.toPointF()).toPoint();
    QTest::mouseMove(dialog, at);
    QTest::mousePress(dialog, Qt::LeftButton, Qt::NoModifier, at);
    CHECK(handle->property("grabDepth").toDouble() != hero->property("flankDepth").toDouble());
    QTest::mouseRelease(dialog, Qt::LeftButton, Qt::NoModifier, at);
    settings->setZoomShape(1);
    CHECK(handle->property("grabDepth").toDouble() == hero->property("flankDepth").toDouble());
    closeSettings();
}

// A screen may have an icon size and zoom of its own: its dock is drawn,
// reserved and hovered by them, and Settings offers the spread while only that
// screen zooms.
TEST_CASE("Per-screen icon size and zoom apply to the whole dock and to Settings", "[settings][per-screen]")
{
    auto *settings = app().settings.get();
    const auto zoom = settings->maxZoomFactor();
    settings->setMaxZoomFactor(1.0);
    resetTo(MultiDockManager::PrimaryOnly);
    QPointer<DockShell> shell = app().manager->primaryShell();
    REQUIRE(shell);
    QPointer<krema::ScreenSettings> screen = shell->findChild<krema::ScreenSettings *>();
    REQUIRE(screen);
    const auto restore = qScopeGuard([&] {
        if (screen) {
            screen->clearOverrides();
        }
        settings->setMaxZoomFactor(zoom);
    });

    auto *view = shell->view();
    const int globalDepth = view->height();
    screen->setIconSize(96);
    screen->setMaxZoomFactor(4.0);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->iconSize() == 96;
        },
        kTimeoutMs));
    CHECK(view->maxZoomFactor() == 4.0);
    CHECK(view->height() > globalDepth + 288);

    openSettingsFrom(shell);
    QPointer<QQuickWindow> dialog = settingsWindow();
    REQUIRE(dialog);
    auto *loader = dialog->findChild<QQuickItem *>(QStringLiteral("settingsPageLoader"));
    REQUIRE(loader);
    QMetaObject::invokeMethod(dialog, "openModule", Q_ARG(QVariant, QStringLiteral("icons")));
    REQUIRE(QTest::qWaitFor(
        [loader, name = view->screen()->name()] {
            auto *page = loader->property("item").value<QQuickItem *>();
            return page && page->property("zoomEnabled").toBool() && page->property("zoomNote").toString().contains(name);
        },
        kTimeoutMs));

    // The Settings window itself is an item of the dock by now.
    const auto drawnSizes = [view] {
        QList<int> sizes;
        QList<QQuickItem *> items{view->rootObject()};
        for (qsizetype i = 0; i < items.size(); ++i) {
            items.append(items.at(i)->childItems());
            if (items.at(i)->metaObject()->indexOfProperty("zoomScale") >= 0) {
                sizes.append(items.at(i)->property("iconSize").toInt());
            }
        }
        return sizes;
    };
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !drawnSizes().isEmpty();
        },
        kTimeoutMs));
    CHECK(drawnSizes().count(96) == drawnSizes().size());

    // The curve of that screen shares the stage with the handles of a dock that
    // does not zoom, also in the smallest window.
    const auto edge = settings->edge();
    const auto spread = settings->zoomSpreadFactor();
    const auto restoreShape = qScopeGuard([settings, edge, spread] {
        settings->setEdge(edge);
        settings->setZoomSpreadFactor(spread);
    });
    REQUIRE(QTest::qWaitForWindowActive(dialog, kTimeoutMs));
    for (int side : {0, 1, 2, 3}) {
        for (double width : {0.6, 2.4}) {
            settings->setEdge(side);
            settings->setZoomSpreadFactor(width);
            // Every state that KWin sends to a new window also sets its size. One
            // from before the resize undoes it, however late it comes.
            REQUIRE(QTest::qWaitFor(
                [&dialog] {
                    dialog->resize(dialog->minimumSize());
                    return laidOut(dialog) && dialog->size() == dialog->minimumSize();
                },
                kTimeoutMs));
            QList<QPointF> centres;
            QList<QQuickItem *> parts{loader->property("item").value<QQuickItem *>()};
            for (qsizetype i = 0; i < parts.size(); ++i) {
                parts.append(parts.at(i)->childItems());
                if (parts.at(i)->isVisible() && parts.at(i)->metaObject()->indexOfProperty("centerX") >= 0) {
                    centres.append(
                        parts.at(i)->parentItem()->mapToScene(QPointF(parts.at(i)->property("centerX").toReal(), parts.at(i)->property("centerY").toReal())));
                }
            }
            REQUIRE(centres.size() == 4);
            for (qsizetype i = 0; i < centres.size(); ++i) {
                for (qsizetype j = 0; j < i; ++j) {
                    CAPTURE(side, width, i, j);
                    const QPointF apart = centres.at(i) - centres.at(j);
                    CHECK(std::max(std::abs(apart.x()), std::abs(apart.y())) > 32);
                }
            }
        }
    }
    closeSettings();
}

namespace
{
/// Launchers for @p count apps, in @p dir.
QStringList crowd(const QTemporaryDir &dir, int count)
{
    QStringList launchers;
    for (int i = 0; i < count; ++i) {
        QFile entry(dir.filePath(QStringLiteral("krema-crowd-%1.desktop").arg(i)));
        REQUIRE(entry.open(QIODevice::WriteOnly));
        entry.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Crowd %1\nExec=/bin/true %1\nIcon=folder\n").arg(i).toUtf8());
        launchers.append(QUrl::fromLocalFile(entry.fileName()).toString());
    }
    return launchers;
}

/// Waits until the row of @p view has exactly @p slots icons: the settings
/// window of the previous test leaves it only a moment later.
bool rowBecomes(const krema::DockView *view, int slots)
{
    return QTest::qWaitFor(
        [&] {
            return view->rootObject()->property("_slotCount").toInt() == slots;
        },
        kTimeoutMs);
}

/// Waits until the icons of @p view have @p size: a fit follows its cause in a
/// later turn of the event loop, and one turn can take long on a busy machine.
bool sizeBecomes(const krema::DockView *view, int size)
{
    return QTest::qWaitFor(
        [&] {
            return view->iconSize() == size;
        },
        kTimeoutMs);
}
} // namespace

TEST_CASE("A move on the dock that pins nothing keeps the undo steps of the pinned apps", "[settings][undo]")
{
    auto *settings = app().settings.get();
    resetTo(MultiDockManager::PrimaryOnly);
    auto *shell = app().manager->primaryShell();
    const QStringList before = settings->pinnedLaunchers();
    const auto restore = qScopeGuard([&] {
        settings->setPinnedLaunchers(before);
    });
    QTemporaryDir dir;
    const QStringList launchers = crowd(dir, 3);
    settings->setPinnedLaunchers(launchers);
    REQUIRE(app().model->pinnedLaunchers() == launchers);
    openSettingsFrom(shell);
    auto *window = qvariant_cast<krema::SettingsWindow *>(qmlContext(settingsWindow())->contextProperty(QStringLiteral("SettingsWindow")));
    REQUIRE(window);

    settings->setPinnedLaunchers(launchers.first(2));
    REQUIRE(window->undoKeys() == QStringList{QStringLiteral("PinnedLaunchers")});
    Q_EMIT shell->actions()->pinnedLaunchersChanged(); // as after a move of the Trash
    CHECK(window->undoKeys() == QStringList{QStringLiteral("PinnedLaunchers")});
    window->undo();
    CHECK(settings->pinnedLaunchers() == launchers);
    closeSettings();
}

TEST_CASE("Launchers of one app resolve to the same", "[settings][launchers]")
{
    krema::SettingsWindow window(app().settings.get());
    const QVariantList apps = window.installedApps();
    if (apps.isEmpty()) {
        SKIP("no application is installed");
    }
    const QString launcher = apps.constFirst().toMap().value(QStringLiteral("launcher")).toString();
    const QString file = QUrl::fromLocalFile(KService::serviceByMenuId(launcher.section(QLatin1Char(':'), 1))->entryPath()).toString();
    const QString scoped = QStringLiteral("[0a1b2c3d-0000-0000-0000-000000000000]\n") + launcher;
    CHECK(window.resolvedLaunchers({launcher, scoped, file}) == QStringList{launcher, launcher, launcher});
    const QString unknown = QStringLiteral("applications:krema.no.such.app.desktop");
    CHECK(window.resolvedLaunchers({unknown}) == QStringList{unknown});
}

// The whole dock follows the fitted size, and a dock that fits keeps the set
// one.
TEST_CASE("A dock too long for its screen shrinks its icons unless they keep their size", "[settings][shrink-to-fit]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, size = settings->iconSize(), shrink = settings->shrinkToFit(), launchers = app().model->pinnedLaunchers()] {
        settings->setIconSize(size);
        settings->setShrinkToFit(shrink);
        app().model->setPinnedLaunchers(launchers);
    });
    QTemporaryDir dir;
    settings->setShrinkToFit(false);
    settings->setIconSize(64);
    resetTo(MultiDockManager::PrimaryOnly);
    QPointer<DockShell> shell = app().manager->primaryShell();
    REQUIRE(shell);
    auto *view = shell->view();
    REQUIRE(sizeBecomes(view, 64));
    const int slots = view->screen()->geometry().width() / 40;
    // KWin's answer to the size before can come after the new one is set.
    int depth = 0;
    REQUIRE(QTest::qWaitFor(
        [&] {
            const int before = std::exchange(depth, view->height());
            QTest::qWait(300);
            return before == depth && view->height() == depth;
        },
        kTimeoutMs));
    CAPTURE(depth);
    QSignalSpy resized(view, &krema::DockView::iconSizeChanged);

    app().model->setPinnedLaunchers(crowd(dir, slots));
    REQUIRE(rowBecomes(view, slots));
    QTest::qWait(200);
    CHECK(view->iconSize() == 64);
    CHECK(resized.isEmpty());

    settings->setShrinkToFit(true);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return resized.count() == 1;
        },
        kTimeoutMs));
    const int fitted = view->iconSize();
    CHECK(fitted < 40);
    CHECK(slots * fitted + (slots - 1) * settings->iconSpacing() < view->screen()->geometry().width());
    CHECK(view->rootObject()->property("_iconSize").toInt() == fitted);
    CHECK(QTest::qWaitFor(
        [&] {
            return view->height() < depth;
        },
        kTimeoutMs));

    // Fewer icons grow back, up to the set size.
    app().model->setPinnedLaunchers(crowd(dir, 3));
    REQUIRE(sizeBecomes(view, 64));
    QTest::qWaitFor(
        [&] {
            return view->height() == depth;
        },
        kTimeoutMs);
    CHECK(view->height() == depth);
}

// The ends of a dock are as round as its thickness allows, and rounder ends need
// more room. That thickness is the one on this screen.
TEST_CASE("A crowded dock with round ends fits its icon size on this screen", "[settings][shrink-to-fit][per-screen]")
{
    auto *settings = app().settings.get();
    QPointer<krema::ScreenSettings> screen;
    const auto restore =
        qScopeGuard([settings, &screen, size = settings->iconSize(), radius = settings->cornerRadius(), launchers = app().model->pinnedLaunchers()] {
            if (screen) {
                screen->clearOverrides();
            }
            settings->setIconSize(size);
            settings->setCornerRadius(radius);
            settings->setShrinkToFit(settings->defaultShrinkToFitValue());
            app().model->setPinnedLaunchers(launchers);
        });
    QTemporaryDir dir;
    settings->setShrinkToFit(true);
    settings->setCornerRadius(56);
    resetTo(MultiDockManager::PrimaryOnly);
    QPointer<DockShell> shell = app().manager->primaryShell();
    REQUIRE(shell);
    screen = shell->findChild<krema::ScreenSettings *>();
    REQUIRE(screen);
    auto *view = shell->view();
    const int screenLength = view->screen()->geometry().width();
    const int spacing = settings->iconSpacing();
    // Icons of @p size beside the free 44 px and the least padding of 8 px.
    const auto fitting = [&](int size) {
        return (screenLength - 2 * (44 + 8) + spacing) / (size + spacing);
    };

    SECTION("larger than on the others: the ends stay clear of the screen edges")
    {
        settings->setIconSize(32);
        const int slots = fitting(96) + 1;
        app().model->setPinnedLaunchers(crowd(dir, slots));
        REQUIRE(rowBecomes(view, slots));
        REQUIRE(sizeBecomes(view, 32));

        screen->setIconSize(96);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return view->iconSize() > 64;
            },
            kTimeoutMs));
        auto *panel = view->rootObject()->findChild<QQuickItem *>(QStringLiteral("dockBackground"));
        REQUIRE(panel);
        qreal length = 0; // it grows in an animation
        REQUIRE(QTest::qWaitFor(
            [&] {
                const qreal before = std::exchange(length, panel->width());
                QTest::qWait(300);
                return before == length && panel->width() == length;
            },
            kTimeoutMs));
        CAPTURE(slots, view->iconSize(), screenLength);
        CHECK(length > slots * view->iconSize());
        CHECK(length <= screenLength - 2 * 44);
    }

    SECTION("smaller than on the others: icons that fit keep their size")
    {
        settings->setIconSize(96);
        const int slots = fitting(40);
        app().model->setPinnedLaunchers(crowd(dir, slots));
        REQUIRE(rowBecomes(view, slots));

        screen->setIconSize(40);
        CHECK(sizeBecomes(view, 40));
    }
}

// Restore Defaults and its undo change the icon size, the spacing and the
// option one after the other. A maximized window beside the dock must not
// follow every step.
TEST_CASE("Restoring and undoing several settings resizes a crowded dock once", "[settings][shrink-to-fit]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, size = settings->iconSize(), spacing = settings->iconSpacing(), launchers = app().model->pinnedLaunchers()] {
        settings->setIconSize(size);
        settings->setIconSpacing(spacing);
        settings->setShrinkToFit(settings->defaultShrinkToFitValue());
        app().model->setPinnedLaunchers(launchers);
    });
    QTemporaryDir dir;
    app().model->setPinnedLaunchers(crowd(dir, 30));
    settings->setIconSize(96);
    settings->setIconSpacing(20);
    settings->setShrinkToFit(false);
    resetTo(MultiDockManager::PrimaryOnly);
    QPointer<DockShell> shell = app().manager->primaryShell();
    REQUIRE(shell);
    auto *view = shell->view();
    REQUIRE(rowBecomes(view, 30));
    REQUIRE(sizeBecomes(view, 96));
    QTest::qWait(200);

    krema::SettingsHistory history(settings);
    history.start();
    QList<int> sizes;
    QObject::connect(view, &krema::DockView::iconSizeChanged, &history, [&] {
        sizes.append(view->iconSize());
    });
    history.restoreDefaults({QStringLiteral("IconSize"), QStringLiteral("IconSpacing"), QStringLiteral("ShrinkToFit")});
    CHECK(settings->shrinkToFit());
    const int fitted = krema::fittingIconSize(settings->iconSize(), 30, settings->iconSpacing(), {}, 8, view->screen()->geometry().width());
    REQUIRE(fitted < settings->iconSize());
    CHECK(sizeBecomes(view, fitted));
    QTest::qWait(200); // for a second change
    CHECK(sizes == QList<int>{fitted});

    sizes.clear();
    history.undo();
    CHECK(sizeBecomes(view, 96));
    QTest::qWait(200);
    CHECK(sizes == QList<int>{96});
}

// The Trash and the closed apps that the dock keeps need room like any other
// icon, and all closed apps that come or go together are one change.
TEST_CASE("Closed apps and the Trash count in a crowded dock", "[settings][shrink-to-fit]")
{
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    REQUIRE(QDir().mkpath(folder));
    QStringList closed;
    for (int i = 0; i < 10; ++i) {
        const QString name = QStringLiteral("krema-closed-%1.desktop").arg(i);
        QFile entry(folder + QLatin1Char('/') + name);
        REQUIRE(entry.open(QIODevice::WriteOnly));
        entry.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Closed %1\nExec=/bin/true %1\nIcon=folder\n").arg(i).toUtf8());
        closed.append(QStringLiteral("applications:") + name);
    }
    REQUIRE(QProcess::execute(QStringLiteral("kbuildsycoca6"), {}) == 0);
    KSycoca::self()->ensureCacheValid();

    auto *settings = app().settings.get();
    auto *recent = app().model->recentApps();
    REQUIRE(recent);
    const auto restore = qScopeGuard([settings, recent, size = settings->iconSize()] {
        settings->setIconSize(size);
        settings->setShrinkToFit(settings->defaultShrinkToFitValue());
        app().model->setTrashVisible(false);
        recent->setEnabled(false);
        recent->setLimit(3);
    });
    recent->setApps(closed);
    recent->setEnabled(true);
    recent->setLimit(10);
    settings->setIconSize(96);
    settings->setShrinkToFit(true);
    resetTo(MultiDockManager::PrimaryOnly);
    QPointer<DockShell> shell = app().manager->primaryShell();
    REQUIRE(shell);
    auto *view = shell->view();
    const auto slots = [view] {
        return view->rootObject()->property("_slotCount").toInt();
    };
    const int others = app().model->pinnedLaunchers().size();
    REQUIRE(rowBecomes(view, others + 10));
    const auto sizeFor = [&](int icons) {
        return krema::fittingIconSize(96, icons, settings->iconSpacing(), {}, 8, view->screen()->geometry().width());
    };
    REQUIRE(sizeBecomes(view, sizeFor(others + 10)));

    QList<int> sizes;
    QObject::connect(view, &krema::DockView::iconSizeChanged, recent, [&] {
        sizes.append(view->iconSize());
    });
    app().model->setTrashVisible(true);
    CHECK(sizeBecomes(view, sizeFor(others + 11)));
    QTest::qWait(200); // for a second change
    CHECK(slots() == others + 11);
    CHECK(sizes == QList<int>{sizeFor(others + 11)});

    sizes.clear();
    recent->setLimit(6);
    CHECK(sizeBecomes(view, sizeFor(others + 7)));
    QTest::qWait(200);
    CHECK(slots() == others + 7);
    CHECK(sizes == QList<int>{sizeFor(others + 7)});

    sizes.clear();
    recent->setLimit(10);
    CHECK(sizeBecomes(view, sizeFor(others + 11)));
    QTest::qWait(200);
    CHECK(sizes == QList<int>{sizeFor(others + 11)});
    QObject::disconnect(view, &krema::DockView::iconSizeChanged, recent, nullptr);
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

TEST_CASE("App menus offer Settings but no other dock-wide action", "[context-menu]")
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
    REQUIRE(QTest::qWaitForWindowExposed(view, kTimeoutMs));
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
    CHECK(labels.constLast() == QStringLiteral("Krema Settings..."));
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
    REQUIRE(QTest::qWaitForWindowExposed(view, kTimeoutMs));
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

TEST_CASE("Settings choice cards support keyboard navigation, Escape clears the search first, and search suppresses its Ctrl+F tooltip", "[settings][keyboard]")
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
    REQUIRE(QTest::qWaitForWindowExposed(window, kTimeoutMs));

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

    // B1: drive the single window click action on Behavior with the keyboard.
    showPage(QStringLiteral("Behavior"), QStringLiteral("Activate window"));
    auto *activateCard = findCard(QStringLiteral("Activate window"));
    REQUIRE(activateCard);
    // The first of two cards with this name; the other one is for groups.
    auto *minimizeCard = findCard(QStringLiteral("Minimize active window"));
    REQUIRE(minimizeCard);
    activateCard->forceActiveFocus(Qt::TabFocusReason);
    REQUIRE(activateCard->hasActiveFocus());

    // Right moves to "Minimize active window" (value 1) without choosing it.
    QTest::keyClick(window, Qt::Key_Right);
    CHECK(minimizeCard->hasActiveFocus());
    CHECK(app().settings->singleWindowClickAction() == 0);
    // Return chooses it and keeps Settings open.
    QTest::keyClick(window, Qt::Key_Return);
    CHECK(app().settings->singleWindowClickAction() == 1);
    CHECK(minimizeCard->property("checked").toBool());
    CHECK(settingsWindow() == window);

    // Moving back leaves the setting alone.
    QTest::keyClick(window, Qt::Key_Left);
    CHECK(activateCard->hasActiveFocus());
    CHECK(app().settings->singleWindowClickAction() == 1);

    // Escape with a search text only clears it: neither the window nor the
    // setting goes away with it.
    QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return searchField->hasActiveFocus();
        },
        kTimeoutMs));
    QTest::keyClick(window, 'z');
    REQUIRE(QTest::qWaitFor(
        [&] {
            return searchField->property("text").toString() == QLatin1String("z");
        },
        kTimeoutMs));
    QTest::keyClick(window, Qt::Key_Escape);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return searchField->property("text").toString().isEmpty();
        },
        kTimeoutMs));
    QCoreApplication::processEvents();
    CHECK(settingsWindow() == window);
    CHECK(app().settings->singleWindowClickAction() == 1);
    CHECK(g_settingsQmlWarnings.isEmpty());
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    QApplication application(argc, argv);
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    // As in main(): without it every i18n() call warns.
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("krema"));
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();
    // As in Application::run(): opt into the layer-shell platform plugin
    // (what the deprecated LayerShellQt::Shell::useLayerShell() did).
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    g_previousHandler = qInstallMessageHandler(messageHandler);

    const int result = Catch::Session().run(argc, argv);
    // As in ~Application(): the docks go before QApplication, whose thread pool
    // their image loading threads still use.
    delete g_app;
    return result;
}
