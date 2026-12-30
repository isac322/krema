# KConfig (Configuration)

> Source: `/usr/include/KF6/KConfigCore/` headers

## Overview

KConfig provides INI-style persistent configuration. The core classes are:
- **KConfig** — Main config file access
- **KSharedConfig** — Reference-counted shared variant (preferred)
- **KConfigGroup** — Group-based key-value access
- **KConfigWatcher** — D-Bus change notifications

---

## Config File Locations

| Location | Path | Usage |
|----------|------|-------|
| App config | `~/.config/<appname>rc` | Primary settings (e.g., `~/.config/kremarc`) |
| State config | `~/.local/share/<appname>/<appname>rc` | Window positions, etc. |
| Global KDE | `~/.config/kdeglobals` | System-wide KDE settings |
| System-wide | `/etc/xdg/*` | Admin defaults (with cascade) |

---

## KSharedConfig (Recommended Entry Point)

```cpp
#include <KSharedConfig>

// Open app config (default: ~/.config/<appname>rc)
KSharedConfig::Ptr config = KSharedConfig::openConfig("kremarc");

// Open state config (for non-critical state like window geometry)
KSharedConfig::Ptr state = KSharedConfig::openStateConfig("krema");
```

### Factory Methods

```cpp
static KSharedConfig::Ptr openConfig(
    const QString &fileName = QString(),             // empty = QCoreApplication::applicationName()
    OpenFlags mode = FullConfig,                     // FullConfig, SimpleConfig, etc.
    QStandardPaths::StandardLocation type = QStandardPaths::GenericConfigLocation);

static KSharedConfig::Ptr openStateConfig(const QString &fileName = QString());
```

---

## KConfig OpenFlags

```cpp
enum OpenFlag {
    IncludeGlobals = 0x01,  // Merge with kdeglobals
    CascadeConfig  = 0x02,  // Cascade to system-wide configs
    SimpleConfig   = 0x00,  // Single file only
    NoCascade      = IncludeGlobals,
    NoGlobals      = CascadeConfig,
    FullConfig     = IncludeGlobals | CascadeConfig,  // Default: merge all
};
```

---

## KConfigGroup (Read/Write)

### Getting a Group

```cpp
#include <KConfigGroup>

KConfigGroup group = config->group("General");

// Nested groups
KConfigGroup sub = group.group("Advanced");
```

### Reading Values

```cpp
// With type inference from default value
QString str   = group.readEntry("Key", QString("default"));
int num       = group.readEntry("Key", 42);
bool flag     = group.readEntry("Key", true);
qreal val     = group.readEntry("Key", 1.0);
QStringList l = group.readEntry("Key", QStringList{});
QColor color  = group.readEntry("Key", QColor(Qt::white));
QRect rect    = group.readEntry("Key", QRect());

// Path with $HOME expansion
QString path  = group.readPathEntry("Key", QString());

// Check existence
bool exists = group.hasKey("Key");
```

### Writing Values

```cpp
group.writeEntry("Key", "value");
group.writeEntry("Key", 42);
group.writeEntry("Key", true);
group.writeEntry("Key", QStringList{"a", "b", "c"});
group.writeEntry("Key", QColor(Qt::red));

// Path with $HOME contraction
group.writePathEntry("Key", "/home/user/.config/file");

// Delete
group.deleteEntry("Key");
group.deleteGroup();  // Delete entire group

// Persist to disk (IMPORTANT: must call after writes)
config->sync();
```

### WriteConfigFlags

```cpp
enum WriteConfigFlag {
    Persistent = 0x01,              // Save on sync() — default
    Global     = 0x02,              // Write to kdeglobals instead
    Localized  = 0x04,              // Add locale tag to key
    Notify     = 0x08 | Persistent, // Notify KConfigWatchers via D-Bus
    Normal     = Persistent,        // Default
};

// Example: write with D-Bus notification
group.writeEntry("Theme", "dark", KConfigGroup::Notify);
config->sync();
```

### Supported Value Types

