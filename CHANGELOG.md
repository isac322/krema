# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/),
and this project adheres to [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

- Added an optional border around the dock panel in Settings -> Look, so the dock stands out from a busy wallpaper. Pull the edge of the dock preview to make it thicker, and choose the system header color, the accent color, or a color of your own with transparency. It is independent of the material and its opacity (#165).
- Added **Show the dock when an app calls** to the Behavior settings for Auto hide and Dodge windows: the hidden dock slides in and plays the attention animation without taking focus, for a set time or until you answer the app, and stays hidden during Do Not Disturb. Off by default (#170).
- Added a way to choose how many icons around the pointer magnify: on the Size & Zoom page, pull the zoom curve over the dock wider or narrower (#122).
- Added a follow delay to the zoom: the magnification glides after the pointer like in the macOS Dock and catches up within 70 ms, and a click right after a quick move opens the app the pointer stopped on. To set it up to one second, or to 0 to keep the zoom on the pointer, pick the Custom animation in Settings -> Size & Zoom and pull the mark on top of the curve. Quick, Relaxed, Instant and an existing Custom animation follow the pointer directly as before (#121).
- Added an optional Trash item (Settings → Behavior → Items in the dock). It uses the full-color theme icon and shows whether the Trash is empty, opens it with a click, moves files dropped on it to the Trash, empties it from the context menu after a confirmation, and can be dragged to any place, in the dock or in its picture in Settings. It is not available in the Flatpak package (#93).
- With the Trash item, dragging files to the screen edge brings up a hidden dock, so they can be dropped on it in the Auto hide and Dodge windows modes.
- Added an optional app menu button to the dock: a searchable menu of all installed apps with categories, full keyboard use, and "Pin to Dock" from its right-click menu. Turn it on under Settings > Position; a global shortcut can be assigned in System Settings (#166).
- Pressing and holding an icon opened its menu, as in the macOS Dock
- Added media controls to window previews: track, position with seeking, play/pause, previous/next and 10 seconds back/forward. The speaker button mutes the app; rest on it for a volume slider, or scroll over it. Apps with several players got a switcher (#203, from an idea by @Logesh-Kumar-002 in #175).
- Added a speaker badge to dock icons of apps that play audio. A click on the badge mutes or unmutes the app. The badge and the volume need PipeWire: they are not available with a plain PulseAudio server, and for Flatpak and Snap apps that use the PulseAudio protocol they need PipeWire 1.6.12 or newer.
- Added controls for apps that play without a window, for example after closing them to the system tray. A pinned app shows the badge and the controls on its icon; an app that is not pinned gets an icon while it plays, and a click brings its window back.
- Added two cards under Settings → Window Previews → Sound and media to turn media controls and the icons of background players off. The speaker badge is turned off in Settings → Attention & Badges, by dragging it off the icon.
- Added free placement of everything around an icon: open windows, notification badge, tray icon, task progress and speaker badge. In Settings → Attention & Badges, drag them to any corner or side, or off the icon to hide them (#102).
- Added styles for each of them: open windows as a number, progress in percent, backgrounds, colors, sizes and fonts, and four complete looks. Existing badge settings were kept (#102).
- Added keys for media while the dock has the keyboard: `M` mutes the selected app; in the preview, `Space` plays or pauses, `J` and `L` skip 10 seconds, and `+` and `-` change the volume. The matching media keys work too.

### Changed

- Dragging a dock icon worked as in the macOS Dock: it started as soon as the pointer moved, the icon followed the pointer anywhere on the screen, the other icons slid aside to show where it would land, and it flew into place when let go
- Dragging an app off the dock removed it only after "Remove" showed; letting go earlier put the icon back
- Pressing an icon darkened it smoothly
- Renamed the "Pinned and running apps" group of the Behavior settings to "Items in the dock"; its picture showed all pinned apps instead of the first few.
- Hovering the dock used about 40% less CPU time
- Closing Settings gave most of its memory back, and opening it repeatedly no longer made Krema grow
- Kept everything around an icon apart and readable: where room ran out, neighbours shrank together, and on very small icons a number became a dot or a bar. The progress bar ended in front of the tray icon instead of running under it (#102).
- Raised the highest zoom factor from 2 to 8. An icon grows at most as far as it and its name fit on the screen.
- Krema no longer filled the system journal with debug messages; start it with `QT_LOGGING_RULES="krema.*=true"` to see them
- Window previews used the dock's blur and tint when the dock style is Acrylic.
- Previews of minimized windows stayed live instead of showing only the app icon.
- Opening Settings and switching its pages used less CPU time: the wallpaper in the previews was loaded once instead of again for almost every picture.
- At most four windows of a preview were captured at once; further ones showed their last frame until hovered.
- An open preview stayed with its app when dock items moved, and closed when the app quit.
- The keyboard selection stayed with its app when dock items moved.

### Fixed

- Blurred the desktop behind the dock right from the start on Plasma 6.7 and newer; it could stay sharp until the dock changed its size.
- Made the dock background follow color scheme and accent color changes right away; it kept the old color until a restart.
- Stopped a dock on the left or right edge from sliding in and out endlessly in Dodge windows while a window covered it.
- Stopped a covered dock in Dodge windows from reopening after "Toggle Dock" was pressed again while it was still sliding in.
- Kept icons magnified while the pointer rests at their inner end, where the name appears.
- Stopped Krema from quitting when Settings was closed right after the monitor with the dock was unplugged or turned off.
- Stopped Settings -> Position from trying to load the wallpaper at an enormous size while the page opened, which could take up huge amounts of memory.
- Reduced Krema's CPU use by reporting pointer movement only when it entered or left a screen-edge strip.
- Stopped other programs from posing as KWin to show or move the dock, and ignored impossible panel positions.
- Moved the dock back to the screen edge while KWin restarts, instead of trusting old panel positions.
- Krema no longer left a script running in KWin after it was stopped or crashed; each restart used to add another
- Stopped Krema from crashing when a file dropped on an app icon started that app.
- Dropped files on the icon under the pointer when the dock was on the left or right edge; another icon could receive them before.
- Kept a starting app where it was dropped in the dock; it jumped to the end when its window opened.
- Stopped a drag in the dock from moving or unpinning another app when an app closed or opened meanwhile.
- Stopped file drops on the dock from telling the source app that the files were moved, for example with Shift held; that app could then delete them.
- Stopped Krema from quitting when a file operation finished while no dock was on screen, for example during startup.
- Fixed a cause of freezes after many monitor changes in "Follow active display" mode with the gap measured from the screen edge.
- Kept the dock of the other monitors hidden after unlocking the screen in "Follow active display" mode.
- Centered window previews on their icon when they opened while the icon was still moving, for example right after moving there with the keyboard.
- Stopped the dock from taking clicks meant for the window above it after a preview or right-click menu closed with the pointer away from the dock.
- Stopped Krema from crashing when the monitor with the dock was unplugged or turned off while "Follow active" was moving the dock to another monitor.
- Stopped a Dodge windows dock from hiding again while it slid in next to a window that only touched its place, with slow animations.
- Kept a dock revealed from the screen edge shown while the pointer crossed the panel toward it, however slowly.
- Let the screen edge reveal the dock again right after it was toggled off while the pointer crossed the panel.
- Stopped panel changes from showing or hiding the dock before its show or hide delay had passed.
- Showed the missing icon on the close button of window previews.
- Showed window titles, app names and monitor names that contain HTML tags or line breaks as one plain line in window previews, dock tooltips and Settings. A web page could make Krema load an image through its title before.
- Kept magnified icons at the ends of a nearly full dock on screen instead of cutting them off.
- Made a per-screen `IconSize` or `MaxZoomFactor` in the configuration file apply to the whole dock of that screen, not only to the space reserved for it.
- Let clicks beside and above magnified icons reach the windows below, and kept the pointer on an enlarged icon that reaches past either end of the dock.
- Fixed a crash when icons zoomed in a dock almost as long as the screen, on distributions that build with extra library checks, such as Fedora and Arch Linux.
- Made the badges of a bouncing icon move with it instead of staying behind.
- Fitted window previews into the space a strongly zoomed dock leaves on small screens instead of cutting them off.
- Kept the tooltip of an icon near the screen edge fully visible instead of cutting off long names.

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
