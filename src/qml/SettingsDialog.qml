// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Settings window: a searchable sidebar of pages next to the selected page.
// Kirigami.AbstractApplicationWindow has no pageStack: Kirigami's
// ApplicationWindow PageRow intercepts input. AT-SPI2
// accessibility works correctly — sidebar and content share one coordinate
// space.
//
// SettingsWindow (C++) creates one window per open, passing `defaultModule`
// as an initial property, calls openModule() to switch pages while open and
// destroys the window once it is closed.
Kirigami.AbstractApplicationWindow {
    id: root

    title: i18nc("@title:window", "Settings")
    width: Kirigami.Units.gridUnit * 60
    height: Kirigami.Units.gridUnit * 44
    minimumWidth: Kirigami.Units.gridUnit * 46
    minimumHeight: Kirigami.Units.gridUnit * 34

    color: Kirigami.Theme.backgroundColor
    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false

    // Module selected when the window is created (initial property).
    property string defaultModule: ""
    // Module whose page is shown.
    property string currentModule: ""
    // The window has shown something: what appears from now on may fade in.
    property bool painted: false
    // Numbers are shown next to the page (its inspector); shared by all pages.
    // Changed through setExactValuesShown().
    property bool exactValuesShown: false

    // The window was widened for the inspector.
    readonly property bool inspectorGrown: _inspectorGrowth > 0
    // Width gained since: what the inspector takes without covering the page.
    // The compositor may refuse the wider size, so it follows the real width.
    readonly property real inspectorRoom: Math.max(0, Math.min(_inspectorGrowth, width - _widthBeforeInspector))
    property real _inspectorGrowth: 0
    property real _widthBeforeInspector: 0

    // Labels of disabled controls. Opaque, and taken from the window because
    // Theme.textColor inside a disabled item is already the disabled color.
    readonly property color fadedTextColor: Kirigami.ColorUtils.linearInterpolation(
        Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.5)

    // What can be changed about every badge.
    readonly property string badgeWords: i18nc("search keywords", "position, place, corner, side, hide, show, color, colour, background, pill, circle, size, font, weight, bold, alignment, style")

    // Sidebar entries in display order. `tile` names the icon tile's color.
    // `settings` drives the search and leads from a change to its setting:
    // - name: what the search result shows
    // - control: accessible name of its control, where that differs
    // - keys: kcfg names
    // - words: other texts of the page about it (group, tiles, descriptions)
    //   and synonyms; one text may hold several, separated by commas
    readonly property var modules: [
        {
            moduleId: "items",
            text: i18n("Dock Items"),
            iconName: "view-list-icons-symbolic",
            iconFallback: "view-list-icons",
            tile: "yellow",
            settings: [
                { name: i18n("Pinned apps"), control: i18n("Pin an app…"), keys: ["PinnedLaunchers"],
                  words: [i18nc("search keywords", "add app, pin, unpin, remove, reorder, launchers, favorites, order")] },
                { name: i18n("App menu"), keys: ["AppMenuEnabled", "AppMenuPosition"],
                  words: [i18n("App menu button"), i18nc("@option:radio place of the app menu button", "Off"), i18nc("@option:radio place of the app menu button", "At the start"), i18nc("@option:radio place of the app menu button", "At the end"),
                          i18nc("search keywords", "launcher, start menu, application launcher, app drawer, search apps")] },
                { name: i18n("Recent apps"), keys: ["ShowRecentApps"],
                  words: [i18n("Keep recently closed apps"), i18n("Items in the dock"),
                          i18nc("search keywords", "recent, history, closed, quit, reopen")] },
                { name: i18n("Number of recent apps"), keys: ["RecentAppsCount"],
                  words: [i18n("Number of closed apps"), i18nc("search keywords", "recent, how many, count, limit")] },
                { name: i18n("Apps not to keep"), keys: ["RecentAppsExcluded"],
                  words: [i18n("Items in the dock"), i18nc("search keywords", "recent, exclude, ignore, never, blacklist")] },
                { name: i18nc("@label an app that plays media", "Players"), keys: ["BackgroundPlayers"],
                  words: [i18n("Background players"),
                          i18nc("search keywords", "sound, audio, music, tray, closed, minimized, window, playing, temporary icon")] },
                { name: i18nc("@option:check windows shown in the dock, plural", "Minimized windows"), keys: ["ShowMinimizedWindows"],
                  words: [i18n("Items in the dock"),
                          i18nc("search keywords", "minimize, thumbnail, picture, tile, restore, mac")] },
                { name: i18n("Trash"), keys: ["ShowTrash", "TrashSlot"],
                  words: [i18n("Show Trash in the dock"), i18n("Trash position"), i18n("Items in the dock"),
                          i18nc("search keywords", "recycle bin, wastebasket, rubbish, delete files, drop, move, order, place")] },
                { name: i18n("Folders and files"), control: i18n("Add a folder…"), keys: ["DockFolders"],
                  words: [i18n("Items in the dock"), i18nc("search keywords", "stack, downloads, documents, directory, add")] },
                { name: i18nc("@title:group how a folder of the dock opens", "Folder view"), keys: ["DockFolders"],
                  words: [i18nc("@option:radio folder view", "Fan"), i18nc("@option:radio folder view", "Grid"), i18nc("@option:radio folder view", "List"), i18nc("search keywords", "stack, downloads, preview")] },
                { name: i18n("Divider after pinned apps"), keys: ["SeparateLaunchers"],
                  words: [i18n("Separate pinned and running apps"), i18n("Apps that are only running follow after a divider"), i18n("Dividers"),
                          i18nc("search keywords", "launchers, favorites, separator, line, section")] },
                { name: i18n("Divider before the end"), keys: ["SeparateRest"],
                  words: [i18n("Dividers"), i18nc("search keywords", "trash, separator, line, section")] },
                { name: i18n("Space around dividers"), keys: ["DividerMargin", "LaunchersDividerMargin", "RestDividerMargin"],
                  words: [i18n("Dividers"), i18nc("search keywords", "separator, margin, gap, distance, padding")] },
                { name: i18n("Set each divider separately"), keys: ["DividerMarginsSeparate", "DividerMarginsSet"],
                  words: [i18n("Dividers"), i18nc("search keywords", "separator, margin, gap, individual")] }
            ]
        },
        {
            moduleId: "menu",
            text: i18n("Right-Click Menu"),
            iconName: "application-menu-symbolic",
            iconFallback: "application-menu",
            tile: "coral",
            settings: [
                { name: i18n("Groups in the menu"), keys: ["MenuGroups", "MenuHidden"],
                  words: [i18n("Show in the menu"), i18nc("@title:group menu entries", "Windows"), i18nc("@title:group menu entries", "Recent Files"), i18nc("@title:group menu entries", "Sound"), i18nc("@title:group menu entries", "Notifications"), i18nc("@title:group menu entries", "Close"),
                          i18nc("search keywords", "context menu, right click, popup, reorder, order, remove, hide, mute, pin, jump list")] },
                { name: i18nc("@title:group menu entries", "Entries"), keys: ["MenuOrder", "MenuInline"],
                  words: [i18nc("@option where a menu entry is: in the submenu More", "Under More"), i18nc("@option where a menu entry is", "In the menu itself"),
                          i18nc("search keywords", "context menu, move, resize, maximize, minimize, keep above, keep below, fullscreen, titlebar, screencast, new window, desktop, activities")] },
                { name: i18n("Number of recent files"), keys: ["MenuRecentCount"],
                  words: [i18nc("search keywords", "documents, history, last opened, how many")] },
                { name: i18n("Your own entries"), control: i18n("Add an entry..."), keys: ["MenuOwn"],
                  words: [i18nc("search keywords", "custom, command, script, run, launch, action, process id, app id")] },
                { name: i18nc("@title:group menu to start from, a preset", "Start from"), keys: [],
                  words: [i18nc("search keywords", "preset, short, simple, plasma, task manager, reset")] }
            ]
        },
        {
            moduleId: "icons",
            text: i18n("Size & Zoom"),
            iconName: "zoom-in-symbolic",
            iconFallback: "zoom-in",
            tile: "blue",
            settings: [
                { name: i18n("Icon size"), keys: ["IconSize"], words: [i18nc("search keywords", "bigger, smaller, large, small, dock size, height")] },
                { name: i18n("Icon spacing"), keys: ["IconSpacing"], words: [i18nc("search keywords", "gap, distance, padding, between icons")] },
                { name: i18n("Too many icons"), keys: ["ShrinkToFit"],
                    words: [i18nc("@option:radio icons when there are too many", "Keep their size"), i18nc("@option:radio icons when there are too many", "Shrink to fit the screen"),
                        i18nc("search keywords", "full, crowded, long, overflow, cut off, automatic icon size")] },
                { name: i18n("Zoom factor"), keys: ["MaxZoomFactor"], words: [i18nc("search keywords", "magnification, magnify, hover, enlarge")] },
                { name: i18n("Zoom style"), keys: [],
                    words: [i18n("Krema"), i18n("Like macOS"), i18n("One at a time"), i18nc("search keywords", "preset, fisheye")] },
                { name: i18nc("@title:group shape of the zoom, noun", "Curve"), keys: ["ZoomShape", "ZoomCurve"],
                    words: [i18n("Fine-tune the curve"), i18nc("@option:radio shape of the zoom curve", "Bell"), i18nc("@option:radio shape of the zoom curve", "Dome"), i18nc("@option:radio shape of the zoom curve", "Straight"), i18nc("@option:radio shape of the zoom curve", "Custom"),
                        i18nc("search keywords", "zoom shape, bezier, cosine, gaussian, linear, wave, control points")] },
                { name: i18nc("@title:group what the neighbors do when an icon zooms", "Making room"), keys: ["ZoomStyle"],
                    words: [i18n("Neighbors move aside"), i18n("Icons overlap"), i18nc("search keywords", "parabolic, in place, magnification")] },
                { name: i18n("Zoom spread"), control: i18nc("@label how many neighbors zoom too, noun", "Spread"), keys: ["ZoomSpreadFactor"],
                    words: [i18nc("search keywords", "curve, wave, width, reach, range, neighbors, narrow, wide")] },
                { name: i18n("Zoom animation"), keys: ["ZoomAnimationPreset", "ZoomInDuration", "ZoomOutDuration", "ZoomInEasing", "ZoomOutEasing", "ZoomFollowDelay"],
                    words: [i18nc("@option:radio zoom animation", "Natural"), i18nc("@option:radio zoom animation", "Quick"), i18nc("@option:radio zoom animation", "Relaxed"), i18nc("@option:radio zoom animation", "Instant"), i18nc("@option:radio zoom animation", "Custom"), i18n("Zoom-in duration"),
                        i18n("Zoom-out duration"), i18n("Follow delay"), i18nc("search keywords", "speed, fast, slow, easing, curve, glide, smooth, follow the pointer, lag, trail")] }
            ]
        },
        {
            moduleId: "layout",
            text: i18nc("@title page of settings, noun", "Position"),
            iconName: "transform-move-symbolic",
            iconFallback: "transform-move",
            tile: "green",
            settings: [
                { name: i18n("Screen edge"), keys: ["Edge"],
                    words: [i18nc("@option:radio screen edge", "Top"), i18nc("@option:radio screen edge", "Bottom"), i18nc("@option:radio screen edge", "Left"), i18nc("@option:radio screen edge", "Right"),
                        i18nc("search keywords", "side, location, place, move, orientation, vertical, horizontal")] },
                { name: i18nc("@label the dock keeps a gap to the screen edge", "Floating"), keys: ["Floating"], words: [i18nc("search keywords", "attached, detached, lift, hover")] },
                { name: i18n("Floating margin"), keys: ["FloatingMargin"], words: [i18nc("search keywords", "gap, distance, offset, lift")] },
                { name: i18n("Measure gap from"), keys: ["FloatingMarginReference"],
                    words: [i18n("Ignores panels"), i18n("Shares the edge with panels"), i18n("Keeps clear of an always-visible panel"),
                        i18nc("search keywords", "taskbar, margin")] }
            ]
        },
        {
            moduleId: "panelstyle",
            text: i18nc("@title page of settings, noun", "Look"),
            iconName: "color-fill-symbolic",
            iconFallback: "color-fill",
            tile: "purple",
            settings: [
                { name: i18nc("@title:group background of the dock", "Material"), control: i18nc("@title:group background of the dock", "Style"), keys: ["BackgroundStyle"],
                    words: [i18nc("@option:radio material of the dock", "Match Plasma"), i18n("Smooth blur, like the Plasma panel"), i18nc("@option:radio material of the dock", "Transparent"), i18n("Only the icons"),
                        i18nc("@option:radio material of the dock", "Tinted"), i18n("Colored glass without blur"), i18nc("@option:radio material of the dock", "Acrylic"), i18n("Blur with a fine grain"),
                        i18n("Liquid Glass"), i18n("Bends what is behind"),
                        i18nc("search keywords", "panel style, background, theme, translucent, frosted, appearance"),
                        i18nc("search keywords", "refraction, refract, lens, macOS")] },
                { name: i18nc("@label strength of the blur, noun", "Blur"), keys: ["AcrylicBlur"],
                    words: [i18nc("@option:radio material of the dock", "Acrylic"), i18nc("search keywords", "blur, frost, frosted, clear, sharp, see-through, glass")] },
                { name: i18nc("@label how much the glass scatters light", "Diffusion"), keys: ["GlassDiffusion"],
                    words: [i18n("Liquid Glass"), i18nc("search keywords", "blur, diffuse, frost, frosted, clear, glass")] },
                { name: i18n("Corner radius"), keys: ["CornerRadius", "GlassCornerRadius"], words: [i18nc("search keywords", "rounded, round, square, shape")] },
                { name: i18n("Corner shape"), keys: ["CornerShape", "GlassCornerShape"],
                    words: [i18nc("@option:radio corner shape", "Round"), i18nc("@option:radio corner shape", "Smooth"),
                        i18nc("search keywords", "rounded, circle, curve, continuous, squircle, macOS")] },
                { name: i18n("Opacity"), keys: ["BackgroundOpacity"],
                    words: [i18nc("search keywords", "transparent, transparency, translucent, see-through, alpha, solid, clear")] },
                { name: i18n("Panel color"), keys: ["UseSystemColor", "UseAccentColor", "TintColor"],
                    words: [i18n("Tint color"), i18n("Use system color"), i18n("Use accent color"), i18nc("search keywords", "system, accent, colour, background, dark, light")] },
                { name: i18nc("@title:group outline of the dock, noun", "Border"), control: i18n("Panel border"), keys: ["BorderEnabled"],
                    words: [i18nc("@option:radio panel border", "Outline"), i18nc("search keywords", "frame, line, stroke, edge, contour")] },
                { name: i18n("Border width"), keys: ["BorderWidth"], words: [i18nc("search keywords", "outline, stroke, thickness, thick, thin, frame")] },
                { name: i18n("Border color"), keys: ["BorderColorSource", "BorderColor"],
                    words: [i18nc("search keywords", "outline, stroke, colour, accent, system, header, custom, transparent, alpha, frame")] },
                { name: i18n("Active window icon opacity"), keys: ["IconOpacityActive"],
                    words: [i18nc("@label how strongly the icons are drawn", "Icon presence"), i18nc("search keywords", "transparent, transparency, fade, dim")] },
                { name: i18n("Inactive window and launcher icon opacity"), keys: ["IconOpacityInactive"],
                    words: [i18nc("@label how strongly the icons are drawn", "Icon presence"), i18nc("search keywords", "transparent, transparency, fade, dim, background")] },
                { name: i18n("Minimized window icon opacity"), keys: ["IconOpacityMinimized"],
                    words: [i18nc("@label how strongly the icons are drawn", "Icon presence"), i18nc("search keywords", "transparent, transparency, fade, dim")] },
                { name: i18nc("@label how the icon fills its place, noun", "Icon fit"), control: i18n("Icon size normalization"), keys: ["IconNormalization"],
                    words: [i18nc("@option:radio icon sizes", "As shipped"), i18nc("@option:radio icon sizes", "Evened out"),
                        i18n("Keeps built-in margins"), i18n("Removes built-in margins"), i18nc("search keywords", "normalize, padding, uneven")] },
                { name: i18n("Icon scale"), keys: ["IconScale"], words: [i18nc("@label how the icon fills its place, noun", "Icon fit"), i18nc("search keywords", "size, padding, margin")] }
            ]
        },
        {
            moduleId: "shadow",
            text: i18n("Light & Shadow"),
            iconName: "weather-clear-symbolic",
            iconFallback: "weather-clear",
            tile: "orange",
            settings: [
                { name: i18n("Enable shadow"), keys: ["ShadowEnabled"], words: [i18nc("search keywords", "drop shadow, turn on, turn off")] },
                { name: i18n("Light position"), keys: ["ShadowLightX", "ShadowLightY"],
                    words: [i18n("Light X"), i18n("Light Y"), i18nc("search keywords", "lamp, sun, direction, angle")] },
                { name: i18n("Light height"), keys: ["ShadowLightZ"], words: [i18nc("search keywords", "lamp, sun, distance")] },
                { name: i18n("Light radius"), keys: ["ShadowLightRadius"], words: [i18nc("search keywords", "lamp, soft, softness, blur, sharp")] },
                { name: i18n("Panel elevation"), keys: ["ShadowElevation"], words: [i18nc("search keywords", "lift, depth, height, raise")] },
                { name: i18n("Icon elevation"), keys: ["ShadowIconElevation"], words: [i18n("Icon shadow"), i18nc("search keywords", "icon drop shadow, lift, depth, height, raise")] },
                { name: i18n("Shadow intensity"), keys: ["ShadowIntensity"],
                    words: [i18nc("@title:group strength of the shadow, noun", "Strength"), i18nc("search keywords", "dark, faint, opacity, strong")] },
                { name: i18n("Light mood"), keys: [],
                    words: [i18nc("@option:radio light mood", "Noon"), i18nc("@option:radio light mood", "Morning"), i18nc("@option:radio light mood", "Evening"), i18nc("@option:radio light mood", "Studio"), i18nc("@option:radio light mood", "Night"), i18nc("search keywords", "preset, lamp")] },
                { name: i18n("Shadow color"), keys: ["ShadowColor"], words: [i18nc("search keywords", "colour, tint")] }
            ]
        },
        {
            moduleId: "animations",
            text: i18n("Attention & Badges"),
            iconName: "notifications-symbolic",
            iconFallback: "preferences-desktop-notification",
            tile: "red",
            settings: [
                { name: i18n("Attention animation"), keys: ["AttentionAnimation"],
                    words: [i18nc("@option:radio attention animation, noun", "None"), i18nc("@option:radio attention animation, noun", "Bounce"), i18nc("@option:radio attention animation, noun", "Wiggle"), i18nc("@option:radio attention animation, noun", "Pulse"), i18nc("@option:radio attention animation, noun", "Glow"), i18nc("@option:radio attention animation, noun", "Dot color"), i18nc("@option:radio attention animation, noun", "Blink"),
                        i18nc("search keywords", "notifications, urgent, alert, shake, flash")] },
                { name: i18n("Attention duration"), keys: ["AttentionAnimationDuration"],
                    words: [i18nc("@title:group moment when the attention animation ends", "Dock calms down"), i18nc("search keywords", "time, how long, notifications, seconds")] },
                { name: i18nc("@title:group presets for the badges, noun", "Looks"), keys: [],
                  words: [i18n("Krema"), i18nc("@info search word, look of the badges", "Numbers"), i18nc("@info search word, look of the badges", "Calm"), i18nc("@info search word, look of the badges", "Large"), i18nc("search keywords", "preset, badges, theme")] },
                { name: i18n("Notification badge"), keys: ["BadgeDecoration"],
                  words: [i18nc("@option:radio style of a badge", "Number"), i18nc("@option:radio style of a badge", "Dot"), i18nc("@option:radio style of a badge", "Only when urgent"), i18n("Badges"), badgeWords,
                          // The names these settings had in earlier releases
                          i18n("Badge display"), i18n("Badge position"), i18n("Badge color"), i18nc("@info search word, a badge that is not shown", "Off"),
                          i18nc("@info search word, color of a badge", "Accent"), i18n("Use accent color"), i18nc("@info search word, place of a badge", "Top-Right"), i18nc("@info search word, place of a badge", "Top-Left"), i18nc("@info search word, place of a badge", "Auto (edge-aware)"),
                          i18nc("search keywords", "notifications, unread, count, counter")] },
                { name: i18n("Open windows"), keys: ["WindowDecoration"],
                  words: [i18nc("@option:radio style of a badge", "Dots"), i18nc("@option:radio style of a badge", "Number"), i18n("One per window, up to three"), i18n("Counts every window"), badgeWords,
                          i18nc("search keywords", "running indicator, dot, count, counter, window count")] },
                { name: i18n("Tray icon"), keys: ["StatusDecoration"],
                  words: [i18nc("@option:radio style of a badge", "Only when urgent"), badgeWords, i18nc("search keywords", "system tray, status, overlay")] },
                { name: i18n("Task progress"), keys: ["ProgressDecoration"],
                  words: [i18nc("@option:radio style of a badge", "Bar"), i18nc("@option:radio style of a badge", "Number"), badgeWords, i18nc("search keywords", "download, copy, percent")] },
                { name: i18n("Speaker badge"), keys: ["AudioDecoration"],
                  words: [badgeWords, i18nc("search keywords", "sound, audio, music, playing, volume, mute, indicator")] }
            ]
        },
        {
            moduleId: "behavior",
            text: i18nc("@title page of settings, noun", "Behavior"),
            iconName: "configure-symbolic",
            iconFallback: "configure",
            tile: "pink",
            settings: [
                { name: i18n("Visibility"), control: i18n("Visibility mode"), keys: ["VisibilityMode"],
                    words: [i18nc("@option:radio visibility", "Always visible"), i18n("Stays on screen"), i18nc("@option:radio visibility", "Auto hide"), i18n("Shows at the screen edge"),
                        i18nc("@option:radio visibility: hides when a window covers it", "Dodge windows"), i18n("Hides under windows"), i18nc("search keywords", "autohide, hidden, disappear, show")] },
                { name: i18n("Reserve screen space"), keys: ["ReserveScreenSpace"],
                    words: [i18n("Maximized windows avoid the dock"), i18nc("search keywords", "maximize, strut, cover")] },
                { name: i18n("Only dodge active window"), keys: ["DodgeActiveOnly"],
                    words: [i18n("When off, hides for any overlapping window")] },
                { name: i18n("Show delay"), keys: ["ShowDelay"], words: [i18nc("@title:group delays, noun", "Timing"), i18nc("search keywords", "time, speed, wait, reveal, appear")] },
                { name: i18n("Hide delay"), keys: ["HideDelay"], words: [i18nc("@title:group delays, noun", "Timing"), i18nc("search keywords", "time, speed, wait, autohide")] },
                { name: i18n("Reveal trigger"), keys: ["RevealTriggerLocation"],
                    words: [i18n("Screen edge"), i18n("Dock position"), i18n("When a panel shares the dock's edge"), i18nc("search keywords", "autohide, show")] },
                { name: i18n("Show the dock when a window is minimized"), keys: ["RevealOnMinimize"],
                    words: [i18n("When a window is minimized"), i18nc("search keywords", "minimize, animation, magic lamp, squash, reveal, autohide")] },
                { name: i18n("Show the dock when an app calls"), keys: ["RevealOnAttention"],
                    words: [i18n("When an app calls"), i18nc("search keywords", "attention, notification, urgent, demand, alert, reveal, autohide, do not disturb")] },
                { name: i18n("Reveal duration"), keys: ["AttentionRevealDuration"],
                    words: [i18n("When an app calls"), i18nc("@label moment on a timeline", "Dock hides again"), i18nc("@label moment on a timeline", "Once I answer"), i18nc("search keywords", "attention, notification, time, how long, seconds")] },
                { name: i18n("Single window click action"), keys: ["SingleWindowClickAction"],
                    words: [i18n("Clicking an app"), i18nc("@option:radio click action", "Activate window"), i18nc("@option:radio click action", "Minimize active window"), i18nc("search keywords", "mouse, focus")] },
                { name: i18n("Grouped window click action"), keys: ["GroupedWindowClickAction"],
                    words: [i18n("Clicking an app"), i18nc("@option:radio click action", "Cycle through windows"), i18nc("@option:radio click action", "Show window previews"), i18nc("@option:radio click action", "Minimize active window"),
                        i18nc("search keywords", "mouse, several windows, group")] }
            ]
        },
        {
            moduleId: "monitors",
            text: i18n("Displays & Desktops"),
            iconName: "monitor-symbolic",
            iconFallback: "video-display",
            tile: "indigo",
            settings: [
                { name: i18nc("@title:group monitors", "Displays"), control: i18n("Monitor mode"), keys: ["MonitorMode", "SelectedOutputs"],
                    words: [i18n("Primary display only"), i18n("All displays"), i18n("Follow active display"), i18n("Selected displays"),
                        i18nc("search keywords", "monitors, screens, multiple")] },
                { name: i18n("What the dock follows"), control: i18n("Follow trigger"), keys: ["FollowActiveTrigger"],
                    words: [i18nc("@option:radio what the dock follows", "Mouse position"), i18nc("@option:radio what the dock follows", "Active window focus"), i18nc("search keywords", "pointer, monitor, screen")] },
                { name: i18n("How it travels"), control: i18n("Screen transition"), keys: ["ScreenTransition"],
                    words: [i18nc("@option:radio how the dock moves to another display", "Fade"), i18nc("@option:radio how the dock moves to another display", "Slide"), i18nc("@option:radio how the dock moves to another display", "Instant"), i18nc("search keywords", "animation, speed, monitor")] },
                { name: i18n("Virtual desktops"), control: i18n("Display mode"), keys: ["VirtualDesktopMode"],
                    words: [i18nc("@option:radio windows of other desktops", "Show all windows"), i18nc("@option:radio windows of other desktops", "Dim other desktops"), i18nc("@option:radio windows of other desktops", "Current desktop only"), i18nc("search keywords", "workspaces")] },
                { name: i18n("Other desktop opacity"), keys: ["OtherDesktopOpacity"],
                    words: [i18n("Other desktops"), i18nc("search keywords", "transparent, transparency, dim, fade, workspaces")] }
            ]
        },
        {
            moduleId: "preview",
            text: i18n("Window Previews"),
            iconName: "view-preview-symbolic",
            iconFallback: "view-preview",
            tile: "teal",
            settings: [
                { name: i18n("Show window previews on hover"), keys: ["PreviewEnabled"],
                    words: [i18nc("search keywords", "thumbnails, popup, tooltip, turn on, turn off")] },
                { name: i18n("Preview style"), keys: ["PreviewStyle"], words: [i18nc("search keywords", "cards, floating, look, design, panel")] },
                { name: i18n("Preview animation"), keys: [],
                    words: [i18nc("@title:group motion of the window preview", "Animation"), i18nc("@option:radio animation of the window preview", "Slide"), i18nc("@option:radio animation of the window preview", "Grow"),
                        i18nc("@option:radio animation of the window preview", "Fade"), i18nc("search keywords", "preset, motion, effect, transition, turn off")] },
                { name: i18n("Opening and closing"), keys: ["PreviewOpenMotion"], words: [i18n("Fine-tune the animation"), i18nc("search keywords", "preview animation, motion, appear, disappear")] },
                { name: i18n("Moving to another app"), keys: ["PreviewSwitchMotion"], words: [i18nc("@option:radio animation of the window preview", "Glide"), i18n("Fine-tune the animation"), i18nc("search keywords", "preview animation, motion, glide, switch")] },
                { name: i18n("A window opens or closes"), keys: ["PreviewWindowMotion"], words: [i18nc("@option:radio animation of the window preview", "Make room"), i18n("Fine-tune the animation"), i18nc("search keywords", "preview animation, motion, new window, close")] },
                { name: i18n("Choosing a window"), keys: ["PreviewPickMotion"], words: [i18nc("@option:radio animation of the window preview", "Come forward"), i18n("Fine-tune the animation"), i18nc("search keywords", "preview animation, motion, click, activate, raise")] },
                { name: i18n("Animation speed"), keys: ["PreviewMotionSpeed"], words: [i18n("Fine-tune the animation"), i18nc("search keywords", "preview animation, fast, slow, duration")] },
                { name: i18n("Thumbnail width"), keys: ["PreviewThumbnailSize"], words: [i18nc("search keywords", "preview size, bigger, smaller, large")] },
                { name: i18n("Media controls"), keys: ["PreviewMediaControls"],
                    words: [i18nc("search keywords", "sound, audio, music, video, player, play, pause, skip, seek, volume")] },
                { name: i18n("Hover delay"), keys: ["PreviewHoverDelay"], words: [i18nc("@title:group delays, noun", "Timing"), i18nc("search keywords", "time, speed, wait, open")] },
                { name: i18n("Hide delay"), keys: ["PreviewHideDelay"], words: [i18nc("@title:group delays, noun", "Timing"), i18nc("search keywords", "time, speed, wait, close")] }
            ]
        },
        {
            moduleId: "about",
            text: i18nc("@title page of settings, noun", "About"),
            iconName: "help-about-symbolic",
            iconFallback: "help-about",
            tile: "gray",
            settings: [
                { name: i18nc("@title:group people", "Credits"), keys: [], words: [i18nc("search keywords", "authors, translators, developers")] },
                { name: i18nc("@label:listbox", "Language of Krema"), keys: ["Language"],
                    words: [i18nc("search keywords", "translation, locale, translate, correction")] },
                { name: i18n("KDE"), keys: [], words: [i18nc("@action:button", "Get Involved")] },
                { name: i18n("License"), keys: [], words: [i18n("Krema"), i18nc("search keywords", "version, homepage, report bug, help")] }
            ]
        }
    ]

    readonly property var pageUrls: ({
        "items": "settings/ItemsPage.qml",
        "menu": "settings/MenuPage.qml",
        "icons": "settings/IconsPage.qml",
        "layout": "settings/LayoutPage.qml",
        "panelstyle": "settings/PanelStylePage.qml",
        "shadow": "settings/ShadowPage.qml",
        "animations": "settings/AnimationsPage.qml",
        "behavior": "settings/BehaviorPage.qml",
        "monitors": "settings/MonitorsPage.qml",
        "preview": "settings/PreviewPage.qml",
        "about": "settings/AboutPage.qml"
    })

    // The lighter of the theme's two inks: symbols on the colored tiles.
    readonly property color tileInk: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Light
        ? Kirigami.Theme.backgroundColor : Kirigami.Theme.textColor

    function tileColor(name) {
        switch (name) {
        case "blue":
            return Kirigami.Theme.linkColor;
        case "green":
            return Kirigami.Theme.positiveTextColor;
        case "purple":
            return Kirigami.Theme.visitedLinkColor;
        case "orange":
            return Kirigami.Theme.neutralTextColor;
        case "red":
            return Kirigami.Theme.negativeTextColor;
        // The theme has no more hues of its own: blends of two.
        case "yellow":
            return Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.neutralTextColor, Kirigami.Theme.positiveTextColor, 0.4);
        case "coral":
            return Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.negativeTextColor, Kirigami.Theme.neutralTextColor, 0.5);
        case "pink":
            return Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.negativeTextColor, Kirigami.Theme.visitedLinkColor, 0.5);
        case "indigo":
            return Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.linkColor, Kirigami.Theme.visitedLinkColor, 0.5);
        case "teal":
            return Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.linkColor, Kirigami.Theme.positiveTextColor, 0.5);
        }
        return Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.5);
    }

    // Page components created on first use, keyed by module id.
    property var pageComponents: ({})
    property Component _shadowSceneComponent: null
    property Item _shadowScene: null
    property Item _shadowSceneHost: null

    // Words of the search text, without hyphens and signs like "&".
    readonly property var searchWords: searchField.text.toLowerCase().split(/\s+/)
        .map(word => word.replace(/[-\u2010-\u2014&,]/g, "")).filter(word => word.length > 0)
    // Module id -> its best matching setting, null if only the page's title
    // matches. Pages that do not match are missing.
    readonly property var searchMatches: {
        const matches = {};
        if (searchWords.length > 0) {
            for (const module of modules) {
                const setting = matchingSetting(module);
                if (setting !== undefined) {
                    matches[module.moduleId] = setting;
                }
            }
        }
        return matches;
    }
    // Entries matching the search text.
    readonly property var visibleModules: searchWords.length === 0 ? modules
        : modules.filter(entry => searchMatches[entry.moduleId] !== undefined)

    // Whether @p text has @p word inside one of its words, or starting at one
    // and running over spaces and hyphens ("autohide" finds "Auto hide").
    function textMatches(text, word) {
        return text.toLowerCase().split(",").some(phrase => {
            const parts = phrase.split(/[\s\-\u2010-\u2014&]+/);
            return parts.some((part, index) => part.includes(word) || parts.slice(index).join("").startsWith(word));
        });
    }

    // The setting of a page every search word matches: by its name if
    // possible, then by its other words, then together with the page's title.
    // null if the title alone matches, undefined if nothing does.
    function matchingSetting(module) {
        const allIn = texts => searchWords.every(word => texts.some(text => textMatches(text, word)));
        const names = setting => [setting.name, setting.control ?? ""];
        return module.settings.find(setting => allIn(names(setting)))
            ?? module.settings.find(setting => allIn(names(setting).concat(setting.words)))
            ?? (allIn([module.text]) ? null
                : module.settings.find(setting => allIn(names(setting).concat(setting.words, module.text))));
    }

    // Opens a page from the sidebar; a search result also points at the
    // setting that was found.
    function openEntry(entry) {
        const setting = searchMatches[entry.moduleId];
        openModule(entry.moduleId);
        highlightSetting(setting);
    }

    function highlightSetting(setting) {
        if (setting && contentLoader.item) {
            contentLoader.item.highlightSetting(setting.control ?? setting.name);
        }
    }

    // The page holding the settings @p keys (kcfg names), preferably the
    // current one; undefined for settings of no page.
    function moduleForKeys(keys) {
        const holds = module => module.settings.some(setting => setting.keys.some(key => keys.includes(key)));
        return modules.find(module => module.moduleId === currentModule && holds(module)) ?? modules.find(holds);
    }

    function undoChange() {
        if (SettingsWindow.canUndo) {
            stepHistory(SettingsWindow.undoKeys, () => SettingsWindow.undo());
        }
    }

    function redoChange() {
        if (SettingsWindow.canRedo) {
            stepHistory(SettingsWindow.redoKeys, () => SettingsWindow.redo());
        }
    }

    // A change on another page is shown where it happens: that page opens
    // first, then the step is taken and its setting pointed at.
    function stepHistory(keys, step) {
        const module = moduleForKeys(keys);
        if (!module || module.moduleId === currentModule) {
            contentLoader.item?.historyStepping(keys);
            step();
            return;
        }
        const setting = module.settings.find(entry => entry.keys.some(key => keys.includes(key)));
        openModule(module.moduleId);
        step();
        highlightSetting(setting);
    }

    // Shows or hides the inspector. The window widens by its width where the
    // screen has room, so the page keeps its size, and shrinks back after.
    function setExactValuesShown(shown) {
        if (shown === exactValuesShown) {
            return;
        }
        const growth = contentLoader.item?.inspectorWidth ?? 0;
        if (shown) {
            if (visibility === Window.Windowed && width + growth <= contentLoader.Screen.width) {
                _widthBeforeInspector = width;
                _inspectorGrowth = growth;
                width += growth;
            }
            exactValuesShown = true;
            return;
        }
        // Only what was really gained: the user may have resized meanwhile.
        const gained = inspectorRoom;
        exactValuesShown = false;
        if (gained > 0 && visibility === Window.Windowed) {
            width = Math.max(minimumWidth, width - gained);
        }
        _inspectorGrowth = 0;
    }

    // "aboutkde" is part of the About page; unknown ids (e.g. the former
    // "appearance" module) open Size & Zoom.
    function resolveModule(moduleId) {
        if (moduleId === "aboutkde") {
            return "about";
        }
        return modules.some(entry => entry.moduleId === moduleId) ? moduleId : "icons";
    }

    // Title of the page holding the settings @p keys (kcfg names).
    function pageTitleForKeys(keys) {
        return moduleForKeys(keys)?.text ?? "";
    }

    // Opens Exact Values with the field of DockSettings property @p key
    // focused; called by the handles and tracks of the pages.
    function focusExactValue(key) {
        const page = contentLoader.item;
        if (!page || !page.exactValues.some(entry => entry.key === key)) {
            return;
        }
        setExactValuesShown(true);
        page.focusExactValue(key);
    }

    // Called by SettingsWindow to select a page, also while already open.
    function openModule(moduleId) {
        const nextModule = resolveModule(moduleId);
        if (nextModule !== currentModule && _shadowSceneHost) {
            releaseShadowScene(_shadowSceneHost);
        }
        currentModule = nextModule;
    }

    function acquireShadowScene(hostItem) {
        if (!hostItem) {
            return null;
        }
        if (!_shadowScene) {
            if (!_shadowSceneComponent) {
                _shadowSceneComponent = Qt.createComponent(
                    Qt.resolvedUrl("settings/ShadowScene3D.qml"),
                    Component.PreferSynchronous,
                    root
                );
            }
            if (_shadowSceneComponent.status !== Component.Ready) {
                console.warn("Failed to load ShadowScene3D.qml:", _shadowSceneComponent.errorString());
                return null;
            }
            _shadowScene = _shadowSceneComponent.createObject(shadowScenePark, {
                "parked": true,
                "active": false
            });
            if (!_shadowScene) {
                return null;
            }
        }
        _shadowScene.anchors.fill = undefined;
        _shadowSceneHost = hostItem;
        _shadowScene.parent = hostItem;
        _shadowScene.anchors.fill = hostItem;
        _shadowScene.parked = false;
        _shadowScene.active = Qt.binding(() =>
            root._shadowSceneHost === hostItem
            && root.visible
            && root.visibility !== Window.Minimized);
        return _shadowScene;
    }

    function releaseShadowScene(hostItem) {
        if (!_shadowScene || _shadowSceneHost !== hostItem) {
            return;
        }
        _shadowSceneHost = null;
        _shadowScene.active = false;
        _shadowScene.parked = true;
        _shadowScene.anchors.fill = undefined;
        _shadowScene.parent = shadowScenePark;
    }

    function componentFor(moduleId) {
        if (!pageComponents[moduleId]) {
            pageComponents[moduleId] = Qt.createComponent(
                Qt.resolvedUrl(pageUrls[moduleId]),
                Component.PreferSynchronous,
                root
            );
        }
        return pageComponents[moduleId];
    }

    function moduleIndex(moduleId) {
        return visibleModules.findIndex(entry => entry.moduleId === moduleId);
    }

    Component.onCompleted: openModule(defaultModule)

    Connections {
        target: root
        enabled: !root.painted
        function onFrameSwapped() {
            root.painted = true
        }
    }

    // Escape clears the search first, then closes the window. Key
    // events not taken by the focused control propagate up to contentItem,
    // which also works while the window lacks shortcut focus.
    contentItem.Keys.onEscapePressed: {
        if (searchField.text.length > 0) {
            searchField.clear()
        } else {
            root.close()
        }
    }

    // Ctrl+F belongs to the search field.
    Shortcut {
        sequences: ["Ctrl+Z"]
        enabled: SettingsWindow.canUndo
        onActivated: root.undoChange()
    }
    Shortcut {
        sequences: ["Ctrl+Shift+Z"]
        enabled: SettingsWindow.canRedo
        onActivated: root.redoChange()
    }
    Shortcut {
        sequences: ["Ctrl+E"]
        enabled: (contentLoader.item?.exactValues.length ?? 0) > 0
        onActivated: root.setExactValuesShown(!root.exactValuesShown)
    }

    // Keeps ShadowScene3D's View3D bound to this QQuickWindow while open.
    // Unloading a View3D through a Loader clears window() before
    // ~QQuick3DViewport(), which schedules QQuick3DWindowAttachment::evaluateEol
    // on the GUI thread and frees backend material/root nodes while
    // QSGRenderThread still renders the sub-scenegraph. Same-window reparenting
    // never derefs the window; closing SettingsDialog invalidates the scenegraph
    // on the render thread before destroying window children.
    Item {
        id: shadowScenePark
        visible: false
        width: 0
        height: 0
        Accessible.ignored: true
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Sidebar: search pill on top, then one entry per page, the selected
        // one filled with the accent color.
        Rectangle {
            // Wider for the longer page names of some languages.
            Layout.preferredWidth: {
                const names = root.modules.map(entry => entryMetrics.advanceWidth(entry.text));
                const around = Kirigami.Units.iconSizes.smallMedium + Kirigami.Units.smallSpacing + Kirigami.Units.largeSpacing * 5;
                return Math.min(Kirigami.Units.gridUnit * 16, Math.max(Kirigami.Units.gridUnit * 13, Math.ceil(Math.max(...names)) + around));
            }
            Layout.fillHeight: true
            color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.03)

            FontMetrics {
                id: entryMetrics
                font: Kirigami.Theme.defaultFont
            }

            // Breeze moves the window on presses nothing accepts.
            MouseArea {
                anchors.fill: parent
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Kirigami.SearchField {
                    id: searchField
                    objectName: "settingsSearchField"
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.largeSpacing
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    Layout.bottomMargin: Kirigami.Units.smallSpacing
                    Accessible.name: i18n("Search settings")
                    // Suppress ActionTextField's floating "Ctrl+F" tooltip on both
                    // newer Kirigami (attached QQC2.ToolTip) and older Kirigami
                    // (child QQC2.ToolTip instance) while keeping SearchField's
                    // native Ctrl+F focus shortcut intact.
                    QQC2.ToolTip.visible: false
                    Component.onCompleted: {
                        for (let i = 0; i < data.length; ++i) {
                            const obj = data[i]
                            if (obj && obj.toString().indexOf("ToolTip") !== -1 && obj.visible !== undefined) {
                                obj.visible = false
                                obj.visibleChanged.connect(() => {
                                    if (obj.visible) {
                                        obj.visible = false
                                    }
                                })
                            }
                        }
                    }
                    // Filtering follows `text` live; only Return opens a
                    // match (the default auto-accept would switch pages
                    // while the user is still typing).
                    autoAccept: false

                    background: Rectangle {
                        radius: height / 2
                        color: Qt.alpha(Kirigami.Theme.textColor, searchField.hovered ? 0.1 : 0.07)
                        border.width: searchField.activeFocus ? 2 : 0
                        border.color: Kirigami.Theme.focusColor
                    }

                    // The shown page may not be among the results.
                    Keys.onDownPressed: {
                        sidebarList.forceActiveFocus(Qt.TabFocusReason)
                        if (sidebarList.currentIndex < 0) {
                            sidebarList.step(1)
                        }
                    }
                    KeyNavigation.tab: sidebarList
                    // Return opens the first match.
                    onAccepted: {
                        if (root.searchWords.length > 0 && root.visibleModules.length > 0) {
                            root.openEntry(root.visibleModules[0])
                        }
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    Layout.margins: Kirigami.Units.gridUnit
                    visible: root.visibleModules.length === 0
                    text: i18n("No results")
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)
                }

                QQC2.ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // The list follows the ScrollView's available width; the
                    // delegate already stops short of the side margins, so
                    // no horizontal scrollbar appears.
                    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                    ListView {
                        id: sidebarList

                        clip: true
                        model: root.visibleModules
                        // Only once the entries are there: the view creates the
                        // current one first, and assistive technology reads them
                        // in the order they were created.
                        property bool listed: false
                        onHeightChanged: if (!listed) Qt.callLater(list)
                        function list() {
                            if (height <= 0) return
                            forceLayout()
                            listed = true
                        }
                        currentIndex: listed ? root.moduleIndex(root.currentModule) : -1
                        activeFocusOnTab: true
                        keyNavigationEnabled: false
                        leftMargin: Kirigami.Units.largeSpacing
                        rightMargin: Kirigami.Units.largeSpacing
                        topMargin: Kirigami.Units.smallSpacing
                        bottomMargin: Kirigami.Units.largeSpacing
                        Accessible.role: Accessible.List
                        Accessible.name: i18n("Settings pages")

                        function step(delta) {
                            const count = root.visibleModules.length
                            if (count === 0) {
                                return
                            }
                            const index = Math.max(0, Math.min(count - 1, currentIndex + delta))
                            root.openEntry(root.visibleModules[index])
                            positionViewAtIndex(index, ListView.Contain)
                        }

                        Keys.onUpPressed: event => {
                            if (currentIndex <= 0) {
                                searchField.forceActiveFocus()
                            } else {
                                step(-1)
                            }
                        }
                        Keys.onDownPressed: step(1)
                        Keys.onReturnPressed: contentLoader.forceActiveFocus()
                        Keys.onEnterPressed: contentLoader.forceActiveFocus()

                        delegate: Item {
                            id: entryItem

                            required property var modelData
                            required property int index

                            // Name of the setting the search found here.
                            readonly property string foundSetting: root.searchMatches[modelData.moduleId]?.name ?? ""

                            // About sits apart from the settings.
                            readonly property real gap: modelData.moduleId === "about" && index > 0 ? Kirigami.Units.gridUnit : 0

                            width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
                            height: gap + entryDelegate.implicitHeight

                            QQC2.ItemDelegate {
                                id: entryDelegate

                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                topInset: 1
                                bottomInset: 1
                                leftInset: 0
                                rightInset: 0
                                topPadding: Kirigami.Units.smallSpacing + 1
                                bottomPadding: Kirigami.Units.smallSpacing + 1
                                leftPadding: Kirigami.Units.smallSpacing * 1.5
                                rightPadding: Kirigami.Units.smallSpacing * 1.5

                                text: entryItem.modelData.text
                                checkable: true
                                checked: entryItem.modelData.moduleId === root.currentModule
                                highlighted: checked
                                focusPolicy: Qt.NoFocus

                                Accessible.name: text
                                Accessible.description: entryItem.foundSetting.length > 0
                                    ? i18nc("@info %1 is a page, %2 a setting found on it", "Settings page: %1, %2", text, entryItem.foundSetting)
                                    : i18n("Settings page: %1", text)

                                // Clicking the selected entry must keep it checked.
                                onToggled: checked = Qt.binding(() => entryItem.modelData.moduleId === root.currentModule)
                                onClicked: root.openEntry(entryItem.modelData)

                                contentItem: RowLayout {
                                    spacing: Kirigami.Units.largeSpacing

                                    Rectangle {
                                        id: tile

                                        readonly property color base: root.tileColor(entryItem.modelData.tile)

                                        implicitWidth: Kirigami.Units.iconSizes.smallMedium + Kirigami.Units.smallSpacing
                                        implicitHeight: implicitWidth
                                        radius: Math.round(width * 0.26)
                                        gradient: Gradient {
                                            GradientStop { position: 0; color: Qt.lighter(tile.base, 1.12) }
                                            GradientStop { position: 1; color: Qt.darker(tile.base, 1.12) }
                                        }
                                        // Keeps the accent tile apart from the accent pill.
                                        border.width: entryDelegate.checked ? 1 : 0
                                        border.color: Qt.alpha(root.tileInk, 0.35)

                                        Kirigami.Icon {
                                            anchors.centerIn: parent
                                            width: Kirigami.Units.iconSizes.small
                                            height: width
                                            source: entryItem.modelData.iconName
                                            fallback: entryItem.modelData.iconFallback
                                            isMask: true
                                            color: root.tileInk
                                        }
                                    }

                                    ColumnLayout {
                                        id: entryLabels

                                        readonly property color ink: entryDelegate.checked
                                            ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor

                                        Layout.fillWidth: true
                                        spacing: 0

                                        QQC2.Label {
                                            Layout.fillWidth: true
                                            text: entryDelegate.text
                                            elide: Text.ElideRight
                                            color: entryLabels.ink
                                            Accessible.ignored: true
                                        }

                                        QQC2.Label {
                                            Layout.fillWidth: true
                                            visible: text.length > 0
                                            text: entryItem.foundSetting
                                            elide: Text.ElideRight
                                            font: Kirigami.Theme.smallFont
                                            color: Qt.alpha(entryLabels.ink, entryDelegate.checked ? 0.9 : 0.7)
                                            Accessible.ignored: true
                                        }
                                    }
                                }

                                background: Rectangle {
                                    radius: 8
                                    color: entryDelegate.checked ? Kirigami.Theme.highlightColor
                                        : Qt.alpha(Kirigami.Theme.textColor, entryDelegate.down ? 0.1 : entryDelegate.hovered ? 0.05 : 0)

                                    // Keyboard focus on the list marks the selected entry.
                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: 2
                                        visible: entryDelegate.checked && sidebarList.activeFocus
                                        radius: 6
                                        color: "transparent"
                                        border.width: 1
                                        border.color: Qt.alpha(Kirigami.Theme.highlightedTextColor, 0.8)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
        }

        // Content area
        Loader {
            id: contentLoader
            objectName: "settingsPageLoader"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            sourceComponent: root.currentModule.length > 0 ? root.componentFor(root.currentModule) : null
            transform: Translate { id: pageSettle }
            onLoaded: {
                pageEntrance.restart()
                // The focused control of the old page is gone and focus fell
                // back to the window's root item, above contentItem and its
                // Escape handler. The page takes it.
                if (!searchField.activeFocus && !sidebarList.activeFocus) {
                    forceActiveFocus()
                }
            }

            ParallelAnimation {
                id: pageEntrance

                NumberAnimation {
                    target: contentLoader
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: pageSettle
                    property: "y"
                    from: 8
                    to: 0
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.OutCubic
                }
            }
        }
    }
}
