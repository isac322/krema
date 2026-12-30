// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockplatform.h"

#include <QPointer>
#include <QScreen>

#include <functional>
#include <memory>

namespace LayerShellQt
{
class Window;
}

namespace krema
{

/**
 * Publish @p window's pending double-buffered Wayland state (input region,
 * layer-shell state) without racing its renderer.
 *
 * An exposed Qt Quick window renders on the scene-graph render thread, and
 * the graphics driver (EGL / Vulkan WSI) commits its wl_surface inside the
 * buffer swap, together with the attach and explicit-sync requests of that
 * frame. A commit from any other thread can land in the middle of that
 * sequence; with linux-drm-syncobj the compositor then disconnects the client
 * (protocol error, the app exits). Such a window therefore gets a new frame
 * instead, and that frame's swap commits the pending state.
 *
 * A raster window, or a Qt Quick window that is not exposed (the threaded
 * render loop finishes the in-flight frame while the window handles its loss
 * of exposure, before other GUI code runs), has no swap in progress; its
 * surface is committed right away.
 */
void publishSurfaceState(QWindow *window);

/**
 * Publish @p window's pending Wayland state now, for state that must reach
 * the compositor before the window's next frame (e.g. a popup's input region,
 * which KWin needs before the popup appears under a resting pointer).
 *
 * For an exposed Qt Quick window the render thread is held between two frames
 * (QQuickWindow::scheduleRenderJob) while the GUI thread commits, so the
 * commit cannot land inside a buffer swap. Prefer publishSurfaceState: a
 * commit outside the swap is outside the driver's frame pacing.
 */
void commitSurfaceNow(QWindow *window);

/**
 * Call @p done on the GUI thread once every event the compositor sent for the
 * requests made so far has arrived, and Qt has updated QWindow::isActive().
 * Never blocks. Not called if @p context is destroyed first.
 */
void afterCompositorCaughtUp(QObject *context, std::function<void()> done);

/**
 * Tell Qt that @p window has the keyboard, if KWin gave it back when a context
 * menu closed and Qt does not know. Call it once the compositor caught up.
 */
void restoreLostFocus(QWindow *window);

/**
 * Wayland implementation of DockPlatform using LayerShellQt.
 *
 * Uses the wlr-layer-shell protocol to position the dock at a screen edge,
 * manage exclusive zones, and control input regions.
 */
class WaylandDockPlatform : public DockPlatform
{
public:
    WaylandDockPlatform();

    void setupWindow(QWindow *window) override;
    void setScreen(QScreen *screen) override;
    void setEdge(Edge edge) override;
    void setExclusiveZone(int zone) override;
    void setPanelRelative(bool enabled) override;
    void setLengthProbed(bool enabled) override;
    void setMargin(int margin) override;
    void setVisibilityMode(VisibilityMode mode) override;
    void setSize(const QSize &size) override;
    void setInputRegion(const QRegion &region) override;
    [[nodiscard]] Edge edge() const override;
    void setKeyboardInteractivity(bool enabled) override;

private:
    void applyAnchors();
    void applyExclusiveZone();
    void showProbe();
    void placeLengthProbe();

    LayerShellQt::Window *m_layerWindow = nullptr;
    QWindow *m_window = nullptr;
    /// Screen the dock surface was pinned to (QWindow::screen() can lag behind).
    QPointer<QScreen> m_screen;
    /// 1 px probe surface on the Bottom layer while panel-relative (see setPanelRelative).
    std::unique_ptr<QWindow> m_probe;
    LayerShellQt::Window *m_probeLayerWindow = nullptr;
    /// See setLengthProbed(). Exists while the dock surface does.
    std::unique_ptr<QWindow> m_lengthProbe;
    /// Set while the length is probed: context of the connection to m_window.
    std::unique_ptr<QObject> m_lengthProbing;
    Edge m_edge = Edge::Bottom;
    VisibilityMode m_visibilityMode = VisibilityMode::AlwaysVisible;
    int m_margin = 0;
    int m_exclusiveZone = 0;
    bool m_panelRelative = false;
    /// The probe is mapped, so it can take over the reservation.
    bool m_probeMapped = false;
    /// The probe has committed the reservation; transient exposure loss does not revoke it.
    bool m_probeOwnsReservation = false;
    /// Suppress lifecycle callbacks while deliberately replacing the probe surface.
    bool m_probeResetting = false;
};

} // namespace krema
