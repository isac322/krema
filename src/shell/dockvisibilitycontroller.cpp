// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockvisibilitycontroller.h"

#include "models/attentiontracker.h"
#include "models/taskbackend.h"
#include "platform/waylanddockplatform.h"
#include "utils/inputregion.h"

#include <QLoggingCategory>
#include <QScreen>
#include <QWindow>

#include <algorithm>

Q_LOGGING_CATEGORY(lcVisibility, "krema.shell.visibility", QtInfoMsg)

namespace krema
{

DockVisibilityController::DockVisibilityController(DockPlatform *platform,
                                                   QAbstractItemModel *tasksModel,
                                                   QObject *virtualDesktopInfo,
                                                   QObject *activityInfo,
                                                   QWindow *dockWindow,
                                                   QObject *parent)
    : QObject(parent)
    , m_platform(platform)
    , m_tasksModel(tasksModel)
    , m_virtualDesktopInfo(virtualDesktopInfo)
    , m_activityInfo(activityInfo)
    , m_dockWindow(dockWindow)
{
    // Region-filtered model: only windows overlapping the dock geometry pass through.
    // Static enum configuration is resolved by the running Plasma QML module.
    QVariantMap initialProperties{
        {QStringLiteral("filterMinimized"), true},
        {QStringLiteral("filterHidden"), true},
        {QStringLiteral("filterByVirtualDesktop"), true},
        {QStringLiteral("filterByActivity"), true},
    };
    if (m_virtualDesktopInfo) {
        initialProperties.insert(QStringLiteral("virtualDesktop"), m_virtualDesktopInfo->property("currentDesktop"));
    }
    if (m_activityInfo) {
        initialProperties.insert(QStringLiteral("activity"), m_activityInfo->property("currentActivity"));
    }
    m_overlapModel =
        tasks::TasksModel(tasks::Backend::instance().createTasksModel("groupMode: TasksModel.GroupDisabled\nfilterByRegion: RegionFilterMode.Intersect",
                                                                      initialProperties,
                                                                      this));

    // Show timer: fires when mouse has dwelled in trigger area long enough
    m_showTimer.setSingleShot(true);
    m_showTimer.setInterval(200);
    connect(&m_showTimer, &QTimer::timeout, this, [this]() {
        setVisible(true);
    });

    // Hide timer: fires when mouse has been outside dock area long enough
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(m_hideDelay);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        // Drop the longer interval used while crossing the panels' band.
        m_hideTimer.setInterval(m_hideDelay);
        evaluateVisibility();
    });

    // Debounce timer for window state changes (fixed 300ms)
    m_evaluateTimer.setSingleShot(true);
    m_evaluateTimer.setInterval(300);
    connect(&m_evaluateTimer, &QTimer::timeout, this, [this]() {
        if (!m_showTimer.isActive() && !m_hideTimer.isActive()) {
            evaluateVisibility();
            return;
        }
        // A running show or hide delay decides when it ends; evaluating now
        // would show or hide the dock before that delay. But both are for a
        // dock that dodges a window: with no window left to dodge the dock
        // shows whatever the pointer does.
        if (m_mode == DockPlatform::VisibilityMode::DodgeWindows && !hasOverlappingWindow(m_dodgeActiveOnly)) {
            m_showTimer.stop();
            setVisible(true);
        }
    });

    for (std::size_t i = 0; i < m_reveals.size(); ++i) {
        auto &expiry = m_reveals[i].expiry;
        expiry.setSingleShot(true);
        connect(&expiry, &QTimer::timeout, this, [this, i]() {
            releaseReveal(static_cast<Reveal>(i));
        });
    }

    // Reveal timer: a window left the dock's area. Long enough to skip the gap
    // while a desktop switch swaps one overlapping window for another.
    m_revealTimer.setSingleShot(true);
    m_revealTimer.setInterval(20);
    connect(&m_revealTimer, &QTimer::timeout, this, [this]() {
        if (m_mode == DockPlatform::VisibilityMode::DodgeWindows && !hasOverlappingWindow(m_dodgeActiveOnly)) {
            setVisible(true);
        }
    });

    // Re-evaluate when virtual desktop or activity changes.
    if (m_virtualDesktopInfo) {
        tasks::connectNotify(m_virtualDesktopInfo, "currentDesktop", this, [this]() {
            m_overlapModel.setProperty("virtualDesktop", m_virtualDesktopInfo->property("currentDesktop"));
            m_evaluateTimer.start();
        });
    }
    if (m_activityInfo) {
        tasks::connectNotify(m_activityInfo, "currentActivity", this, [this]() {
            m_overlapModel.setProperty("activity", m_activityInfo->property("currentActivity"));
            m_evaluateTimer.start();
        });
    }

    // Wayland gives the dock no pointer events while the pointer is over other
    // windows; KWin reports that motion so keyboard navigation can end.
    connect(&m_pointerMotionWatcher, &KWinPointerMotionWatcher::pointerMoved, this, [this]() {
        if (m_keyboardActive) {
            Q_EMIT pointerMovedDuringKeyboardNavigation();
        }
    });

    if (m_dockWindow) {
        connect(m_dockWindow, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible) {
                updateEdgeTriggerWatcher();
                return;
            }
            updateEdgeTriggerWatcher();
        });
    }

    connectModelSignals();

    // Other modes do not depend on it: re-evaluating Auto hide would hide a
    // dock revealed with Toggle Dock.
    connect(m_showDesktop.get(), &KWinShowDesktopWatcher::showingDesktopChanged, this, [this]() {
        if (m_mode == DockPlatform::VisibilityMode::DodgeWindows) {
            requestEvaluate();
        }
    });
}

