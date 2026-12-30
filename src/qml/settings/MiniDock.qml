// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."
import "../panelshape.js" as PanelShape
import "../shadowgeometry.js" as ShadowGeometry
import "dockapps.js" as DockApps
import "../dividers.js" as Dividers

// Lifelike miniature of the dock: real theme icons on the panel background,
// drawn at `unit` preview pixels per real pixel. Every look property defaults
// to the live setting and can be overridden (e.g. a picker tile showing one
// option). Hovering the miniature zooms the icons under the pointer like the
// dock; `hoveredIndex` forces the zoom on one icon.
//
// Placed inside a DesktopStage it sits on the stage's screen edge:
//
//     DesktopStage {
//         id: stage
//         MiniDock {
//             unit: stage.unit
//             backdrop: stage.backdrop
//             active: stage.active
//         }
//     }
//
// `focusIcon`, `spacingMarker`, `panelItem` and `floatingMarker` are items
// whose geometry is the measured thing; pass them to DesktopStage's
// measurement overlay.
Item {
    id: dock

    /// Preview pixels per real pixel.
    property real unit: 1.0
    /// 0 Top, 1 Bottom, 2 Left, 3 Right.
    property int edge: DockSettings.edge

    property real iconSize: DockSettings.iconSize
    property real iconSpacing: DockSettings.iconSpacing
    property real maxZoomFactor: DockSettings.maxZoomFactor
    /// 0 Parabolic, 1 In place.
    property int zoomStyle: DockSettings.zoomStyle
    property real zoomSpreadFactor: DockSettings.zoomSpreadFactor
    /// 0 Bell, 1 Dome, 2 Straight, 3 Custom, with its control points (percent).
    property int zoomShape: DockSettings.zoomShape
    property list<int> zoomPoints: DockSettings.zoomCurve
    property real iconScale: DockSettings.iconScale
    property bool iconNormalization: DockSettings.iconNormalization
    /// Corner radius of the panel, in real pixels, and whether the corners are
    /// smooth instead of round.
    property real panelRadius: PanelShape.panelRadius(DockSettings, backgroundStyle, iconSize + 2 * Kirigami.Units.largeSpacing)
    property bool smoothCorners: PanelShape.smoothCorners(DockSettings, backgroundStyle)
    /// Radius of an outline around the panel, in real pixels. A Rectangle cannot
    /// draw smooth corners; this comes closest.
    readonly property real cornerRadius: smoothCorners ? PanelShape.circleRadius(panelRadius) : panelRadius
    /// Liquid Glass and Acrylic are drawn from what is behind them. Where that
    /// is not possible the dock only has a tone over KWin's blur; until the
    /// style is chosen, its preview shows what it normally becomes, since KWin
    /// loads the effect then.
    property bool materialDrawn: SettingsWindow.materialDrawn || DockSettings.backgroundStyle !== backgroundStyle
    property bool floating: DockSettings.floating
    property int floatingMargin: DockSettings.floatingMargin
    /// 0 Panel Inherit, 1 Transparent, 2 Tinted, 3 Acrylic, 4 Liquid Glass.
    property int backgroundStyle: DockSettings.backgroundStyle
    property real backgroundOpacity: DockSettings.backgroundOpacity
    /// Of Acrylic, in real pixels.
    property real acrylicBlur: DockSettings.acrylicBlur
    property bool useAccentColor: DockSettings.useAccentColor
    property bool useSystemColor: DockSettings.useSystemColor
    property color tintColor: DockSettings.tintColor
    property bool borderEnabled: DockSettings.borderEnabled && !glass
    property real borderWidth: DockSettings.borderWidth
    /// 0 System header, 1 Accent, 2 Custom.
    property int borderColorSource: DockSettings.borderColorSource
    property color borderColor: SettingsWindow.customBorderColor
    property real opacityActive: DockSettings.iconOpacityActive
    property real opacityInactive: DockSettings.iconOpacityInactive
    property real opacityMinimized: DockSettings.iconOpacityMinimized
    /// The lamp and the heights of the panel and of the icons above it, for
    /// their shadows; 0 for none.
    property real lightX: DockSettings.shadowLightX
    property real lightY: DockSettings.shadowLightY
    property real lightZ: DockSettings.shadowLightZ
    property real lightRadius: DockSettings.shadowLightRadius
    property color shadowColor: DockSettings.shadowColor
    property real shadowIntensity: DockSettings.shadowIntensity
    property real panelElevation: DockSettings.shadowEnabled && backgroundStyle !== 1 ? DockSettings.shadowElevation : 0
    property real iconElevation: DockSettings.shadowEnabled ? DockSettings.shadowIconElevation : 0
    /// See IconShadowLayer.
    property bool panelCatches: glass || background.acrylicDrawn || background.panelColor.a > 0
    property bool desktopCatches: true
    property bool footprintShown: true
    property bool shadedUnderPanel: false
    /// The panel's shadow falls on what the dock is on.
    property bool panelShadowShown: backdrop !== null
    /// That shadow is there, drawn here or by the page.
    property bool panelCasts: panelShadowShown
    /// For a page that shows the panel, the icons and their shadows apart.
    property bool panelShown: true
    property bool iconsShown: true

    /// The DecorationSet drawn around the icons.
    property var look: Decorations
    /// Open windows of every running app; 0 takes them from `apps`.
    property int windowsPerApp: 0
    /// Off hides the notification badges.
    property bool badges: true

    function _chatStateFor(data) {
        return data.chatUnreadState ?? data.chatState ?? 0
    }

    function _badgeCountFor(data) {
        const appCount = data.badge ?? 0
        const mentionCount = data.chatMentionCount ?? data.mentionCount ?? 0
        return appCount > 0 ? appCount : mentionCount > 0 ? mentionCount : 0
    }

    /// Dock entries: icon name, fallback icon, window state ("active",
    /// "inactive", "minimized" or "launcher"), badge count and the simulated
    /// internal padding (icon fill ratio) that icon size normalization removes.
    /// `windows` is the number of open windows (default 1).
    /// Defaults to the user's pinned apps and the Trash (`isTrash`), which is
    /// no app: it has no windows, attention or previews.
    property var apps: {
        const own = SettingsWindow.previewApps
        const shown = own && own.length > 0 ? own : fallbackApps
        return DockSettings.showTrash && SettingsWindow.trashAvailable ? DockApps.withTrash(shown, DockSettings.trashSlot) : shown
    }
    readonly property var fallbackApps: [
        { icon: "org.kde.dolphin", fallback: "system-file-manager", state: "inactive", windows: 3, badge: 0, padding: 1.0 },
        { icon: "org.kde.konsole", fallback: "utilities-terminal", state: "active", badge: 0, padding: 1.0 },
        { icon: "org.kde.kate", fallback: "accessories-text-editor", state: "minimized", badge: 0, padding: 0.82 },
        { icon: "firefox", fallback: "org.kde.falkon", state: "inactive", windows: 2, badge: 0, padding: 1.0 },
        { icon: "systemsettings", fallback: "preferences-system", state: "launcher", badge: 0, padding: 0.88 },
        { icon: "org.kde.discover", fallback: "system-software-install", state: "launcher", badge: 3, padding: 1.0 }
    ]

    /// App menu button beside the apps: -1 none, 0 at the start, 1 at the end.
    /// Icon indices below count it as an icon.
    property int appMenuPosition: -1
    readonly property var _icons: {
        const button = { icon: "applications-all", fallback: "start-here-kde", state: "launcher", badge: 0, padding: 1.0 }
        return appMenuPosition < 0 ? apps : (appMenuPosition === 0 ? [button].concat(apps) : apps.concat([button]))
    }
    /// Item drawn behind the dock (the stage wallpaper), blurred under the
    /// Panel Inherit and Acrylic styles. Must share the dock's parent
    /// coordinates with its origin at the parent's origin.
    property Item backdrop: null
    /// Looping demo animations may run (pause while the window is hidden).
    property bool active: true
    /// Icon zoomed as if hovered while the pointer is elsewhere (-1: none).
    property int hoveredIndex: -1
    /// Zoom the icons under the pointer while it is over the miniature.
    property bool followsPointer: true
    /// The panel normally poses with an icon magnified. The pointer then
    /// counts as over it up to the ends of the zoomed panel, whatever is
    /// zoomed at the moment.
    property bool posesZoomed: false
    /// Centre of the zoom in icons, for a picture that plays its own motion
    /// (NaN: none).
    property real playedSlot: NaN
    /// Zoom in and out on `focusIndex` in a loop (picker previews).
    property bool pulse: false
    /// For a panel that stands still while something moves on it: keeps the
    /// backdrop that KWin would blur as a picture, instead of blurring it for
    /// every frame. Without a GPU the blur is the most expensive part of one. A
    /// panel that moves or changes size gains nothing and pays for the extra
    /// texture. Not for Acrylic, whose grain belongs to the pixels of the window.
    property bool backdropCached: false
    /// Draw the focus icon as a running app at full opacity while the page
    /// magnifies it (`hoveredIndex` or `pulse`), so that the panel's edge
    /// does not show through the enlarged icon.
    property bool opaqueFocus: true
    /// Icon not drawn, for a page that draws its own animated copy in its
    /// place (-1: none), together with what surrounds it.
    property int hiddenIconIndex: -1
    /// That copy (an AttentionIconSample), whose shadow this dock draws.
    property Item standIn: null
    /// App that calls for attention (-1: none): its badge counts one more and,
    /// while `callPlaying`, its icon plays the attention animation.
    property int callingIndex: -1
    property bool callPlaying: false
    /// App that plays audio (-1: none). It carries the speaker badge.
    property int playingIndex: -1
    /// First app after the divider between pinned and running apps (-1:
    /// none), and how far the divider's gap is open, 0..1.
    property int zoneBoundary: -1
    property real zoneOpening: 0
    /// The same for the divider in front of what is at the end.
    property int restBoundary: -1
    property real restOpening: 0
    /// Margins of the two in percent of the icon size.
    property real zoneMargin: Dividers.launchersMargin(DockSettings)
    property real restMargin: Dividers.restMargin(DockSettings)

    /// Zoom transition timing: effective milliseconds and Easing.Type values.
    property int zoomInDuration: zoomProfile.effectiveZoomInDuration
    property int zoomOutDuration: zoomProfile.effectiveZoomOutDuration
    property int zoomInEasing: zoomProfile.zoomInEasingType
    property int zoomOutEasing: zoomProfile.zoomOutEasingType

    readonly property bool vertical: edge === 2 || edge === 3
    readonly property bool glass: backgroundStyle === 4
    readonly property int count: _icons.length
    readonly property int middleIndex: Math.floor(count / 2)
    /// Icon the measurement markers refer to.
    readonly property int focusIndex: hoveredIndex >= 0 ? Math.min(hoveredIndex, count - 1) : middleIndex
    /// The pointer is over the miniature.
    readonly property bool hovered: hoverArea.containsMouse

    /// Space between the icons and each end of the panel, in real pixels.
    readonly property real endPadding: PanelShape.endPadding(
        Math.min(panelRadius, iconSize / 2 + Kirigami.Units.largeSpacing), Kirigami.Units.largeSpacing)
    /// Length of the resting dock along its edge in real pixels.
    readonly property real restLengthReal: Math.max(
        count * iconSize + Math.max(0, count - 1) * iconSpacing + _gaps.reduce((sum, gap) => sum + gap.extra, 0) + 2 * endPadding,
        Kirigami.Units.gridUnit * 6)

    /// Bounds of the focus icon at its current zoom.
    readonly property Item focusIcon: {
        // itemAt() is not observable; re-evaluate when delegates change.
        if (repeater.count <= focusIndex) {
            return null
        }
        const slot = repeater.itemAt(focusIndex)
        return slot ? slot.iconBox : null
    }
    /// Bounds of the icon at `index` at its current zoom, or null.
    function iconItemAt(index) {
        if (index < 0 || index >= repeater.count) {
            return null
        }
        const slot = repeater.itemAt(index)
        return slot ? slot.iconBox : null
    }
    /// The gap after the focus icon (before it for the last icon).
    readonly property Item spacingMarker: spacingMarkerItem
    /// The panel background.
    readonly property Item panelItem: background
    /// The gap between the panel and the screen edge (floating).
    readonly property Item floatingMarker: floatingMarkerItem

    // Geometry in preview pixels. Padding and floating margin mirror
    // main.qml (largeSpacing around the icons) and DockView::floatingPadding.
    readonly property real iconPx: iconSize * unit
    readonly property real gapPx: iconSpacing * unit
    readonly property real padPx: Kirigami.Units.largeSpacing * unit
    readonly property real floatPx: floating ? floatingMargin * unit : 0
    readonly property real pitch: iconPx + gapPx
    // Extra space in front of the divided icons, as main.qml's taskZoneGap.
    readonly property var _gaps: [
        { boundary: zoneBoundary, margin: zoneMargin, opening: zoneOpening },
        { boundary: restBoundary, margin: restMargin, opening: restOpening },
    ].filter(gap => gap.boundary > 0 && gap.boundary < count && gap.opening > 0)
     .map(gap => ({
        boundary: gap.boundary,
        opening: gap.opening,
        extra: gap.opening * (Dividers.space(iconSize, gap.margin) - iconSpacing),
    }))
    readonly property real thickness: iconPx + 2 * padPx
    readonly property real length: restLengthReal * unit
    readonly property real restContentLength: count * iconPx + Math.max(0, count - 1) * gapPx
        + _gaps.reduce((sum, gap) => sum + gap.extra * unit, 0)
    readonly property real restStart: (length - restContentLength) / 2
    // How far zoomed icons reach past the panel, away from the edge.
    readonly property real zoomOverflow: iconPx * Math.max(0, maxZoomFactor - 1.0)

    width: vertical ? thickness : length
    height: vertical ? length : thickness
    x: parent ? (vertical ? (edge === 2 ? floatPx : parent.width - width - floatPx) : (parent.width - width) / 2) : 0
    y: parent ? (vertical ? (parent.height - height) / 2 : (edge === 0 ? floatPx : parent.height - height - floatPx)) : 0

    Accessible.ignored: true

    ZoomAnimationProfile {
        id: zoomProfile
    }

    // --- Hover zoom (same layout as the dock's computeDockZoom) ---

    property bool _pulseOn: false
    readonly property bool _following: followsPointer && hoverArea.containsMouse
    // The forced icon, -1 for none. One property, so that a release is never
    // seen as a move to the icon `focusIndex` falls back to.
    readonly property int _posedIndex: hoveredIndex >= 0 || _pulseOn ? focusIndex : -1
    readonly property bool _posed: _posedIndex >= 0
    readonly property bool zoomed: _following || _posed
    // Zoom centres are in icons (n = centre of icon n), so that a size or
    // spacing under the user's hand moves the zoomed icon at once.
    //
    // Where the pointer has the zoom. As in the dock, it glides after a
    // pointer that stays on the panel and starts at one that enters. A zoomed
    // pose never collapses, so there the zoom keeps gliding.
    PointerGlide {
        id: pointerGlide
        delay: zoomProfile.effectiveGlideDuration
    }
    property bool _tracking: false
    onFollowsPointerChanged: hoverArea.track()
    // The forced icon, and the share of the pointer (1) against it (0) in the
    // zoom's centre. Bound only until completion: once nothing holds the zoom
    // both keep their value, so it collapses where it last was.
    property real _poseSlot: focusIndex
    property real _pointerShare: _posed ? 0 : 1
    Behavior on _poseSlot {
        enabled: dock.zoomAmount > 0 && dock._pointerShare < 1
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
    }
    Behavior on _pointerShare {
        enabled: dock.zoomAmount > 0
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
    }
    function _holdZoom() {
        if (_posedIndex >= 0) {
            _poseSlot = _posedIndex
        }
        if (_following) {
            _pointerShare = 1
        } else if (_posedIndex >= 0) {
            _pointerShare = 0
        }
    }
    on_FollowingChanged: {
        if (!_following) {
            _tracking = false // the next entry places the zoom at the pointer
        }
        _holdZoom()
    }
    on_PosedIndexChanged: _holdZoom()
    Component.onCompleted: {
        _poseSlot = focusIndex
        _pointerShare = _posed && !_following ? 0 : 1
    }
    /// Centre of the zoom, in icons.
    readonly property real cursorSlot: !isNaN(playedSlot) ? playedSlot
        : _poseSlot + (pointerGlide.position - _poseSlot) * _pointerShare
    readonly property real cursor: _positionOf(cursorSlot)
    function _positionOf(slot) {
        return slot * pitch + iconPx / 2 + zoneGapsBefore(slot)
    }
    /// The dividers' space in front of an icon; part of one between two icons.
    function zoneGapsBefore(slot) {
        return _gapsBefore(slot) * unit
    }
    function _gapsBefore(slot) {
        return _gaps.reduce((sum, gap) => sum + gap.extra * Math.max(0, Math.min(1, slot - gap.boundary + 1)), 0)
    }
    // Inverse of _positionOf(); a divider's gap lies between two slots.
    function _slotAt(position) {
        const step = Math.max(1e-6, pitch)
        let fromFirst = position - iconPx / 2
        for (const gap of _gaps) {
            const intoGap = fromFirst - (gap.boundary - 1) * step
            const extra = gap.extra * unit
            if (intoGap <= 0) break
            if (intoGap < step + extra) return gap.boundary - 1 + intoGap / (step + extra)
            fromFirst -= extra
        }
        return fromFirst / step
    }

    // 0 = rest, 1 = full zoom.
    property real zoomAmount: zoomed && maxZoomFactor > 1.0 ? 1.0 : 0.0
    Behavior on zoomAmount {
        id: zoomBehavior
        enabled: dock.zoomInDuration > 0 || dock.zoomOutDuration > 0
        NumberAnimation {
            duration: zoomBehavior.targetValue > 0.5 ? dock.zoomInDuration : dock.zoomOutDuration
            easing.type: zoomBehavior.targetValue > 0.5 ? dock.zoomInEasing : dock.zoomOutEasing
        }
    }

    // Scales/offsets/growth from the same computeDockZoom the dock uses
    // (via SettingsWindow.zoomLayout), in the rest frame of the row
    // (0 = leading edge of the first icon; the panel's rest edges are the
    // background bounds). The growth is split between both ends, so far
    // icons and the background edges stay still while the pointer moves.
    //
    // In real pixels: a layout scales with its sizes, so `unit` needs no new
    // one. A stage that rescales while it is dragged changes it all the time.
    readonly property var zoomLayout: _layoutAt(cursorSlot, zoomAmount)
    function _layoutAt(slot, amount) {
        const content = count * iconSize + Math.max(0, count - 1) * iconSpacing + _gaps.reduce((sum, gap) => sum + gap.extra, 0)
        const start = (restLengthReal - content) / 2
        const cursor = slot * (iconSize + iconSpacing) + iconSize / 2 + _gapsBefore(slot)
        return SettingsWindow.zoomLayout(
            count, 0,
            iconSize, iconSpacing,
            _gaps[0]?.boundary ?? -1, _gaps[0]?.extra ?? 0,
            -start, content + start,
            1.0 + (maxZoomFactor - 1.0) * amount,
            zoomStyle, zoomSpreadFactor, zoomShape, zoomShape === 3 ? zoomPoints : [],
            amount > 0,
            cursor, -Infinity, Infinity,
            _gaps[1]?.boundary ?? -1, _gaps[1]?.extra ?? 0)
    }

    SequentialAnimation {
        id: pulseAnimation
        running: dock.pulse && dock.active && Kirigami.Units.longDuration > 0
        loops: Animation.Infinite
        onRunningChanged: if (!running) dock._pulseOn = false

        PauseAnimation { duration: 500 }
        PropertyAction { target: dock; property: "_pulseOn"; value: true }
        PauseAnimation { duration: dock.zoomInDuration + 700 }
        PropertyAction { target: dock; property: "_pulseOn"; value: false }
        PauseAnimation { duration: dock.zoomOutDuration }
    }
    function _restartPulse() {
        if (pulseAnimation.running) {
            pulseAnimation.restart()
        }
    }
    onZoomInDurationChanged: _restartPulse()
    onZoomOutDurationChanged: _restartPulse()

    // --- Running dots (DockItem.qml, kept readable on any panel) ---

    // The panel as seen over a mid-tone wallpaper.
    readonly property color _solidPanelColor: _composite(background.panelColor, "#808080")
    readonly property color _dotColor: _readableOnPanel(Qt.alpha(Kirigami.Theme.textColor, 0.8))
    readonly property color _minimizedDotColor: _readableOnPanel(Qt.alpha(Kirigami.Theme.textColor, 0.4))
    // The wallpaper shows through more than the panel does.
    readonly property bool _clearPanel: background.panelColor.a < 0.5

    function _mix(from, to, amount) {
        return Qt.rgba(from.r + (to.r - from.r) * amount,
                       from.g + (to.g - from.g) * amount,
                       from.b + (to.b - from.b) * amount, 1.0)
    }
    function _composite(top, bottom) {
        return _mix(Qt.color(bottom), top, top.a)
    }
    // WCAG relative luminance.
    function _luminance(c) {
        const linear = v => v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b)
    }
    /// `ink` on the panel, moved towards black or white until it stands out.
    /// A light ink stays light and a dark one dark wherever that can work.
    function _readableOnPanel(ink) {
        // Above the required 3:1, since the real wallpaper tints the panel.
        const wanted = 3.5
        const panel = _luminance(_solidPanelColor)
        const start = _composite(ink, _solidPanelColor)
        const whiteWorks = 1.05 / (panel + 0.05) >= wanted
        const blackWorks = (panel + 0.05) / 0.05 >= wanted
        const lighter = _luminance(start) > panel ? whiteWorks : !blackWorks
        const end = Qt.color(lighter ? "#ffffff" : "#000000")
        let result = start
        for (let step = 1; step <= 10; ++step) {
            const own = _luminance(result)
            if ((Math.max(own, panel) + 0.05) / (Math.min(own, panel) + 0.05) >= wanted) {
                break
            }
            result = _mix(start, end, step / 10)
        }
        return result
    }

    /// Part of the space beside the icons that the border takes, with 1 px
    /// clear of it (DockItem.qml).
    readonly property real borderReach: borderEnabled ? background.strokeWidth / unit + 1 : 0

    // --- Panel background (mirrors computeBackgroundColor()) ---

    // The dock's own shadow (dockShadow in main.qml) in real pixels, scaled
    // like the miniature.
    Loader {
        anchors.centerIn: background
        active: dock.panelShadowShown && dock.panelShown && dock.panelElevation > 0
        sourceComponent: ShaderEffect {
            property real panelWidth: background.width / dock.unit
            property real panelHeight: background.height / dock.unit
            property real cornerRadius: background.radius / dock.unit
            property real smoothCorners: dock.smoothCorners ? 1 : 0
            property real elevation: dock.panelElevation
            property real lightX: dock.lightX
            property real lightY: dock.lightY
            property real lightZ: dock.lightZ
            property real lightRadius: dock.lightRadius
            property real shadowR: dock.shadowColor.r
            property real shadowG: dock.shadowColor.g
            property real shadowB: dock.shadowColor.b
            property real shadowA: dock.shadowIntensity
            property real margin: ShadowGeometry.projectedMargin(
                panelWidth, panelHeight, elevation, lightX, lightY, lightZ, lightRadius)
            property real panelAlpha: background.edgeOpacity

            width: panelWidth + margin * 2
            height: panelHeight + margin * 2
            scale: dock.unit
            fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
            Accessible.ignored: true
        }
    }

    Item {
        id: background
        opacity: dock.panelShown ? 1 : 0

        readonly property bool refracting: dock.glass && dock.materialDrawn && dock.backdrop !== null
        readonly property bool acrylicDrawn: dock.backgroundStyle === 3 && dock.materialDrawn && dock.backdrop !== null
        /// KWin's blur is behind the panel.
        readonly property bool blurred: (dock.backgroundStyle === 0 || ((dock.backgroundStyle === 3 || dock.glass) && !dock.materialDrawn))
            && dock.backdrop !== null
        readonly property color baseColor: dock.backgroundStyle === 2 && !dock.useSystemColor
            ? dock.tintColor
            : dock.useAccentColor ? SettingsWindow.accentPanelColor
            : dock.backgroundStyle === 3 ? SettingsWindow.acrylicPanelColor
            : SettingsWindow.systemPanelColor
        readonly property color panelColor: Qt.alpha(baseColor, dock.backgroundStyle === 1 || dock.glass ? 0.0 : dock.backgroundOpacity)
        readonly property real radius: Math.min(dock.thickness / 2, dock.panelRadius * dock.unit)
        // How far around the panel the backdrop is read. The glass bends in
        // what lies there; KWin's blur leaves out what shows through a
        // translucent border (computeInnerRegion() in the dock).
        readonly property real backdropMargin: refracting ? 24 * dock.unit
            : dock.borderEnabled && !acrylicDrawn ? -strokeWidth : 0
        // Material and blur are drawn over the shadow here, unlike in the dock.
        readonly property real edgeOpacity: refracting || acrylicDrawn || (blurred && !dock.borderEnabled) ? 1 : surface.edgeOpacity
        // At least one pixel, so the border stays visible in small previews.
        readonly property real strokeWidth: Math.max(1, dock.borderWidth * dock.unit)

        // Rests on the panel extent and grows by the zoom layout's growth
        // on each side (Parabolic only; In place never grows it).
        readonly property real leadingGrowth: (dock.zoomLayout.leadingGrowth ?? 0) * dock.unit
        readonly property real trailingGrowth: (dock.zoomLayout.trailingGrowth ?? 0) * dock.unit

        x: dock.vertical ? 0 : -leadingGrowth
        y: dock.vertical ? -leadingGrowth : 0
        width: dock.vertical ? dock.thickness : dock.length + leadingGrowth + trailingGrowth
        height: dock.vertical ? dock.length + leadingGrowth + trailingGrowth : dock.thickness

        ShaderEffectSource {
            id: backdropSource
            visible: false
            sourceItem: background.blurred || background.acrylicDrawn || background.refracting ? dock.backdrop : null
            sourceRect: Qt.rect(dock.x + background.x - background.backdropMargin, dock.y + background.y - background.backdropMargin,
                                background.width + 2 * background.backdropMargin, background.height + 2 * background.backdropMargin)
            // All of them take their blur from the mipmaps.
            mipmap: true
        }

        Loader {
            // Like the inset of DockView::updateMaterial().
            readonly property real inset: dock.borderEnabled ? 0.5 / Screen.devicePixelRatio : 0
            anchors.fill: parent
            anchors.margins: inset
            active: background.acrylicDrawn
            sourceComponent: ShaderEffect {
                property real panelWidth: width
                property real panelHeight: height
                property real cornerRadius: Math.max(0, background.radius - parent.inset)
                property real smoothCorners: dock.smoothCorners ? 1 : 0
                property real unit: dock.unit
                property real backdropMargin: background.backdropMargin + parent.inset
                property color tint: background.baseColor
                property real luminosity: dock.backgroundOpacity
                property real colorBlend: dock.backgroundOpacity * (dock.useAccentColor ? 1 : SettingsWindow.acrylicColorRatio)
                property real blur: dock.acrylicBlur
                property Item backdrop: backdropSource
                fragmentShader: "qrc:/qml/shaders/acrylic_preview.frag.qsb"
                Accessible.ignored: true
            }
        }

        // What KWin's blur makes of the wallpaper.
        Item {
            id: blurFrame

            // Whole pixels of the stage, or the kept picture would be resampled
            // where it is drawn.
            readonly property real ratio: Screen.devicePixelRatio
            readonly property real startX: dock.x + background.x - background.backdropMargin
            readonly property real startY: dock.y + background.y - background.backdropMargin
            x: Math.floor(startX * ratio) / ratio - dock.x - background.x
            y: Math.floor(startY * ratio) / ratio - dock.y - background.y
            width: Math.ceil((startX + blur.width) * ratio) / ratio - Math.floor(startX * ratio) / ratio
            height: Math.ceil((startY + blur.height) * ratio) / ratio - Math.floor(startY * ratio) / ratio

            // An item of its own: Qt stretches a layer by a pixel when the x or
            // y of its item is not whole.
            Item {
                anchors.fill: parent
                layer.enabled: dock.backdropCached && background.blurred

                Loader {
                    id: blur
                    x: -background.backdropMargin - blurFrame.x
                    y: -background.backdropMargin - blurFrame.y
                    width: background.width + 2 * background.backdropMargin
                    height: background.height + 2 * background.backdropMargin
                    active: background.blurred
                    sourceComponent: ShaderEffect {
                        property real panelWidth: width
                        property real panelHeight: height
                        property real cornerRadius: Math.max(0, background.radius + background.backdropMargin)
                        property real smoothCorners: dock.smoothCorners ? 1 : 0
                        property real blurRadius: SettingsWindow.blurRadius * dock.unit
                        property real saturation: SettingsWindow.blurSaturation
                        property Item backdrop: backdropSource
                        fragmentShader: "qrc:/qml/shaders/blur_preview.frag.qsb"
                        Accessible.ignored: true
                    }
                }
            }
        }

        // The dock's own surface.
        PanelBackground {
            id: surface
            anchors.fill: parent
            fillColor: background.acrylicDrawn ? "transparent" : background.panelColor
            acrylic: dock.backgroundStyle === 3 && !background.acrylicDrawn
            materialColor: background.acrylicDrawn ? background.panelColor : "transparent"
            glassMode: !dock.glass ? PanelBackground.NoGlass
                : background.refracting ? PanelBackground.Preview : PanelBackground.Overlay
            glassBackdrop: backdropSource
            glassLight: SettingsWindow.glassLight
            glassDiffusion: DockSettings.glassDiffusion
            glassUnit: dock.unit
            cornerRadius: background.radius
            smoothCorners: dock.smoothCorners
            borderEnabled: dock.borderEnabled
            borderWidth: background.strokeWidth
            // Mirrors computeBorderColor().
            borderColor: dock.borderColorSource === 2 ? dock.borderColor
                : dock.borderColorSource === 1 ? SettingsWindow.accentPanelColor
                                               : SettingsWindow.systemPanelColor
        }
    }

    // --- Icons ---

    // Under all icons, so that no shadow falls on a neighbour (main.qml).
    Loader {
        id: iconShadows
        x: row.x
        y: row.y
        active: dock.iconElevation > 0 && dock.shadowIntensity > 0 && (dock.panelCatches || dock.desktopCatches)
        sourceComponent: IconShadowLayer {
            // Works in real pixels.
            transformOrigin: Item.TopLeft
            scale: dock.unit
            panel: Qt.rect((background.x - row.x) / dock.unit, (background.y - row.y) / dock.unit,
                           background.width / dock.unit, background.height / dock.unit)
            cornerRadius: Math.min(dock.thickness / 2 / dock.unit, dock.cornerRadius)
            panelCatches: dock.panelCatches
            desktopCatches: dock.desktopCatches
            footprintShown: dock.footprintShown
            panelCasts: dock.panelCasts
            shadedUnderPanel: dock.shadedUnderPanel
            iconsCover: dock.iconsShown
            lightX: dock.lightX
            lightY: dock.lightY
            lightZ: dock.lightZ
            lightRadius: dock.lightRadius
            shadowColor: dock.shadowColor
            intensity: dock.shadowIntensity
            panelElevation: dock.panelElevation
            iconElevation: dock.iconElevation
        }
    }

    // Static rest-position container (rest frame: its primary-axis origin is
    // the leading edge of the first icon). Zoom moves each slot explicitly.
    Item {
        id: row
        x: dock.vertical ? dock.padPx : dock.restStart
        y: dock.vertical ? dock.restStart : dock.padPx
        // Not hidden: the shadows take their outlines from the icons.
        opacity: dock.iconsShown ? 1 : 0

        Repeater {
            id: repeater
            model: dock._icons

            Item {
                id: slot

                required property var modelData
                required property int index

                readonly property real zoomScale: dock.zoomLayout.scales?.[index] ?? 1.0
                readonly property real zoomOffset: (dock.zoomLayout.offsets?.[index] ?? 0.0) * dock.unit
                // Kept, because the zoom moves the icon in every frame.
                readonly property real gapsBefore: dock.zoneGapsBefore(index)
                // Parabolic: the slot covers the zoomed icon's positional
                // extent; neighbours are pushed aside through zoomOffset.
                // In place: the slot keeps its rest size and the icon
                // magnifies over its neighbours (offsets are always 0).
                readonly property real slotLength: dock.zoomStyle === 1 ? dock.iconPx : dock.iconPx * zoomScale
                // Slot centre = rest centre + the layout's centre shift.
                readonly property real primaryCenter: index * dock.pitch + dock.iconPx / 2 + zoomOffset
                    + gapsBefore
                readonly property bool emphasized: dock.opaqueFocus && index === dock.focusIndex
                    && (dock.hoveredIndex >= 0 || dock.pulse)
                readonly property string windowState: {
                    const state = modelData.state ?? "launcher"
                    return emphasized && state !== "active" ? "inactive" : state
                }
                // 0 = opacity of the window state, 1 = opaque.
                property real emphasis: emphasized ? 1 : 0
                Behavior on emphasis {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
                readonly property bool calling: index === dock.callingIndex
                readonly property Item iconBox: box

                x: dock.vertical ? 0 : primaryCenter - slotLength / 2
                y: dock.vertical ? primaryCenter - slotLength / 2 : 0
                width: dock.vertical ? dock.iconPx : slotLength
                height: dock.vertical ? slotLength : dock.iconPx
                z: zoomScale

                // Zoomed icon bounds (no transform), centered on the slot
                // and growing away from the screen edge.
                Item {
                    id: box
                    width: dock.iconPx * slot.zoomScale
                    height: width
                    x: dock.vertical ? (dock.edge === 3 ? slot.width - width : 0) : (slot.width - width) / 2
                    y: dock.vertical ? (slot.height - height) / 2 : (dock.edge === 1 ? slot.height - height : 0)
                }

                // Cell rendered at the maximum zoom size and scaled down to
                // the current zoom, so magnified icons stay crisp.
                Item {
                    id: iconCell
                    readonly property real cellSize: dock.iconPx * Math.max(1.0, dock.maxZoomFactor)
                    x: box.x + (box.width - width) / 2
                    y: box.y + (box.height - height) / 2
                    width: cellSize
                    height: cellSize
                    scale: slot.zoomScale / Math.max(1.0, dock.maxZoomFactor)

                    Kirigami.Icon {
                        id: appIcon
                        anchors.centerIn: parent
                        // Simulated internal padding of padded icons, which
                        // icon size normalization removes in the dock.
                        readonly property real paddingRatio: dock.iconNormalization ? 1.0 : (slot.modelData.padding ?? 1.0)
                        width: parent.width * dock.iconScale * paddingRatio
                        height: width
                        source: slot.modelData.icon
                        fallback: slot.modelData.fallback ?? "application-x-executable"
                        visible: slot.index !== dock.hiddenIconIndex && !slot.calling
                        readonly property real stateOpacity: slot.windowState === "active" ? dock.opacityActive
                            : slot.windowState === "minimized" ? dock.opacityMinimized
                            : dock.opacityInactive
                        opacity: stateOpacity + (1 - stateOpacity) * slot.emphasis
                    }

                    Loader {
                        id: callingIcon
                        anchors.centerIn: parent
                        active: slot.calling
                        sourceComponent: AttentionIconSample {
                            width: appIcon.width
                            iconSource: appIcon.source
                            iconFallback: appIcon.fallback
                            baseOpacity: appIcon.opacity
                            edge: dock.edge
                            animationType: DockSettings.attentionAnimation
                            playing: dock.callPlaying
                        }
                    }
                }

                Loader {
                    parent: iconShadows.item
                    active: iconShadows.item !== null && (slot.index !== dock.hiddenIconIndex || dock.standIn !== null)
                    sourceComponent: IconShadow {
                        // Set while the icon plays an attention animation.
                        readonly property Item sample: slot.index === dock.hiddenIconIndex ? dock.standIn : callingIcon.item
                        // The page draws its copy at the size of the box.
                        readonly property real sampleScale: slot.index === dock.hiddenIconIndex ? 1 : iconCell.scale

                        lighting: iconShadows.item
                        icon: Qt.vector4d((slot.x + box.x + box.width / 2 + (sample?.bounceX ?? 0) * sampleScale) / dock.unit,
                                          (slot.y + box.y + box.height / 2 + (sample?.bounceY ?? 0) * sampleScale) / dock.unit,
                                          appIcon.width * iconCell.scale * (sample?.scale ?? 1) / dock.unit,
                                          (sample?.rotation ?? 0) * Math.PI / 180)
                        iconOpacity: sample?.icon.opacity ?? appIcon.opacity
                        outline: iconOutline

                        // A child: only an item of the window has a texture.
                        ShaderEffectSource {
                            id: iconOutline
                            sourceItem: sample?.icon ?? appIcon
                            textureSize: Qt.size(128, 128)
                            mipmap: true
                            visible: false
                        }
                    }
                }

                Loader {
                    z: 1
                    active: slot.index !== dock.hiddenIconIndex
                    sourceComponent: MiniDockDecorations {
                        miniDock: dock
                        zoomScale: slot.zoomScale
                        iconX: box.x
                        iconY: box.y
                        windowState: slot.windowState
                        windowCount: dock.windowsPerApp || (slot.modelData.windows ?? 1)
                        badgeCount: dock.badges ? dock._badgeCountFor(slot.modelData) + (slot.calling ? 1 : 0) : 0
                        chatState: dock.badges ? dock._chatStateFor(slot.modelData) : 0
                        urgent: dock.badges && slot.calling
                        attention: slot.calling && dock.callPlaying && DockSettings.attentionAnimation === 5
                        blinkOpacity: callingIcon.item?.dotBlinkOpacity ?? 1
                        audio: slot.index === dock.playingIndex ? 1 : 0
                    }
                }
            }
        }
    }

    // Dividers, each in the middle of its gap (DockDivider.qml).
    Repeater {
        model: dock._gaps.length

        Rectangle {
            required property int index
            readonly property var gap: dock._gaps[index] ?? null
            readonly property Item before: gap && repeater.count > gap.boundary ? repeater.itemAt(gap.boundary - 1) : null
            readonly property Item after: gap && repeater.count > gap.boundary ? repeater.itemAt(gap.boundary) : null
            readonly property real middle: !before || !after ? 0
                : dock.vertical ? (before.y + before.height + after.y) / 2
                : (before.x + before.width + after.x) / 2

            visible: before !== null && after !== null
            opacity: gap?.opening ?? 0
            x: row.x + (dock.vertical ? 0 : Math.round(middle - 0.5))
            y: row.y + (dock.vertical ? Math.round(middle - 0.5) : 0)
            width: dock.vertical ? dock.iconPx : 1
            height: dock.vertical ? 1 : dock.iconPx
            color: dock.backgroundStyle === 1 ? Dividers.bareInk
                : Dividers.ink(dock.glass ? !SettingsWindow.glassLight
                    : Kirigami.ColorUtils.brightnessForColor(background.baseColor) === Kirigami.ColorUtils.Dark)

            Rectangle {
                visible: dock.backgroundStyle === 1
                x: dock.vertical ? 0 : 1
                y: dock.vertical ? 1 : 0
                width: parent.width
                height: parent.height
                color: Dividers.bareEdge
            }
        }
    }

    // --- Measurement markers (geometry only, never drawn) ---

    Item {
        id: spacingMarkerItem
        readonly property int slotIndex: Math.max(0, Math.min(dock.focusIndex, dock.count - 2))
        readonly property Item slot: {
            if (repeater.count <= slotIndex) {
                return null
            }
            return repeater.itemAt(slotIndex)
        }
        x: row.x + (dock.vertical ? 0 : (slot ? slot.x + slot.width : 0))
        y: row.y + (dock.vertical ? (slot ? slot.y + slot.height : 0) : 0)
        width: dock.vertical ? dock.iconPx : dock.gapPx
        height: dock.vertical ? dock.gapPx : dock.iconPx
    }

    Item {
        id: floatingMarkerItem
        x: dock.vertical ? (dock.edge === 2 ? -dock.floatPx : dock.width) : dock.width / 2
        y: dock.vertical ? dock.height / 2 : (dock.edge === 0 ? -dock.floatPx : dock.height)
        width: dock.vertical ? dock.floatPx : 0
        height: dock.vertical ? 0 : dock.floatPx
    }

    // Pointer tracking over the panel plus the zoom overflow away from the
    // edge, which is the dock's input region while it is hovered. A panel
    // that poses zoomed is longer: covered at its full zoomed length, because
    // its ends draw back once the zoom is on an outer icon or released.
    MouseArea {
        id: hoverArea

        readonly property var pose: dock.posesZoomed && dock.maxZoomFactor > 1.0
            ? dock._layoutAt(dock.middleIndex, 1) : null
        readonly property real leading: (pose?.leadingGrowth ?? 0) * dock.unit
        readonly property real trailing: (pose?.trailingGrowth ?? 0) * dock.unit

        x: dock.vertical ? (dock.edge === 3 ? -dock.zoomOverflow : 0) : -leading
        y: dock.vertical ? -leading : (dock.edge === 1 ? -dock.zoomOverflow : 0)
        width: dock.width + (dock.vertical ? dock.zoomOverflow : leading + trailing)
        height: dock.height + (dock.vertical ? leading + trailing : dock.zoomOverflow)
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        function track() {
            if (dock.followsPointer && containsMouse) {
                const slot = dock._slotAt((dock.vertical ? mouseY + y : mouseX + x) - dock.restStart)
                // Past the resting panel an end of the pose zooms its icon.
                const target = pose ? Math.max(0, Math.min(dock.count - 1, slot)) : slot
                if (dock.zoomAmount > 0 && (dock._tracking || (dock._posed && dock._pointerShare > 0))) {
                    pointerGlide.moveTo(target)
                } else {
                    pointerGlide.position = target
                }
                dock._tracking = true
            }
        }
        // Entering does not report a position change.
        onEntered: track()
        onPositionChanged: track()
    }
}
