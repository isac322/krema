# Wayland Layer-Shell (LayerShellQt)

> Source: `/usr/include/LayerShellQt/` headers (KDE Plasma 6)

## Overview

When enabling keyboard interactivity on an already mapped, empty dock,
schedule a frame with `QQuickWindow::update()` after focusing the QML root.
Otherwise no icon focus/zoom changes dirty the scene and the new layer-shell
state may wait indefinitely for a surface commit. This was reproduced in
private KWin: the empty dock failed to become active until a frame was
requested. `void update()` was verified in
`/usr/include/qt6/QtQuick/qquickwindow.h`.

LayerShellQt is a Qt interface library for the `wlr-layer-shell` Wayland protocol. It allows Qt applications to create windows on specific "layers" in a Wayland compositor (docks, panels, overlays, etc.).

**Headers:**
- `/usr/include/LayerShellQt/shell.h` — `Shell` class
- `/usr/include/LayerShellQt/window.h` — `Window` class

---

## Shell Class

Static utility class to enable layer-shell mode.

```cpp
// Preferred (useLayerShell() is deprecated since Qt 6.10 / LayerShellQt 6.6;
// it only sets this variable). Must run before the first QWindow is created.
qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

// Deprecated equivalent — literally calls the qputenv above (verified in
// LayerShellQt 6.7.5 source/disassembly):
//   LayerShellQt::Shell::useLayerShell();
```