DockVisibilityController::~DockVisibilityController() = default;

bool DockVisibilityController::isDockVisible() const
{
    return m_visible;
}

bool DockVisibilityController::isInteracting() const
{
    return m_interactingCount > 0 || m_keyboardActive;
}

int DockVisibilityController::mode() const
{
    return static_cast<int>(m_mode);
}

void DockVisibilityController::setMode(int mode)
{
    setMode(static_cast<DockPlatform::VisibilityMode>(mode));
}

void DockVisibilityController::setMode(DockPlatform::VisibilityMode mode)
{
    if (m_mode == mode) {
        return;
    }

    m_mode = mode;
    m_platform->setVisibilityMode(mode);

    // Stop all pending timers when switching modes
    m_showTimer.stop();
    m_hideTimer.stop();
    m_evaluateTimer.stop();
    m_revealTimer.stop();
    qCDebug(lcVisibility) << "Visibility mode changed to:" << static_cast<int>(mode);

    updateEdgeTriggerWatcher();

    // Immediately evaluate with new mode
    evaluateVisibility();
    Q_EMIT modeChanged();
}

void DockVisibilityController::toggleVisibility()
{
    if (m_mode == DockPlatform::VisibilityMode::AlwaysVisible) {
        return;
    }
    setShownByUser(!m_visible);
}

void DockVisibilityController::hide()
{
    setShownByUser(false);
}

void DockVisibilityController::setShownByUser(bool show)
{
    // Cancel any pending show/hide
    m_showTimer.stop();
    m_hideTimer.stop();
    if (m_crossingFrom) {
        // Off the screen edge, only the way to the shown dock counted as
        // hovered. Without it, touching the edge again reveals the dock.
        m_crossingFrom.reset();
        m_edgeHovered = false;
        m_hovered = m_surfaceHovered;
    }

    if (!show) {
        cancelReveals();
    }
    setVisible(show);
}

void DockVisibilityController::holdReveal(Reveal reason, std::chrono::milliseconds duration)
{
    auto &reveal = m_reveals[static_cast<std::size_t>(reason)];
    if (duration > duration.zero()) {
        reveal.expiry.start(duration);
    } else {
        reveal.expiry.stop();
    }
    if (!reveal.held) {
        reveal.held = true;
        evaluateVisibility();
    }
}

void DockVisibilityController::releaseReveal(Reveal reason)
{
    auto &reveal = m_reveals[static_cast<std::size_t>(reason)];
    reveal.expiry.stop();
    if (!reveal.held) {
        return;
    }
    reveal.held = false;
    // A pending hide (pointer just left the dock) evaluates on its own.
    if (!m_hideTimer.isActive()) {
        evaluateVisibility();
    }
    if (reason == Reveal::Minimize) {
        Q_EMIT minimizeRevealEnded();
    }
}

