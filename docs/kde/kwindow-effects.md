# KWindowSystem / KWindowEffects / KWaylandExtras

> Source: `/usr/include/KF6/KWindowSystem/` headers

## KWindowEffects Namespace

Visual effects applied to windows (blur, contrast, slide).

**Header:** `/usr/include/KF6/KWindowSystem/kwindoweffects.h`

### Enums

```cpp
enum Effect {
    Slide           = 1,
    BlurBehind      = 7,
    BackgroundContrast = 9,
};

enum SlideFromLocation {
    NoEdge     = 0,
    TopEdge,
    RightEdge,
    BottomEdge,
    LeftEdge,
};
```

### Functions

```cpp
// Check if compositor supports an effect
bool isEffectAvailable(Effect effect);

// Enable blur behind window
// region: logical pixels relative to client area top-left; empty = whole window
void enableBlurBehind(QWindow *window, bool enable = true, const QRegion &region = QRegion());

// Background contrast for readability (panel/dock backgrounds)
void enableBackgroundContrast(QWindow *window,
                             bool enable = true,
                             qreal contrast = 1,    // 0.0-1.0
                             qreal intensity = 1,   // 0.0-1.0
                             qreal saturation = 1,  // 0.0-1.0
                             const QRegion &region = QRegion());

// Frost effect (tinted translucent)
void setBackgroundFrost(QWindow *window,
                       QColor frostColor,
                       const QRegion &region = QRegion());

// Slide window from screen edge (e.g., dock show/hide)
// offset: -1 = auto-calculate from window geometry
void slideWindow(QWindow *window, SlideFromLocation location, int offset = -1);
```

### Usage Notes
- All functions take `QWindow*` (not WId)
- Region excludes shadow/halo areas
- Empty region = effect on entire window
- Effects are compositor-dependent (KWin supports all)
- Do not call `isEffectAvailable()` to decide whether to enable an effect. Since Plasma 6.7 and KDE Frameworks 6.24, KWin
  reports blur with an event (`ext_background_effect_manager_v1.capabilities`) that arrives only when the event loop runs, so
  at startup the answer is "no". `enableBlurBehind()` remembers the region and applies it when the effect becomes available.
- Blur, contrast and frost are all that KWin offers a client. Bending the backdrop is not, nor is a blur of a chosen
  width: Krema brings its own KWin effect for Liquid Glass and Acrylic, draws them itself from a stream of the screen without it,
  and uses `enableBlurBehind()` only where neither works. See [kwin-material-effect.md](kwin-material-effect.md).

---

## KWindowSystem Class

Platform-aware window management singleton.

**Header:** `/usr/include/KF6/KWindowSystem/kwindowsystem.h`

### Properties

```cpp
Q_PROPERTY(bool isPlatformWayland READ isPlatformWayland CONSTANT)
Q_PROPERTY(bool isPlatformX11 READ isPlatformX11 CONSTANT)
Q_PROPERTY(bool showingDesktop READ showingDesktop WRITE setShowingDesktop NOTIFY showingDesktopChanged)
```

### Enums

```cpp
enum class Platform { Unknown, X11, Wayland };
```

### Static Methods

```cpp
static KWindowSystem *self();

// Window activation
static void activateWindow(QWindow *window, long time = 0);  // since 5.89

// Desktop showing
static bool showingDesktop();
static void setShowingDesktop(bool showing);

// Parent window (cross-app dialogs)
static void setMainWindow(QWindow *subwindow, WId mainwindow);            // X11
static void setMainWindow(QWindow *subwindow, const QString &mainwindow); // Wayland (XDG Foreign token)

// Platform detection
static Platform platform();
static bool isPlatformX11();
static bool isPlatformWayland();

// Startup/activation token
static void updateStartupId(QWindow *window);
static void setCurrentXdgActivationToken(const QString &token);
```

### Signals

```cpp
void showingDesktopChanged(bool showing);
```

---

## KWaylandExtras Class

Wayland-specific extensions.

**Header:** `/usr/include/KF6/KWindowSystem/kwaylandextras.h`

