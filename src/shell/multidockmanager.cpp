// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "multidockmanager.h"

#include "attentionreveal.h"

#include "outputordermonitor.h"

#include "config/screensettings.h"
#include "dockshell.h"
#include "dockview.h"
#include "dockvisibilitycontroller.h"
#include "edgetrigger.h"
#include "krema.h"
#include "minimizewatcher.h"
#include "models/dockactions.h"
#include "models/dockmodel.h"
#include "models/recentapps.h"
#include "platform/dockplatform.h"
#include "platform/dockplatformfactory.h"
#include "settingswindow.h"

#include "models/taskbackend.h"

#include <QCursor>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QScopedValueRollback>
#include <QScreen>

#include <algorithm>
#include <chrono>
#include <limits>
#include <utility>

Q_LOGGING_CATEGORY(lcMultiDock, "krema.shell.multidock", QtInfoMsg)

namespace krema
{

namespace
{

// Outlasts KWin's minimize animations at the default animation speed.
constexpr std::chrono::milliseconds kMinimizeReveal{1500};

/// Where KWin has the surface of a dock that can hide: along the whole edge.
QRect surfaceGeometry(const DockView *view, const QRect &screen)
{
    QRect rect(screen.topLeft(), view->size());
    if (view->edge() == static_cast<int>(DockPlatform::Edge::Bottom)) {
        rect.moveBottom(screen.bottom());
    } else if (view->edge() == static_cast<int>(DockPlatform::Edge::Right)) {
        rect.moveRight(screen.right());
    }
    return rect;
}

} // namespace

MultiDockManager::MultiDockManager(KremaSettings *settings, DockModel *model, NotificationTracker *tracker, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_model(model)
    , m_tracker(tracker)
    , m_settingsWindow(std::make_unique<SettingsWindow>(settings))
{
    // Debounce screen topology changes (hot-plug, mirror→extended transitions)
    m_topologyDebounce.setSingleShot(true);
    m_topologyDebounce.setInterval(300);
    connect(&m_topologyDebounce, &QTimer::timeout, this, &MultiDockManager::processTopologyUpdate);

    // Debounce follow-active screen switches (prevents flicker on rapid Alt+Tab)
    m_followActiveDebounce.setSingleShot(true);
    m_followActiveDebounce.setInterval(300);
    connect(&m_followActiveDebounce, &QTimer::timeout, this, &MultiDockManager::followActive);

    // Monitor screen lifecycle
    connect(qApp, &QGuiApplication::screenAdded, this, &MultiDockManager::onScreenAdded);
    connect(qApp, &QGuiApplication::screenRemoved, this, &MultiDockManager::onScreenRemoved);
    // The Plasma primary is published via kde_output_order_v1, not Qt's
    // primaryScreenChanged (which never fires on QtWayland).
    connect(OutputOrderMonitor::instance(), &OutputOrderMonitor::primaryOutputChanged, this, &MultiDockManager::onPrimaryScreenChanged);
    connect(m_settings, &KremaSettings::SelectedOutputsChanged, this, [this] {
        if (m_initialized && m_mode == SelectedScreens) {
            reconcileSelectedScreens();
        }
    });

    connect(m_settings, &KremaSettings::RevealOnMinimizeChanged, this, &MultiDockManager::updateMinimizeWatcher);

    // Apps are pinned, and the Trash is moved, on the dock and in Settings.
    connect(m_model, &DockModel::trashMoved, this, [this] {
        if (!m_applyingLaunchers) {
            m_settingsWindow->adoptFromDock(QStringLiteral("TrashSlot"), m_model->trashSlot());
        }
    });
    connect(m_settings, &KremaSettings::PinnedLaunchersChanged, this, [this] {
        if (m_model->pinnedLaunchers() == m_settings->pinnedLaunchers()) {
            return;
        }
        // Settings has written the slot that belongs to its list, or will.
        const QScopedValueRollback applying(m_applyingLaunchers, true);
        m_model->setPinnedLaunchers(m_settings->pinnedLaunchers());
        m_model->setTrashSlot(m_settings->trashSlot());
    });
    // Closed apps are excluded in their menu and in Settings.
    if (const auto *recentApps = m_model->recentApps()) {
        connect(recentApps, &RecentApps::excludeRequested, this, [this](const QString &launcher) {
            m_settingsWindow->adoptFromDock(QStringLiteral("RecentAppsExcluded"), m_settings->recentAppsExcluded() << launcher);
        });
    }
    connect(m_settings, &KremaSettings::TrashSlotChanged, this, [this] {
        m_model->setTrashSlot(m_settings->trashSlot());
    });
}

MultiDockManager::~MultiDockManager() = default;

void MultiDockManager::setAttentionReveal(AttentionReveal *reveal)
{
    m_attentionReveal = reveal;
    // Every dock shows the same tasks, so all of them reveal the one that asks.
    const auto update = [this]() {
        for (const auto &[screen, shell] : m_shells) {
            shell->view()->visibilityController()->setAttentionReveal(m_attentionReveal->isRevealing(), m_attentionReveal->pendingApps());
        }
    };
    connect(reveal, &AttentionReveal::revealingChanged, this, update);
    connect(reveal, &AttentionReveal::pendingAppsChanged, this, update);
}

void MultiDockManager::updateMinimizeWatcher()
{
    const bool needed = m_settings->revealOnMinimize() && std::ranges::any_of(m_shells, [](const auto &entry) {
                            return entry.second->view()->visibilityController()->mode() != static_cast<int>(DockPlatform::VisibilityMode::AlwaysVisible);
                        });
    if (needed == (m_minimizeWatcher != nullptr)) {
        return;
    }
    if (needed) {
        m_minimizeWatcher = std::make_unique<MinimizeWatcher>(m_model);
        connect(m_minimizeWatcher.get(), &MinimizeWatcher::windowMinimized, this, &MultiDockManager::revealForMinimize);
        return;
    }
    m_minimizeWatcher.reset();
    for (const auto &[screen, shell] : m_shells) {
        shell->view()->visibilityController()->releaseReveal(DockVisibilityController::Reveal::Minimize);
    }
}

void MultiDockManager::revealForMinimize(const QRect &window)
{
    // Every dock on screen has an icon for the window; KWin takes the nearest.
    DockView *target = nullptr;
    int targetDistance = std::numeric_limits<int>::max();
    for (const auto &[screen, shell] : m_shells) {
        auto *view = shell->view();
        if (!view->isVisible()) {
            continue;
        }
        const int distance = m_minimizeWatcher->targetDistance(window, surfaceGeometry(view, screen->geometry()));
        if (distance < targetDistance) {
            target = view;
            targetDistance = distance;
        }
    }
    if (target) {
        target->visibilityController()->holdReveal(DockVisibilityController::Reveal::Minimize, kMinimizeReveal);
    }
}

void MultiDockManager::initialize()
{
    if (m_initialized) {
        return;
    }
    m_initialized = true;
    m_mode = static_cast<MonitorMode>(m_settings->monitorMode());
    applyMode();
}

void MultiDockManager::setMonitorMode(MonitorMode mode)
{
    if (m_mode == mode) {
        return;
    }
    qCInfo(lcMultiDock) << "Monitor mode changed:" << m_mode << "->" << mode;
    m_mode = mode;
    if (m_initialized) {
        applyMode();
    }
}

void MultiDockManager::showSettings()
{
    m_settingsWindow->show();
}

DockShell *MultiDockManager::primaryShell() const
{
    auto *primary = OutputOrderMonitor::instance()->primaryScreen();
    if (primary) {
        auto it = m_shells.find(primary);
        if (it != m_shells.end()) {
            return it->second.get();
        }
    }
    if (m_mode == SelectedScreens) {
        const auto shellNamed = [this](const QString &name) -> DockShell * {
            for (const auto &[screen, shell] : m_shells) {
                if (screen->name() == name) {
                    return shell.get();
                }
            }
            return nullptr;
        };
        // Only the adopted order is authoritative. A pending compositor list
        // may still contain outputs whose QScreen has not appeared.
        const auto order = OutputOrderMonitor::instance()->outputOrder();
        for (const auto &name : order) {
            if (auto *shell = shellNamed(name)) {
                return shell;
            }
        }
        const auto selected = m_settings->selectedOutputs();
        for (const auto &name : selected) {
            if (auto *shell = shellNamed(name)) {
                return shell;
            }
        }
        return nullptr;
    }
    // Fallback: return any available shell
    if (!m_shells.empty()) {
        return m_shells.begin()->second.get();
    }
    return nullptr;
}

DockShell *MultiDockManager::activeShell() const
{
    // In Follow Active mode the visible dock is the one on m_activeScreen;
    // global shortcuts (toggle, focus, Meta+N) must target it, not the
    // hidden primary-screen shell.
    if (m_mode == FollowActive && m_activeScreen) {
        if (auto it = m_shells.find(m_activeScreen); it != m_shells.end()) {
            return it->second.get();
        }
    }
    return primaryShell();
}

void MultiDockManager::toggleDock()
{
    // All of them first: hiding one dock dismisses the attention on every other.
    QList<DockVisibilityController *> revealed;
    for (const auto &[screen, shell] : m_shells) {
        auto *visibility = shell->view()->visibilityController();
        if (shell->view()->isVisible() && visibility->isRevealed()) {
            revealed.append(visibility);
        }
    }
    if (!revealed.isEmpty()) {
        for (auto *visibility : std::as_const(revealed)) {
            visibility->hide();
        }
    } else if (auto *shell = activeShell()) {
        shell->view()->visibilityController()->toggleVisibility();
    }
}

DockShell *MultiDockManager::shellAtCursor() const
{
    if (m_mode == FollowActive) {
        return activeShell();
    }
    auto *screen = QGuiApplication::screenAt(QCursor::pos());
    if (screen) {
        auto it = m_shells.find(screen);
        if (it != m_shells.end()) {
            return it->second.get();
        }
    }
    return primaryShell();
}

QList<DockShell *> MultiDockManager::shells() const
{
    QList<DockShell *> result;
    result.reserve(static_cast<qsizetype>(m_shells.size()));
    for (const auto &[screen, shell] : m_shells) {
        result.append(shell.get());
    }
    return result;
}

void MultiDockManager::applyMode()
{
    // Stop follow-active tracking when switching modes
    m_followActiveDebounce.stop();
    m_pendingScreen = nullptr;
    m_focusMoved = false;
    m_activeScreen = nullptr;
    m_edgeTriggers.clear();

    destroyAllShells();

    switch (m_mode) {
    case PrimaryOnly:
        setupPrimaryOnly();
        break;
    case AllScreens:
        setupAllScreens();
        break;
    case FollowActive:
        setupFollowActive();
        break;
    case SelectedScreens:
        reconcileSelectedScreens();
        break;
    }
}

void MultiDockManager::setupPrimaryOnly()
{
    auto *screen = OutputOrderMonitor::instance()->primaryScreen();
    if (!screen) {
        qCWarning(lcMultiDock) << "No primary screen available";
        return;
    }
    createShellForScreen(screen);
}

void MultiDockManager::setupAllScreens()
{
    const auto screens = QGuiApplication::screens();
    for (auto *screen : screens) {
        if (screen->geometry().isEmpty()) {
            qCDebug(lcMultiDock) << "Skipping screen with empty geometry:" << screen->name();
            continue;
        }
        createShellForScreen(screen);
    }
}

void MultiDockManager::reconcileSelectedScreens()
{
    const auto screens = QGuiApplication::screens();
    const auto selected = m_settings->selectedOutputs();
    const auto isSelected = [&selected](QScreen *screen) {
        return screen && !screen->geometry().isEmpty() && selected.contains(screen->name());
    };
    const bool hasSelectedScreen = std::any_of(screens.cbegin(), screens.cend(), isSelected);
    auto *fallback = hasSelectedScreen ? nullptr : OutputOrderMonitor::instance()->primaryScreen();

    // Remove only outputs no longer desired. A primary reorder or unrelated
    // hotplug must not replace retained dock/preview surfaces or their state.
    for (auto it = m_shells.begin(); it != m_shells.end();) {
        auto *screen = it->first;
        ++it;
        if (hasSelectedScreen ? !isSelected(screen) : screen != fallback) {
            destroyShellForScreen(screen);
        }
    }

    if (hasSelectedScreen) {
        for (auto *screen : screens) {
            if (isSelected(screen) && !m_shells.contains(screen)) {
                createShellForScreen(screen);
            }
        }
    } else if (fallback && !fallback->geometry().isEmpty() && !m_shells.contains(fallback)) {
        // Keep the saved names intact: this dock is temporary, so the intended
        // subset returns automatically when any selected output reconnects.
        createShellForScreen(fallback);
    }
}

void MultiDockManager::setIconSizeOverride(const QString &screenName, int size)
{
    const auto shell = std::ranges::find_if(m_shells, [&screenName](const auto &entry) {
        return entry.first->name() == screenName;
    });
    // The screen may have no dock any more, or a new one.
    ScreenSettings unused(screenName, m_settings);
    ScreenSettings *settings = shell != m_shells.end() ? shell->second->screenSettings() : &unused;
    settings->setIconSize(size);
    settings->save();
}

DockShell *MultiDockManager::createShellForScreen(QScreen *screen)
{
    if (auto it = m_shells.find(screen); it != m_shells.end()) {
        qCDebug(lcMultiDock) << "Shell already exists for screen:" << screen->name();
        return it->second.get();
    }

    qCInfo(lcMultiDock) << "Creating dock shell for screen:" << screen->name() << "geometry:" << screen->geometry();

    // Create per-screen settings overlay (falls back to global KremaSettings)
    auto *screenSettings = new ScreenSettings(screen->name(), m_settings, this);

    auto platform = DockPlatformFactory::create();
    auto shell = std::make_unique<DockShell>(m_settings, screenSettings, m_model, m_tracker, m_settingsWindow.get(), std::move(platform), this);
    // Destroy the overlay after its own dock view, not at manager teardown:
    // repeated selection toggles must not retain old settings connections.
    screenSettings->setParent(shell.get());
    connect(screenSettings, &ScreenSettings::iconSizeOverrideChanged, this, [this, name = screen->name()](int before, int after) {
        m_settingsWindow->recordChange(QStringLiteral("IconSize"), before, after, [this, name](const QVariant &size) {
            setIconSizeOverride(name, size.toInt());
        });
    });

    // Set the QWindow screen AND position before initialization. On QtWayland
    // the platform window re-derives its QScreen from the window geometry at
    // creation (QWindowPrivate::create -> screenForGeometry): with a default
    // geometry centered at (0,0) every window snaps to the first output and
    // stays there because the outputs are virtual siblings (no window
    // recreation). Placing the window on the target screen makes the derived
    // QScreen match the pinned layer-surface output; layer-shell itself
    // ignores absolute position (the compositor's anchors decide placement).
    shell->view()->setScreen(screen);
    shell->view()->setPosition(screen->geometry().topLeft());

    auto edge = static_cast<DockPlatform::Edge>(screenSettings->edge());
    auto visibilityMode = static_cast<DockPlatform::VisibilityMode>(screenSettings->visibilityMode());
    shell->initialize(edge, visibilityMode);

    if (m_attentionReveal) {
        auto *visibility = shell->view()->visibilityController();
        visibility->setAttentionReveal(m_attentionReveal->isRevealing(), m_attentionReveal->pendingApps());
        connect(visibility, &DockVisibilityController::attentionDismissed, m_attentionReveal, &AttentionReveal::dismiss);
    }

    // Forward pinned launcher changes from this shell to the manager-level signal
    connect(shell->actions(), &DockActions::pinnedLaunchersChanged, this, [this] {
        // Also sent for every other move, such as that of a running app.
        if (const QStringList launchers = m_model->pinnedLaunchers(); launchers != m_settings->pinnedLaunchers()) {
            m_settingsWindow->adoptFromDock(QStringLiteral("PinnedLaunchers"), launchers);
        }
    });

    connect(shell->view()->visibilityController(), &DockVisibilityController::modeChanged, this, &MultiDockManager::updateMinimizeWatcher);
    connect(shell->view()->visibilityController(), &DockVisibilityController::minimizeRevealEnded, this, [this] {
        if (m_focusMoved) {
            m_followActiveDebounce.start();
        }
    });

    auto *shellPtr = shell.get();
    m_shells.emplace(screen, std::move(shell));
    updateMinimizeWatcher();
    return shellPtr;
}

void MultiDockManager::destroyShellForScreen(QScreen *screen)
{
    m_edgeTriggers.erase(screen);
    if (m_pendingScreen == screen) {
        m_followActiveDebounce.stop();
        m_pendingScreen = nullptr;
    }
    // A debounced follow-active switch can still run before the topology update
    // picks a new active screen; the removed QScreen is gone by then.
    if (m_activeScreen == screen) {
        m_activeScreen = nullptr;
    }
    if (auto it = m_shells.find(screen); it != m_shells.end()) {
        qCInfo(lcMultiDock) << "Destroying dock shell for screen:" << screen->name();
        m_shells.erase(it);
        updateMinimizeWatcher();
    }
}

void MultiDockManager::destroyAllShells()
{
    if (!m_shells.empty()) {
        qCDebug(lcMultiDock) << "Destroying all" << m_shells.size() << "dock shells";
        m_shells.clear();
    }
}

void MultiDockManager::setupFollowActive()
{
    // Create shells on all screens (like AllScreens), but only the active one is visible
    const auto screens = QGuiApplication::screens();
    for (auto *screen : screens) {
        if (screen->geometry().isEmpty()) {
            continue;
        }
        createShellForScreen(screen);
    }

    // Determine initial active screen (Plasma primary output)
    auto *initial = OutputOrderMonitor::instance()->primaryScreen();
    m_activeScreen = initial;

    // Hide all shells except the active one
    for (const auto &[screen, shell] : m_shells) {
        setShellVisible(shell.get(), screen == m_activeScreen);
    }

    // Set up tracking based on trigger type
    auto trigger = static_cast<FollowActiveTrigger>(m_settings->followActiveTrigger());

    if (trigger == TriggerFocus || trigger == TriggerComposite) {
        // Watch TasksModel for active window changes
        connect(m_model->tasksModel(),
                &QAbstractItemModel::dataChanged,
                this,
                [this](const QModelIndex &topLeft, const QModelIndex &, const QList<int> &roles) {
                    if (roles.contains(tasks::roles().IsActive) && topLeft.data(tasks::roles().IsActive).toBool()) {
                        onActiveWindowChanged();
                    }
                });
    }

    if (trigger == TriggerMouse || trigger == TriggerComposite) {
        // The inactive screens' docks are unmapped and receive no pointer
        // events, so each screen gets an edge strip of its own, mapped while
        // the screen is inactive: the pointer reaching the dock edge there
        // moves the dock. Event-driven (wl_pointer enter/leave), no polling.
        for (const auto &[screen, shell] : m_shells) {
            auto *view = shell->view();
            auto edgeTrigger = std::make_unique<EdgeTrigger>(screen, static_cast<DockPlatform::Edge>(view->edge()));
            auto *edgeTriggerPtr = edgeTrigger.get();
            connect(view, &DockView::edgeChanged, edgeTriggerPtr, [edgeTriggerPtr, view]() {
                edgeTriggerPtr->setEdge(static_cast<DockPlatform::Edge>(view->edge()));
            });
            connect(edgeTriggerPtr, &EdgeTrigger::hoveredChanged, this, [this, screen = screen](bool hovered) {
                onEdgeTriggerHovered(screen, hovered);
            });
            // Only Trash is a reason to bring up a dock with a dragged file.
            edgeTriggerPtr->setFollowsDrags(m_settings->showTrash() && TrashManager::isAvailable());
            connect(m_settings, &KremaSettings::ShowTrashChanged, edgeTriggerPtr, [this, edgeTriggerPtr]() {
                edgeTriggerPtr->setFollowsDrags(m_settings->showTrash() && TrashManager::isAvailable());
            });
            m_edgeTriggers.emplace(screen, std::move(edgeTrigger));
        }
        updateEdgeTriggers();
    }

    qCInfo(lcMultiDock) << "Follow Active mode initialized, trigger:" << trigger
                        << "active screen:" << (m_activeScreen ? m_activeScreen->name() : QStringLiteral("none"));
}

void MultiDockManager::setActiveScreen(QScreen *screen)
{
    if (!screen || screen == m_activeScreen) {
        return;
    }

    auto it = m_shells.find(screen);
    if (it == m_shells.end()) {
        return;
    }

    qCInfo(lcMultiDock) << "Active screen changing:" << (m_activeScreen ? m_activeScreen->name() : QStringLiteral("none")) << "->" << screen->name();

    // Hide old active shell
    if (m_activeScreen) {
        auto oldIt = m_shells.find(m_activeScreen);
        if (oldIt != m_shells.end()) {
            setShellVisible(oldIt->second.get(), false);
        }
    }

    // Show new active shell
    m_focusMoved = false;
    m_activeScreen = screen;
    setShellVisible(it->second.get(), true);
    updateEdgeTriggers();
}

void MultiDockManager::scheduleActiveScreen(QScreen *screen)
{
    m_pendingScreen = screen;
    m_followActiveDebounce.start();
}

void MultiDockManager::followActive()
{
    if (auto *screen = std::exchange(m_pendingScreen, nullptr)) {
        setActiveScreen(screen);
        return;
    }
    if (!m_focusMoved) {
        return;
    }
    // Minimizing the active window moves the focus, perhaps to another screen,
    // while the window still flies to this dock: minimizeRevealEnded() returns.
    const auto active = m_shells.find(m_activeScreen);
    if (active != m_shells.end() && active->second->view()->visibilityController()->isRevealHeld(DockVisibilityController::Reveal::Minimize)) {
        return;
    }
    m_focusMoved = false;
    setActiveScreen(focusedScreen());
}

void MultiDockManager::onEdgeTriggerHovered(QScreen *screen, bool hovered)
{
    if (m_mode != FollowActive || screen == m_activeScreen) {
        return;
    }

    if (!hovered) {
        // Left the edge before the debounce elapsed: stay put, unless the
        // focus moved as well.
        if (m_pendingScreen == screen) {
            m_pendingScreen = nullptr;
        }
        return;
    }

    // A context menu, preview, drag, keyboard navigation or the settings
    // dialog holds the dock shown where it is; do not pull it away.
    if (auto *active = activeShell(); active && active->view()->visibilityController() && active->view()->visibilityController()->isInteracting()) {
        qCDebug(lcMultiDock) << "Pointer at the edge of" << screen->name() << "ignored: the active dock is in use";
        return;
    }

    qCDebug(lcMultiDock) << "Pointer at the edge of" << screen->name();
    scheduleActiveScreen(screen);
}

void MultiDockManager::updateEdgeTriggers()
{
    for (const auto &[screen, edgeTrigger] : m_edgeTriggers) {
        edgeTrigger->setVisible(screen != m_activeScreen);
    }
}

void MultiDockManager::onActiveWindowChanged()
{
    if (m_mode != FollowActive) {
        return;
    }
    // followActive() looks where the focus is by then: it may have returned.
    if (auto *screen = focusedScreen(); screen && screen != m_activeScreen) {
        m_pendingScreen = nullptr;
        m_focusMoved = true;
        m_followActiveDebounce.start();
    }
}

QScreen *MultiDockManager::focusedScreen() const
{
    const auto *tasksModel = m_model->tasksModel();
    for (int i = 0; i < tasksModel->rowCount(); ++i) {
        const auto idx = tasksModel->index(i, 0);
        if (!idx.data(tasks::roles().IsActive).toBool()) {
            continue;
        }

        // Skip KDE internal surfaces (task switcher, etc.)
        if (idx.data(tasks::roles().SkipTaskbar).toBool()) {
            continue;
        }

        const QRect screenGeo = idx.data(tasks::roles().ScreenGeometry).toRect();
        if (!screenGeo.isEmpty()) {
            return QGuiApplication::screenAt(screenGeo.center());
        }
    }
    return nullptr;
}

void MultiDockManager::setShellVisible(DockShell *shell, bool visible)
{
    if (!shell || !shell->view()) {
        return;
    }

    // hide() unmaps the layer surface, which releases its exclusive zone;
    // show() recreates it with the zone of the current visibility mode.
    shell->view()->setShown(visible);
}

void MultiDockManager::onScreenAdded(QScreen *screen)
{
    qCDebug(lcMultiDock) << "Screen added:" << screen->name() << "geometry:" << screen->geometry();
    if (m_mode == AllScreens || m_mode == FollowActive || m_mode == SelectedScreens) {
        scheduleTopologyUpdate();
    }
}

void MultiDockManager::onScreenRemoved(QScreen *screen)
{
    qCDebug(lcMultiDock) << "Screen removed:" << screen->name();

    // Immediately destroy the shell for the removed screen to avoid dangling
    // pointers
    destroyShellForScreen(screen);

    if (m_mode == AllScreens) {
        // No need to schedule — we already removed the shell synchronously
    } else if (m_mode == PrimaryOnly || m_mode == FollowActive || m_mode == SelectedScreens) {
        // Re-evaluate primary placement, follow-active state, or the selected
        // subset's temporary fallback after the output disappears.
        scheduleTopologyUpdate();
    }
}

void MultiDockManager::onPrimaryScreenChanged()
{
    auto *screen = OutputOrderMonitor::instance()->primaryScreen();
    qCDebug(lcMultiDock) << "Primary output changed to:" << (screen ? screen->name() : QStringLiteral("null"));
    if (m_initialized && (m_mode == PrimaryOnly || m_mode == FollowActive || m_mode == SelectedScreens)) {
        scheduleTopologyUpdate();
    }
}

void MultiDockManager::scheduleTopologyUpdate()
{
    m_topologyDebounce.start();
}

void MultiDockManager::processTopologyUpdate()
{
    qCDebug(lcMultiDock) << "Processing topology update, mode:" << m_mode;
    if (!m_initialized) {
        return;
    }
    if (m_mode == SelectedScreens) {
        reconcileSelectedScreens();
    } else {
        applyMode();
    }
}

} // namespace krema