void DockVisibilityController::cancelReveals()
{
    const bool attention = isRevealHeld(Reveal::Attention);
    const bool minimize = isRevealHeld(Reveal::Minimize);
    for (auto &reveal : m_reveals) {
        reveal.held = false;
        reveal.expiry.stop();
    }
    if (attention) {
        // Hiding the dock acknowledges the attention that revealed it.
        Q_EMIT attentionDismissed();
    }
    if (minimize) {
        Q_EMIT minimizeRevealEnded();
    }
}

void DockVisibilityController::setAttentionReveal(bool revealed, const QStringList &apps)
{
    if (revealed) {
        holdReveal(Reveal::Attention);
    } else {
        releaseReveal(Reveal::Attention);
    }
    if (m_attentionApps != apps) {
        m_attentionApps = apps;
        Q_EMIT attentionAppsChanged();
    }
}

QStringList DockVisibilityController::attentionApps() const
{
    return m_attentionApps;
}

bool DockVisibilityController::isAttentionPending(const QUrl &launcherUrl, const QString &appId) const
{
    return m_attentionApps.contains(TaskAttention::keyFor(launcherUrl, appId));
}

void DockVisibilityController::setHovered(bool hovered)
{
    if (m_surfaceHovered == hovered) {
        return;
    }

    m_surfaceHovered = hovered;
    if (hovered) {
        // Reached the dock: drop the longer interval used while crossing the panels' band.
        m_hideTimer.setInterval(m_hideDelay);
    }

    updateHoveredState(false);
}

void DockVisibilityController::updateHoveredState(bool transitFromEdge)
{
    const bool hovered = m_surfaceHovered || m_edgeHovered;
    if (m_hovered == hovered) {
        return;
    }

    m_hovered = hovered;

    if (hovered) {
        // Mouse entered dock/trigger area
        m_hideTimer.stop(); // Cancel any pending hide
        if (!m_visible) {
            // Dock is hidden — start show timer (dwell-based)
            m_showTimer.start();
        }
    } else {
        // Mouse left dock area
        m_showTimer.stop(); // Cancel any pending show

        // Don't start hide timer if interacting (context menu / settings window open)
        if (m_interactingCount > 0) {
            return;
        }

        // In AlwaysVisible mode, never hide
        if (m_mode == DockPlatform::VisibilityMode::AlwaysVisible) {
            return;
        }

        // Revealed from the screen edge: the pointer may just be passing from
        // the panels' band onto the dock, so give it time even with a zero
        // hide delay.
        const bool crossingBand = transitFromEdge && m_visible && !m_surfaceHovered;
        m_hideTimer.setInterval(crossingBand ? std::max(m_hideDelay, 250) : m_hideDelay);

        // Start hide timer
        m_hideTimer.start();
    }
}

void DockVisibilityController::evaluateVisibility()
{
    qCDebug(lcVisibility) << "evaluateVisibility: mode=" << static_cast<int>(m_mode) << "hovered=" << m_hovered << "interacting=" << m_interactingCount;

    // If interacting (context menu / settings open), always show
    if (m_interactingCount > 0) {
        setVisible(true);
        return;
    }

    // If keyboard navigation is active, always show
    if (m_keyboardActive) {
        setVisible(true);
        return;
    }

    // If hovered, always show
    if (m_hovered) {
        setVisible(true);
        return;
    }

    // Revealed for a while: show the dock over other windows
    if (std::ranges::any_of(m_reveals, &RevealHold::held)) {
        setVisible(true);
        return;
    }

    switch (m_mode) {
    case DockPlatform::VisibilityMode::AlwaysVisible:
        setVisible(true);
        break;

    case DockPlatform::VisibilityMode::AutoHide:
        setVisible(false);
        break;

    case DockPlatform::VisibilityMode::DodgeWindows:
        setVisible(!hasOverlappingWindow(m_dodgeActiveOnly));
        break;
    }
}