> **Verified (issue #18):** `useLayerShell()` is deprecated and does nothing
> but `qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell")`. Set the
> environment variable directly and drop the `LayerShellQt/Shell` include.

---

## Window Class

Configures a `QWindow` to use the `wlr-layer-shell` protocol.

### Getting a Window Instance

```cpp
#include <LayerShellQt/Window>

// Get the LayerShell wrapper for a QWindow (ownership NOT transferred)
LayerShellQt::Window *layerWindow = LayerShellQt::Window::get(qwindow);
```

Also available as QML attached properties via `qmlAttachedProperties(QObject*)`.

### Enums

#### Anchor (Flags — combinable with `|`)

```cpp
enum Anchor {
    AnchorNone   = 0,
    AnchorTop    = 1,
    AnchorBottom = 2,
    AnchorLeft   = 4,
    AnchorRight  = 8,
};
Q_DECLARE_FLAGS(Anchors, Anchor)
```

A bottom dock typically uses: `AnchorBottom | AnchorLeft | AnchorRight`

#### Layer

```cpp
enum Layer {
    LayerBackground = 0,   // Wallpaper level
    LayerBottom     = 1,   // Behind normal windows
    LayerTop        = 2,   // Above windows (typical for docks)
    LayerOverlay    = 3,   // Topmost (notifications, lock screens)
};
```

#### KeyboardInteractivity

```cpp
enum KeyboardInteractivity {
    KeyboardInteractivityNone      = 0,  // No keyboard focus
    KeyboardInteractivityExclusive = 1,  // Exclusive keyboard access
    KeyboardInteractivityOnDemand  = 2,  // Keyboard focus only when needed
};
```

**KWin focus hand-back (verified in KWin 6.7.5 `src/layershellv1window.cpp`
`LayerShellV1Window::handleAcceptsFocusChanged`):** when a Top/Overlay layer
surface switches to a focus-accepting mode, KWin calls
`workspace()->activateWindow(this)` and the surface becomes the *active
window* (the previously active window gets `IsActive=false` in the
TaskManager models). Switching back to `KeyboardInteractivityNone` does
**nothing**: KWin does not call `activateNextWindow()`, so the layer surface
stays active and no task is active. The client must hand focus back itself,
e.g. remember `TasksModel::activeTask()` before enabling interactivity and
call `TasksModel::requestActivate()` on it afterwards (KWin honours that
request with forced activation, `window.cpp` `activeRequested` →
`activateWindow(this, true)`). Krema does this in
`DockVisibilityController::applyKeyboardInteractivity()`. Until KWin has
answered that request, still no task is active: when the surface takes the
keyboard again in that time, the window remembered last has to be kept.

#### ScreenConfiguration (deprecated since 6.6)

```cpp
enum ScreenConfiguration {
    ScreenFromQWindow   = 0,  // Use QWindow::screen() (default)
    ScreenFromCompositor = 1, // Let compositor decide (pass nil)
};
```

Deprecated: use `setScreen(QScreen*)` / `setWantsToBeOnActiveScreen(bool)`
instead. `ScreenFromCompositor` ≡ `setWantsToBeOnActiveScreen(true)`;
`ScreenFromQWindow` ≡ `setWantsToBeOnActiveScreen(false)` + `setScreen(nullptr)`
(the `QWindow::screen()` fallback).

### Properties

| Property | Type | Read | Write | Signal |
|----------|------|------|-------|--------|
| `anchors` | `Anchors` | `anchors()` | `setAnchors()` | `anchorsChanged()` |
| `exclusionZone` | `qint32` | `exclusionZone()` | `setExclusiveZone()` | `exclusionZoneChanged()` |
| `margins` | `QMargins` | `margins()` | `setMargins()` | `marginsChanged()` |
| `layer` | `Layer` | `layer()` | `setLayer()` | `layerChanged()` |
| `keyboardInteractivity` | `KeyboardInteractivity` | `keyboardInteractivity()` | `setKeyboardInteractivity()` | `keyboardInteractivityChanged()` |
| `scope` | `QString` | `scope()` | `setScope()` | — |
| `screen` | `QScreen*` | `screen()` | `setScreen()` | `screenChanged()` |
| `wantsToBeOnActiveScreen` | `bool` | `wantsToBeOnActiveScreen()` | `setWantsToBeOnActiveScreen()` | `wantsToBeOnActiveScreenChanged()` |
| `screenConfiguration` | `ScreenConfiguration` | `screenConfiguration()` | `setScreenConfiguration()` | — (deprecated) |
| `activateOnShow` | `bool` | `activateOnShow()` | `setActivateOnShow()` | — |

### Methods

```cpp
// Anchor — which edges of the screen the window attaches to
void setAnchors(Anchors anchor);
Anchors anchors() const;

// Exclusive zone — space the window reserves (in pixels)
void setExclusiveZone(int32_t zone);
int32_t exclusionZone() const;

// Exclusive edge — which edge the zone applies to
void setExclusiveEdge(Window::Anchor edge);
Window::Anchor exclusiveEdge() const;

// Margins around the window
void setMargins(const QMargins &margins);
QMargins margins() const;

// Desired size
void setDesiredSize(const QSize &size);
QSize desiredSize() const;

// Layer (z-order)
void setLayer(Layer layer);
Layer layer() const;

// Keyboard focus behavior
void setKeyboardInteractivity(KeyboardInteractivity interactivity);
KeyboardInteractivity keyboardInteractivity() const;

// Screen selection — the output the layer surface binds to.
// setScreen() resets wantsToBeOnActiveScreen to false. When screen() is null
// and wantsToBeOnActiveScreen() is false, QWindow::screen() is used.
// NOTE (verified, issue #18): QWindow::setScreen() alone is NOT honored for
// layer surfaces on QtWayland — the surface re-derives the primary wl_output
// when it maps. Pin via LayerShellQt::Window::setScreen() before show().
void setScreen(QScreen *screen);
QScreen *screen() const;
void setWantsToBeOnActiveScreen(bool set);
bool wantsToBeOnActiveScreen() const;

// Screen configuration (deprecated — use setScreen/wantsToBeOnActiveScreen)
void setScreenConfiguration(ScreenConfiguration screenConfiguration);
ScreenConfiguration screenConfiguration() const;

// Scope — string identifier for compositor stacking within a layer
void setScope(const QString &scope);
QString scope() const;

// Close when dismissed by compositor (useful for multi-monitor re-mapping)
void setCloseOnDismissed(bool close);
bool closeOnDismissed() const;

// Request activation on show (default: true, ignored if keyboard = None)
void setActivateOnShow(bool activateOnShow);
bool activateOnShow() const;
```

### Signals

| Signal | Description |
|--------|-------------|
| `anchorsChanged()` | Anchors changed |
| `exclusionZoneChanged()` | Exclusive zone changed |
| `exclusiveEdgeChanged()` | Exclusive edge changed |
| `marginsChanged()` | Margins changed |
| `desiredSizeChanged()` | Desired size changed |
| `keyboardInteractivityChanged()` | Keyboard mode changed |
| `layerChanged()` | Layer changed |

## Dynamic Exclusive-Zone Updates

`Window::setExclusiveZone()` changes the layer-shell exclusion-zone request, but the `wlr-layer-shell` state is double-buffered. The compositor applies the new zone only when the client commits the `wl_surface`; changing the wrapper property alone does not publish a new work-area reservation.

When a dock's reservation setting changes while it is mapped, the setting-change callback should update the dock view's geometry and then request a repaint from the public Qt API:

```cpp
void onReserveScreenSpaceChanged()
{
    view->updateSize();
    view->update(); // QQuickWindow::update()
}
```

`QQuickWindow::update()` requests a repaint even when the scene has not otherwise changed. Qt and the Wayland integration then own the frame and surface commit; callers should not add a private Wayland commit, timer, resize workaround, or direct protocol commit for this path.

For a preview surface whose edge-dependent layout changes, call its existing edge-layout update and request `QQuickWindow::update()` only when the preview is visible. Keep this refresh scoped to the setting-change/layout path rather than adding a repaint to every geometry update.

---
## Panel-Relative Reservation Handoff

Panel-relative docks use a small Bottom-layer probe to carry the dock's
positive exclusive zone. The probe's first true expose establishes reservation
ownership; a transient `isExposed() == false` during an anchor or size
reconfigure is not a teardown and MUST NOT return the positive zone to the
dock surface. The handoff code therefore keeps the probe owner state sticky
until a real hide, platform-surface destruction, or explicit panel-relative
disable.

When ownership is established, the probe requests the positive zone and the
dock requests `-1` in the same committed update. During a transient exposure
loss, `applyExclusiveZone()` MUST continue that owner branch and commit the
probe when its native handle exists. On a genuine teardown, clear the probe
zone and commit it before resetting ownership or destroying the probe; only
then may the dock take the positive reservation. This preserves the invariant
that at most one dock/probe surface has a positive exclusive zone at any
observable protocol point.

---

## Input Region

LayerShellQt does **NOT** have a `setInputRegion` method. Input region control uses:
- `QWindow::setMask(QRegion)` — standard Qt way
- Direct Wayland protocol access (Krema abstracts this via `DockPlatform::setInputRegion`)

Notes:
- Empty `QRegion()` means the **entire surface** receives input (no restriction)
- A hidden dock should still keep a thin trigger strip for hover detection

### Publishing a changed input mask or layer-surface state

QtWayland's `QWaylandWindow::setMask()` sends `wl_surface.set_input_region`
without committing the surface, and LayerShellQt's setters only send their
layer-surface request. All of this is double-buffered: the compositor uses the
old state until the next `wl_surface.commit`.
AT-SPI visibility does not establish that the new region has been committed.

Never send that commit yourself on a surface a Qt Quick window renders to.
The scene graph renders on its own thread, and the graphics driver (EGL or
Vulkan WSI) commits the surface inside the buffer swap, together with the
frame's `attach` and, with `linux-drm-syncobj-v1`, its acquire and release
points. Those requests are not sent atomically. A commit from the GUI thread
can land between them, and KWin then disconnects the client with
`wp_linux_drm_syncobj_surface_v1` error 5 ("explicit sync is used, but no
release point is set"). NVIDIA's egl-wayland2 README states the rule: if an
EGLSurface exists, the application must not commit that surface itself; it
sends the other double-buffered state and lets `eglSwapBuffers` commit it.
Plasma's `PanelView` follows it (`setMask`, LayerShellQt setters, then
`requestUpdate()`).

`publishSurfaceState()` (`src/platform/waylanddockplatform.h`) applies this
rule for the dock and the preview:

- Exposed Qt Quick window: `QQuickWindow::update()`. It renders and swaps a
  frame even when the scene has no changes, and that frame's swap commits the
  pending state.
- Raster window (the probe, the edge trigger) or a Qt Quick window that is not
  exposed: commit directly through
  `nativeResourceForWindow("surface", window)`. No swap can be running: a
  raster window commits on the GUI thread, and Qt's threaded render loop
  finishes the in-flight frame while the window handles its loss of exposure,
  before other GUI code runs.

Two kinds of state cannot wait for a frame, and go through
`commitSurfaceNow()` / the `RenderPause` guard in
`src/platform/waylanddockplatform.cpp` instead:

- The preview input region (#55): KWin sends no `wl_pointer.enter` for a
  region that appears under a resting pointer, so it must arrive before the
  popup's first frame.
- Moving the reservation between the probe and the dock (lesson 21): both
  surfaces must commit in one flush, or KWin re-arranges twice.

The guard posts `QQuickWindow::scheduleRenderJob(job, NoStage)`. Qt runs a
NoStage job only while the render thread is not rendering a frame, and the job
blocks there until the guard ends, so the GUI thread's commits cannot land
inside a swap. A dropped job (window lost exposure, no render thread) means
nothing renders the window; the non-threaded loop runs the job on the GUI
thread. The guard gives up after 1 s and falls back to the next frame. In a
standalone repro under the stress that disconnects raw GUI commits within a
second, ~70,000 guarded commits ran without an error. These commits are still
outside the driver's frame pacing, so keep them to these rare state changes.

The native-interface API needs `<qpa/qplatformnativeinterface.h>` and
`Qt6::GuiPrivate`. Qt 6.9+ requires finding the separate `Qt6GuiPrivate`
CMake package at the exact public Qt GUI version.

The preview stays mapped with a 1x1 mask while hidden. Its initial mask is
set before `show()` and left to Qt's normal layer-shell configure sequence.
Unchanged regions do not request extra frames. Keep the input region limited
to the popup: expanding it or increasing the hide delay does not fix
publication order.

### Tracking the preview content extent

The existing size APIs were rechecked in the installed E2E image headers:
`/usr/include/LayerShellQt/window.h` exposes `setDesiredSize(const QSize&)`
and `desiredSizeChanged()`; `/usr/include/qt6/QtGui/qwindow.h` exposes
`setWidth(int)`, `setHeight(int)`, and `resize(const QSize&)`.

`PreviewController::setContentSize()` receives the actual QML popup extent.
Apply the edge layout before publishing the new input mask: vertical previews
need the popup's width, not the fixed 400px reserve adequate for its height on
a horizontal dock. Keep the existing double anchors along the dock axis and
limit perpendicular depth by the output extent minus the dock-side margin
and any reserved panel bar.

The thumbnail row remains unbounded. Groups wider than the available output
can still be clipped; this sizing fix does not add wrapping or scrolling.


Verified sources:
- [Qt 6.8 QtWayland window implementation](https://github.com/qt/qtwayland/blob/v6.8.0/src/client/qwaylandwindow.cpp) (`setMask`, `updateInputRegion`)
- [Qt 6.8 native surface lookup](https://github.com/qt/qtwayland/blob/v6.8.0/src/client/qwaylandnativeinterface.cpp) (`nativeResourceForWindow`)
- [Qt 6.9 private CMake package handling](https://github.com/qt/qtbase/blob/v6.9.0/cmake/QtModuleConfig.cmake.in)

---

## Surface Coordinate Calculation

Layer-shell surfaces do **not** report screen position via `QWindow::geometry()`. Instead, compute from screen geometry + anchored edge + margin:

```cpp
const QRect screenGeo = dockWindow->screen()->geometry();
const int surfaceW = dockWindow->width();
const int surfaceH = dockWindow->height();

switch (edge) {
case Bottom:
    surfaceX = screenGeo.x();
    surfaceY = screenGeo.y() + screenGeo.height() - surfaceH;
    break;
case Top:
    surfaceX = screenGeo.x();
    surfaceY = screenGeo.y();
    break;
case Left:
    surfaceX = screenGeo.x();
    surfaceY = screenGeo.y();
    break;
case Right:
    surfaceX = screenGeo.x() + screenGeo.width() - surfaceW;
    surfaceY = screenGeo.y();
    break;
}

// Panel screen coordinates = surface origin + panel local offset
QRect panelScreenRect(surfaceX + panelX, surfaceY + panelY, panelW, panelH);
```

---

## Typical Dock Configuration

```cpp
qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");  // at startup, before first QWindow

auto *layerWindow = LayerShellQt::Window::get(qwindow);
layerWindow->setLayer(LayerShellQt::Window::LayerTop);
layerWindow->setAnchors(LayerShellQt::Window::AnchorBottom
                      | LayerShellQt::Window::AnchorLeft
                      | LayerShellQt::Window::AnchorRight);
layerWindow->setExclusiveZone(0);  // 0 = no reserved space (auto-hide dock)
layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
layerWindow->setScope("dock");  // KWin types only "dock" as a Dock (see below)
layerWindow->setCloseOnDismissed(false);  // allow re-mapping on screen change
```

## Design Notes

- **Wrapping pattern**: `Window` wraps `QWindow`, does not subclass it
- **Anchor flags**: Combine with `|` — e.g., top+left+right for a top panel
- **Exclusive zone**: Positive = reserve space; 0 = no reservation; -1 = special (depends on compositor)
- **Scope**: The layer-shell namespace. KWin derives the window type from it (`layershellv1window.cpp` `scopeToType`, case-insensitive): only `"dock"` becomes `WindowType::Dock` (others: `desktop`, `notification`, `tooltip`, `on-screen-display`, `dialog`, `splash`, `utility`); any other namespace becomes `WindowType::Normal`. A normal-typed dock is hidden by Show Desktop (`Workspace::setShowingDesktop` hides every window for which `breaksShowingDesktop()` is true, which excludes docks). Never use a branded namespace such as `"krema-dock"` for the dock surface (issue #16).
- **Preview scope is `"tooltip"`**: The window preview (`PreviewController`, `LayerOverlay`) is pre-shown full-width at startup and stays mapped. Under a branded namespace (formerly `"krema-preview"`) it was a Normal window, and KWin's Slide Back effect (`plugins/slideback/slideback.cpp`) only fires when the topmost "usable" window changes, where usable means `isNormalWindow() || isDialog()`, not keep-above, not deleted, not minimized, and on the screen. The always-mapped Normal preview permanently topped that list, so Slide Back never fired. `"tooltip"` maps to `WindowType::Tooltip`, which is neither normal nor dialog, and matches Plasma's own task-manager previews (tooltip windows). `tests/kwin/test_show_desktop.cpp` asserts, through the probe effect, that no Krema surface is normal or dialog.
- **Drag layer** (`DragLayer`): an icon dragged off the dock is drawn on a second, input-transparent `LayerOverlay` surface over the whole screen, mapped only during the drag. KWin places zone-0 surfaces inside all reserved space, including the dock's own, so when the dock reserves space the layer takes that part back with a negative margin on the dock's edge; a dock with zone -1 gets a layer with zone -1. KWin's Fading Popups effect fades `tooltip` surfaces in over 150 ms, so the dock surface keeps drawing the icon until then.
- **A popup opened while a button is held gets that button's release**: the `MouseArea` that got the press stays pressed and ignores the next one. Toggling its `visible` ends the grab (`MouseArea.enabled` does not).
- **Known limitation: Krema's popups lack the exemption Plasma's own popups get.** KWin exempts every window of a client that also owns a `desktop`-typed window (`WaylandWindow::belongsToDesktop()`, KWin 6.7.5 `waylandwindow.cpp:136-146`). plasmashell owns a `desktop` layer surface (plasma-workspace 6.3.6 `desktopview.cpp:51`), so its applet popups (`AppletPopup` toplevels, libplasma 6.3.6 `appletpopup.cpp:71`, KWin 6.7.5 `xdgshellwindow.cpp:376-377`) and its `xdg_popup` context menus survive Show Desktop. Krema owns no desktop window, so (a) the window preview (`tooltip`, a Tooltip window) is still hidden by Show Desktop, because `Workspace::breaksShowingDesktop` only exempts dock, desktop, unmanaged, input-method and `belongsToDesktop()` windows, and (b) a dock context menu (`xdg_popup`, `WindowType::Unknown`, `xdgshellwindow.cpp` `XdgPopupWindow`) ends Show Desktop when it maps (`Workspace::addWaylandWindow`). Typing the always-mapped preview `"dock"` is not sound: it would count as a second panel for every `isDock()` consumer (`slide`, `slideback`, `magiclamp`, `diminactive`; `slidingnotifications` on 6.7). Adding a `desktop` surface to borrow the exemption is a hack (`setShowingDesktop` focuses the Desktop window). The sound direction: map the preview only while shown and type it `"dock"`, as libplasma does for stay-on-top dialogs (libplasma 6.3.6 `dialog.cpp:753-757`), and/or render the context menu in-scene.
- **Screen management**: `ScreenFromCompositor` is useful for single-dock setups; `ScreenFromQWindow` for multi-monitor
