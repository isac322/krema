// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "platform/dockplatform.h"

#include <QObject>
#include <QTimer>

#include <memory>
#include <unordered_map>

class KremaSettings;
class QScreen;

namespace krema
{

class AttentionReveal;
class DockModel;
class DockShell;
class EdgeTrigger;
class MinimizeWatcher;
class MultiDockManagerTestAccess;
class NotificationTracker;
class SettingsWindow;

/**
 * Manages multiple dock instances across screens.
 *
 * Replaces the single DockShell in Application. Creates and destroys
 * DockShell instances based on the monitor mode setting:
 *   - PrimaryOnly: one dock on the primary screen (default, current behavior)
 *   - AllScreens: one dock per connected screen
 *   - FollowActive: all screens have shells, only the active one is visible
 *   - SelectedScreens: one dock per selected connected output, or a temporary
 *     primary-screen dock when no selected output is available
 */
class MultiDockManager : public QObject
{
    Q_OBJECT

public:
    enum MonitorMode {
        PrimaryOnly = 0,
        AllScreens = 1,
        FollowActive = 2,
        SelectedScreens = 3,
    };

    explicit MultiDockManager(KremaSettings *settings, DockModel *model, NotificationTracker *tracker, QObject *parent = nullptr);
    ~MultiDockManager() override;

    /// Show hidden docks while @p reveal asks for it. Call before initialize().
    void setAttentionReveal(AttentionReveal *reveal);

    /// Initialize all dock shells based on the current monitor mode.
    void initialize();

    /// Change the monitor mode at runtime (e.g. from settings).
    void setMonitorMode(MonitorMode mode);

    /// Return the primary-screen shell. SelectedScreens falls back to adopted
    /// compositor output order, then saved selection order; other modes use
    /// any shell when the primary has none.
    [[nodiscard]] DockShell *primaryShell() const;

    /// Return the shell global shortcuts should act on: the Follow Active
    /// screen's shell in that mode, primaryShell() otherwise.
    [[nodiscard]] DockShell *activeShell() const;

    /// Hide the docks held out for attention or a minimized window, on every
    /// screen; without any, show or hide activeShell().
    void toggleDock();

    /// Return the shell on the screen containing the given point, or
    /// primaryShell(). In Follow Active mode returns activeShell().
    [[nodiscard]] DockShell *shellAtCursor() const;

    /// Open the settings window, or raise it if it is open.
    void showSettings();
    /// The same with the page called @p page, a module id of SettingsDialog.qml.
    void showSettingsPage(const QString &page);

    /// Return all active shells.
    [[nodiscard]] QList<DockShell *> shells() const;

private:
    friend class MultiDockManagerTestAccess;

    enum FollowActiveTrigger {
        TriggerMouse = 0,
        TriggerFocus = 1,
        TriggerComposite = 2,
    };

    void applyMode();
    void setupPrimaryOnly();
    void setupAllScreens();
    void setupFollowActive();
    void reconcileSelectedScreens();

    /// Watch for windows being minimized while the setting is on and a dock
    /// can be hidden.
    void updateMinimizeWatcher();
    /// Show the dock KWin animates @p window (its frame) into, for the length
    /// of the animation.
    void revealForMinimize(const QRect &window);

    DockShell *createShellForScreen(QScreen *screen);
    void destroyShellForScreen(QScreen *screen);
    void destroyAllShells();

    void onScreenAdded(QScreen *screen);
    void onScreenRemoved(QScreen *screen);
    void onPrimaryScreenChanged();

    /// Debounced handler for screen topology changes.
    void scheduleTopologyUpdate();
    void processTopologyUpdate();

    // --- Follow Active ---
    void setActiveScreen(QScreen *screen);
    /// Debounced switch to @p screen (prevents flicker on rapid Alt+Tab).
    void scheduleActiveScreen(QScreen *screen);
    /// The debounce is over: switch to where the pointer or the focus is.
    void followActive();
    [[nodiscard]] QScreen *focusedScreen() const;
    void onActiveWindowChanged();
    void onEdgeTriggerHovered(QScreen *screen, bool hovered);
    /// Map the Mouse-trigger edge strips of the inactive screens only.
    void updateEdgeTriggers();
    void setShellVisible(DockShell *shell, bool visible);

    KremaSettings *m_settings;
    DockModel *m_model;
    NotificationTracker *m_tracker;
    AttentionReveal *m_attentionReveal = nullptr;
    // One for all docks; exists only while needed.
    std::unique_ptr<MinimizeWatcher> m_minimizeWatcher;

    MonitorMode m_mode = PrimaryOnly;
    // One settings dialog for all docks. Declared before m_shells so it outlives
    // them: the dialog's own handlers (e.g. Monitor mode) destroy and recreate
    // shells.
    std::unique_ptr<SettingsWindow> m_settingsWindow;
    std::unordered_map<QScreen *, std::unique_ptr<DockShell>> m_shells;
    QScreen *m_activeScreen = nullptr;
    QScreen *m_pendingScreen = nullptr;
    bool m_focusMoved = false; // to another screen; not followed yet
    // Follow Active + Mouse/Composite trigger: one edge strip per screen. The
    // inactive screens' docks are unmapped and get no pointer events.
    std::unordered_map<QScreen *, std::unique_ptr<EdgeTrigger>> m_edgeTriggers;

    QTimer m_topologyDebounce;
    QTimer m_followActiveDebounce;
    bool m_initialized = false;
    bool m_applyingLaunchers = false; ///< the change comes from the settings
};

} // namespace krema