bool DockVisibilityController::isRevealHeld(Reveal reason) const
{
    return m_reveals[static_cast<std::size_t>(reason)].held;
}

bool DockVisibilityController::isRevealed() const
{
    return m_mode != DockPlatform::VisibilityMode::AlwaysVisible && std::ranges::any_of(m_reveals, &RevealHold::held);
}

void DockVisibilityController::setDodgeActiveOnly(bool activeOnly)
{
    if (m_dodgeActiveOnly == activeOnly) {
        return;
    }
    m_dodgeActiveOnly = activeOnly;
    if (m_mode == DockPlatform::VisibilityMode::DodgeWindows) {
        m_evaluateTimer.start();
    }
}

void DockVisibilityController::setPanelRect(qreal x, qreal y, qreal width, qreal height, const QVariantList &extraInputRects)
{
    const QRect before(m_panelX, m_panelY, m_panelWidth, m_panelHeight);
    m_panelX = static_cast<int>(x);
    m_panelY = static_cast<int>(y);
    m_panelWidth = static_cast<int>(width);
    m_panelHeight = static_cast<int>(height);

    qCDebug(lcVisibility) << "setPanelRect: y=" << m_panelY << "visible=" << m_visible;

    m_extraInputRects.clear();
    for (const QVariant &rect : extraInputRects) {
        m_extraInputRects.append(rect.toRectF().toAlignedRect());
    }

    // Reapply input region with the updated geometry
    applyInputRegion();

    // Update overlap model's region geometry for SmartHide/DodgeWindows
    updateRegionGeometry();

    if (QRect(m_panelX, m_panelY, m_panelWidth, m_panelHeight) != before) {
        Q_EMIT panelRectChanged();
    }
}

void DockVisibilityController::setRestExtent(qreal start, qreal length, qreal thickness)
{
    const bool moved = m_restStart != static_cast<int>(start) || m_restLength != static_cast<int>(length);
    m_restStart = static_cast<int>(start);
    m_restLength = static_cast<int>(length);
    m_restThickness = static_cast<int>(thickness);
    updateRegionGeometry();
    if (moved && m_crossingFrom && !crossingRect(*m_crossingFrom).contains(m_crossingPath)) {
        // The dock got shorter and the path with it. KWin still watches the
        // old one, so a pointer resting beside the new one is not reported:
        // stop waiting for it.
        m_crossingFrom.reset();
        m_edgeHovered = false;
        updateHoveredState(true);
    }
}

void DockVisibilityController::setShowDelay(int ms)
{
    m_showTimer.setInterval(ms);
    qCDebug(lcVisibility) << "Show delay set to:" << ms << "ms";
}

void DockVisibilityController::setHideDelay(int ms)
{
    m_hideDelay = ms;
    m_hideTimer.setInterval(ms);
    qCDebug(lcVisibility) << "Hide delay set to:" << ms << "ms";
}

void DockVisibilityController::setEdgeInset(int inset)
{
    if (m_edgeInset == inset) {
        return;
    }
    m_edgeInset = inset;
    // Arms or disarms the screen-edge watcher and reapplies the input region.
    updateEdgeTriggerWatcher();
    applyInputRegion();
}

void DockVisibilityController::setRestEdgeDistance(int distance)
{
    if (m_restEdgeDistance == distance) {
        return;
    }
    m_restEdgeDistance = distance;
    // Panels can appear or change while the dock is hidden: re-check Dodge
    // against the dock's new resting place. Other modes do not depend on it.
    if (m_mode == DockPlatform::VisibilityMode::DodgeWindows) {
        requestEvaluate();
    }
}

void DockVisibilityController::setRevealTriggerLocation(int location)
{
    if (m_revealTriggerLocation == location) {
        return;
    }
    m_revealTriggerLocation = location;
    qCDebug(lcVisibility) << "Reveal trigger location set to:" << location;
    updateEdgeTriggerWatcher();
}

QRect DockVisibilityController::reportedOutputGeometry() const
{
    if (!m_edgeWatcher || !m_dockWindow || !m_dockWindow->screen()) {
        return {};
    }
    return m_edgeWatcher->output(m_dockWindow->screen()->name()).geometry;
}