### Static Methods

```cpp
static KWaylandExtras *self();

// Input serial for event handling
static quint32 lastInputSerial(QWindow *window);

// XDG Foreign (window parent relationship)
static void exportWindow(QWindow *window);
static void unexportWindow(QWindow *window);

// XDG Activation token (async, since 6.19)
static QFuture<QString> xdgActivationToken(QWindow *window, uint32_t serial, const QString &appId);
static QFuture<QString> xdgActivationToken(QWindow *window, const QString &appId);

// XDG Toplevel properties (since 6.22)
static void setXdgToplevelTag(QWindow *window, const QString &tag);
static void setXdgToplevelDescription(QWindow *window, const QString &description);
```

### Signals

```cpp
void windowExported(QWindow *window, const QString &handle);
```

---

## Wayland vs X11 Differences

| Feature | Wayland | X11 |
|---------|---------|-----|
| Window activation | XDG Activation protocol | X server time-based |
| Parent window | XDG Foreign handle (string) | Window ID (WId) |
| Effects (blur, etc.) | Compositor-dependent | EWMH atoms |
| Activation tokens | QFuture async | N/A |

---

## Dock-Relevant Patterns

### Blur Behind Dock

```cpp
// Enable blur for the entire dock surface
KWindowEffects::enableBlurBehind(dockWindow, true);
```

### Acrylic

The Acrylic style is the Acrylic material of Windows 11 (`AcrylicBackgroundFillColorDefaultBrush` in
[AcrylicBrush_themeresources.xaml](https://github.com/microsoft/microsoft-ui-xaml/blob/main/controls/dev/Materials/Acrylic/AcrylicBrush_themeresources.xaml)):
a blur with a standard deviation of 30 px, a blend that takes the lightness from the tint, a blend that takes its hue and
saturation, and noise.

| | Light | Dark |
|---|---|---|
| Tint | `#FCFCFC` | `#2C2C2C` |
| Opacity of the lightness blend | 0.85 | 0.96 |
| Opacity of the color blend | 0 | 0.15 |
| Noise | 0.02 | 0.02 |

**Acrylic does not follow KWin's blur settings**; Match Plasma is the style that does. Like Liquid Glass it is drawn from what
is behind the dock, by Krema's KWin effect or else by Krema itself ([kwin-material-effect.md](kwin-material-effect.md)), with
`src/qml/shaders/acrylic.glsl`. The Blur setting is the standard deviation, from 0 to the 30 px of Windows.
The Opacity setting is the opacity of the lightness blend. The color blend has the same share
of it as on Windows: 0.15 / 0.96 in dark, nothing in light. With the accent color as the tint it has all of it, as the accent
Acrylic of Windows. The blur reads nothing from beside the panel and continues with the mirror image of what is behind it: WinUI sets
`EffectBorderMode::Hard`
([AcrylicBrush.cpp](https://github.com/microsoft/microsoft-ui-xaml/blob/main/controls/dev/Materials/Acrylic/AcrylicBrush.cpp)),
for which Direct2D uses a
[mirror border](https://learn.microsoft.com/en-us/windows/win32/direct2d/gaussian-blur#border-modes).

Where neither can draw it (KWin older than 6.6, QPainter, no PipeWire), the tint is a plain layer over KWin's blur, with the
blur strength set there. The lightness is the same, `(1 - opacity) * backdrop + opacity * tint`; only colors differ.
Calculated for the colors of a photo at 60 %, the mean difference is 6/255 in light and 9/255 in dark, where the original
keeps more of a strong color. At 96 % in dark it is 26/255.

The default is 60 %, less than on Windows: a dock has icons, not text. 85 % in light and 96 % in dark cover as much as the
menus of Windows 11 do.

### Slide Animation

```cpp
// Dock slides from bottom edge
KWindowEffects::slideWindow(dockWindow, KWindowEffects::BottomEdge);
```

### Background Contrast

```cpp
// Translucent dock with readable text
KWindowEffects::enableBackgroundContrast(dockWindow, true, 0.5, 0.8, 1.2);
```
