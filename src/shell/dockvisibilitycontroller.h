// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "models/taskbackend.h"
#include "platform/dockplatform.h"
#include "platform/kwinpanelwatcher.h"
#include "platform/kwinpointermotionwatcher.h"
#include "platform/kwinshowdesktopwatcher.h"
#include <QRect>
#include <array>
#include <chrono>
#include <memory>
#include <optional>

#include <QModelIndex>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

class QWindow;

namespace krema
{

/**
 * Controls dock visibility based on the selected mode.
 *
 * Monitors the task model for window state changes and decides
 * whether the dock should be shown or hidden. Exposes a single
 * `dockVisible` property for the QML slide animation.
 *
 * Modes:
 *  - AlwaysVisible: dock is always shown
 *  - AutoHide: dock is hidden, shown on edge hover
 *  - DodgeWindows: dock hides when a window overlaps its geometry
 */
class DockVisibilityController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool dockVisible READ isDockVisible NOTIFY dockVisibleChanged)
    Q_PROPERTY(int mode READ mode WRITE setMode NOTIFY modeChanged)
    /// Apps the dock is shown for; see isAttentionPending().
    Q_PROPERTY(QStringList attentionApps READ attentionApps NOTIFY attentionAppsChanged)
public:
    /// Why a hidden dock is shown although its mode would hide it.
    enum class Reveal {
        Attention, ///< an app wants attention (see AttentionReveal)
        Minimize, ///< a window is minimizing to its icon (see MinimizeWatcher)
    };

    explicit DockVisibilityController(DockPlatform *platform,
                                      QAbstractItemModel *tasksModel,
                                      QObject *virtualDesktopInfo,
                                      QObject *activityInfo,
                                      QWindow *dockWindow,
                                      QObject *parent = nullptr);
    ~DockVisibilityController() override;

    [[nodiscard]] bool isDockVisible() const;
    /// Whether the dock is held shown by an interaction lock (context menu,
    /// preview, drag, settings dialog) or keyboard navigation.
    [[nodiscard]] bool isInteracting() const;

    [[nodiscard]] int mode() const;
    void setMode(int mode);
    void setMode(DockPlatform::VisibilityMode mode);

    /// Toggle dock visibility. Used by global shortcut.
    /// In AlwaysVisible mode this is a no-op.
    Q_INVOKABLE void toggleVisibility();

    /// Hide the dock as toggleVisibility() does, whatever shows it.
    void hide();

    /// Hold the dock shown for @p reason until releaseReveal() or, unless it
    /// is zero, for @p duration from now. Each reason holds it on its own; the
    /// user hiding the dock ends all of them.
    void holdReveal(Reveal reason, std::chrono::milliseconds duration = {});
    void releaseReveal(Reveal reason);
    [[nodiscard]] bool isRevealHeld(Reveal reason) const;
    /// Whether a reveal holds a dock that can hide, also while something else
    /// (the pointer, no window to dodge) shows it too.
    [[nodiscard]] bool isRevealed() const;

    /// Hold the dock shown for the attention of @p apps, or return to the
    /// mode's behavior. Never changes focus or keyboard interactivity.
    void setAttentionReveal(bool revealed, const QStringList &apps);

    [[nodiscard]] QStringList attentionApps() const;

    /// Whether the dock is shown for this app's attention.
    Q_INVOKABLE bool isAttentionPending(const QUrl &launcherUrl, const QString &appId) const;

    /// Called when the mouse enters/leaves the dock area.
    Q_INVOKABLE void setHovered(bool hovered);

    /// Called from QML when the panel geometry changes.
    /// Used to restrict the input region to the visible panel area and
    /// @p extraInputRects, a list of surface-local rects: magnified icons as
    /// drawn and the way to an open preview.
    Q_INVOKABLE void setPanelRect(qreal x, qreal y, qreal width, qreal height, const QVariantList &extraInputRects);

    /// Called from QML with the shown and settled panel's extent in whole
    /// pixels, free of any animation: @p start and @p length along the edge,
    /// @p thickness across it. See setRestEdgeDistance().
    Q_INVOKABLE void setRestExtent(qreal start, qreal length, qreal thickness);

    /// Set the delay before the dock appears when the mouse enters the trigger area.
    void setShowDelay(int ms);

    /// Set the delay before the dock hides when the mouse leaves the dock area.
    void setHideDelay(int ms);

    /// Depth of the band of other panels along the screen edge that the dock
    /// is drawn past (see InputRegionParams::edgeInset).
    void setEdgeInset(int inset);

    /// Set the distance from the screen edge to the dock at rest (panels plus
    /// gap). Dodge tests window overlap there, whatever the dock's animated position.
    void setRestEdgeDistance(int distance);

    /// Where a hidden dock is revealed from when other panels occupy the
    /// screen edge: 0 = the outer screen edge (watched through KWin),
    /// 1 = the dock's resting edge, past the panels' band.
    void setRevealTriggerLocation(int location);

    /// Re-check the pointer against the outer screen-edge strip that reveals
    /// the dock (after a screen, screen geometry or edge change).
    void updateEdgeTriggerStrip();

    /// Increment/decrement interaction lock (context menu, settings window open).
    /// While interacting, the dock will never hide.
    Q_INVOKABLE void setInteracting(bool interacting);

    /// Set keyboard navigation active state. Prevents dock from hiding.
    /// Entering remembers the active window; leaving with @p restoreFocus
    /// re-activates it, because KWin keeps a layer surface active after its
    /// keyboard interactivity is dropped. Pass false when leaving because a
    /// task was just activated (that activation already moves focus).
    Q_INVOKABLE void setKeyboardActive(bool active, bool restoreFocus = true);
    [[nodiscard]] bool isKeyboardActive() const;

    /// Leave the focus where it is when keyboard navigation or a drag ends,
    /// because the dock itself just opened a window.
    void forgetReturnWindow();

    /// Set internal (reorder) drag active state. Holds the interaction lock and
    /// grabs layer-shell keyboard interactivity so Escape can cancel the drag;
    /// the release hands focus back to the previously active window.
    Q_INVOKABLE void setDragActive(bool active);

    /// Current panel rectangle (surface-local coordinates).
    [[nodiscard]] QRect panelRect() const;

    /// Request a deferred visibility re-evaluation (e.g. after screen change).
    void requestEvaluate();

    /// Set whether DodgeWindows mode only dodges the active window.
    void setDodgeActiveOnly(bool activeOnly);

    /// Whether the KWin screen-edge trigger is active for this dock.
    [[nodiscard]] bool isExternalEdgeTriggerActive() const;

