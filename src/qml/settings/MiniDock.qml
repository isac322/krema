// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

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
    property bool macMagnification: DockSettings.macMagnification
    property real magnificationSize: DockSettings.magnificationSize
    /// 0 Parabolic, 1 In place.
    property int zoomStyle: DockSettings.zoomStyle
    readonly property real effectiveMaxZoom: macMagnification
        ? Math.max(1.0, magnificationSize / Math.max(1.0, iconSize))
        : maxZoomFactor
    /// 0 Parabolic, 1 In place, 2 macOS.
    readonly property int effectiveZoomStyle: macMagnification ? 2 : zoomStyle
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
    property real opacityActive: DockSettings.iconOpacityActive
    property real opacityInactive: DockSettings.iconOpacityInactive
    property real opacityMinimized: DockSettings.iconOpacityMinimized
    /// 0 Number, 1 Dot, 2 Off.
    property int badgeDisplayMode: DockSettings.badgeDisplayMode
    /// 0 Top-Right, 1 Top-Left, 2 Auto (edge-aware).
    property int badgePosition: DockSettings.badgePosition
    property bool badgeUseAccentColor: DockSettings.badgeUseAccentColor
    property string badgeCustomColor: DockSettings.badgeCustomColor

    /// Optional multi-section preview (Pinned | Recent & Running | Minimized & Trash)
    /// for Presets and Layout previews. Off by default so existing pages keep `apps`.
    property bool showSections: false
    property bool separateLaunchers: DockSettings.separateLaunchers
    property bool showRecentApps: DockSettings.showRecentApps
    property bool showMinimizedWindows: DockSettings.showMinimizedWindows
    property bool showTrash: DockSettings.showTrash
    property bool spaciousSeparators: DockSettings.spaciousSeparators
    property bool stillSeparators: DockSettings.stillSeparators
    property int separatorHeight: DockSettings.separatorHeight
    property bool singleRunningIndicator: DockSettings.singleRunningIndicator
    property int snapshotBadgeSize: DockSettings.snapshotBadgeSize
    property string trashIconTheme: DockSettings.trashIconTheme
    property int recentAppsCount: DockSettings.recentAppsCount
    property bool interactive: true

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
    property var apps: [
        { icon: "org.kde.dolphin", fallback: "system-file-manager", state: "inactive", badge: 0, padding: 1.0, windows: 1 },
        { icon: "org.kde.konsole", fallback: "utilities-terminal", state: "active", badge: 0, padding: 1.0, windows: 2 },
        { icon: "org.kde.kate", fallback: "accessories-text-editor", state: "minimized", badge: 0, padding: 0.82, windows: 1 },
        { icon: "firefox", fallback: "org.kde.falkon", state: "inactive", badge: 0, padding: 1.0, windows: 1 },
        { icon: "systemsettings", fallback: "preferences-system", state: "launcher", badge: 0, padding: 0.88, windows: 0 },
        { icon: "org.kde.discover", fallback: "system-software-install", state: "launcher", badge: 3, padding: 1.0, windows: 0 }
    ]

    readonly property bool _hasMiddleZone: showSections && (separateLaunchers || showRecentApps)
    readonly property bool _hasTrailingZone: showSections && (showMinimizedWindows || showTrash)
    readonly property int _closedRecentDemoCount: showRecentApps
        ? Math.min(3, Math.max(1, recentAppsCount - (separateLaunchers ? 1 : 0)))
        : 0
    readonly property int _middleCount: _hasMiddleZone ? ((separateLaunchers ? 1 : 0) + _closedRecentDemoCount) : 0
    readonly property int _middleBoundary: _hasMiddleZone ? 4 : -1
    readonly property int _trailingBoundary: _hasTrailingZone ? 4 + _middleCount : -1
    readonly property var _separatorBoundaries: {
        let b = []
        if (_middleBoundary > 0) b.push(_middleBoundary)
        if (_trailingBoundary > 0) b.push(_trailingBoundary)
        return b
    }
    readonly property var displayedApps: {
        if (!showSections || (!_hasMiddleZone && !_hasTrailingZone)) {
            return apps
        }
        let items = [
            { icon: "org.kde.dolphin", fallback: "system-file-manager", state: "inactive", badge: 0, padding: 1.0, windows: 1 },
            { icon: "org.kde.konsole", fallback: "utilities-terminal", state: "active", badge: 0, padding: 1.0, windows: 2 },
            { icon: "systemsettings", fallback: "preferences-system", state: "launcher", badge: 0, padding: 0.88, windows: 0 },
            { icon: "org.kde.discover", fallback: "system-software-install", state: "launcher", badge: 3, padding: 1.0, windows: 0 }
        ]
        if (_hasMiddleZone) {
            if (separateLaunchers) {
                items.push({ icon: "firefox", fallback: "org.kde.falkon", state: "inactive", badge: 0, padding: 1.0, windows: 1 })
            }
            const recentSamples = [
                { icon: "org.kde.kate", fallback: "accessories-text-editor", state: "launcher", badge: 0, padding: 0.82, windows: 0 },
                { icon: "org.kde.gwenview", fallback: "image-x-generic", state: "launcher", badge: 0, padding: 1.0, windows: 0 },
                { icon: "org.kde.ark", fallback: "package-x-generic", state: "launcher", badge: 0, padding: 1.0, windows: 0 }
            ]
            for (let i = 0; i < _closedRecentDemoCount; ++i) {
                items.push(recentSamples[i])
            }
        }
        if (_hasTrailingZone) {
            if (showMinimizedWindows) {
                items.push({ icon: "org.kde.dolphin", fallback: "system-file-manager", state: "launcher", badge: 0, padding: 1.0, windows: 0, kind: "minimized" })
            }
            if (showTrash) {
                items.push({ icon: "user-trash", fallback: "user-trash", state: "launcher", badge: 0, padding: 1.0, windows: 0, kind: "trash" })
            }
        }
        return items
    }

    /// Item drawn behind the dock (the stage wallpaper), blurred under the
    /// Panel Inherit and Acrylic styles. Must share the dock's parent
    /// coordinates with its origin at the parent's origin.
    property Item backdrop: null
    /// Looping demo animations may run (pause while the window is hidden).
    property bool active: true
    /// Icon zoomed as if hovered while the pointer is elsewhere (-1: none).
    property int hoveredIndex: -1
    /// Zoom in and out on `focusIndex` in a loop (picker previews).
    property bool pulse: false
    /// Icon not drawn, for a page that draws its own animated copy in its
    /// place (-1: none). Its cell, indicator and badge stay.
    property int hiddenIconIndex: -1

    /// Zoom transition timing: effective milliseconds and Easing.Type values.
    property int zoomInDuration: zoomProfile.effectiveZoomInDuration
    property int zoomOutDuration: zoomProfile.effectiveZoomOutDuration
    property int zoomInEasing: zoomProfile.zoomInEasingType
    property int zoomOutEasing: zoomProfile.zoomOutEasingType

    readonly property bool vertical: edge === 2 || edge === 3
    readonly property int count: displayedApps.length
    readonly property int middleIndex: Math.floor(count / 2)
    /// Icon the measurement markers refer to.
    readonly property int focusIndex: hoveredIndex >= 0 ? Math.min(hoveredIndex, count - 1) : middleIndex
    /// The pointer is over the miniature.
    readonly property bool hovered: hoverArea.containsMouse

    readonly property real _sepExtraReal: showSections
        ? (spaciousSeparators
            ? Math.max(iconSpacing + 1, 2 * Math.round(iconSize / 4) + 1 - iconSpacing)
            : iconSpacing + 1)
        : 0

    /// Length of the resting dock along its edge in real pixels.
    readonly property real restLengthReal: Math.max(
        count * iconSize + Math.max(0, count - 1) * iconSpacing
            + _separatorBoundaries.length * _sepExtraReal + 2 * Kirigami.Units.largeSpacing,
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
    readonly property real _sepThickness: Math.max(1, unit)
    readonly property real _sepExtraGap: showSections
        ? (spaciousSeparators
            ? Math.max(gapPx + _sepThickness, 2 * Math.round(iconPx / 4) + _sepThickness - gapPx)
            : gapPx + _sepThickness)
        : 0
    readonly property real _totalSepGap: _separatorBoundaries.length * _sepExtraGap
    function _gapBefore(idx) {
        let g = 0
        if (_middleBoundary > 0 && idx >= _middleBoundary) g += _sepExtraGap
        if (_trailingBoundary > 0 && idx >= _trailingBoundary) g += _sepExtraGap
        return g
    }
    function _cursorWithoutGaps(c) {
        let adjusted = c
        let prev = 0
        for (let i = 0; i < _separatorBoundaries.length; ++i) {
            const b = _separatorBoundaries[i]
            const gapStart = b * pitch - gapPx / 2 + prev
            adjusted -= Math.max(0, Math.min(_sepExtraGap, c - gapStart))
            prev += _sepExtraGap
        }
        return adjusted
    }
    readonly property real thickness: iconPx + 2 * padPx
    readonly property real length: restLengthReal * unit
    readonly property real restContentLength: count * iconPx + Math.max(0, count - 1) * gapPx + _totalSepGap
    readonly property real restStart: (length - restContentLength) / 2
    // How far zoomed icons reach past the panel, away from the edge.
    readonly property real zoomOverflow: iconPx * Math.max(0, effectiveMaxZoom - 1.0)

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
    readonly property bool zoomed: hoverArea.containsMouse || hoveredIndex >= 0 || _pulseOn
    readonly property real _staticCursor: focusIndex * pitch + _gapBefore(focusIndex) + iconPx / 2
    // Cursor in rest-row coordinates (0 = start of the first icon). Kept when
    // the pointer leaves so the zoom collapses where it left, as in the dock.
    property real _mouseCursor: _staticCursor
    // Not readonly: the Behavior intercepts its writes.
    property real cursor: hoverArea.containsMouse ? _mouseCursor : _staticCursor
    Behavior on cursor {
        enabled: !hoverArea.containsMouse
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
    }

    // 0 = rest, 1 = full zoom.
    property real zoomAmount: zoomed && effectiveMaxZoom > 1.0 ? 1.0 : 0.0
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
    readonly property var zoomLayout: SettingsWindow.zoomLayout(
        count, 0,
        iconPx, gapPx,
        -1, 0,
        -restStart, restContentLength + restStart,
        1.0 + (effectiveMaxZoom - 1.0) * zoomAmount,
        effectiveZoomStyle,
        zoomAmount > 0,
        _cursorWithoutGaps(cursor), -Infinity, Infinity)

    SequentialAnimation {
        id: pulseAnimation
        running: dock.pulse && dock.active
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

    // --- Panel background (mirrors computeBackgroundColor()) ---

    Item {
        id: headerColors
        visible: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Header
        Kirigami.Theme.inherit: false
    }

    Item {
        id: accentColors
        visible: false
        Kirigami.Theme.colorSet: Kirigami.Theme.Selection
        Kirigami.Theme.inherit: false
    }

    Item {
        id: background

        readonly property bool blurred: (dock.backgroundStyle === 0 || dock.backgroundStyle === 3) && dock.backdrop !== null
        readonly property color baseColor: dock.backgroundStyle === 2 && !dock.useSystemColor
            ? dock.tintColor
            : (dock.useAccentColor ? accentColors.Kirigami.Theme.backgroundColor
                                   : headerColors.Kirigami.Theme.backgroundColor)
        readonly property color panelColor: Qt.alpha(baseColor, dock.backgroundStyle === 1 ? 0.0 : dock.backgroundOpacity)
        readonly property real radius: Math.min(dock.thickness / 2, dock.cornerRadius * dock.unit)

        // Rests on the panel extent and grows by the zoom layout's growth
        // on each side (Parabolic only; In place never grows it).
        readonly property real leadingGrowth: dock.zoomLayout.leadingGrowth ?? 0
        readonly property real trailingGrowth: dock.zoomLayout.trailingGrowth ?? 0

        x: dock.vertical ? 0 : -leadingGrowth
        y: dock.vertical ? -leadingGrowth : 0
        width: dock.vertical ? dock.thickness : dock.length + leadingGrowth + trailingGrowth
        height: dock.vertical ? dock.length + leadingGrowth + trailingGrowth : dock.thickness
        visible: dock.backgroundStyle !== 1

        ShaderEffectSource {
            id: backdropSource
            visible: false
            sourceItem: background.blurred ? dock.backdrop : null
            sourceRect: Qt.rect(dock.x + background.x, dock.y + background.y, background.width, background.height)
        }

        Rectangle {
            id: backgroundMask
            anchors.fill: parent
            visible: false
            radius: background.radius
            color: Kirigami.Theme.textColor
            layer.enabled: background.blurred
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

        Rectangle {
            anchors.fill: parent
            visible: dock.backgroundStyle !== 3
            radius: background.radius
            color: background.panelColor
        }

        // Acrylic: the dock's own tint + noise overlay (see main.qml).
        ShaderEffect {
            anchors.fill: parent
            visible: dock.backgroundStyle === 3
            property real tintR: background.panelColor.r
            property real tintG: background.panelColor.g
            property real tintB: background.panelColor.b
            property real tintOpacity: background.panelColor.a
            property real noiseStrength: 0.02
            property real resX: width
            property real resY: height
            property real cornerRadius: background.radius
            fragmentShader: "qrc:/qml/shaders/acrylic_overlay.frag.qsb"
        }
    }

    // --- Icons ---

    // Static rest-position container (rest frame: its primary-axis origin is
    // the leading edge of the first icon). Zoom moves each slot explicitly.
    Item {
        id: row
        x: dock.vertical ? dock.padPx : dock.restStart
        y: dock.vertical ? dock.restStart : dock.padPx

        Repeater {
            id: repeater
            model: dock.displayedApps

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
                readonly property real slotLength: dock.effectiveZoomStyle === 1 ? dock.iconPx : dock.iconPx * zoomScale
                // Slot centre = rest centre + fixed section gap + the layout's centre shift.
                readonly property real primaryCenter: index * dock.pitch + dock._gapBefore(index) + dock.iconPx / 2 + zoomOffset
                readonly property string windowState: modelData.state ?? "launcher"
                readonly property string itemKind: modelData.kind ?? "app"
                readonly property int dotCount: windowState === "launcher" || itemKind !== "app"
                    ? 0
                    : (dock.singleRunningIndicator ? 1 : Math.min(3, Math.max(1, modelData.windows ?? 1)))
                readonly property int chatState: dock._chatStateFor(modelData)
                readonly property int badgeCount: dock._badgeCountFor(modelData)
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
                    readonly property real cellSize: dock.iconPx * Math.max(1.0, dock.effectiveMaxZoom)
                    x: box.x + (box.width - width) / 2
                    y: box.y + (box.height - height) / 2
                    width: cellSize
                    height: cellSize
                    scale: slot.zoomScale / Math.max(1.0, dock.effectiveMaxZoom)
                    visible: slot.index !== dock.hiddenIconIndex

                    Kirigami.Icon {
                        anchors.centerIn: parent
                        visible: slot.itemKind !== "minimized"
                        // Simulated internal padding of padded icons, which
                        // icon size normalization removes in the dock.
                        readonly property real paddingRatio: dock.iconNormalization ? 1.0 : (slot.modelData.padding ?? 1.0)
                        width: parent.width * dock.iconScale * paddingRatio
                        height: width
                        source: slot.itemKind === "trash" && typeof DockSections !== "undefined"
                            ? DockSections.trashIconForTheme(dock.trashIconTheme, false)
                            : slot.modelData.icon
                        fallback: slot.modelData.fallback ?? "application-x-executable"
                        opacity: slot.windowState === "active" ? dock.opacityActive
                            : slot.windowState === "minimized" ? dock.opacityMinimized
                            : dock.opacityInactive
                    }

                    // Miniature minimized-window snapshot card with app icon badge.
                    Item {
                        anchors.centerIn: parent
                        visible: slot.itemKind === "minimized"
                        width: parent.width * dock.iconScale * 0.92
                        height: width

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: parent.height * 0.72
                            radius: Math.max(2, width * 0.08)
                            color: Kirigami.Theme.backgroundColor
                            border.width: 1
                            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.22)
                            clip: true

                            Rectangle {
                                anchors.top: parent.top
                                anchors.left: parent.left
                                anchors.right: parent.right
                                height: Math.max(2, parent.height * 0.22)
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
                            }
                            Column {
                                anchors.fill: parent
                                anchors.topMargin: Math.max(3, parent.height * 0.3)
                                anchors.margins: Math.max(2, parent.width * 0.1)
                                spacing: Math.max(1, parent.height * 0.08)
                                Rectangle {
                                    width: parent.width * 0.65
                                    height: Math.max(1, parent.height * 0.12)
                                    radius: height / 2
                                    color: Qt.alpha(Kirigami.Theme.textColor, 0.24)
                                }
                                Rectangle {
                                    width: parent.width * 0.85
                                    height: Math.max(1, parent.height * 0.12)
                                    radius: height / 2
                                    color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
                                }
                            }
                        }

                        Kirigami.Icon {
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.margins: Math.max(1, parent.width * 0.04)
                            width: parent.width * Math.max(0.2, Math.min(0.55, dock.snapshotBadgeSize / 100))
                            height: width
                            source: slot.modelData.icon
                            fallback: slot.modelData.fallback ?? "application-x-executable"
                        }
                    }
                }

                // Running indicator between the icon and the screen edge
                // (launchers have none).
                Item {
                    id: indicatorHolder
                    readonly property real dotSize: dock.singleRunningIndicator
                        ? Math.max(2, Math.round(dock.iconPx * 4 / 48))
                        : Math.max(2, Math.round(dock.iconPx / 10))
                    readonly property real gap: (dock.padPx - dotSize) / 2
                    readonly property bool darkDock: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Dark
                    visible: slot.dotCount > 0
                    width: dock.vertical ? dotSize : indicatorFlow.implicitWidth
                    height: dock.vertical ? indicatorFlow.implicitHeight : dotSize
                    x: dock.vertical ? (dock.edge === 2 ? -dock.padPx + gap : slot.width + gap) : (slot.width - width) / 2
                    y: dock.vertical ? (slot.height - height) / 2 : (dock.edge === 0 ? -dock.padPx + gap : slot.height + gap)

                    Grid {
                        id: indicatorFlow
                        columns: dock.vertical ? 1 : Math.max(1, slot.dotCount)
                        spacing: Math.max(1, Math.round(indicatorHolder.dotSize * 0.5))

                        Repeater {
                            model: slot.dotCount
                            Rectangle {
                                width: indicatorHolder.dotSize
                                height: width
                                radius: width / 2
                                color: dock.singleRunningIndicator
                                    ? Kirigami.Theme.textColor
                                    : (slot.windowState === "active" ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor)
                                opacity: dock.singleRunningIndicator
                                    ? (indicatorHolder.darkDock ? 0.6 : 0.9)
                                    : (slot.windowState === "active" ? 1.0 : slot.windowState === "minimized" ? 0.35 : 0.6)
                            }
                        }
                    }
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

        // Section dividers (shown in multi-section preview).
        Repeater {
            model: dock._separatorBoundaries
            delegate: Rectangle {
                required property int modelData
                readonly property int b: modelData
                readonly property Item leftSlot: b > 0 && b - 1 < repeater.count ? repeater.itemAt(b - 1) : null
                readonly property Item rightSlot: b < repeater.count ? repeater.itemAt(b) : null
                readonly property real leftFar: leftSlot
                    ? (dock.vertical ? leftSlot.y + leftSlot.height : leftSlot.x + leftSlot.width)
                    : 0
                readonly property real rightNear: rightSlot
                    ? (dock.vertical ? rightSlot.y : rightSlot.x)
                    : 0
                readonly property real primaryMid: (leftFar + rightNear) / 2
                readonly property real avgScale: dock.stillSeparators
                    ? 1.0
                    : (((leftSlot ? leftSlot.zoomScale : 1.0) + (rightSlot ? rightSlot.zoomScale : 1.0)) / 2)
                readonly property real crossLen: Math.max(2, Math.round(dock.iconPx * dock.separatorHeight / 100) * avgScale)
                readonly property real secondaryCenter: dock.stillSeparators
                    ? dock.iconPx / 2
                    : (dock.edge === 0 || dock.edge === 2
                        ? (dock.iconPx * avgScale) / 2
                        : dock.iconPx - (dock.iconPx * avgScale) / 2)

                visible: leftSlot !== null && rightSlot !== null
                width: dock.vertical ? crossLen : dock._sepThickness
                height: dock.vertical ? dock._sepThickness : crossLen
                radius: Math.min(width, height) / 2
                x: Math.round((dock.vertical ? secondaryCenter : primaryMid) - width / 2)
                y: Math.round((dock.vertical ? primaryMid : secondaryCenter) - height / 2)
                color: Qt.alpha(Kirigami.Theme.textColor, 0.28)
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
    // edge, which is the dock's input region while it is hovered.
    MouseArea {
        id: hoverArea
        visible: dock.interactive
        x: dock.edge === 3 ? -dock.zoomOverflow : 0
        y: dock.edge === 1 ? -dock.zoomOverflow : 0
        width: dock.width + (dock.vertical ? dock.zoomOverflow : 0)
        height: dock.height + (dock.vertical ? 0 : dock.zoomOverflow)
        hoverEnabled: true
        acceptedButtons: Qt.NoButton
        onPositionChanged: mouse => {
            dock._mouseCursor = (dock.vertical ? mouse.y + y : mouse.x + x) - dock.restStart
        }
    }
}
