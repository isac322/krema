// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."
import "dockapps.js" as DockApps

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
    property real iconScale: DockSettings.iconScale
    property bool iconNormalization: DockSettings.iconNormalization
    property real cornerRadius: DockSettings.cornerRadius
    property bool floating: DockSettings.floating
    property int floatingMargin: DockSettings.floatingMargin
    /// 0 Panel Inherit, 1 Transparent, 2 Tinted, 3 Acrylic.
    property int backgroundStyle: DockSettings.backgroundStyle
    property real backgroundOpacity: DockSettings.backgroundOpacity
    property bool useAccentColor: DockSettings.useAccentColor
    property bool useSystemColor: DockSettings.useSystemColor
    property color tintColor: DockSettings.tintColor
    property bool borderEnabled: DockSettings.borderEnabled
    property real borderWidth: DockSettings.borderWidth
    /// 0 System header, 1 Accent, 2 Custom.
    property int borderColorSource: DockSettings.borderColorSource
    property color borderColor: SettingsWindow.customBorderColor
    property real opacityActive: DockSettings.iconOpacityActive
    property real opacityInactive: DockSettings.iconOpacityInactive
    property real opacityMinimized: DockSettings.iconOpacityMinimized
    property bool iconShadowEnabled: DockSettings.iconShadowEnabled
    /// 0 Number, 1 Dot, 2 Off.
    property int badgeDisplayMode: DockSettings.badgeDisplayMode
    /// 0 Top-Right, 1 Top-Left, 2 Auto (edge-aware).
    property int badgePosition: DockSettings.badgePosition
    property bool badgeUseAccentColor: DockSettings.badgeUseAccentColor
    property string badgeCustomColor: DockSettings.badgeCustomColor
    property bool audioIndicator: DockSettings.audioIndicator

    /// The dock's speaker badge, coming and going with a setting.
    component FadingBadge: SpeakerBadge {
        property bool shown: true
        objectName: "miniDockSpeakerBadge"
        opacity: shown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }
    }

    readonly property bool _badgeOnLeft: badgePosition === 1
        || (badgePosition === 2 && edge === 2)
    readonly property color _badgeBgColor: {
        if (badgeUseAccentColor) {
            return Kirigami.Theme.highlightColor
        }
        let str = badgeCustomColor ? badgeCustomColor.trim() : ""
        if (/^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/.test(str)) {
            return Qt.color(str)
        }
        return Kirigami.Theme.highlightColor
    }
    readonly property color _badgeTextColor: {
        if (badgeUseAccentColor) {
            return Kirigami.Theme.highlightedTextColor
        }
        return Kirigami.ColorUtils.brightnessForColor(_badgeBgColor) === Kirigami.ColorUtils.Light
            ? "#000000"
            : "#ffffff"
    }
    function _chatStateFor(data) {
        return data.chatUnreadState ?? data.chatState ?? 0
    }
    function _mentionCountFor(data) {
        return data.chatMentionCount ?? data.mentionCount ?? 0
    }
    function _badgeCountFor(data) {
        const appCount = data.badge ?? 0
        const mentionCount = _mentionCountFor(data)
        return appCount > 0 ? appCount : mentionCount > 0 ? mentionCount : 0
    }
    function _badgeColorFor(data) {
        const state = _chatStateFor(data)
        if (state === 2)
            return Kirigami.Theme.negativeTextColor
        if (state === 1)
            return Kirigami.Theme.linkColor
        return _badgeBgColor
    }
    function _badgeTextColorFor(data) {
        if (_chatStateFor(data) === 0 && badgeUseAccentColor)
            return Kirigami.Theme.highlightedTextColor
        const color = _badgeColorFor(data)
        return Kirigami.ColorUtils.brightnessForColor(color) === Kirigami.ColorUtils.Light
            ? "#000000"
            : "#ffffff"
    }
    /// Dock entries: icon name, fallback icon, window state ("active",
    /// "inactive", "minimized" or "launcher"), badge count and the simulated
    /// internal padding (icon fill ratio) that icon size normalization removes.
    /// Defaults to the user's pinned apps and the Trash (`isTrash`), which is
    /// no app: it has no windows, attention or previews.
    property var apps: {
        const own = SettingsWindow.previewApps
        const shown = own && own.length > 0 ? own : fallbackApps
        return DockSettings.showTrash && SettingsWindow.trashAvailable ? DockApps.withTrash(shown, DockSettings.trashSlot) : shown
    }
    readonly property var fallbackApps: [
        { icon: "org.kde.dolphin", fallback: "system-file-manager", state: "inactive", badge: 0, padding: 1.0 },
        { icon: "org.kde.konsole", fallback: "utilities-terminal", state: "active", badge: 0, padding: 1.0 },
        { icon: "org.kde.kate", fallback: "accessories-text-editor", state: "minimized", badge: 0, padding: 0.82 },
        { icon: "firefox", fallback: "org.kde.falkon", state: "inactive", badge: 0, padding: 1.0 },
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
    /// Draw the focus icon as a running app at full opacity while the page
    /// magnifies it (`hoveredIndex` or `pulse`), so that the panel's edge
    /// does not show through the enlarged icon.
    property bool opaqueFocus: true
    /// Icon not drawn, for a page that draws its own animated copy in its
    /// place (-1: none). Its cell, indicator and badge stay.
    property int hiddenIconIndex: -1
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

    /// Zoom transition timing: effective milliseconds and Easing.Type values.
    property int zoomInDuration: zoomProfile.effectiveZoomInDuration
    property int zoomOutDuration: zoomProfile.effectiveZoomOutDuration
    property int zoomInEasing: zoomProfile.zoomInEasingType
    property int zoomOutEasing: zoomProfile.zoomOutEasingType

    readonly property bool vertical: edge === 2 || edge === 3
    readonly property int count: _icons.length
    readonly property int middleIndex: Math.floor(count / 2)
    /// Icon the measurement markers refer to.
    readonly property int focusIndex: hoveredIndex >= 0 ? Math.min(hoveredIndex, count - 1) : middleIndex
    /// The pointer is over the miniature.
    readonly property bool hovered: hoverArea.containsMouse

    /// Length of the resting dock along its edge in real pixels.
    readonly property real restLengthReal: Math.max(
        count * iconSize + Math.max(0, count - 1) * iconSpacing + _zoneGapReal + 2 * Kirigami.Units.largeSpacing,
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
    readonly property bool _zoned: zoneBoundary > 0 && zoneBoundary < count && zoneOpening > 0
    // Extra gap before the divided apps, as main.qml's taskZoneGap.
    readonly property real _zoneGapReal: _zoned ? (iconSpacing + 1) * zoneOpening : 0
    readonly property real zoneGapPx: _zoneGapReal * unit
    readonly property real thickness: iconPx + 2 * padPx
    readonly property real length: restLengthReal * unit
    readonly property real restContentLength: count * iconPx + Math.max(0, count - 1) * gapPx + zoneGapPx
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
        return slot * pitch + iconPx / 2 + (_zoned ? zoneGapPx * Math.max(0, Math.min(1, slot - zoneBoundary + 1)) : 0)
    }
    // Inverse of _positionOf(); the divider's gap lies between two slots.
    function _slotAt(position) {
        const step = Math.max(1e-6, pitch)
        const fromFirst = position - iconPx / 2
        const intoGap = fromFirst - (zoneBoundary - 1) * step
        if (!_zoned || intoGap <= 0) {
            return fromFirst / step
        }
        return intoGap >= step + zoneGapPx ? (fromFirst - zoneGapPx) / step
            : zoneBoundary - 1 + intoGap / (step + zoneGapPx)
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
    readonly property var zoomLayout: _layoutAt(cursor, zoomAmount)
    function _layoutAt(position, amount) {
        return SettingsWindow.zoomLayout(
            count, 0,
            iconPx, gapPx,
            _zoned ? zoneBoundary : -1, zoneGapPx,
            -restStart, restContentLength + restStart,
            1.0 + (maxZoomFactor - 1.0) * amount,
            zoomStyle, zoomSpreadFactor,
            amount > 0,
            position, -Infinity, Infinity)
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

    /// How far the border pushes a dot of `width` in from its place between
    /// icon and panel edge (DockItem.qml).
    function indicatorLift(width) {
        return borderEnabled ? Math.max(0, background.strokeWidth + unit - (padPx - width) / 2) : 0
    }

    // --- Panel background (mirrors computeBackgroundColor()) ---

    Item {
        id: background

        readonly property bool blurred: (dock.backgroundStyle === 0 || dock.backgroundStyle === 3) && dock.backdrop !== null
        readonly property color baseColor: dock.backgroundStyle === 2 && !dock.useSystemColor
            ? dock.tintColor
            : (dock.useAccentColor ? SettingsWindow.accentPanelColor : SettingsWindow.systemPanelColor)
        readonly property color panelColor: Qt.alpha(baseColor, dock.backgroundStyle === 1 ? 0.0 : dock.backgroundOpacity)
        readonly property real radius: Math.min(dock.thickness / 2, dock.cornerRadius * dock.unit)
        // At least one pixel, so the border stays visible in small previews.
        readonly property real strokeWidth: Math.max(1, dock.borderWidth * dock.unit)

        // Rests on the panel extent and grows by the zoom layout's growth
        // on each side (Parabolic only; In place never grows it).
        readonly property real leadingGrowth: dock.zoomLayout.leadingGrowth ?? 0
        readonly property real trailingGrowth: dock.zoomLayout.trailingGrowth ?? 0

        x: dock.vertical ? 0 : -leadingGrowth
        y: dock.vertical ? -leadingGrowth : 0
        width: dock.vertical ? dock.thickness : dock.length + leadingGrowth + trailingGrowth
        height: dock.vertical ? dock.length + leadingGrowth + trailingGrowth : dock.thickness

        ShaderEffectSource {
            id: backdropSource
            visible: false
            sourceItem: background.blurred ? dock.backdrop : null
            sourceRect: Qt.rect(dock.x + background.x, dock.y + background.y, background.width, background.height)
        }

        // Blur only the fill, not what shows through a translucent border
        // (computeBlurRegion() in the dock).
        Item {
            id: backgroundMask
            anchors.fill: parent
            visible: false
            layer.enabled: background.blurred

            Rectangle {
                anchors.fill: parent
                anchors.margins: dock.borderEnabled ? background.strokeWidth : 0
                radius: Math.max(0, background.radius - anchors.margins)
                color: Kirigami.Theme.textColor
            }
        }

        MultiEffect {
            anchors.fill: parent
            visible: background.blurred
            source: backdropSource
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 1.0
            blurMax: 32
            maskEnabled: true
            maskSource: backgroundMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // The dock's own surface.
        PanelBackground {
            anchors.fill: parent
            fillColor: background.panelColor
            acrylic: dock.backgroundStyle === 3
            cornerRadius: background.radius
            borderEnabled: dock.borderEnabled
            borderWidth: background.strokeWidth
            // Mirrors computeBorderColor().
            borderColor: dock.borderColorSource === 2 ? dock.borderColor
                : dock.borderColorSource === 1 ? SettingsWindow.accentPanelColor
                                               : SettingsWindow.systemPanelColor
        }
    }

    // --- Icons ---

    // Shadows of all icons, so that none falls on a neighbour.
    Item {
        id: iconShadows
        x: row.x
        y: row.y
    }

    // Static rest-position container (rest frame: its primary-axis origin is
    // the leading edge of the first icon). Zoom moves each slot explicitly.
    Item {
        id: row
        x: dock.vertical ? dock.padPx : dock.restStart
        y: dock.vertical ? dock.restStart : dock.padPx

        Repeater {
            id: repeater
            model: dock._icons

            Item {
                id: slot

                required property var modelData
                required property int index

                readonly property real zoomScale: dock.zoomLayout.scales?.[index] ?? 1.0
                readonly property real zoomOffset: dock.zoomLayout.offsets?.[index] ?? 0.0
                // Parabolic: the slot covers the zoomed icon's positional
                // extent; neighbours are pushed aside through zoomOffset.
                // In place: the slot keeps its rest size and the icon
                // magnifies over its neighbours (offsets are always 0).
                readonly property real slotLength: dock.zoomStyle === 1 ? dock.iconPx : dock.iconPx * zoomScale
                // Slot centre = rest centre + the layout's centre shift.
                readonly property real primaryCenter: index * dock.pitch + dock.iconPx / 2 + zoomOffset
                    + (dock._zoned && index >= dock.zoneBoundary ? dock.zoneGapPx : 0)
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
                readonly property int chatState: dock._chatStateFor(modelData)
                readonly property bool calling: index === dock.callingIndex
                readonly property int badgeCount: dock._badgeCountFor(modelData) + (calling ? 1 : 0)
                readonly property bool numericBadge:
                    badgeCount > 0 && dock.badgeDisplayMode !== 2
                readonly property bool chatStateDot:
                    badgeCount === 0
                    && (chatState === 2
                        || (chatState === 1 && dock.badgeDisplayMode !== 2))
                readonly property bool showBadge: numericBadge || chatStateDot
                readonly property Item iconBox: box

                x: dock.vertical ? 0 : primaryCenter - slotLength / 2
                y: dock.vertical ? primaryCenter - slotLength / 2 : 0
                width: dock.vertical ? dock.iconPx : slotLength
                height: dock.vertical ? slotLength : dock.iconPx
                // A calling icon brings its own shadow: under its neighbours.
                z: calling && dock.iconShadowEnabled ? zoomScale - 0.001 : zoomScale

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
                            shadowed: dock.iconShadowEnabled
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
                    parent: iconShadows
                    active: dock.iconShadowEnabled
                    x: slot.x + iconCell.x
                    y: slot.y + iconCell.y
                    width: iconCell.width
                    height: iconCell.height
                    scale: iconCell.scale
                    sourceComponent: Item {
                        SampleShadow {
                            anchors.centerIn: parent
                            sampleIcon: appIcon
                            opacity: appIcon.opacity
                            visible: appIcon.visible
                        }
                    }
                }

                // Running indicator between the icon and the screen edge
                // (launchers have none).
                Rectangle {
                    objectName: "miniDockDot"
                    // "Dot color" calls with a red dot that swells as it blinks.
                    readonly property bool calls: slot.calling && dock.callPlaying && DockSettings.attentionAnimation === 5
                    readonly property real blinkOpacity: calls ? callingIcon.item?.dotBlinkOpacity ?? 1 : 1
                    readonly property real gap: (dock.padPx - width) / 2
                    readonly property real lift: dock.indicatorLift(width)
                    scale: calls ? 1 + 0.8 * (blinkOpacity - 0.3) / 0.7 : 1
                    opacity: blinkOpacity
                    visible: slot.windowState !== "launcher"
                    width: Math.max(2, Math.round((slot.windowState === "active" ? 4 : 3) * dock.unit))
                    height: width
                    radius: width / 2
                    x: dock.vertical ? (dock.edge === 2 ? -dock.padPx + gap + lift : slot.width + gap - lift) : (slot.width - width) / 2
                    y: dock.vertical ? (slot.height - height) / 2 : (dock.edge === 0 ? -dock.padPx + gap + lift : slot.height + gap - lift)
                    color: calls ? Kirigami.Theme.negativeTextColor
                        : slot.windowState === "minimized" ? dock._minimizedDotColor : dock._dotColor

                    // On a mostly clear panel the wallpaper decides the
                    // contrast: a faint halo in the opposite tone, thin
                    // enough for the dot itself to stay dominant. A dot the
                    // border pushed over the icon gets a ring instead.
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -(parent.lift > 0 ? Math.max(1, dock.unit) : Math.max(0.5, parent.width * 0.15))
                        z: -1
                        visible: parent.lift > 0 || background.panelColor.a < 0.5
                        radius: width / 2
                        color: parent.lift > 0 ? dock._solidPanelColor
                            : dock._luminance(parent.color) > 0.179 ? "#59000000" : "#40ffffff"
                    }
                }

                // In the corner the notification badge leaves free.
                FadingBadge {
                    z: 2
                    shown: dock.audioIndicator && slot.index === dock.playingIndex
                    iconWidth: box.width
                    x: dock._badgeOnLeft ? box.x + box.width - width : box.x
                    y: box.y
                }

                // Badge (DockItem.qml): number or dot at the icon's corner.
                Rectangle {
                    objectName: "miniDockBadge"
                    z: 2
                    visible: slot.showBadge
                    width: Math.round(box.width * (slot.numericBadge ? 0.38 : 0.18))
                    height: width
                    radius: width / 2
                    x: dock._badgeOnLeft ? box.x - width * 0.2 : box.x + box.width - width * 0.8
                    y: box.y - height * 0.2
                    color: dock._badgeColorFor(slot.modelData)

                    QQC2.Label {
                        objectName: "miniDockBadgeLabel"
                        visible: slot.numericBadge
                        anchors.centerIn: parent
                        width: parent.width - 2
                        height: parent.height - 2
                        text: slot.badgeCount > 99 ? "99+" : String(slot.badgeCount)
                        color: dock._badgeTextColorFor(slot.modelData)
                        font.pixelSize: Math.max(1, parent.height * 0.55)
                        font.bold: true
                        fontSizeMode: Text.Fit
                        minimumPixelSize: 4
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        Accessible.ignored: true
                    }
                }
            }
        }
    }

    // Divider between pinned and running apps, in the middle of their gap.
    Rectangle {
        readonly property Item before: dock._zoned && repeater.count > dock.zoneBoundary
            ? repeater.itemAt(dock.zoneBoundary - 1) : null
        readonly property Item after: dock._zoned && repeater.count > dock.zoneBoundary
            ? repeater.itemAt(dock.zoneBoundary) : null
        readonly property real middle: !before || !after ? 0
            : dock.vertical ? (before.y + before.height + after.y) / 2
            : (before.x + before.width + after.x) / 2
        readonly property real span: Math.min(dock.iconPx, Kirigami.Units.gridUnit * 2 * dock.unit)

        visible: before !== null && after !== null
        opacity: dock.zoneOpening
        x: row.x + (dock.vertical ? (dock.iconPx - width) / 2 : Math.round(middle - 0.5))
        y: row.y + (dock.vertical ? Math.round(middle - 0.5) : (dock.iconPx - height) / 2)
        width: dock.vertical ? span : 1
        height: dock.vertical ? 1 : span
        color: Qt.alpha(dock._dotColor, 0.5)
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
            ? dock._layoutAt(dock._positionOf(dock.middleIndex), 1) : null
        readonly property real leading: pose?.leadingGrowth ?? 0
        readonly property real trailing: pose?.trailingGrowth ?? 0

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