QRect DockVisibilityController::edgeTriggerStrip() const
{
    // KWin's own geometry, as the script last reported it: the script tests the
    // pointer against the same rectangle, so the strips cannot differ.
    const QRect geo = reportedOutputGeometry();
    if (geo.isEmpty()) {
        return {};
    }
    switch (m_platform->edge()) {
    case DockPlatform::Edge::Top:
        return {geo.x(), geo.y(), geo.width(), kEdgeTriggerThickness};
    case DockPlatform::Edge::Bottom:
        return {geo.x(), geo.y() + geo.height() - kEdgeTriggerThickness, geo.width(), kEdgeTriggerThickness};
    case DockPlatform::Edge::Left:
        return {geo.x(), geo.y(), kEdgeTriggerThickness, geo.height()};
    case DockPlatform::Edge::Right:
        return {geo.x() + geo.width() - kEdgeTriggerThickness, geo.y(), kEdgeTriggerThickness, geo.height()};
    }
    return {};
}

void DockVisibilityController::updateEdgeTriggerStrip()
{
    if (m_crossingFrom) {
        // KWin holds the path of the old edge or output: let the dock hide.
        m_crossingFrom.reset();
        m_edgeHovered = false;
        updateHoveredState(false);
    }
    checkCursorAtEdge();
    updateEdgeTriggerWatcher();
}

bool DockVisibilityController::isExternalEdgeTriggerActive() const
{
    return m_watchingEdge && m_edgeWatcher && m_edgeWatcher->isAvailable();
}

void DockVisibilityController::checkCursorAtEdge()
{
    const auto pos = m_watchingEdge ? m_edgeWatcher->cursorPos() : std::nullopt;
    const bool onEdge = pos && edgeTriggerStrip().contains(*pos);
    if (!pos || onEdge || !m_visible || !m_edgeHovered) {
        m_crossingFrom.reset();
    } else if (!m_crossingFrom) {
        m_crossingFrom = pos;
    }
    // The dock waits for a crossing pointer only while KWin holds the matching
    // rectangle, so leaving it is always reported. When the panels change, KWin
    // reports the pointer again right after them and gets the new rectangle.
    const QRect path = m_crossingFrom ? crossingRect(*m_crossingFrom) : QRect();
    const bool crossing = m_crossingFrom && path.contains(*pos);
    if (crossing) {
        m_crossingPath = path;
        m_edgeWatcher->reportLeaving(path);
    } else {
        m_crossingFrom.reset();
    }
    const bool hovered = onEdge || crossing;
    if (m_edgeHovered == hovered) {
        return;
    }
    m_edgeHovered = hovered;
    updateHoveredState(!hovered);
}

QRect DockVisibilityController::crossingRect(const QPoint &from) const
{
    const QRect dock = dockScreenRect();
    if (dock.isEmpty()) {
        return {};
    }
    // The dock's own input region starts right past the panels' band.
    const QRect screen = reportedOutputGeometry();
    if (!screen.contains(from)) {
        return {}; // the output moved away
    }
    const int left = std::min(dock.left(), from.x());
    const int right = std::max(dock.right(), from.x());
    const int top = std::min(dock.top(), from.y());
    const int bottom = std::max(dock.bottom(), from.y());
    switch (m_platform->edge()) {
    case DockPlatform::Edge::Top:
        return QRect(QPoint(left, screen.top()), QPoint(right, screen.top() + m_edgeInset - 1));
    case DockPlatform::Edge::Left:
        return QRect(QPoint(screen.left(), top), QPoint(screen.left() + m_edgeInset - 1, bottom));
    case DockPlatform::Edge::Right:
        return QRect(QPoint(screen.right() - m_edgeInset + 1, top), QPoint(screen.right(), bottom));
    case DockPlatform::Edge::Bottom:
        break;
    }
    return QRect(QPoint(left, screen.bottom() - m_edgeInset + 1), QPoint(right, screen.bottom()));
}