Strings, int, uint, bool, double, qlonglong, qulonglong, QStringList, QVariantList, QColor, QFont, QPoint, QPointF, QRect, QRectF, QSize, QSizeF, QDateTime, QDate, `std::chrono::duration`

---

## KConfig Methods

```cpp
QString name() const;              // Config file name
bool isDirty() const;              // Has unsaved changes
bool sync();                       // Write to disk
void markAsClean();                // Mark as not dirty
void reparseConfiguration();       // Reload from disk

QStringList groupList() const;     // All group names
QMap<QString, QString> entryMap(const QString &group = {}) const;  // All entries in group

AccessMode accessMode() const;     // NoAccess / ReadOnly / ReadWrite
bool isConfigWritable(bool warnUser);
bool isImmutable() const;          // System admin locked

void copyTo(const QString &file, KConfig *other = nullptr) const;
```

---

## KConfigWatcher (Change Notifications)

Watch for external config changes (other processes writing to the same file).

```cpp
#include <KConfigWatcher>

auto watcher = KConfigWatcher::create(config);
connect(watcher.data(), &KConfigWatcher::configChanged,
        this, [](const KConfigGroup &group, const QByteArrayList &keys) {
    qDebug() << "Changed keys in" << group.name() << ":" << keys;
});
```

Requires `WriteConfigFlag::Notify` on the writing side for D-Bus notification.

**kdeglobals and colors:** `plasma-apply-colorscheme --accent-color` sends `KGlobalSettings.notifyChange` (which becomes
`QEvent::ApplicationPaletteChange`) about 1 ms *before* it commits kdeglobals, so a handler may read the old colors.
`KConfigWatcher` on `kdeglobals` fires after the commit (8 of 8 scheme and accent changes, Plasma 6.8). `KColorScheme`
reads the application's own `KSharedConfig::openConfig()`, so call `reparseConfiguration()` on that one first.
`KDirWatch` also works but reports the file about 500 ms later.

### D-Bus notification flushes

`WriteConfigFlag::Notify` schedules KConfig's client notification through an
asynchronous D-Bus send. `KConfig::sync()` persists the write, but it does not
make a short-lived external writer wait for that notification to be delivered.
The installed KF6 sources show this split in `kconfig.cpp` (`notifyClients`)
and `kwriteconfig.cpp` (write/delete, `sync()`, then return). A helper that
exits immediately after a valid typed write can therefore leave a watcher
without the expected `configChanged` event.

For deterministic integration QA, keep the writer on a `KSharedConfig` opened
with `NoGlobals`, write or delete with `KConfig::Notify`, call `sync()`, then
issue a blocking D-Bus `GetId` round trip on the same `QDBusConnection`.
That round trip flushes the connection before the helper exits; it does not
change KConfig's notification semantics or the product runtime path.

---

## KConfigBase (Abstract Base)

Both `KConfig` and `KConfigGroup` inherit from `KConfigBase`:

```cpp
class KConfigBase {
    virtual QStringList groupList() const = 0;
    bool hasGroup(const QString &group) const;
    KConfigGroup group(const QString &group);
    void deleteGroup(const QString &group, WriteConfigFlags flags = Normal);
    virtual bool sync() = 0;
    virtual AccessMode accessMode() const = 0;
    virtual bool isImmutable() const = 0;
};
```

---

## Krema Usage Pattern

```cpp
// docksettings.h
class DockSettings : public QObject {
    KSharedConfig::Ptr m_config;
    KConfigGroup m_group;

    DockSettings() {
        m_config = KSharedConfig::openConfig("kremarc");
        m_group = m_config->group("General");
    }

    int iconSize() const {
        return m_group.readEntry("IconSize", 48);
    }

    void setIconSize(int size) {
        m_group.writeEntry("IconSize", size);
        m_config->sync();
    }
};
```

### Config Keys Used in Krema

