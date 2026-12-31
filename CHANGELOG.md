# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/),
and this project adheres to [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

- Krema now speaks your language: German, Spanish, French, Italian, Japanese, Korean, Polish, Brazilian Portuguese, Russian, Turkish, Ukrainian, and Simplified and Traditional Chinese, besides English. The dock, its menus and Settings follow the language of Plasma, or the one you choose in **Settings > About**. That page also says how well each translation is checked and lets you suggest a correction (#60).
- Added the **Liquid Glass** background style, modeled on the macOS 27 Dock: the dock bends what is behind it at its edges, and Diffusion takes the glass from clear to frosted. Its corners are as round as those of the macOS Dock until you pull them to another radius. It needs KWin 6.6 or newer; on an older one the style is shown in Settings but cannot be chosen, and hovering it says which KWin is running. A KWin effect that comes with Krema draws the glass at the lowest cost. Where it is missing, or after an update to a new KWin minor version until Krema is rebuilt, Krema draws the same glass itself.
- Added **Corners** to Settings > Look: the panel can have the smooth corners of macOS, which ease into the sides, or round ones with every material. Liquid Glass keeps a choice of its own, smooth until you change it; the others stay round until you do. The corner can be pulled further with every material now, until the ends of the dock are half circles; before, it stopped at 24 px
- Added **Show the dock when a window is minimized** to the Behavior settings for Auto hide and Dodge windows: the hidden dock comes out while the window flies to its icon, so effects like Magic Lamp no longer end at an empty spot, and hides again. With several docks only the one the window flies to comes out. Off by default (#204).
- Icons can float above the panel and cast shadows of their own: lift them in Settings > Light & Shadow. The panel can also lie flat there, so that only the icons cast a shadow.
- Added **Undo** to the right-click menu of the Trash: it names what was dropped last and puts it back where it came from. If a file cannot go back, for example because a new one has its name, nothing is moved and a notification says why.
- Added the **Dock Items** page to Settings. It shows your dock with the apps you pinned: drag them, the Trash and the app menu button into place, or off the dock to remove them. Cards below turn each kind of item on and off, and **Pin an app** adds one. The settings for the app menu button, the Trash, separate pinned and running apps, and background players moved there from other pages (#169)
- Added a second divider in front of the Trash or the app menu button at the end of the dock. Each divider is turned on by itself, with a click between two groups on the Dock Items page, and you can change the space around them, together or separately. Off by default (#169)
- Added three zoom presets to Settings > Size & Zoom that differ at a glance: **Krema**, **Like macOS** with a wide, round wave over three icons on each side, and **One at a time**, where only the icon you point at grows. **Fine-tune the curve** below them opens the shape of the curve (Bell, Dome or Straight), its spread, and whether neighbors make room, or lets you draw a curve of your own with two points. Your zoom stays as it was until you pick something (#122, #169).
- Added **Recent apps** to the new Dock Items page: an app you did not pin keeps its icon after you close it. Click the icon to open the app again in the same place, drag it among the pinned apps to pin it, or drag it off to remove it. You choose how many stay and which apps never do. Off by default.
- Added **Minimized windows** to the new Dock Items page: each minimized window gets a small picture at the end of the dock, besides its app's icon. KWin's minimize effects like Magic Lamp fly into it, a click brings the window back, and the right-click menu restores or closes it. Windows hidden from screencasts and those of another activity show only a large icon. Off by default (#169)
- Added the **Right-Click Menu** page to Settings: it shows the menu of an app and lets you turn groups or single entries off, change their order, bring window actions out of "More", choose how many recent files are listed, and add entries of your own that start an app or a command. Three complete menus to start from: Krema, Short and Like Plasma (#169)
- The right-click menu of an app lists the files it opened last and opens or forgets them. It follows System Settings > Recent Files and leaves out files that no longer exist. Packagers: this needs the new optional build dependency PlasmaActivitiesStats (#169)
- The right-click menu of an app has the window actions of Plasma's task manager: move to another desktop or activity, move, resize, maximize, minimize, keep above or below others, fullscreen, no titlebar and hide from screencast (#169)
- The right-click menu of an app with several windows lists them, to switch to one (#169)
- The right-click menu of an app that plays sound can mute it, as long as the speaker badge or the media controls of previews are on (#169)
- Added folders and files to the dock: hold one over the end of your apps until "Keep in Dock" shows, or add it on the Dock Items page of Settings. A folder opens as a fan, a grid or a list with previews, takes files you drop on it, and lets you drag files out. Packagers: the previews need `kio-extras` at runtime (#169)
- Window previews have a new look, and you choose it in Settings > Window Previews. **Cards** shows the icon and title above each window and is the default; **Floating windows** shows nothing but the windows, with the title under the pointer. An app with more than six windows opens as a list of titles.
- Added animations for window previews: **Slide** (the default), **Grow**, **Fade** or **None**. **Fine-tune the animation** sets each moment on its own, that is opening and closing, moving to another app, a window that opens or closes, and choosing a window, and how fast it all goes.

### Changed

- Previews follow the shape of each window, are easier to read, and are a little larger: 240 px wide by default instead of 200. A size you set yourself stays.
- Dragging the handles in Settings is smoother, because they no longer wait for the disk at every step. On Size & Zoom, a mouse with a high polling rate no longer slows them down either.
- The Transparent material shows only the icons now, without the shadow of a panel that is not there. If you use it with the light on, that shadow is gone after the update; lift the icons in Settings > Light & Shadow to give them shadows of their own. A border you turned on stays, but casts no shadow. Another material brings the panel's shadow back at the height you had set.
- **Acrylic** now has the tint, the blur and the grain of the Acrylic of Windows 11: near white with a light color scheme, dark grey with a dark one, instead of the color of the Plasma panel. Its blur is that of Windows whatever strength you set for the blur of KWin; Match Plasma still follows that setting. **Blur** in the same place takes it down to clear. Both need KWin 6.6 or newer, an older one gives Acrylic the blur of KWin. **Opacity** is how much of the panel is its own color: at the default of 60 %, 40 % of what is behind shows through, and at 100 % nothing does. The Acrylic of Windows keeps more of a strong color behind it. The accent color works as the panel color too
- With Match Plasma and Acrylic, **Opacity** at 0 % now only takes the color away and keeps the blur; before, the whole panel vanished between 1 % and 0 %. For a dock without a panel, choose the Transparent material
- A dock that would come closer than 44 px to the ends of its screen edge now gets smaller icons, so that all of them fit and 44 px stay free on both sides; before, the ends of a dock that was too long left the screen. This also applies to a dock that only just fitted: on a 1920 px wide screen, 36 icons of 48 px with 4 px spacing now have 46 px. After the update such docks look smaller, all others stay as they are. To go back, choose **Settings > Size & Zoom > Too many icons > Keep their size** (#169)
- The divider between pinned and running apps now looks like that of the macOS Dock: it is as long as the icons, easier to see on every panel color, and has more space on both sides, so a dock with a divider gets a little longer. Zooming moves it aside and changes nothing else about it (#169)
- The right-click menu of an app follows the order and wording of Plasma's task manager: "New Instance" is now "Open New Window", which is left out for an app that cannot open another one, and "Close" is the last entry, or "Close All" for several windows (#169)
- Settings opens with your wallpaper already in its pictures instead of fading it in over a plain gradient, which also takes less work: about a fifth less CPU time without a GPU. A very large picture may still fade in.
- The Attention & Badges page in Settings takes about a third less CPU time while its picture plays on a computer without a GPU.

### Fixed

- Fixed the preview disappearing when you closed one of several windows in it. The preview now stays, and where there is room the next close button comes to the pointer, so you can close several windows in a row.
- Fixed Undo in Settings taking back two quick drags or clicks at once
- Fixed a thin dark line along the edge of a translucent panel, and a light one in the corners of a panel with a border, where the shadow of the panel begins
- The dock in the settings previews now looks like the real one: it blurs the wallpaper as strongly as the dock blurs what is behind it, with the same richer colors, and casts the shadow of its panel. Before, much more of the wallpaper showed through in the preview than in the dock.
- Fixed a neighbor being picked instead of the app under the pointer, near the divider and in a dock that nearly fills its screen
- Fixed Krema being killed at random after showing a window preview, on systems without rtkit or whose desktop portal could not reach it
- Kept the dock visible while Show Desktop (Meta+D) is active in Dodge windows; the windows it hid still counted as covering the dock.
- Fixed "Close" in the menu of an app also closing a window that opened while the menu was open
- Fixed right-click menus opening at the edge of the screen, over the icon, instead of at the pointer, in a dock that hides or reserves no space
- Fixed a file dropped on an app opening a broken web address instead of the file while the system was busy (Qt 6.12.0 and 6.12.1)
- Made "Toggle Dock" hide a dock that came out for an app that calls when the dock on the first monitor never hides; it did nothing before.
- Kept the dock in "Follow active display" where it is when the focus moved to another monitor and right back.
- Fixed a window preview opening by itself, and sometimes staying open, when a window opened while the dock was used with the keyboard
- Fixed the keyboard selection in the dock disappearing right after "Focus Dock" when the pointer had just left the dock
- Fixed the dock covering a panel, and the keyboard selection staying after the pointer moved, once another KWin script had been turned off.
- Fixed the Trash refusing files, sometimes for minutes, when your home had no trash folder yet (#236)
- Fixed a dock ignoring a material set for its screen alone (`BackgroundStyle` in a `[Screen-…]` group of `kremarc`) and showing the global one. If you have such an entry, that dock changes its look after the update.
- Fixed files and folders sometimes missing from the Trash after they were moved there, by Krema or another program, so that they could not be restored; it happened mostly with very large folders (#248)
- Fixed a rare crash, mostly while a Settings page opened, on systems with a Qt older than 6.10.3 (#271)
- Fixed Krema sometimes quitting when the screen was unlocked or a monitor changed while the system was busy, on systems with Qt 6.8 or 6.9 (#293)
- Fixed the app menu sometimes closing by itself after you chose an entry of its right-click menu, such as "Pin to Dock", while the system was busy (#300)
- Fixed the dock sometimes ignoring the keyboard after you closed its right-click menu during keyboard navigation, while the system was busy (#302)
- Fixed a dock that could end up too thick and away from its place after it was moved to another screen edge
- Fixed the keyboard staying with the dock instead of going back to your window after icons were dragged in quick succession while the system was busy

## [0.15.0] - 2026-12-27

Krema can now control your music, open any app and show each badge where you want it.

### Highlights

- **Media controls:** play, seek and set the volume from an app's window preview, and click the speaker badge on its icon to mute it.
- **Free badges:** drag the window count, notifications, progress and speaker badge around the icon, change their style, or drag them off to hide them (#102).
- **App menu:** add a button that opens a searchable menu of all your apps (#166).

![A window preview with media controls and a volume slider above the dock](https://media.githubusercontent.com/media/isac322/krema/v0.15.0/branding/screenshots/media-controls.png)

### New

- Trash item: open it, empty it, or drop files on it (#93)
- Panel border in the system color, the accent color or your own (#165)
- A hidden dock can come out when an app calls for you (#170)
- Zoom curve: choose how many icons grow, and zoom up to 8x (#122)
- Follow delay: the zoom glides after the pointer (#121)
- Apps that play without a window keep an icon with media controls

### Changed

- Icons drag as in the macOS Dock, and an app leaves only once "Remove" shows
- The default Natural zoom trails the pointer by up to 70 ms; Quick, Relaxed and Instant do not
- Hovering the dock uses about 40% less CPU time, and closing Settings frees most of its memory
- Previews of minimized windows stay live

### Fixed

- Crashes when the monitor with the dock went away, when a dropped file started an app, and when icons zoomed in a very long dock
- Krema quit when Settings closed after a monitor was unplugged, or when a file operation ended with no dock on screen
- The dock could freeze after many monitor changes in "Follow active display"
- Settings → Position could take up huge amounts of memory
- A file dropped on the dock with Shift held could be deleted by the app it came from
- A web page could make Krema load an image through its window title
- Other programs could pose as KWin to show or move the dock

<details>
<summary><b>Small fixes and details</b></summary>

- The speaker badge and volume need PipeWire; Flatpak and Snap apps that use PulseAudio need PipeWire 1.6.12 or newer
- Media keys work while the dock has the keyboard: `M` mutes, `Space` plays or pauses, `J` and `L` skip 10 seconds
- Pressing and holding an icon opens its menu
- Dragging a file to the screen edge brings up a hidden dock that has the Trash item
- Badges shrink together where room runs out, and bounce with their icon
- At most four windows of a preview are live at once
- Previews use the dock's blur and tint, center on their icon and fit small screens
- An open preview and the keyboard selection stay with their app when icons move
- The dock background is blurred from the start and follows color scheme changes
- Dodge windows and the screen edge no longer hide, reopen or slide the dock at the wrong moment
- Other monitors keep their dock hidden after unlocking in "Follow active display"
- Clicks beside magnified icons and after a closed preview reach the window below
- Dropped files go to the icon under the pointer on side docks
- Starting apps stay where they were dropped, and a drag never moves another app
- Per-screen `IconSize` and `MaxZoomFactor` apply to the whole dock
- Krema leaves no script behind in KWin and no debug messages in the journal

</details>

Thanks to @Sadi58 (#102), @cameronschoettle3-crypto (#166), @iguruspain (#165), @H2AIL (#170) and @wmostert76 (#121, #122) for their ideas, @Logesh-Kumar-002 for the idea of media controls (#175), and @vicanera for cutting CPU use (#168).

## [0.14.0] - 2026-12-24

A new Settings window: shape your dock by hand instead of moving sliders.

### Highlights

- **Direct manipulation:** pull a corner to resize icons, spread them apart, carry the dock to another edge.
- **3D light and shadow:** move a lamp and the shadow follows, or pick one of five moods.
- **Easier to open:** right-click any app icon, or start Krema again.

![The Light & Shadow page in the new Settings window](https://media.githubusercontent.com/media/isac322/krema/v0.14.0/branding/screenshots/settings.png)

### New

- Undo, redo and per-page Restore Defaults in Settings
- Exact Values (`Ctrl+E`): a numeric field for every size, delay and opacity
- openSUSE Leap 16.1 packages (#174)

### Changed

- Icon opacity, icon scale and corner radius moved to the Look page
- Fedora COPR packages follow Qt updates (#173)

<details>
<summary><b>Small fixes and details</b></summary>

- Dragging an icon on a busy machine could move its neighbor instead
- Settings could fall behind another window when opened from the keyboard
- A `Ctrl+F` tooltip covered the sidebar in Settings
- Behavior and Window Previews react with your real delays
- The two About pages became one

</details>

Thanks to @zakaria-kabir for reporting the Fedora crash after a Qt update (#173).

## [0.13.1] - 2026-12-21

Krema v0.13.1 improved stability and icon sizing on this lightweight KDE Plasma 6 dock for Wayland, fixing mid-animation explicit-sync disconnects, Shadow settings crashes, Wayland portal file drops, and tiny small-raster icons such as Steam games. It also added automatic recovery when Plasma-launched Krema exits unexpectedly and Fedora 45 OBS packaging targets.

### Added

- Added Fedora 45 to the OBS packaging targets for x86_64 and aarch64.

### Fixed

- Kept local file drops working when Qt's Wayland portal returned a transfer token instead of the original file URL.
- Stopped Krema from crashing when turning off the dock shadow or switching away from the Shadow page while the Settings window remained open.
- Stopped the dock from vanishing mid-animation on systems using Wayland explicit sync (such as current NVIDIA drivers), where KWin previously closed Krema's connection with a protocol error during slides or resizes.
- Restarted Krema automatically after a crash or lost KWin connection when started by Plasma (autostart, the application launcher, or KRunner), while keeping explicit quit permanent.
- Stopped dock icons for apps and games that only provide small raster icons (such as Steam and Proton windows with 32×32 window icons) from shrinking to a tiny icon when icon size normalization was enabled.

## [0.13.0] - 2026-11-02

Krema v0.13.0 expanded this KDE Plasma 6 dock for Wayland with chat app unread and mention indicators for Slack, Discord, Mattermost, Telegram, Element, and Ferdium, plus panel-relative floating gaps and reveal triggers. It also added badge position and color options and separated dock and app context menus while preserving pinned app order during startup notifications.

### Added

- Added Slack Desktop unread and mention indicators: blue unread dots and red mention badges, with reported counts and support for Electron tray identities.
- Added Discord, Vesktop, and WebCord unread and mention indicators, including support for the official Arch/Manjaro Discord package without `libunity`. Unread channels received blue dots; mentions and DMs received red badges with their counts. Counts persisted after popups timed out and cleared when messages were read. WebCord reported mention counts while closed to the tray, and Flatpak and native installs shared one badge.
- Added Mattermost Desktop unread and mention indicators. Unread channels received blue dots and mentions received red badges, even while Mattermost was closed to the tray. Mention counts persisted after popups timed out and cleared once the mentions were read in Mattermost.
- Added Telegram Desktop unread indicators. The dock showed Telegram's unread count even while it was closed to the tray, in red when Telegram's tray icon flagged unread messages and in blue for muted chats. Installs from Telegram's own updater were recognized as the same app.
- Added Element Desktop unread and highlight indicators. Unread rooms received blue dots and highlights received red badges with their counts, including while Element was closed to the tray or offline.
- Added Ferdium unread indicators. Direct messages received red badges with their counts and other unread messages received blue dots, using Ferdium's own unread counts. The badge cleared as soon as the messages were read in Ferdium.
- Added live SNI metadata for dock items: attention and overlay icon names were shown from the app's StatusNotifierItem, and SNI tooltip title and subtitle text was exposed to accessibility while canonical identity matching and generation checks prevented stale tray data.
- Added Ubuntu 26.10 to the OBS packaging targets for x86_64 and aarch64.
- Added a "Measure gap from" setting (Settings → Layout & Position). With Panels, the default, the dock's gap started at the inner edge of an always-visible Plasma panel, such as the taskbar, on the same screen edge, and followed it live when the panel changed. Hidden auto-hide and dodge panels were ignored; visible same-edge panel frames, including frames with no exclusive zone, could define the panel-relative depth. Without such a panel, or without KWin scripting, the gap fell back to the screen edge as before.
- Added notification badge position choices (Top-Right, Top-Left, and edge-aware Auto) and color options in Settings → Animations & Badges. Badges used the system accent color or a custom color with automatic text contrast.
- Added a persistent attention-only dot to dock badges for live SNI, Unity urgent, and task-manager attention states with no numeric count; Badge display: Off hid numeric badges while keeping the live attention marker visible.
- Added a "Reveal trigger" setting (Settings → Behavior, Auto hide and Dodge windows) for a hidden dock that rested past an always-visible Plasma panel on the same edge. With Screen edge, pushing the pointer against the screen edge revealed the dock even over the panel, and the panel still received every click there. With Dock position, the dock was revealed only from the panel's inner edge. Without KWin scripting, panel-relative placement was unavailable and both reveal choices used the dock surface's screen-edge strip.

### Changed

- Moved Settings and About Krema into the dock-only context menu, keeping application menus focused on the clicked app.
- Raised the Floating margin setting to 128 px instead of 32 px.
- Required Krema packages (Arch, Fedora, openSUSE, Debian, Ubuntu) to use only the Qt minor release they were built against. Plasma upgrades no longer required rebuilding Krema because it loaded Plasma's task manager and notification settings through their QML modules.

### Fixed

- Stopped source builds from failing to link (for example `undefined reference to vtable for Catch::ITransientExpression`) or producing crashing binaries after a system upgrade of Qt, Plasma, Catch2, or the compiler; the next build recompiled everything against the new libraries.
- Stopped Krema from crashing on startup after a Plasma upgrade because it no longer linked Plasma's task manager and notification manager C++ libraries.
- Kept floating gaps tied to the effective per-screen Floating state and configured global margin. Shadows no longer shifted the requested gap, screen reservation, or preview position; same-edge panel behavior remained unchanged.
- Made Floating-off gaps follow the visible same-edge panel surface, ignored hidden dodge and auto-hide frames, and animated panel-depth updates without leaving the dock or its previews at a stale depth.
- Prevented dock shadows from clipping at low light heights by their containing surfaces; when the requested gap was smaller than the outward shadow, pixels could still clip at the layer-surface/output boundary. Screen reservation and window preview placement kept the requested gap, and previews stayed interactive after native surface resizes.
- Ignored unknown files when dragging an uninstalled .desktop file onto the dock while still pinning application-menu launchers that pointed to symlinked files correctly.
- Preserved pinned app order when startup notifications gave way to windows.
- Kept icons fully visible while a zoomed dock icon bounced during launch or attention animations.
- Kept window previews open while the pointer crossed the enlarged zoom and bounce reserve between the dock and preview.
- Kept dock settings and actions accessible from keyboard navigation with Shift+F10 or Shift+Menu, including on populated docks.
- Moved the dock's quit action out of application context menus into an empty-area dock menu and renamed it "Quit Krema", preventing it from being mistaken for closing the clicked app.
- Centered dock icons across the panel thickness with equal padding on vertical and horizontal docks, and centered running-window indicator dots within the screen-edge margin.
- Reconnected notification tracking after Plasma notification and StatusNotifier services restarted or changed owners directly, discarded stale SNI attention, and handled asynchronous SNI state updates.
- Kept a valid expiry timer during long Do Not Disturb periods on older Qt versions and ended it only when its configured deadline passed.
- Prevented transient duplicate panel reservations while a panel-relative dock probe was reconfigured or remapped across edges; real probe teardown handed the exclusive zone back to the dock exactly once.

## [0.12.0] - 2026-10-12

Krema v0.12.0 lets you set the gap between the floating dock and the screen edge in this lightweight KDE Plasma 6 dock for Wayland, adds each app's own .desktop actions such as Firefox's "New Private Window" to the right-click menu, and keeps a magnified icon magnified while its context menu is open.

### Added

- Added a Floating margin setting (Settings → Layout & Position) that sets the gap between the floating dock and the screen edge, or an adjacent Plasma panel, from 1 to 32 px (default 8) (#90)
- Added the app's own .desktop file actions, such as Firefox's "New Private Window" or Konsole's "New Tab", to the dock item's right-click menu, with translated names and icons in the order the app declares them (#92)

### Fixed

- On Plasma 6.8, an app opened from a pinned dock icon took that icon's place again instead of jumping to the end of the dock
- Right-clicking a magnified dock icon kept it magnified while the context menu was open instead of shrinking it back. The icon's window preview closed when the menu opened, so it no longer covered the menu, and it came back after the menu closed if the pointer was still on the icon

## [0.11.0] - 2026-10-10

Krema v0.11.0 redesigns the settings window of this lightweight KDE Plasma 6 dock for Wayland around a live miniature of your own desktop and a 3D shadow editor, adds zoom animation presets with a smoother macOS-like parabolic zoom by default, and fixes KWin's Slide Back effect and pinned launchers stored as file paths.

### Added

- Added zoom animation presets on the Icons settings page (Natural, Quick, Relaxed, and Instant) and a Custom tab with separate zoom-in and zoom-out duration and easing
- `krema --version`, `--help`, `--author` and `--license` now printed their information and exited, also without a display (handy for package smoke checks) and while the dock was already running; unknown options stopped with an error instead of being silently ignored
- Added separate opacity settings for icons of active windows, minimized windows, and inactive windows or launchers
- Every visual picker in the settings window worked from the keyboard and was announced to screen readers, including the screen-edge picker on the desktop preview and the 3D shadow light-source editor

### Changed

- Redesigned the settings window into 8 focused pages plus About, with a sidebar search that also matches setting names
- Settings pages now opened with a live miniature of your own desktop, drawn with your Plasma wallpaper at your screen's proportions, holding a lifelike dock with real theme icons that followed every look setting and zoomed under the pointer; on Layout & Position the miniature itself was the screen-edge picker, and the style, zoom style, visibility, monitor, virtual desktop, attention animation, and badge pickers showed the same miniature in each option
- Hovering, dragging, or keyboard-focusing the icon size, spacing, zoom factor, corner radius, or thumbnail width slider, or the Floating switch of a floating dock, drew measurement guides and the current value on the desktop preview
- The Shadow page became a 3D view of your desktop with the dock floating above the wallpaper and a draggable lamp whose shadow fell on it: dragging the lamp moved the light, scrolling changed its height, Shift+scrolling its softness, and dragging the dock its elevation; a "Result" inset showed the shadow the real dock drew, and "Advanced settings" kept exact values
- Distribution packages now depended on the Qt Quick 3D QML module for the 3D shadow editor (Arch `qt6-quick3d`, Debian/Ubuntu `qml6-module-qtquick3d`, Fedora `qt6-qtquick3d`, openSUSE `qt6-quick3d-imports`)
- Monitor and virtual desktop options moved from Behavior to a new "Monitors & Desktops" page
- Hover zoom now eased in and out by default (180 ms in, 240 ms out at normal animation speed) for a smoother, macOS-like magnification
- In place zoom now followed the pointer directly and only animated when the pointer entered or left the dock, like Parabolic
- Zoom animation presets replaced the single zoom duration setting; a previously customized duration was kept as a Custom setting with the old ease-out curve
- Icon spacing could be set up to 64 pixels instead of 16
- Dock right-click menu entries gained their standard KDE icons
- The shadow settings were relabeled "Light height" and "Panel elevation" (formerly "Light Z (height)" and "Elevation"), the light height slider moved in steps of 50, and the light radius value stopped claiming to be in pixels

### Fixed

- Software-center screenshots (Discover, GNOME Software) pointed at fixed image versions, so they matched the installed release instead of changing with later repository updates, and the settings screenshot caption was corrected
- KWin's Slide Back effect never fired while Krema was running, because Krema's always-mapped window preview surface counted as an ordinary window stacked above all others; raising a window, including from the dock, slid covering windows aside again
- Apps pinned through a `.desktop` file path (as stored by hand-edited or imported configurations) were recognized as pinned: the context menu offered "Unpin from Dock" instead of "Pin to Dock", unpinning worked, and "Separate pinned and running apps" kept them on the pinned side

## [0.10.0] - 2026-10-05

### Added

- Krema now ships its own app icon, shown in the application launcher, task switcher, Discover, and window title bars
- Added a "Zoom animation duration" setting in Appearance for Parabolic and In place hover zoom, with a range of 0 to 1000 ms (default 100 ms, an unscaled baseline that preserves the normal-speed zoom feel); Plasma animation scaling still applies, and 0 ms makes the zoom snap instantly
- Added independent left-click choices for single and grouped windows: optional active-window minimization or grouped previews, with activation and grouped cycling kept as defaults
- Added "Selected monitors" in Behavior settings so users could keep docks on chosen outputs, retain disconnected selections, and use a temporary primary-display dock until a selected monitor returned
- Added an enabled-by-default "Reserve screen space" setting for Always visible mode, so maximized windows avoid the dock while Auto hide and Dodge windows retain their existing behavior.
- Added an optional "Separate pinned and running apps" setting, keeping pinned apps together before unpinned running apps, reserving a themed separator slot with normal icon spacing on each side, and keeping cross-boundary drags in their section without pinning or unpinning.

### Changed

- The default Focus Dock shortcut moved from Meta+F5 to Meta+Alt+D: Meta+F5 belongs to KWin's "Move Mouse to Focus", so it never reached the dock and was left unbound on Plasma older than 6.7. Setups still on the old default switched automatically

### Fixed

- Corrected the Debian/Ubuntu package copyright notice to include the full MIT-CMU terms for the bundled KDE protocol.
- Application icons supplied by KDE/Wayland task metadata stayed visible when they lacked a theme name and refreshed when delayed metadata arrived.
- Minimized live previews now retained their application icon when PipeWire was ready instead of becoming blank.
- Changing visibility mode while the Settings window was open now released or applied the dock's screen-space reservation immediately.
- The README now lists the four available background styles and no longer advertises unsupported Semi-Transparent or Mica styles
- Windows minimized with KWin's Magic Lamp or Squash effects now animate toward their Krema dock icon instead of an unrelated fallback position
- The software-center description (Discover, GNOME Software) now lists the four available background styles and no longer advertises unsupported Mica or adaptive opacity
- "Follow active screen" with the "Mouse position" trigger moved the dock: pushing the pointer against the dock edge of another monitor brought the dock there
- Changing the icon size or screen edge resized and moved the dock immediately on distributions with LayerShellQt older than 6.4 (e.g. Debian 13, Ubuntu 25.04) instead of only after a restart
- Preserved the current positive dock window size before changing layer-shell anchors, preventing KWin from rejecting an intermediate zero-axis configure during edge transitions
- Clicking a dock icon worked when the icon had just appeared or moved under a resting pointer; the click was previously ignored or went to the wrong icon
- Clicking a pinned app bounced its icon until the app's window appeared, including on sessions without startup notifications
- Launching a new instance of a running app (middle click or New Instance) kept the launch bounce going until the new window appeared, instead of stopping after half a second
- Pressing Escape while dragging a dock icon cancelled the drag and kept the original order
- Releasing a dock-item drag after leaving and re-entering the dock no longer activated or minimized a window or opened a grouped preview; the next click still followed its configured action
- Leaving dock keyboard navigation with Escape returned keyboard focus to the previously active window, so typing worked right away and "Dodge active window" hid the dock again
- Moving the mouse anywhere on screen ended dock keyboard navigation, not only when the pointer moved over the dock
- The window preview no longer captured the mouse in the invisible area around it, which had ended thumbnail keyboard navigation (e.g. after closing a window with Delete) and blocked clicks beneath the preview
- A window's hover preview no longer reopened or stayed open after the pointer left the dock through the preview while the dock re-centred for a newly opened window
- Grouped previews on left and right docks now grow their native surface to contain the laid-out thumbnail row, so the last thumbnail remains clickable instead of passing input to the window underneath
- Window previews stayed open after fast pointer entry, instead of closing under a resting pointer while their Wayland input region was still pending
- The website's settings demo no longer stuttered while scrolling in Firefox on phones

## [0.9.0] - 2026-09-28

### Added

- A "Zoom style" option in Appearance settings: Parabolic (default, neighbours move aside) or In place (the previous behaviour, where magnified icons overlapped)

### Changed

- Hover zoom now makes room macOS-style: magnified icons push their neighbours aside and the dock background grows, keeping the icon under the pointer; in the middle of the dock the background edges and far icons stay still, and near an end the dock grows smoothly toward it without shaking

### Fixed

- Hovering and clicking dock icons worked for every icon on left and right docks (previously only the first icon responded), and zoomed icons on a top dock stayed hovered across their whole enlarged area
- Fixed the whole dock surface being blurred at startup; blur now covers only the visible panel from launch
- Setting the background opacity to 0% made the dock background fully transparent and removed the blur, instead of silently saving 10%
- Icon scale, attention animation duration, badge display mode, "Use system color", "Use accent color" and "Only dodge active window" now persist across restarts instead of reverting to their defaults
- Fixed tooltips on left and right docks being cut off after a few characters; they now show the full app name, and very long names end with an ellipsis
- Fixed the window preview popping up when a window opened while a dock icon was hovered (for example right after clicking a launcher), even with "Enable window preview" turned off
- App badge counts and progress bars sent through the Unity LauncherEntry API (for example download progress or unread counts) show on dock icons again on Plasma 6.6 and later, where they had stopped appearing; these badges also stay visible during Do Not Disturb, like Krema's other badges

## [0.8.0] - 2026-09-28

### Added

- Multi-monitor support with three modes: Primary Only, All Screens, and Follow Active Screen
- Per-screen settings override: each monitor can have independent icon size, edge, visibility mode, background, and pinned launchers
- Follow Active Screen mode with three trigger types: mouse position, active window focus, and composite
- Virtual desktop filtering: show windows from current desktop only, or all desktops with dimmed icons for other desktops
- Fedora (COPR), openSUSE (OBS), Debian, and Ubuntu packaging support
- Compile-time LayerShellQt API detection for cross-distribution compatibility
- OBS build targets for Fedora 44 and openSUSE Leap 16.0
- Docker GUI runtime smoke images for installing externally built distro packages on isolated KWin virtual displays
- Docker GUI smoke screenshots and Krema process readiness checks for package runtime validation

### Fixed

- Build compatibility with LayerShellQt < 6.4 (Ubuntu 25.04, Debian 13)
- Build compatibility with strict `QT_NO_CAST_FROM_ASCII` flag on non-Arch distributions
- Fedora Rawhide OBS resolver preferences for current ICU and systemd packages
- openSUSE Slowroll OBS support corrected to x86_64, matching upstream Slowroll architecture availability
- openSUSE Leap 16.0 OBS compiler dependency aligned with Krema's GCC 13 minimum
- openSUSE Docker GUI runtime images now include the `dbus-run-session` provider required by package smoke tests
- Debian/Ubuntu and openSUSE runtime package dependency names in OBS packaging metadata so the package installs cleanly against current distribution repositories (release bumped to 0.7.0-2)
- Launching Krema from Kickoff/KRunner/Application menu no longer fails with "The name com.bhyoo.krema was not provided by any .service files"; the desktop entry no longer declares `DBusActivatable` without a matching D-Bus service file (#18)
- The dock and window-preview surfaces now follow the Plasma primary output (kde_output_order_v1) instead of the first-announced Wayland output, and they migrate when the primary output is changed in System Settings (#18)
- Debian/Ubuntu package now declares all runtime QML module dependencies (Kirigami Addons settings/formcard, QtQuick.Effects) so the Settings dialog and dock UI load on minimal installs without recommended packages (packaging release bumped to 0.7.0-3)
- Krema no longer crashes when you change "Monitor mode" in Settings; the new mode applies and the Settings window stays open (#16)
- Docks recreated by a monitor mode change now stay visible while the Settings window is open, and docks on different screens share one Settings window instead of opening one each
- "All monitors" and "Follow active screen" modes now place each dock on its own screen instead of stacking every dock on the primary screen, and switching back no longer crashes Krema the next time a window (such as Settings) opens
- Switching monitor mode no longer leaves an invisible window preview surface behind for each dock it replaced
- "Toggle Dock", "Focus Dock" and the Meta+number shortcuts now act on the visible dock in "Follow active screen" mode instead of the hidden primary-screen dock
- On Debian 13 and Ubuntu 25.04 (kirigami-addons 1.7), choosing "Settings..." again now brings the open Settings window forward instead of opening another one, and the dock stays visible while Settings is open (#24)
- Krema builds again against LayerShellQt < 6.6 (Debian 13, Ubuntu 25.04), which lacks `Window::setScreen`, and on those versions the dock and its window previews now appear on their intended output (the Plasma primary output, or each screen in "All monitors" mode) instead of all landing on the first output
- Show Desktop (Meta+D) no longer hides the dock; KWin now treats Krema as a dock, like Plasma panels (#16)
- Krema no longer crashes on Debian 13 and Ubuntu 25.04 when you quit it while the Settings window is still opening or open (#27)
- Window previews now appear next to the hovered icon when the dock is on a monitor that does not start at the top-left corner of the desktop, instead of being pushed to that monitor's far edge
- Left-clicking an app with two or more open windows now brings up the window you used last, and each further click switches to the app's next window; previously the click did nothing. Scrolling over such an app from another app also starts at its last-used window instead of its first one (#10)

## [0.7.0] - 2026-03-28

### Added

- Progress bar on dock icons for apps reporting task progress (e.g. file copy in Dolphin)
- Badge display mode setting: Number, Dot, or Off
- Attention animation duration setting with auto-stop (default 5 seconds, 0 for infinite)
- "Clear Notifications" context menu action for manually dismissing notification badges
- Do Not Disturb integration — attention animations are suppressed when system DND is active

### Fixed

- Notification badges now always clear on focus, even when SmartLauncher count was previously active
- Attention animation no longer runs infinitely for persistent notification badges
- Dodge mode now correctly resumes after closing the settings window

## [0.6.0] - 2026-03-02

### Added

- Notification badge count on dock icons (via D-Bus RegisterWatcher and SmartLauncher Unity API)
- SNI (StatusNotifierItem) NeedsAttention monitoring for tray-based attention requests
- Six attention animation styles: Bounce, Wiggle, Pulse, Glow, Dot color, and Blink
- Attention animation setting in Appearance settings page
- Single-instance enforcement — launching Krema again while it's already running is now silently ignored
- Automatic startup on KDE Plasma login
- Desktop launcher entry visible in application menu

## [0.5.1] - 2026-03-01

### Fixed

- Fixed icon rendering on HiDPI displays when icon normalization or icon scale is active
- Fixed dock edge trigger unreachable in AutoHide/DodgeWindows mode when KDE panel occupies the screen edge

## [0.5.0] - 2026-02-22

Initial public release.

### Added

- Pinned app launcher with drag-and-drop reordering
- Running app tracking via KDE Task Manager
- Parabolic zoom animation on hover
- Live window preview on hover via PipeWire
- Middle-click to close windows from preview
- Context menu with pin/unpin, new instance, and quit actions
- AutoHide, DodgeWindows, and AlwaysVisible visibility modes
- Floating dock style with acrylic blur background
- Icon size normalization for visually consistent icons
- Icon scale setting for uniform icon padding
- Notification badge indicators
- KDE Plasma 6 native integration (Layer Shell, KConfig, Kirigami)
- Full keyboard accessibility (Meta+F5, arrow navigation, focus ring)
- Screen reader support via AT-SPI accessible properties
- Settings UI with Kirigami FormCard delegates