void DockVisibilityController::updateEdgeTriggerWatcher()
{
    if (!m_edgeWatcher && m_edgeInset > 0) {
        m_edgeWatcher = KWinPanelWatcher::acquire();
        connect(m_edgeWatcher.get(), &KWinPanelWatcher::cursorMoved, this, &DockVisibilityController::checkCursorAtEdge);
        connect(m_edgeWatcher.get(), &KWinPanelWatcher::panelsChanged, this, &DockVisibilityController::checkCursorAtEdge);
        connect(m_edgeWatcher.get(), &KWinPanelWatcher::availableChanged, this, &DockVisibilityController::updateEdgeTriggerWatcher);
    }
    const bool reveals = m_mode != DockPlatform::VisibilityMode::AlwaysVisible && m_edgeInset > 0 && m_revealTriggerLocation == 0 && m_edgeWatcher
        && m_dockWindow && m_dockWindow->isVisible();
    if (!reveals) {
        m_cursorTracking.reset();
    } else if (!m_cursorTracking) {
        m_cursorTracking = m_edgeWatcher->trackCursor();
    }
    const bool want = reveals && m_edgeWatcher->isAvailable();
    const bool wasActive = isExternalEdgeTriggerActive();
    if (want && !m_watchingEdge) {
        m_watchingEdge = true;
        checkCursorAtEdge();
    } else if (!want && m_watchingEdge) {
        m_watchingEdge = false;
        m_crossingFrom.reset();
        if (m_edgeHovered) {
            m_edgeHovered = false;
            updateHoveredState(false);
        }
    }
    if (isExternalEdgeTriggerActive() != wasActive) {
        applyInputRegion();
    }
}

bool DockVisibilityController::isKeyboardActive() const
{
    return m_keyboardActive;
}

void DockVisibilityController::setKeyboardActive(bool active, bool restoreFocus)
{
    if (m_keyboardActive == active) {
        return;
    }
    m_keyboardActive = active;
    qCDebug(lcVisibility) << "Keyboard navigation active:" << active << "restoreFocus:" << restoreFocus;

    // The ending action activated a task itself and that activation already
    // moved focus: forget the remembered window so the release of keyboard
    // interactivity (a drag may still hold it) does not steal focus back.
    if (!active && !restoreFocus) {
        m_returnWindowIds.clear();
    }

    if (active) {
        m_pointerMotionWatcher.arm();
        m_hideTimer.stop();
        m_evaluateTimer.stop();
        setVisible(true);
    } else {
        m_pointerMotionWatcher.disarm();

        // When keyboard navigation ends and mouse is not hovering, start hide timer
        if (m_interactingCount == 0 && !m_hovered) {
            if (m_mode != DockPlatform::VisibilityMode::AlwaysVisible) {
                m_hideTimer.start();
            }
        }
    }

    // Store/restore of the previously active window lives in
    // applyKeyboardInteractivity(): it is shared with internal drags.
    applyKeyboardInteractivity();
}

void DockVisibilityController::forgetReturnWindow()
{
    m_returnWindowIds.clear();
}

void DockVisibilityController::restoreReturnTask()
{
    // Dropping layer-shell keyboard interactivity does not deactivate the dock:
    // KWin (LayerShellV1Window::handleAcceptsFocusChanged) only activates a
    // layer surface when it gains focus and never hands focus back. The dock
    // would stay the active window, keeping keys away from the user's window
    // and hiding the active window from DodgeActiveOnly (SmartHide).
    if (!m_tasksModel.isValid() || m_returnWindowIds.isEmpty()) {
        return;
    }
    // The user moved focus to another window meanwhile: leave it there.
    const QModelIndex current = m_tasksModel.activeTask();
    if (current.isValid() && current.data(tasks::roles().WinIdList).toList() != m_returnWindowIds) {
        return;
    }
    const QModelIndex task = findTask(m_returnWindowIds);
    // Closed meanwhile, or minimized while the dock held focus: don't undo that.
    if (!task.isValid() || task.data(tasks::roles().IsMinimized).toBool()) {
        return;
    }
    qCDebug(lcVisibility) << "Returning focus to" << task.data(Qt::DisplayRole).toString();
    m_tasksModel.requestActivate(task);
    ++m_focusReturns;
    afterCompositorCaughtUp(this, [this]() {
        --m_focusReturns;
    });
}

