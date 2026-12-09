// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockvisibilitycontroller.h"

#include "models/taskbackend.h"
#include "utils/inputregion.h"

#include <QLoggingCategory>
#include <QScreen>
#include <QWindow>

#include <algorithm>

Q_LOGGING_CATEGORY(lcVisibility, "krema.shell.visibility")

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
        m_crossingBand = false;
        m_hideTimer.setInterval(m_hideDelay);
        evaluateVisibility();
    });

    // Debounce timer for window state changes (fixed 300ms)
    m_evaluateTimer.setSingleShot(true);
    m_evaluateTimer.setInterval(300);
    connect(&m_evaluateTimer, &QTimer::timeout, this, &DockVisibilityController::evaluateVisibility);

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
    m_crossingBand = false;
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

    // Cancel any pending show/hide
    m_showTimer.stop();
    m_hideTimer.stop();
    m_crossingBand = false;
    setVisible(!m_visible);
}

void DockVisibilityController::setHovered(bool hovered)
{
    if (m_surfaceHovered == hovered) {
        return;
    }

    m_surfaceHovered = hovered;
    if (hovered) {
        // Reached the dock: drop the longer interval used while crossing the panels' band.
        m_crossingBand = false;
        m_hideTimer.setInterval(m_hideDelay);
    }

    // Update input region: hovered → include zoom overflow, unhovered → panel only.
    // When interacting (e.g. preview open) and mouse leaves dock, skip input region
    // shrink to prevent compositor pointer-focus oscillation between surfaces.
    if (m_interactingCount == 0 || hovered) {
        applyInputRegion();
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
        m_crossingBand = false;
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

        // Revealed from the screen edge: the pointer is crossing the panels'
        // band toward the dock, so give it time even with a zero hide delay.
        const bool crossingBand = transitFromEdge && m_visible && !m_surfaceHovered;
        m_crossingBand = crossingBand;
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

    // While the pointer crosses the panels' band from the screen edge toward
    // the dock, wait for the hide timer's crossing floor before hiding.
    if (m_crossingBand && m_hideTimer.isActive()) {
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

void DockVisibilityController::setPanelRect(qreal x, qreal y, qreal width, qreal height)
{
    const int nx = static_cast<int>(x);
    const int ny = static_cast<int>(y);
    const int nw = static_cast<int>(width);
    const int nh = static_cast<int>(height);
    if (nx == m_panelX && ny == m_panelY && nw == m_panelWidth && nh == m_panelHeight && (!m_visible || m_panelRefY == ny)) {
        return;
    }

    m_panelX = nx;
    m_panelY = ny;
    m_panelWidth = nw;
    m_panelHeight = nh;

    // Record the Y coordinate only while the dock is visible (for overlap detection).
    // During hide animation m_panelY moves off-screen, but hasOverlappingWindow()
    // needs to answer "would there be overlap if the dock were visible?",
    // so we must use the last visible-state Y. If we started hidden before ever
    // becoming visible, estimate the resting Y along the anchored edge so
    // switching into DodgeWindows computes an accurate screen rect.
    if (m_visible) {
        m_panelRefY = m_panelY;
    } else if (m_panelRefY == 0 && nh > 0 && m_dockWindow) {
        if (m_platform->edge() == DockPlatform::Edge::Bottom) {
            m_panelRefY = std::max(0, m_dockWindow->height() - nh - m_edgeInset);
        } else if (m_platform->edge() == DockPlatform::Edge::Left || m_platform->edge() == DockPlatform::Edge::Right) {
            m_panelRefY = ny;
        }
    }

    qCDebug(lcVisibility) << "setPanelRect: y=" << m_panelY << "refY=" << m_panelRefY << "visible=" << m_visible;

    // Reapply input region with the updated panel geometry
    applyInputRegion();

    // Update overlap model's region geometry for SmartHide/DodgeWindows
    updateRegionGeometry();

    Q_EMIT panelRectChanged();
}

void DockVisibilityController::setPanelRestRect(qreal x, qreal y, qreal width, qreal height)
{
    const int rx = static_cast<int>(x);
    const int ry = static_cast<int>(y);
    const int rw = static_cast<int>(width);
    const int rh = static_cast<int>(height);
    if (m_hasRestRect && rx == m_panelRestX && ry == m_panelRestY && rw == m_panelRestWidth && rh == m_panelRestHeight) {
        return;
    }

    m_hasRestRect = true;
    m_panelRestX = rx;
    m_panelRestY = ry;
    m_panelRestWidth = rw;
    m_panelRestHeight = rh;
    updateRegionGeometry();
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

void DockVisibilityController::setZoomOverflowHeight(int height)
{
    if (m_zoomOverflowHeight == height) {
        return;
    }
    m_zoomOverflowHeight = height;
    applyInputRegion();
}

void DockVisibilityController::setEdgeInset(int inset)
{
    if (m_edgeInset == inset) {
        return;
    }
    const int delta = inset - m_edgeInset;
    m_edgeInset = inset;
    // While hidden, QML reports the slid-out position, so m_panelRefY keeps
    // the last rest position. On the top edge that position is measured from
    // the screen edge and moves with the inset; on the bottom edge it is
    // relative to the surface, which grows with the inset.
    if (!m_visible && m_platform->edge() == DockPlatform::Edge::Top) {
        m_panelRefY += delta;
    }
    // Arms or disarms the screen-edge watcher and reapplies the input region.
    updateEdgeTriggerWatcher();
    applyInputRegion();
    // Panels can appear or change while the dock is hidden: re-check Dodge
    // against the dock's new resting place.
    requestEvaluate();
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

void DockVisibilityController::updateEdgeTriggerStrip()
{
    QRect strip;
    if (m_dockWindow && m_dockWindow->screen()) {
        const QRect geo = m_dockWindow->screen()->geometry();
        switch (m_platform->edge()) {
        case DockPlatform::Edge::Top:
            strip = QRect(geo.x(), geo.y(), geo.width(), kEdgeTriggerThickness);
            break;
        case DockPlatform::Edge::Bottom:
            strip = QRect(geo.x(), geo.y() + geo.height() - kEdgeTriggerThickness, geo.width(), kEdgeTriggerThickness);
            break;
        case DockPlatform::Edge::Left:
            strip = QRect(geo.x(), geo.y(), kEdgeTriggerThickness, geo.height());
            break;
        case DockPlatform::Edge::Right:
            strip = QRect(geo.x() + geo.width() - kEdgeTriggerThickness, geo.y(), kEdgeTriggerThickness, geo.height());
            break;
        }
    }
    m_edgeStripRect = strip;
    if (m_watchingEdge && m_edgeWatcher && m_edgeWatcher->cursorPos()) {
        checkCursorAtEdge(*m_edgeWatcher->cursorPos());
    }
    updateEdgeTriggerWatcher();
}

bool DockVisibilityController::isExternalEdgeTriggerActive() const
{
    return m_watchingEdge && m_edgeWatcher && m_edgeWatcher->isAvailable();
}

void DockVisibilityController::checkCursorAtEdge(const QPoint &pos)
{
    const bool hovered = m_watchingEdge && !m_edgeStripRect.isEmpty() && m_edgeStripRect.contains(pos);
    if (m_edgeHovered == hovered) {
        return;
    }
    m_edgeHovered = hovered;
    updateHoveredState(!hovered);
}

void DockVisibilityController::updateEdgeTriggerWatcher()
{
    if (!m_edgeWatcher && m_edgeInset > 0) {
        m_edgeWatcher = KWinPanelWatcher::acquire();
        connect(m_edgeWatcher.get(), &KWinPanelWatcher::cursorMoved, this, &DockVisibilityController::checkCursorAtEdge);
        connect(m_edgeWatcher.get(), &KWinPanelWatcher::availableChanged, this, &DockVisibilityController::updateEdgeTriggerWatcher);
    }
    const bool want = m_mode != DockPlatform::VisibilityMode::AlwaysVisible && m_edgeInset > 0 && m_revealTriggerLocation == 0 && m_edgeWatcher
        && m_edgeWatcher->isAvailable() && m_dockWindow && m_dockWindow->isVisible();
    const bool wasActive = isExternalEdgeTriggerActive();
    if (want && !m_watchingEdge) {
        m_watchingEdge = true;
        if (m_edgeWatcher->cursorPos()) {
            checkCursorAtEdge(*m_edgeWatcher->cursorPos());
        }
    } else if (!want && m_watchingEdge) {
        m_watchingEdge = false;
        if (m_edgeHovered) {
            m_edgeHovered = false;
            updateHoveredState(false);
        }
    }
    if (isExternalEdgeTriggerActive() != wasActive) {
        applyInputRegion();
    }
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
        if (m_tasksModel.isValid()) {
            m_returnWindowIds = m_tasksModel.activeTask().data(tasks::roles().WinIdList).toList();
        }
    }
    m_interactivityActive = interactive;
    m_platform->setKeyboardInteractivity(interactive);
    if (!interactive) {
        restoreReturnTask();
        m_returnWindowIds.clear();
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
    params.zoomOverflowHeight = m_zoomOverflowHeight;
    params.visible = m_visible;
    // Zoom overflow is only needed while the pointer is on the dock surface.
    params.hovered = m_surfaceHovered;
    params.edge = static_cast<int>(m_platform->edge());
    params.edgeInset = m_edgeInset;
    params.externalEdgeTrigger = isExternalEdgeTriggerActive();

    m_platform->setInputRegion(computeDockInputRegion(params));
}

QRect DockVisibilityController::dockScreenRect() const
{
    const bool useRest = m_hasRestRect && m_panelRestWidth > 0 && m_panelRestHeight > 0;
    if (!m_dockWindow || !m_dockWindow->screen() || (!useRest && m_panelWidth <= 0)) {
        return {};
    }

    const QRect screenGeo = m_dockWindow->screen()->geometry();

    DockScreenRectParams params;
    params.screenX = screenGeo.x();
    params.screenY = screenGeo.y();
    params.screenWidth = screenGeo.width();
    params.screenHeight = screenGeo.height();
    params.surfaceWidth = m_dockWindow->width();
    params.surfaceHeight = m_dockWindow->height();
    params.panelX = useRest ? m_panelRestX : m_panelX;
    params.panelRefY = useRest ? m_panelRestY : m_panelRefY;
    params.panelWidth = useRest ? m_panelRestWidth : m_panelWidth;
    params.panelHeight = useRest ? m_panelRestHeight : m_panelHeight;
    params.edge = static_cast<int>(m_platform->edge());

    return computeDockScreenRect(params);
}

bool DockVisibilityController::hasOverlappingWindow(bool activeOnly) const
{
    const int count = m_overlapModel.rowCount();
    qCDebug(lcVisibility) << "hasOverlappingWindow: overlapModel rows=" << count << "activeOnly=" << activeOnly
                          << "regionGeometry=" << m_overlapModel.property("regionGeometry").toRect();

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
    if (m_mode == DockPlatform::VisibilityMode::DodgeWindows) {
        m_evaluateTimer.start();
    }
}

} // namespace krema