| Key | Type | Default | Description |
|-----|------|---------|-------------|
| `PinnedLaunchers` | QStringList | `{}` | Pinned launcher URLs |
| `IconSize` | int | 48 | Icon size in pixels |
| `IconSpacing` | int | 8 | Spacing between icons |
| `ShrinkToFit` | bool | `true` | Draw the icons smaller than `IconSize` (down to 16 px) while the dock would come closer than 44 px to the ends of its screen edge, or to a panel that reserves its space on a neighboring edge; so also a dock that would just fit. Global, no per-screen override |
| `IconOpacityActive` | qreal | 1.0 | Icon opacity for the active window (0.1 to 1.0) |
| `IconOpacityInactive` | qreal | 0.8 | Icon opacity for inactive windows and launchers (0.1 to 1.0) |
| `IconOpacityMinimized` | qreal | 0.5 | Icon opacity for minimized windows (0.1 to 1.0) |
| `MaxZoomFactor` | qreal | 1.6 | Maximum zoom magnification (1.0 to 8.0). A dock uses at most as much of it as fits on its screen |
| `ZoomStyle` | int | `0` | How magnified icons make room: 0 = Parabolic (neighbours pushed aside, background grows), 1 = InPlace (icons overlap) |
| `ZoomSpreadFactor` | qreal | `1.2` | How far the hover zoom reaches around the pointer (0.6 to 2.4): the width of the curve, in icon sizes for the Bell shape and in icons with their spacing for the others (`src/utils/zoomcurve.h`). Global, no per-screen override |
| `ZoomShape` | int | `0` | Shape of the hover zoom around the pointer: 0 = Bell, 1 = Dome (half a cosine wave, as in the macOS Dock), 2 = Straight, 3 = Custom. The presets in Settings are combinations of this, `ZoomStyle` and `ZoomSpreadFactor` and are not stored |
| `ZoomCurve` | int list | empty | Control points x1, y1, x2, y2 of the Custom shape in percent: a cubic Bezier curve from the full zoom at the pointer (0, 100) to none at the end of the reach (100, 0), with y2 at most y1. Empty: not set yet. Incomplete or invalid points are repaired at startup. One setting, so that a moved point is one change |
| `ZoomAnimationPreset` | int | 0 | Hover zoom animation preset (0 to 4): 0 = Natural (180 ms in, 240 ms out, ease in and out; while zoomed, the zoom follows the pointer within 70 ms), 1 = Quick (100 ms ease out both ways), 2 = Relaxed (300 ms in, 400 ms out, gentle ease in and out), 3 = Instant (no transition), 4 = Custom (uses the five entries below). Durations are unscaled baselines; Plasma animation scaling still applies |
| `ZoomInDuration` | int | 180 | Custom preset: zoom-in duration in milliseconds at normal animation speed (0 to 1000; 0 = snap) |
| `ZoomOutDuration` | int | 240 | Custom preset: zoom-out duration in milliseconds at normal animation speed (0 to 1000; 0 = snap) |
| `ZoomInEasing` | int | 3 | Custom preset: zoom-in easing (0 to 4): 0 = Linear, 1 = Ease in (`InCubic`), 2 = Ease out (`OutCubic`), 3 = Ease in and out (`InOutCubic`), 4 = Gentle ease in and out (`InOutSine`) |
| `ZoomOutEasing` | int | 3 | Custom preset: zoom-out easing, same values as `ZoomInEasing` |
| `ZoomFollowDelay` | int | 70 | Custom preset: time in milliseconds the zoom takes to catch up with the pointer, at normal animation speed (0 to 1000; 0 = stays on the pointer). On the first start with this entry, a configuration that already has a Custom animation gets 0; `ZoomFollowDelayMigrated` records that this was done |
| `CornerRadius` | int | 12 | Panel corner radius (0 to 56). The panel is drawn with at most half of its thickness, which makes its ends half circles |
| `CornerShape` | int | 0 | Corners of the panel: 0 = Round (part of a circle), 1 = Smooth (continuous, as on macOS). Liquid Glass has `GlassCornerRadius` and `GlassCornerShape` (default 1) instead |
| `Floating` | bool | true | Floating panel mode |
| `VisibilityMode` | int | 0 | Dock visibility behavior |
| `Edge` | int | 0 | Screen edge (0=Bottom, 1=Top, 2=Left, 3=Right) |
| `ShowDelay` | int | 200 | Show delay in ms |
| `ReserveScreenSpace` | bool | true | In Always visible mode, reserve the dock's panel-bar height as the exclusive screen zone so maximized windows avoid the dock; when false, do not reserve that zone |
| `SeparateLaunchers` | bool | false | Keep pinned applications, including running pinned applications, before unpinned running tasks in the dock |
| `SeparateRest` | bool | false | Divider in front of what is at the end of the dock: the Trash, unless `TrashSlot` puts it among the apps, or the app menu button |
| `DividerMargin` | int | 27 | Space on both sides of a divider in percent of the icon size (0-100), instead of `IconSpacing` |
| `DividerMarginsSeparate` | bool | false | Use `LaunchersDividerMargin` and `RestDividerMargin` instead of `DividerMargin` |
| `DividerMarginsSet` | bool | false | Set by Krema once the separate margins have been in use; until then they start as `DividerMargin` |
| `LaunchersDividerMargin` | int | 27 | Margin of the divider between pinned and running apps; kept while `DividerMarginsSeparate` is off |
| `RestDividerMargin` | int | 27 | Margin of the divider at the end; kept while `DividerMarginsSeparate` is off |
| `ShowTrash` | bool | false | Show the Trash item in the dock |
| `ShowMinimizedWindows` | bool | false | Show each minimized window as an item of its own with a still picture |
| `TrashSlot` | int | -1 | Number of pinned launchers in front of the Trash item; -1 keeps it at the end of the dock. Written when Trash is dragged on the dock or in Settings |
| `HideDelay` | int | 500 | Hide delay in ms |
| `PreviewStyle` | int | `0` | Look of the window preview: 0 = Cards (icon and title above each window, on a panel), 1 = Floating windows |
| `PreviewOpenMotion` | int | `0` | How the preview opens and closes: 0 = Slide, 1 = Grow, 2 = Fade, 3 = None. The presets in Settings are combinations of this and the next three and are not stored |
| `PreviewSwitchMotion` | int | `0` | How the preview moves on to another app: 0 = Glide, 1 = Fade, 2 = None |
| `PreviewWindowMotion` | int | `0` | What a window that opens or closes does in an open preview: 0 = Make room, 1 = Fade, 2 = None |
| `PreviewPickMotion` | int | `0` | What happens when a window in the preview is chosen: 0 = Come forward, 1 = Fade, 2 = None |
| `PreviewMotionSpeed` | int | `100` | Speed of these animations in percent of Plasma's animation speed (25 to 200) |
| `SingleWindowClickAction` | int | `0` | Left-click action (0 to 1): 0 = Activate window; 1 = Minimize active window (restore a minimized window or focus a background window) |
| `GroupedWindowClickAction` | int | `0` | Grouped left-click action (0 to 2): 0 = Cycle through windows; 1 = Show window previews; 2 = Minimize only the currently active child (activate or restore the most recently used child when none is active) |

`ReserveScreenSpace` is a global `[General]` setting. The Behavior switch is shown only when `VisibilityMode=0` (Always visible). The dock applies a changed value while running and persists it for the next start. Auto hide and Dodge modes keep their existing platform behavior rather than using this reservation setting.

`SeparateLaunchers` is also global and optional. When enabled, the dock keeps pinned applications in the first section and unpinned running applications after the boundary. A drag that crosses the boundary is clamped to the source section and does not implicitly pin or unpin an application. When disabled, the existing free-reorder behavior remains in effect.

The switch for the reservation is **Reserve screen space** (shown only for Always visible mode; maximized windows avoid the dock). `SeparateLaunchers` is the card **Divider after pinned apps** on the Dock Items page, and `SeparateRest` the card **Divider before the end**. The two do not depend on each other.

Both click-action keys are global values in the `[General]` group of `~/.config/kremarc`, shared by every monitor's dock through the application's `DockSettings` singleton. Each choice saves independently when changed and loads on startup. Their default value of `0` preserves single-window activation and grouped-window cycling on upgrade.

These choices apply only to mouse left clicks. Hover previews remain independent: `GroupedWindowClickAction=1` opens the grouped preview even when `PreviewEnabled=false`.