QModelIndex DockVisibilityController::findTask(const QVariantList &windowIds) const
{
    // Look the task up by window ids at restore time: a model index taken when
    // the dock grabbed focus does not survive a reorder (TasksModel::move() +
    // syncLaunchers() reset the launcher rows the window task is merged into).
    const auto matches = [&windowIds](const QModelIndex &index) {
        return index.data(tasks::roles().WinIdList).toList() == windowIds;
    };
    for (int row = 0; row < m_tasksModel.rowCount(); ++row) {
        const QModelIndex task = m_tasksModel.index(row, 0);
        if (matches(task)) {
            return task;
        }
        for (int child = 0; child < m_tasksModel.rowCount(task); ++child) {
            const QModelIndex window = m_tasksModel.index(child, 0, task);
            if (matches(window)) {
                return window;
            }
        }
    }
    return {};
}

void DockVisibilityController::setDragActive(bool active)
{
    if (m_dragActive == active) {
        return;
    }
    m_dragActive = active;
    qCDebug(lcVisibility) << "Internal drag active:" << active;

    // A pointer drag gives the dock no keyboard focus by itself; grab it so
    // Escape can cancel the drag. Released as soon as the drag ends.
    applyKeyboardInteractivity();
    setInteracting(active);
}

void DockVisibilityController::applyKeyboardInteractivity()
{
    const bool interactive = m_keyboardActive || m_dragActive;
    if (interactive == m_interactivityActive) {
        return;
    }
    if (interactive) {
        // Remember the active window before the dock takes keyboard focus:
        // KWin activates the dock surface once it becomes keyboard-interactive
        // (keyboard navigation or a drag) and never hands focus back.
        // No task is active either while the focus is still on its way back to
        // the window remembered last, as when a busy dock ends a drag and finds
        // the next one waiting. That window stays the one to return to.
        const QModelIndex active = m_tasksModel.isValid() ? m_tasksModel.activeTask() : QModelIndex();
        if (active.isValid() || m_focusReturns == 0) {
            m_returnWindowIds = active.data(tasks::roles().WinIdList).toList();
        }
    }
    m_interactivityActive = interactive;
    m_platform->setKeyboardInteractivity(interactive);
    if (!interactive) {
        restoreReturnTask();
    }
}

void DockVisibilityController::setInteracting(bool interacting)
{
    if (interacting) {
        ++m_interactingCount;
        qCDebug(lcVisibility) << "Interaction lock acquired, count:" << m_interactingCount;

        // While interacting, cancel any pending hide and ensure dock is visible
        m_hideTimer.stop();
        m_evaluateTimer.stop();
        setVisible(true);
    } else {
        m_interactingCount = qMax(0, m_interactingCount - 1);
        qCDebug(lcVisibility) << "Interaction lock released, count:" << m_interactingCount;

        // When all interactions are done and mouse is not hovering, start hide timer
        if (m_interactingCount == 0 && !m_hovered) {
            if (m_mode != DockPlatform::VisibilityMode::AlwaysVisible) {
                m_hideTimer.start();
            }
        }
    }
}

void DockVisibilityController::setVisible(bool visible)
{
    if (m_visible == visible) {
        return;
    }

    m_visible = visible;
    qCDebug(lcVisibility) << "Dock visible:" << visible;

    applyInputRegion();

    Q_EMIT dockVisibleChanged();
}

QRect DockVisibilityController::panelRect() const
{
    return {m_panelX, m_panelY, m_panelWidth, m_panelHeight};
}

void DockVisibilityController::requestEvaluate()
{
    updateRegionGeometry();
    m_evaluateTimer.start();
}

void DockVisibilityController::applyInputRegion()
{
    if (!m_dockWindow) {
        return;
    }

    InputRegionParams params;
    params.surfaceWidth = m_dockWindow->width();
    params.surfaceHeight = m_dockWindow->height();
    params.panelX = m_panelX;
    params.panelY = m_panelY;
    params.panelWidth = m_panelWidth;
    params.panelHeight = m_panelHeight;
    params.visible = m_visible;
    params.extraRects = m_extraInputRects;
    params.edge = static_cast<int>(m_platform->edge());
    params.edgeInset = m_edgeInset;
    params.externalEdgeTrigger = isExternalEdgeTriggerActive();

    m_platform->setInputRegion(computeDockInputRegion(params));
}