Q_SIGNALS:
    void dockVisibleChanged();
    void attentionAppsChanged();
    /// The user hid the dock while it was shown for attention.
    void attentionDismissed();
    /// The time for a minimized window is over or was cut short.
    void minimizeRevealEnded();
    void modeChanged();
    void panelRectChanged();
    /// The pointer moved (anywhere on screen) during keyboard navigation.
    void pointerMovedDuringKeyboardNavigation();

private:
    void evaluateVisibility();
    void setVisible(bool visible);
    void cancelReveals();
    void setShownByUser(bool show);

    /// Check if any window overlaps the dock geometry. None does while KWin
    /// shows the desktop.
    /// @param activeOnly If true, only checks if an active window overlaps.
    [[nodiscard]] bool hasOverlappingWindow(bool activeOnly = false) const;

    /// Check if any window is maximized or fullscreen.
    [[nodiscard]] bool hasMaximizedOrFullscreenWindow() const;

    void connectModelSignals();

    /// Re-activate the window that was active when keyboard interactivity
    /// (keyboard navigation or internal drag) was first acquired.
    void restoreReturnTask();

    /// Task (top-level or grouped child) whose window ids equal @p windowIds.
    [[nodiscard]] QModelIndex findTask(const QVariantList &windowIds) const;

    /// Apply layer-shell keyboard interactivity: exclusive while keyboard
    /// navigating or dragging, none otherwise. Remembers the active window
    /// on acquisition and hands focus back on full release.
    void applyKeyboardInteractivity();

    DockPlatform *m_platform;
    tasks::TasksModel m_tasksModel;
    tasks::TasksModel m_overlapModel;
    QObject *m_virtualDesktopInfo = nullptr;
    QObject *m_activityInfo = nullptr;
    QWindow *m_dockWindow;

    /// Combine surface and screen-edge hover into m_hovered and drive the
    /// show/hide timers. @p transitFromEdge: the pointer just left the screen
    /// edge and may be crossing the panels' band toward the dock.
    void updateHoveredState(bool transitFromEdge);

    /// Arm the screen-edge watcher when the reveal trigger must sit on the
    /// outer screen edge, and refresh the input region accordingly.
    void updateEdgeTriggerWatcher();
    void checkCursorAtEdge();
    /// The dock's output in KWin's coordinates, as last reported.
    [[nodiscard]] QRect reportedOutputGeometry() const;
    /// The strip along the outer edge of that output.
    [[nodiscard]] QRect edgeTriggerStrip() const;
    /// Path from @p from, just off the screen edge, across the panels' band to the dock.
    [[nodiscard]] QRect crossingRect(const QPoint &from) const;
    void applyInputRegion();
    void updateRegionGeometry();

    /// Calculate the dock panel rect in screen coordinates.
    /// Layer-shell surfaces don't report screen position via QWindow::geometry(),
    /// so we compute it from screen geometry + edge + panel position.
    [[nodiscard]] QRect dockScreenRect() const;

    DockPlatform::VisibilityMode m_mode = DockPlatform::VisibilityMode::AlwaysVisible;
    bool m_visible = true;
    bool m_hovered = false; // m_surfaceHovered || m_edgeHovered
    bool m_surfaceHovered = false; // pointer on the dock surface (from QML)
    bool m_edgeHovered = false; // pointer on the outer screen edge (from KWin)

    // Panel geometry (reported from QML) for input region calculation
    int m_panelX = 0;
    int m_panelY = 0;
    int m_panelWidth = 0;
    int m_panelHeight = 0;

    // Distance from the screen edge to the shown dock (for overlap detection).
    // The reported panel position moves with the slide and gap animations.
    int m_restEdgeDistance = 0;
    // Shown and settled panel, along and across the edge.
    int m_restStart = 0;
    int m_restLength = 0;
    int m_restThickness = 0;

    // See setPanelRect().
    QList<QRect> m_extraInputRects;

    // Band of other panels next to the screen edge (kept click-through).
    int m_edgeInset = 0;

    // Reveal trigger location (0 = screen edge, 1 = dock position)
    int m_revealTriggerLocation = 0;

    // Configured hide delay; the hide timer may run longer while the pointer
    // crosses the panels' band from the screen edge.
    int m_hideDelay = 400;

    std::shared_ptr<KWinShowDesktopWatcher> m_showDesktop = KWinShowDesktopWatcher::acquire();

    // Shared KWin script when watching the outer screen edge past panels
    std::shared_ptr<KWinPanelWatcher> m_edgeWatcher;
    std::shared_ptr<void> m_cursorTracking; // while the dock can be revealed at the edge
    // Where the pointer left the edge strip while it crosses the panels' band
    // toward the revealed dock (see crossingRect()).
    std::optional<QPoint> m_crossingFrom;
    QRect m_crossingPath; // as KWin watches it
    bool m_watchingEdge = false;

    struct RevealHold {
        bool held = false;
        QTimer expiry;
    };
    std::array<RevealHold, 2> m_reveals; // indexed by Reveal
    QStringList m_attentionApps;

    // Interaction lock: dock stays visible while context menu / settings window is open
    int m_interactingCount = 0;

    // Keyboard navigation active: dock stays visible while keyboard-navigating
    bool m_keyboardActive = false;

    // Window ids of the task that was active when keyboard interactivity was
    // acquired (focus returns there)
    QVariantList m_returnWindowIds;
    // Returns that KWin has not answered yet
    int m_focusReturns = 0;
    // Reports pointer motion outside the dock surface while keyboard-navigating
    KWinPointerMotionWatcher m_pointerMotionWatcher;

    // Internal reorder drag active: dock holds keyboard focus so Escape reaches it
    bool m_dragActive = false;

    // Layer-shell keyboard interactivity currently requested from the platform
    bool m_interactivityActive = false;

    // DodgeWindows sub-option: true = dodge active window only, false = dodge all
    bool m_dodgeActiveOnly = false;

    // Show timer: fires after mouse dwells in trigger area for showDelay ms
    QTimer m_showTimer;

    // Hide timer: fires after mouse leaves dock area for hideDelay ms
    QTimer m_hideTimer;

    // Debounce timer for window state changes (fixed 300ms)
    QTimer m_evaluateTimer;
    // Shows a dodging dock once no window is left to dodge
    QTimer m_revealTimer;
};

} // namespace krema
