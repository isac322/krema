// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QMargins>
#include <QRegion>
#include <QSize>
#include <QWindow>

namespace krema
{

/**
 * Abstract platform interface for dock window management.
 *
 * Encapsulates display-server-specific logic (Wayland layer-shell, X11 NET_WM)
 * so the rest of the application stays platform-agnostic.
 */
class DockPlatform
{
public:
    enum class Edge {
        Top,
        Bottom,
        Left,
        Right,
    };

    enum class VisibilityMode {
        AlwaysVisible, ///< Dock is always shown, reserves exclusive zone
        AutoHide, ///< Dock is always hidden, revealed by edge hover
        DodgeWindows, ///< Dock hides when a window overlaps it (active-only controlled by DodgeActiveOnly)
    };

    virtual ~DockPlatform() = default;

    /// Configure platform-specific properties on @p window before it is shown.
    virtual void setupWindow(QWindow *window) = 0;

    /// Pin the dock surface to @p screen. Must be called after setupWindow()
    /// and before the window is shown: layer-shell surfaces bind their output
    /// at creation, so changing screens later requires recreating the surface.
    virtual void setScreen(QScreen *screen) = 0;

    /// Anchor the dock to the given screen edge.
    virtual void setEdge(Edge edge) = 0;

    /// In AlwaysVisible, a positive value reserves the panel bar (icon + padding
    /// + floating gap), measured from the screen edge, or from the inner edge of
    /// other panels' reserved space while panel-relative; zero disables
    /// reservation. It excludes zoom/tooltip overflow. AutoHide and DodgeWindows
    /// ignore it and retain their -1 no-reservation policy.
    virtual void setExclusiveZone(int zone) = 0;

    /// Measure the dock's distance from the always-visible panels on its edge
    /// instead of the screen edge. While enabled, the dock surface ignores other
    /// surfaces' exclusive zones (it stays at the screen edge and draws the
    /// offset itself), and a 1 px probe surface marks where the space those
    /// panels reserve ends; the AlwaysVisible reservation moves to the probe.
    virtual void setPanelRelative(bool enabled) = 0;

    /// Keep an invisible strip along the dock's edge, between the panels on the
    /// neighbouring edges. KWin tells nobody that a panel starts or stops to
    /// reserve its space without moving; it resizes this strip then, which
    /// makes KWinPanelWatcher report again. For a dock surface that ignores
    /// those reservations; KWin resizes the others themselves.
    virtual void setLengthProbed(bool enabled) = 0;

    /// Set the gap between the dock and the screen edge (floating mode).
    virtual void setMargin(int margin) = 0;

    /// Switch between always-visible and auto-hide modes.
    virtual void setVisibilityMode(VisibilityMode mode) = 0;

    /// Set the desired surface size for the dock window.
    /// For layer-shell: a dimension of 0 means "stretch to fill" in that direction.
    virtual void setSize(const QSize &size) = 0;

    /// Set the input region for the dock window.
    /// Used to define a thin trigger strip when the dock is hidden.
    virtual void setInputRegion(const QRegion &region) = 0;

    /// Current edge.
    [[nodiscard]] virtual Edge edge() const = 0;

    /// Enable or disable keyboard interactivity on the dock surface.
    /// When enabled, the surface can receive keyboard focus on demand.
    /// Used for keyboard navigation mode.
    virtual void setKeyboardInteractivity(bool enabled) = 0;
};

} // namespace krema