QRect DockVisibilityController::dockScreenRect() const
{
    if (!m_dockWindow || !m_dockWindow->screen() || m_restLength <= 0) {
        return {};
    }

    const QRect screenGeo = m_dockWindow->screen()->geometry();

    DockScreenRectParams params;
    params.screenX = screenGeo.x();
    params.screenY = screenGeo.y();
    params.screenWidth = screenGeo.width();
    params.screenHeight = screenGeo.height();
    const auto edge = m_platform->edge();
    const bool vertical = edge == DockPlatform::Edge::Left || edge == DockPlatform::Edge::Right;
    params.panelX = m_restStart;
    params.panelY = m_restStart;
    params.edgeDistance = m_restEdgeDistance;
    params.panelWidth = vertical ? m_restThickness : m_restLength;
    params.panelHeight = vertical ? m_restLength : m_restThickness;
    params.edge = static_cast<int>(edge);

    return computeDockScreenRect(params);
}

bool DockVisibilityController::hasOverlappingWindow(bool activeOnly) const
{
    const int count = m_overlapModel.rowCount();
    qCDebug(lcVisibility) << "hasOverlappingWindow: overlapModel rows=" << count << "activeOnly=" << activeOnly
                          << "regionGeometry=" << m_overlapModel.property("regionGeometry").toRect();

    // Show Desktop hides windows without minimizing them, so the model still
    // lists them.
    if (m_showDesktop->isShowingDesktop()) {
        return false;
    }

    if (!activeOnly) {
        return count > 0;
    }

    // DodgeWindows: only hide when an *active* window overlaps
    for (int i = 0; i < count; ++i) {
        const QModelIndex idx = m_overlapModel.index(i, 0);
        if (idx.data(tasks::roles().IsActive).toBool()) {
            return true;
        }
    }
    return false;
}

bool DockVisibilityController::hasMaximizedOrFullscreenWindow() const
{
    const int count = m_overlapModel.rowCount();
    for (int i = 0; i < count; ++i) {
        const QModelIndex idx = m_overlapModel.index(i, 0);
        if (idx.data(tasks::roles().IsMaximized).toBool() || idx.data(tasks::roles().IsFullScreen).toBool()) {
            return true;
        }
    }
    return false;
}

void DockVisibilityController::connectModelSignals()
{
    // The overlap model already filters by region, virtual desktop, activity,
    // minimized, and hidden windows. Row changes mean the overlap set changed.
    auto *overlapModel = m_overlapModel.model();
    if (!overlapModel) {
        return;
    }
    connect(overlapModel, &QAbstractItemModel::rowsInserted, this, [this]() {
        m_evaluateTimer.start();
    });
    connect(overlapModel, &QAbstractItemModel::rowsRemoved, this, [this]() {
        m_evaluateTimer.start();
        // With no window left to dodge there is nothing to wait for.
        m_revealTimer.start();
    });
    connect(overlapModel, &QAbstractItemModel::modelReset, this, [this]() {
        m_evaluateTimer.start();
    });

    // IsActive changes don't add/remove rows — needed for DodgeWindows mode
    connect(overlapModel, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
        static const QList<int> relevantRoles = {
            tasks::roles().IsActive,
            tasks::roles().IsMaximized,
            tasks::roles().IsFullScreen,
        };

        if (roles.isEmpty()) {
            m_evaluateTimer.start();
            return;
        }

        for (int role : roles) {
            if (relevantRoles.contains(role)) {
                m_evaluateTimer.start();
                return;
            }
        }
    });
}

void DockVisibilityController::updateRegionGeometry()
{
    const QRect rect = dockScreenRect();
    if (rect == m_overlapModel.property("regionGeometry").toRect()) {
        return;
    }
    qCDebug(lcVisibility) << "updateRegionGeometry:" << rect;
    m_overlapModel.setProperty("regionGeometry", rect);
}

} // namespace krema
