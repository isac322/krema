<h1 align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="branding/logo/krema-lockup-dark.svg">
    <img src="branding/logo/krema-lockup.svg" alt="Krema — KDE Plasma 6 dock" height="96">
  </picture>
</h1>

<p align="center"><strong>The zooming dock for KDE Plasma 6, native to Wayland.</strong></p>

<p align="center">

[![WIP](https://img.shields.io/badge/Status-Work_in_Progress-yellow.svg)](#roadmap)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/License-GPL--3.0--or--later-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)
[![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-a8682f.svg)](https://kde.org/plasma-desktop/)
[![Qt 6](https://img.shields.io/badge/Qt-6.8+-41cd52.svg)](https://www.qt.io/)
[![Website](https://img.shields.io/badge/Website-krema.bhyoo.com-d69a5e.svg)](https://krema.bhyoo.com/)

</p>

<p align="center">
  <a href="https://krema.bhyoo.com/">Website</a> ·
  <a href="#installation">Install</a> ·
  <a href="ROADMAP.md">Roadmap</a> ·
  <a href="CHANGELOG.md">Changelog</a>
</p>

> **Note:** Krema is under active development. Core features are functional, but some features are still in progress. See the [Roadmap](ROADMAP.md) for details.

A lightweight, high-performance dock for KDE Plasma 6 — spiritual successor to [Latte Dock](https://github.com/KDE/latte-dock).

Krema brings back the beloved dock experience for KDE Plasma users who miss Latte Dock. Built from scratch with C++23, Qt 6, and KDE Frameworks 6, it delivers smooth parabolic zoom animations, live window previews via PipeWire, and deep native integration with the Plasma desktop.

## Why Krema?

- **Your dock is back** — Krema picks up where Latte Dock left off, purpose-built for Plasma 6
- **A dock that speaks Plasma** — Uses KDE's own frameworks (Kirigami, KConfig, KColorScheme, KGlobalAccel) and respects your theme, shortcuts, and desktop conventions
- **Lightweight by design** — GPU-accelerated rendering via QRhi, Wayland-native via Layer Shell, lazy resource allocation
- **Make it yours** — 5 background styles including acrylic frosted glass and Liquid Glass, configurable zoom, spacing, and position

## Screenshots

<img src="branding/screenshots/dock-zoom.png" alt="Krema dock with parabolic zoom — icons magnify smoothly as the pointer glides across them" width="100%">

<table>
  <tr>
    <td><img src="branding/screenshots/dock-overview.png" alt="Krema dock along the bottom of a Plasma desktop, pinned launchers with running-app indicators below open Dolphin and Konsole windows"></td>
    <td><img src="branding/screenshots/settings.png" alt="Krema settings window on the Light & Shadow page: a lamp over a 3D view of the dock casts its shadow, with five light moods below"></td>
  </tr>
</table>

## Features

### Core Dock
- **Parabolic Zoom** — macOS-style magnification on hover that pushes neighbouring icons aside, with an optional in-place style
- **Zoom presets and curves** — Choose Krema, Like macOS or One at a time, or fine-tune the shape and spread of the zoom, down to a curve you draw with two points
- **Zoom Animation** — Pick a hover zoom preset: Natural (default, eases in and out like the macOS Dock), Quick, Relaxed, or Instant; or switch to Custom to set zoom-in and zoom-out duration and easing separately, and how far the zoom trails the pointer
- **Icon Size Normalization** — Auto-detects icon padding and scales for uniform appearance
- **Indicator Dots** — Visual markers for running applications
- **Pin/Unpin** — Keep favorite apps in the dock
- **Context Menu** — Right-click for pin, close, a new window, and the app's own actions like "New Private Window" (KDE Breeze native)
- **Dock Items page** — Arrange pinned apps, dividers, the Trash and the app menu button on a picture of your dock
- **App menu and Trash** — Optional items: search all your apps from the dock, or drop files on the Trash and undo it from its menu
- **Recent apps** — Optionally keep the icon of an app you closed, to open it again or pin it
- **Auto-fit** — Icons get smaller when the dock is too long for its screen edge
- **Minimized windows** — Show minimized windows as small still pictures at the end of the dock, besides their app's icon; KWin's minimize effects such as Magic Lamp fly into them
- **Folders and files** — Keep folders in the dock and open them as a fan, a grid or a list with previews; drop files on one to move or copy them, and drag files out
- **Right-Click Menu page** — Choose what is in the menu of an app and in which order, with recent files, window actions, mute, and entries of your own
- **Mouse Wheel Cycling** — Scroll to switch between windows of the same app
- **Single-Window Click Action** — Activate by default; optionally minimize the active window with a left click, while clicking a minimized or background window still restores or focuses it
- **Grouped-Window Click Action** — Cycle through windows by default, or independently choose previews of all windows or minimize only the currently active window; with no active group window, the minimize choice restores or focuses the most recently used window

### Visual Styles
- **Panel-Inherit** — Match your Plasma panel style automatically
- **Transparent** — Fully transparent dock background
- **Tinted** — Custom color with adjustable opacity
- **Acrylic / Frosted Glass** — Blur + noise texture effect
- **Corners and icon shadows** — Round or smooth corners up to half circles, and icons that float above the panel with shadows of their own
- **Liquid Glass** — The glass of the macOS 27 Dock: what is behind the dock bends at its edges, and Diffusion takes it from clear to frosted. It needs KWin 6.6 or newer with OpenGL compositing

### Window Previews
- **PipeWire Thumbnails** — Live GPU-efficient window previews on hover
- **Multi-Window List** — All windows of grouped apps shown together; the optional grouped click action opens this list even with hover previews off
- **Click-to-Activate** — Click a preview to switch to that window
- **Preview Close Button** — Close windows directly from the preview popup
- **Two Looks** — Cards with icon and title, or nothing but the windows
- **Preview Animations** — Slide, Grow, Fade or None, or each moment and the speed on its own
- **Media Controls** — Play, pause, seek, skip and set the volume of the app from its preview
- **Background Players** — An app that keeps playing from the system tray stays within reach: badge and controls on its pinned icon, or an icon of its own while it plays
- **Minimized Windows** — Previews of minimized windows stay live

### Notifications & Attention
- **Notification Badges** — Badge count on dock icons via D-Bus and SmartLauncher Unity API
- **Discord-family chat badges** — Discord and Vesktop recognize `• Discord` unread and `(N) Discord` mention titles; WebCord recognizes `*WebCord` unread and `[N] WebCord` mention titles. Their tray icons add unread or mention states, while Unity Launcher counts remain authoritative.
- **Mattermost Desktop badges** — Recognizes `mattermost`, `mattermost-desktop`, and `com.mattermost.desktop`; detects Mention and Unread from lower-right tray-icon pixels or tooltip text, with Mention taking precedence
- **Telegram Desktop badges** — Supports `org.telegram.desktop`, `telegram`, `telegram-desktop`, and `telegramdesktop`; reads theme icon names or composited tray badges, with window-title counts as a fallback
- **Element Desktop badges** — Recognizes `io.element.element`, `im.riot.riot`, `element`, and `element-desktop`; `Element [N]` titles report a Mention count, while `Element *` / `Element •` titles, optionally with `[offline]`, report Unread. Grouped windows keep the highest mention count.
- **Ferdium Desktop badges** — Uses direct-message D-Bus counts for numeric Mention badges and indirect-message counts for state-only Unread badges. When both counts are zero, top-right tray-icon markers provide a red Mention or teal Unread fallback; owner changes invalidate stale state.
- **Speaker Badge** — Marks apps that play audio; click it to mute the app. Badge and volume need PipeWire: they are not available with a plain PulseAudio server, and Flatpak and Snap apps that use the PulseAudio protocol need PipeWire 1.6.12 or newer
- **Badge Display Modes** — Choose between Number, Dot, or Off
- **Free Badge Placement** — Drag open windows, notification badge, tray icon, progress and speaker badge around the icon, hide them, and change their style, color, size and font
- **6 Attention Animations** — Bounce, Wiggle, Pulse, Glow, Dot Color, and Blink
- **Task Progress Bar** — Progress indicator on dock icons (e.g. file copy in Dolphin)
- **Do Not Disturb** — Attention animations suppressed when system DND is active
- **Auto-Stop** — Attention animations stop after configurable duration (default 5s)

### Multi-Monitor & Virtual Desktops
- **Multi-Monitor Modes** — Primary monitor only, All monitors, Follow active screen, or Selected monitors
- **Per-Screen Settings** — Override icon size, edge, visibility mode per monitor
- **Follow Active Triggers** — Mouse, focus, or composite trigger for dock follows
- **Virtual Desktop Filtering** — Show all desktops, dim other desktops, or current only
- **Automatic Startup** — Launches on login, enforces single instance

Click the displays that should have a dock in Settings → Displays & Desktops, or choose **Selected displays** there. Each selected connected output with usable geometry gets a dock. Primary-display changes and unselected monitor connections or disconnections leave retained docks and previews in place. Disconnected selections stay listed and can be removed with a click.

If the selection is empty or no selected output is usable, Krema shows a temporary dock on the primary display and a warning in Settings. The saved selection stays unchanged; reconnecting a selected monitor restores its dock and removes the fallback. Switching to another mode hides the selection controls without clearing the saved names.

In `kremarc`, `MonitorMode=3` means `SelectedScreens`; `SelectedOutputs` is a string list of exact output names such as `eDP-1` and `HDMI-A-1`. Existing values remain `0=PrimaryOnly` (default), `1=AllScreens`, and `2=FollowActive`.

### Integration & Accessibility
- **KDE Native Integration** — Kirigami UI, KDE color schemes, Plasma theme colors
- **Wayland Native** — Built on Layer Shell protocol for proper dock behavior
- **Smart Visibility** — Always visible, auto-hide, or dodge windows modes
- **Drag & Drop** — Reorder dock items, drop files onto apps, add launchers by dragging .desktop files
- **Settings UI** — Kirigami-based settings window where you shape a live preview of your dock by hand, with exact numeric values one click away; right-click any icon or launch Krema again to open it
- **Keyboard Accessibility** — Full keyboard navigation with AT-SPI screen reader support

### Languages

Krema speaks the language of your Plasma session, or another one that you choose in Settings → About. Each translation says how well it is checked:

- **Maintained** — the maintainer speaks the language and checks every text in the app
- **Reviewed** — a native speaker has checked the texts
- **AI-translated** — complete, but not checked by a native speaker yet

| Language | Level |
|---|---|
| English (`en`) | Original |
| Deutsch (`de`) | AI-translated |
| Español (`es`) | AI-translated |
| Français (`fr`) | AI-translated |
| Italiano (`it`) | AI-translated |
| 日本語 (`ja`) | AI-translated |
| 한국어 (`ko`) | Maintained |
| Polski (`pl`) | AI-translated |
| Português do Brasil (`pt_BR`) | AI-translated |
| Русский (`ru`) | AI-translated |
| Türkçe (`tr`) | AI-translated |
| Українська (`uk`) | AI-translated |
| 简体中文 (`zh_CN`) | AI-translated |
| 繁體中文 (`zh_TW`) | AI-translated |

**Native speakers wanted.** Most of these translations are the work of an AI, and every improvement is welcome, down to a single word. [Suggest a correction](https://github.com/isac322/krema/issues/new?template=translation.yml), or check a whole language and make it *Reviewed*: [po/README.md](po/README.md) says how, and how to add a language.

### Keyboard Shortcuts

| Shortcut | Action |
|----------|--------|
| Meta+\` | Toggle dock visibility |
| Meta+1-9 | Activate Nth app |
| Meta+Shift+1-9 | Launch new instance of Nth app |
| Meta+Alt+D | Focus dock for keyboard navigation |
| Arrow keys | Navigate between dock items / preview thumbnails |
| Enter | Activate focused item |
| Escape | Exit keyboard navigation |

In Selected monitors mode, Toggle Dock and app-number shortcuts target the selected primary display, then the first selected output in the adopted compositor order, then the saved selection order. Focus Dock uses the dock on the cursor's screen when available; a cursor on an unselected output falls back to the same order.

## Installation

[![AUR](https://img.shields.io/aur/version/krema?logo=archlinux&label=AUR)](https://aur.archlinux.org/packages/krema)
[![COPR](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fcopr.fedorainfracloud.org%2Fapi_3%2Fpackage%3Fownername%3Disac322%26projectname%3Dkrema%26packagename%3Dkrema%26with_latest_succeeded_build%3Dtrue&query=%24.packages%5B0%5D.builds.latest_succeeded.source_package.version&logo=fedora&label=COPR&color=51A2DA)](https://copr.fedorainfracloud.org/coprs/isac322/krema/)
[![OBS](https://build.opensuse.org/projects/home:isac322/packages/krema/badge.svg?type=default)](https://build.opensuse.org/package/show/home:isac322/krema)
[![PPA](https://img.shields.io/badge/PPA-ppa%3Aisac322%2Fkrema-E95420?logo=ubuntu)](https://launchpad.net/~isac322/+archive/ubuntu/krema)

| Distribution | Versions | Architectures |
|---|---|---|
| Arch Linux / Manjaro | Rolling | x86_64, aarch64 |
| Fedora | 42, 43, 44, 45, Rawhide | x86_64, aarch64 |
| openSUSE Tumbleweed | Rolling | x86_64, aarch64 |
| openSUSE Slowroll | Rolling | x86_64 |
| openSUSE Leap | 16.0, 16.1 | x86_64, aarch64 |
| Ubuntu | 25.04, 25.10, 26.04, 26.10, 27.04 | x86_64, aarch64 |
| Debian | 13 (Trixie) | x86_64, aarch64 |

<details>
<summary><strong>Arch Linux / Manjaro (AUR)</strong></summary>

```bash
yay -S krema
# or
paru -S krema
```
</details>

<details>
<summary><strong>Fedora (COPR)</strong></summary>

```bash
sudo dnf copr enable isac322/krema
sudo dnf install krema
```
</details>

<details>
<summary><strong>openSUSE (OBS)</strong></summary>

```bash
# Tumbleweed
sudo zypper addrepo https://download.opensuse.org/repositories/home:isac322/openSUSE_Tumbleweed/home:isac322.repo
sudo zypper refresh
sudo zypper install krema

# Slowroll
sudo zypper addrepo https://download.opensuse.org/repositories/home:isac322/openSUSE_Slowroll/home:isac322.repo
sudo zypper refresh
sudo zypper install krema

# Leap 16.0
sudo zypper addrepo https://download.opensuse.org/repositories/home:isac322/openSUSE_Leap_16.0/home:isac322.repo
sudo zypper refresh
sudo zypper install krema

# Leap 16.1
sudo zypper addrepo https://download.opensuse.org/repositories/home:isac322/openSUSE_Leap_16.1/home:isac322.repo
sudo zypper refresh
sudo zypper install krema
```
</details>

<details>
<summary><strong>Ubuntu (PPA)</strong></summary>

```bash
sudo add-apt-repository ppa:isac322/krema
sudo apt update
sudo apt install krema
```

Alternatively, use the [OBS repository](https://download.opensuse.org/repositories/home:/isac322/) for Ubuntu 25.04, 25.10, 26.04, or 26.10.
</details>

<details>
<summary><strong>Debian 13 (OBS)</strong></summary>

```bash
echo 'deb http://download.opensuse.org/repositories/home:/isac322/Debian_13/ /' | sudo tee /etc/apt/sources.list.d/krema.list
curl -fsSL https://download.opensuse.org/repositories/home:isac322/Debian_13/Release.key | gpg --dearmor | sudo tee /etc/apt/trusted.gpg.d/home_isac322.gpg > /dev/null
sudo apt update
sudo apt install krema
```
</details>

<details>
<summary><strong>Building from Source</strong></summary>

### Dependencies (Arch Linux / Manjaro)

```bash
sudo pacman -S --needed \
    cmake extra-cmake-modules ninja ccache just gcc pkgconf \
    qt6-base qt6-declarative qt6-wayland qt6-shadertools \
    kwindowsystem kconfig kcoreaddons ki18n \
    kglobalaccel kcolorscheme kguiaddons kiconthemes kcrash kxmlgui kservice kio kjobwidgets \
    kirigami kirigami-addons qt6-quick3d layer-shell-qt wayland kpipewire libpipewire libepoxy pulseaudio-qt plasma-activities-stats plasma-workspace \
    kwin vulkan-headers catch2
```

The build also uses private Qt GUI and Wayland client headers (`Qt6::GuiPrivate`, `Qt6::WaylandClientPrivate`). Arch's
`qt6-base` includes them. On distributions that package them separately,
install `qt6-base-private-dev` and `qt6-wayland-private-dev` (Debian/Ubuntu), `qt6-qtbase-private-devel`
(Fedora), or `qt6-gui-private-devel` and `qt6-waylandclient-private-devel` (openSUSE).

The KWin effect behind Liquid Glass and Acrylic is built when the development files of a supported KWin (6.6.4 to 6.8.x) and the
Vulkan headers are installed. Otherwise CMake says so and builds Krema without it. `-DKREMA_MATERIAL_EFFECT=OFF` leaves it out,
`-DKREMA_MATERIAL_EFFECT=ON` stops with an error when only the headers of a supported KWin's dependencies are missing.

### Minimum Versions

| Dependency | Minimum Version |
|---|---|
| KDE Plasma | 6.0.0 |
| Qt 6 | 6.8.0 |
| KDE Frameworks 6 | 6.0.0 |
| CMake | 3.22 |
| C++ Compiler | GCC 13+ / Clang 17+ |

### Build & Run

```bash
just configure    # cmake --preset dev
just build        # cmake --build --preset dev
just test         # ctest --preset dev
just run          # run krema
just dev-desktop  # add a launcher and app icon for build/dev/bin/krema to ~/.local/share
just package      # Arch: build and install a package from this checkout
```

`just test` also runs the GUI integration tests on a private, headless `kwin_wayland --virtual` compositor when `kwin_wayland`, `dbus-daemon` and `python3` are installed; your session and settings are not touched.

After a system upgrade (Qt, KDE Frameworks, Plasma, the compiler, Catch2, ...), the next build recompiles everything once; ccache keeps that fast. A Krema binary built before a Qt minor upgrade can crash against the new Qt private/QPA libraries, so rebuild it. Plasma upgrades do not require a Krema rebuild: Krema loads Plasma's task manager and notification settings through their QML modules. Installed Krema packages require only the Qt minor release they were built against.

The KWin effect behind Liquid Glass and Acrylic is the exception: it works in every patch release of the KWin minor version it was built for, such as 6.8.x. After an update to the next minor version Krema draws both itself, which looks the same and takes a little more of the GPU and the CPU while something moves behind the dock. The effect takes over again once Krema is rebuilt or its package is updated and you have logged in again. Krema never holds back a KWin update.

</details>

## Roadmap

See [ROADMAP.md](ROADMAP.md) for the full development roadmap.

## Acknowledgments

Krema is a spiritual successor to [Latte Dock](https://github.com/KDE/latte-dock), which served the KDE community for years as the go-to dock application. We are grateful for the Latte Dock project and the community that built and maintained it. Krema aims to carry that spirit forward for KDE Plasma 6.

## Contributing

Contributions are welcome! Please open an issue to discuss your idea before submitting a pull request.

## License

Krema is licensed under [GPL-3.0-or-later](LICENSES/GPL-3.0-or-later.txt).
