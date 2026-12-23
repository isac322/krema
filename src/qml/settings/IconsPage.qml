// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

SettingsPage {
    id: page

    title: i18n("Size & Zoom")
    subtitle: i18n("Take hold of the dock and shape it")
    // The zoom handle sits on the side of the icon that faces away from the
    // screen edge. Beside a side dock, which fills the stage's height, there
    // is only room for a short line.
    hint: sideDock ? i18n("Drag the corner, gap or icon edge")
        : DockSettings.edge === 0 ? i18n("Drag the corner, the gap or the bottom of the big icon")
        : i18n("Drag the corner, the gap or the top of the big icon")
    settingKeys: ["IconSize", "IconSpacing", "MaxZoomFactor", "ZoomStyle", "ZoomAnimationPreset",
        "ZoomInDuration", "ZoomOutDuration", "ZoomInEasing", "ZoomOutEasing"]

    readonly property ZoomAnimationProfile zoomProfile: ZoomAnimationProfile {}
    readonly property bool zoomEnabled: DockSettings.maxZoomFactor > 1.0
    readonly property bool zoomCustom: DockSettings.zoomAnimationPreset === zoomProfile.customPreset
    /// Zoom played by the tiles: at least clearly visible.
    readonly property real sampleZoom: Math.max(DockSettings.maxZoomFactor, 1.5)
    readonly property bool sideDock: DockSettings.edge === 2 || DockSettings.edge === 3
    /// A dock on a side edge needs taller tiles.
    readonly property real styleTileHeight: Kirigami.Units.gridUnit * (sideDock ? 13 : 6)
    /// Tile corner away from the dock.
    readonly property int styleBadgeCorner: DockSettings.edge === 0 ? Qt.BottomLeftCorner
        : DockSettings.edge === 2 ? Qt.TopRightCorner
        : Qt.TopLeftCorner

    // The length of a side dock is the stage's short side.
    stageHeight: Kirigami.Units.gridUnit * (sideDock ? 25 : 20)

    exactValues: [
        { key: "iconSize", label: i18n("Icon size"), from: 24, to: 96, step: 1, decimals: 0, scale: 1, suffix: i18n("px") },
        { key: "iconSpacing", label: i18n("Icon spacing"), from: 0, to: 64, step: 1, decimals: 0, scale: 1, suffix: i18n("px") },
        { key: "maxZoomFactor", label: i18n("Zoom factor"), from: 1.0, to: 2.0, step: 0.05, decimals: 2, scale: 1, suffix: i18nc("@label multiplication sign after a factor", "×") },
        { key: "zoomInDuration", label: i18n("Zoom-in duration"), from: 0, to: 1000, step: 10, decimals: 0, scale: 1, suffix: i18n("ms"), enabled: zoomEnabled && zoomCustom, disabledReason: durationHint },
        { key: "zoomOutDuration", label: i18n("Zoom-out duration"), from: 0, to: 1000, step: 10, decimals: 0, scale: 1, suffix: i18n("ms"), enabled: zoomEnabled && zoomCustom, disabledReason: durationHint }
    ]
    /// Why the zoom durations cannot be edited. Without zoom the animation
    /// tiles are disabled too.
    readonly property string durationHint: zoomEnabled ? i18n("Choose Custom to edit") : i18n("Turn on zoom to edit")

    /// Distance of a side dock's middle from its own side in a picture `width`
    /// wide. Its real distance from the screen edge is the Position page's
    /// matter; here it stands where it and its handles have room.
    function sideDockCentre(width) {
        return width * 0.28
    }

    function sizeWords(size) {
        return size < 36 ? i18n("Small")
            : size < 56 ? i18n("Medium")
            : size < 76 ? i18n("Large")
            : i18n("Very large")
    }

    function spacingWords(spacing) {
        return spacing <= 0 ? i18n("Touching")
            : spacing <= 6 ? i18n("Close together")
            : spacing <= 20 ? i18n("Airy")
            : i18n("Far apart")
    }

    function zoomWords(factor) {
        return factor <= 1.0 ? i18n("No zoom")
            : factor < 1.3 ? i18n("Subtle")
            : factor < 1.7 ? i18n("Clear")
            : factor < 2.0 ? i18n("Strong")
            : i18n("Double size")
    }

    // The first `count` preview apps; the magnified one, `front`, is running.
    function sampleApps(count, front) {
        return SettingsWindow.previewApps.slice(0, count).map((app, index) => {
            const state = index === front ? "active" : app.state === "active" ? "inactive" : app.state
            return Object.assign({}, app, { state: state })
        })
    }

    stage: Component {
        Item {
            id: hero

            readonly property bool vertical: dock.vertical
            readonly property real acrossSize: vertical ? width : height
            readonly property bool keyboardFocus: Window.activeFocusItem?.visualFocus ?? false

            // The handles sit on the dock's start-to-corner axis: left to
            // right on a horizontal dock, bottom to top on a vertical one, so
            // the corner is always a free top corner.
            readonly property vector2d alongAxis: vertical ? Qt.vector2d(0, -1) : Qt.vector2d(1, 0)
            readonly property vector2d acrossAxis: dock.edge === 0 ? Qt.vector2d(0, 1)
                : dock.edge === 2 ? Qt.vector2d(1, 0)
                : dock.edge === 3 ? Qt.vector2d(-1, 0)
                : Qt.vector2d(0, -1)

            // --- Framing ---

            // The dock is shown whole, its middle icon magnified, centred
            // along its edge. A side dock has the stage's short side for its
            // length, so it holds three icons.
            readonly property int front: dock.vertical ? 1 : 2
            readonly property real originAlong: (vertical ? height : width) / 2

            readonly property real pad: Kirigami.Units.largeSpacing
            readonly property real floatReal: dock.floating ? dock.floatingMargin : 0
            // Height a bottom dock stands at: clear of the hint, which lies
            // over the bottom edge, and a little higher on a tall stage. The
            // compact stage (11 grid units) never shows the hint and gives its
            // room to the dock.
            readonly property real lift: {
                if (dock.edge !== 1) {
                    return 0
                }
                const unit = Kirigami.Units.gridUnit
                const hintShare = Math.max(0, Math.min(1, (height - 11 * unit) / (2 * unit)))
                return hintShare * (page.hintInset + Kirigami.Units.largeSpacing) + Math.max(0, height - 13 * unit) * 0.2
            }
            // Room from the origin to the corner and from the screen edge to
            // the crown; whole handles fit into the margins beyond.
            readonly property real cornerRoom: originAlong - Kirigami.Units.gridUnit * (vertical ? 1 : 1.25)
            readonly property real crownRoom: acrossSize - Kirigami.Units.gridUnit * 1.75
            // Scale of a dock that is small enough to have all the room. On a
            // side it is one at which about 290 real pixels fill the stage, so
            // the default dock has room to grow before the scale gives way.
            readonly property real freeUnit: vertical ? cornerRoom / 146
                : 1.6 * Math.min(...limitsFor(layoutFor(96, 4, 1.6), 96, 1.6))

            // Scales that keep the dock inside the stage along and across the
            // edge. They fall more slowly than the dock grows, so a handle
            // always moves outwards with its value; the constants make the
            // largest dock end at the margins, a side dock slightly inside
            // them. A side dock has width to spare.
            function limitsFor(layout, icon, zoom) {
                if (vertical) {
                    return [Math.max(0.05, 1.24 * cornerRoom / (layout.corner + 0.4 * (icon + 2 * pad)))]
                }
                const along = 1.29 * cornerRoom / (layout.corner + icon + 2 * pad)
                const tallest = pad + 96 * 2
                const across = Math.min(crownRoom / (tallest + floatReal), (crownRoom - lift) / tallest)
                const ease = 90
                return [Math.max(0.05, along), Math.max(0.05, across * (ease + 96 * 2) / (ease + icon * zoom))]
            }

            // Smooth minimum of the free scale and the limits.
            function unitFor(layout, icon, zoom) {
                const sharpness = vertical ? 10 : 5
                const sum = limitsFor(layout, icon, zoom)
                    .reduce((total, limit) => total + Math.pow(limit, -sharpness), Math.pow(freeUnit, -sharpness))
                return Math.pow(sum, -1 / sharpness)
            }

            // --- Geometry with the front icon magnified ---

            // In real pixels: the zoom layout, the padding at the panel's
            // ends, the distance of the front icon from the leading end (left
            // or top) and that of the corner from the origin.
            function layoutFor(icon, gap, zoom) {
                const content = dock.count * icon + (dock.count - 1) * gap
                const cursor = front * (icon + gap) + icon / 2
                const zoomed = SettingsWindow.zoomLayout(dock.count, 0, icon, gap, -1, 0, -pad, content + pad, zoom, dock.zoomStyle,
                    zoom > 1.0, cursor, -Infinity, Infinity)
                // A short dock keeps the minimum length of MiniDock.restLengthReal.
                const end = Math.max(pad, (Kirigami.Units.gridUnit * 6 - content) / 2)
                return {
                    zoomed: zoomed,
                    end: end,
                    crown: end + cursor + (zoomed.offsets[front] ?? 0) + zoomed.leadingGrowth,
                    corner: (content + zoomed.leadingGrowth + zoomed.trailingGrowth) / 2 + end
                }
            }

            // In stage pixels. Distances along the edge count from the origin
            // towards the corner, distances across it from the dock's side of
            // the stage.
            function shapeFor(icon, gap, zoom) {
                const layout = layoutFor(icon, gap, zoom)
                const zoomed = layout.zoomed
                const unit = unitFor(layout, icon, zoom)
                const inset = vertical ? page.sideDockCentre(width) - (icon / 2 + pad) * unit
                    : Math.max(floatReal * unit, lift)
                const along = distance => (vertical ? layout.corner - distance : distance - layout.corner) * unit
                // The outermost icon at the corner's end and the gap on its
                // inner side.
                const outer = vertical ? 0 : dock.count - 1
                const inner = vertical ? 1 : dock.count - 2
                const inwards = vertical ? 1 : -1
                const scale = zoomed.scales[outer] ?? 1
                const slot = dock.zoomStyle === 1 ? icon : icon * scale
                const gapEdge = layout.end + outer * (icon + gap) + icon / 2 + (zoomed.offsets[outer] ?? 0) + zoomed.leadingGrowth
                    + inwards * slot / 2
                const tallest = Math.max(scale, zoomed.scales[inner] ?? 1)
                const crownInset = inset + (pad + icon * zoom) * unit
                // The grip stands beside the icons at the gap, and farther out
                // where a small dock brings it close to the zoom handle.
                const grid = Kirigami.Units.gridUnit
                const beside = inset + Math.max(icon + 2 * pad, pad + icon * tallest) * unit + grid
                const apart = Math.abs(gapEdge - layout.crown) * unit
                const clear = crownInset + grid / 2 + Math.sqrt(Math.max(0, 4 * grid * grid - apart * apart))
                const crowding = Math.max(0, Math.min(1, (2 * grid - apart) * 2 / grid))
                return {
                    unit: unit,
                    inset: inset,
                    corner: layout.corner * unit,
                    thickness: (icon + 2 * pad) * unit,
                    gap: along(gapEdge + inwards * gap / 2),
                    // Its outer side, the inner edge of the outermost icon.
                    gapEdge: along(gapEdge),
                    gripInset: beside + Math.max(0, clear - beside) * crowding,
                    crown: along(layout.crown),
                    crownInset: crownInset,
                    // Leading end of the resting panel, from the origin.
                    restStart: (zoomed.leadingGrowth - layout.corner) * unit
                }
            }

            readonly property var shape: shapeFor(dock.iconSize, dock.iconSpacing, dock.maxZoomFactor)

            // Stage point `along` from the origin, `inset` from the dock's side.
            function pointAt(along, inset) {
                const across = acrossAt(inset, 0)
                return vertical ? Qt.point(across, originAlong - along) : Qt.point(originAlong + along, across)
            }

            // Coordinate across the edge of something `size` thick that starts
            // `inset` away from the dock's side of the stage.
            function acrossAt(inset, size) {
                return dock.edge === 1 || dock.edge === 3 ? acrossSize - inset - size : inset
            }

            // --- Dragging ---

            // The scale changes with the value, so a drag looks up the value
            // that puts the handle under the pointer. `measure` is how far the
            // handle is out along `axis` for a value; it grows with the value.
            property var drag: null

            function beginDrag(handle, axis, measure, write) {
                drag = {
                    handle: handle, axis: axis, measure: measure, write: write,
                    start: measure(handle.value), pressed: -1
                }
                drag.pressed = stepAt(drag.start)
                drag.lowest = measure(handle.minimumValue)
                drag.highest = measure(handle.maximumValue)
            }

            // Nearest step of the dragged handle for a distance.
            function stepAt(distance) {
                const handle = drag.handle
                let low = 0
                let high = Math.round((handle.maximumValue - handle.minimumValue) / handle.stepSize)
                while (low < high) {
                    const middle = (low + high) >> 1
                    if (drag.measure(handle.minimumValue + (middle + 0.5) * handle.stepSize) < distance) {
                        low = middle + 1
                    } else {
                        high = middle
                    }
                }
                return low
            }

            function followPointer() {
                if (!drag || !drag.handle.pressed) {
                    return
                }
                const from = mapFromItem(null, pointer.point.scenePressPosition)
                const to = mapFromItem(null, pointer.point.scenePosition)
                const distance = drag.start + (to.x - from.x) * drag.axis.x + (to.y - from.y) * drag.axis.y
                if (drag.handle === gapHandle) {
                    const beyond = distance - Math.max(drag.lowest, Math.min(drag.highest, distance))
                    gapHandle.strain = Kirigami.Units.gridUnit * beyond / (Math.abs(beyond) + Kirigami.Units.gridUnit * 3)
                }
                const step = stepAt(distance)
                // A plain click never rounds a value between two steps.
                if (step === drag.pressed) {
                    return
                }
                drag.pressed = -1
                drag.write(drag.handle.minimumValue + step * drag.handle.stepSize)
            }

            DesktopStage {
                id: stage

                anchors.fill: parent
                // The wallpaper keeps its own scale: it stands still while the
                // dock is resized.
                framedLength: hero.vertical ? 300 : 650
                active: page.windowActive

                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Dock preview")

                MiniDock {
                    id: dock

                    apps: page.sampleApps(dock.vertical ? 3 : 5, hero.front)
                    // The corner handle sits where a badge would.
                    badgeDisplayMode: 2
                    unit: hero.shape.unit
                    backdrop: stage.backdrop
                    active: stage.active
                    // Poses with its front icon magnified, also under the
                    // pointer: the handles belong to this pose.
                    hoveredIndex: hero.front
                    _cursorSlot: hero.front
                    x: dock.vertical ? hero.acrossAt(hero.shape.inset, dock.width) - stage.desktop.x
                        : hero.originAlong + hero.shape.restStart - stage.desktop.x
                    y: dock.vertical ? hero.originAlong + hero.shape.restStart - stage.desktop.y
                        : hero.acrossAt(hero.shape.inset, dock.height) - stage.desktop.y
                }
            }

            // Reach of the zoom.
            Shape {
                id: dome

                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                opacity: crownHandle.pressed || crownHandle.hovered || (crownHandle.activeFocus && hero.keyboardFocus) ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                ShapePath {
                    strokeColor: Qt.alpha(Kirigami.Theme.highlightColor, 0.75)
                    strokeWidth: 2
                    fillColor: Qt.alpha(Kirigami.Theme.highlightColor, 0.1)
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin

                    PathPolyline {
                        path: {
                            if (!dome.visible) {
                                return []
                            }
                            const shape = hero.shape
                            const iconPx = dock.iconSize * shape.unit
                            const zoom = dock.maxZoomFactor
                            // Spread of krema::parabolicZoomFactor().
                            const sigma = iconPx * 1.2
                            // Neighbours that move aside stretch the curve by the
                            // integral of the zoom; tanh stands in for erf.
                            const stretch = dock.zoomStyle === 1 ? 0
                                : (zoom - 1) * dock.iconSize / (dock.iconSize + dock.iconSpacing) * sigma * Math.sqrt(Math.PI) / 2
                            const samples = 48
                            const result = []
                            for (let i = 0; i <= samples; ++i) {
                                const reach = (i / samples - 0.5) * 5
                                const rise = iconPx * (1 + (zoom - 1) * Math.exp(-reach * reach))
                                result.push(hero.pointAt(
                                    shape.crown + reach * sigma + stretch * Math.tanh(1.2025 * reach),
                                    shape.inset + hero.pad * shape.unit + rise))
                            }
                            return result
                        }
                    }
                }
            }

            // The gap between two guides that lead to its grip beside the
            // icons. Faint until the grip is in use.
            Rectangle {
                id: gapLight

                readonly property real breadth: Math.max(1, dock.iconSpacing * hero.shape.unit)
                readonly property real reach: hero.shape.gripInset - hero.shape.inset
                    - Kirigami.Units.gridUnit + Kirigami.Units.smallSpacing
                readonly property real across: hero.acrossAt(hero.shape.inset, reach)
                readonly property point middle: hero.pointAt(hero.shape.gap, 0)

                x: hero.vertical ? across : middle.x - breadth / 2
                y: hero.vertical ? middle.y - breadth / 2 : across
                width: hero.vertical ? reach : breadth
                height: hero.vertical ? breadth : reach
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
                opacity: gapHandle.pressed || gapHandle.hovered || (gapHandle.activeFocus && hero.keyboardFocus) ? 1 : 0.45
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                Repeater {
                    model: 2

                    Rectangle {
                        required property int index

                        x: hero.vertical ? 0 : (index === 0 ? -width : gapLight.width)
                        y: hero.vertical ? (index === 0 ? -height : gapLight.height) : 0
                        width: hero.vertical ? gapLight.width : 1
                        height: hero.vertical ? 1 : gapLight.height
                        color: Kirigami.Theme.highlightColor
                    }
                }
            }

            // --- Handles ---
            // While one is pressed followPointer() sets the value; onMoved
            // serves the keyboard, the wheel, assistive technology and Escape.

            StageHandle {
                id: cornerHandle

                readonly property point spot: hero.pointAt(hero.shape.corner, hero.shape.inset + hero.shape.thickness)

                function write(value) {
                    DockSettings.iconSize = Math.round(value)
                }

                centerX: spot.x
                centerY: spot.y
                settingName: i18n("Icon size")
                exactKey: "iconSize"
                suffix: i18n("px")
                kind: StageHandle.Corner
                value: DockSettings.iconSize
                minimumValue: 24
                maximumValue: 96
                stepSize: 1
                // Outwards and away from the edge count alike.
                axis: hero.alongAxis.plus(hero.acrossAxis)
                valueText: page.sizeWords(DockSettings.iconSize)
                onPressedChanged: {
                    if (pressed) {
                        hero.beginDrag(cornerHandle, axis, value => {
                            const shape = hero.shapeFor(value, dock.iconSpacing, dock.maxZoomFactor)
                            return shape.corner + shape.inset + shape.thickness
                        }, write)
                    }
                }
                onMoved: value => {
                    if (!pressed) {
                        write(value)
                    }
                }
            }

            StageHandle {
                id: gapHandle

                // On the edge of the outermost icon, which the drag pulls away
                // from the others.
                readonly property point spot: hero.pointAt(hero.shape.gapEdge + strain, hero.shape.gripInset)
                /// How far the pointer has stretched the grip past a limit.
                property real strain: 0

                function write(value) {
                    DockSettings.iconSpacing = Math.round(value)
                }

                centerX: spot.x
                centerY: spot.y
                settingName: i18n("Icon spacing")
                exactKey: "iconSpacing"
                suffix: i18n("px")
                kind: hero.vertical ? StageHandle.VerticalGrip : StageHandle.HorizontalGrip
                value: DockSettings.iconSpacing
                minimumValue: 0
                maximumValue: 64
                stepSize: 1
                // Outwards, away from the middle of the dock.
                axis: hero.alongAxis
                // Away from the icons of a dock at the top.
                bubbleBelow: DockSettings.edge === 0
                valueText: page.spacingWords(DockSettings.iconSpacing)
                onPressedChanged: {
                    if (pressed) {
                        relax.stop()
                        strain = 0
                        hero.beginDrag(gapHandle, axis,
                            value => hero.shapeFor(dock.iconSize, value, dock.maxZoomFactor).gapEdge, write)
                    } else {
                        relax.start()
                    }
                }
                NumberAnimation {
                    id: relax
                    target: gapHandle
                    property: "strain"
                    to: 0
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.OutCubic
                }
                onMoved: value => {
                    if (!pressed) {
                        write(value)
                    }
                }
            }

            StageHandle {
                id: crownHandle

                // Just clear of the icon.
                readonly property point spot: hero.pointAt(hero.shape.crown, hero.shape.crownInset + Kirigami.Units.gridUnit / 2)

                function write(value) {
                    // Free of the binary noise of the steps.
                    DockSettings.maxZoomFactor = Math.round(value * 100) / 100
                }

                centerX: spot.x
                centerY: spot.y
                settingName: i18n("Zoom factor")
                exactKey: "maxZoomFactor"
                suffix: i18nc("@label multiplication sign after a factor", "×")
                kind: StageHandle.Dot
                value: DockSettings.maxZoomFactor
                minimumValue: 1.0
                maximumValue: 2.0
                stepSize: 0.05
                axis: hero.acrossAxis
                valueText: page.zoomWords(DockSettings.maxZoomFactor)
                onPressedChanged: {
                    if (pressed) {
                        hero.beginDrag(crownHandle, axis,
                            value => hero.shapeFor(dock.iconSize, dock.iconSpacing, value).crownInset, write)
                    }
                }
                onMoved: value => {
                    if (!pressed) {
                        write(value)
                    }
                }
            }

            // On top, so its passive grab sees every press before the handle
            // below takes it.
            Item {
                anchors.fill: parent
                z: 10

                PointHandler {
                    id: pointer
                    onPointChanged: hero.followPointer()
                }
            }
        }
    }

    // A whole dock with its middle icon magnified, on the dock's own edge and
    // framed alike in both styles: five icons, or three on a side edge.
    component StyleTile: DesktopStage {
        id: styleTile

        property alias zoomStyle: tileDock.zoomStyle

        anchors.fill: parent
        framed: false
        active: page.windowActive
        Accessible.ignored: true

        MiniDock {
            id: tileDock

            // Strong enough to tell pushed from overlapped neighbours.
            readonly property real zoom: Math.max(DockSettings.maxZoomFactor, 1.8)
            readonly property real sideCentre: page.sideDockCentre(styleTile.width)

            apps: page.sampleApps(page.sideDock ? 3 : 5, page.sideDock ? 1 : 2)
            floating: false
            iconSize: 48
            iconSpacing: 4
            maxZoomFactor: zoom
            badgeDisplayMode: 2
            hoveredIndex: tileDock.middleIndex
            // Neighbours that move aside add about two icons' growth.
            unit: Math.min((tileDock.vertical ? 0.95 * styleTile.height : 0.9 * styleTile.width)
                    / (tileDock.restLengthReal + 2 * tileDock.iconSize * (zoom - 1)),
                0.85 * (tileDock.vertical ? styleTile.width : styleTile.height)
                    / (tileDock.iconSize * zoom + 2 * Kirigami.Units.largeSpacing))
            x: (tileDock.vertical
                ? (tileDock.edge === 2 ? sideCentre : styleTile.width - sideCentre) - styleTile.desktop.x
                : styleTile.desktop.width / 2) - tileDock.width / 2
            backdrop: styleTile.backdrop
            active: styleTile.active
        }
    }

    // A zoom animation as its curve, all drawn on one time scale. Plays while
    // the card is hovered or focused.
    component MotionCard: ChoiceCard {
        id: motionCard

        required property int preset
        readonly property bool custom: preset === page.zoomProfile.customPreset
        readonly property var timing: custom
            ? { inDuration: DockSettings.zoomInDuration, outDuration: DockSettings.zoomOutDuration,
                inEasing: DockSettings.zoomInEasing, outEasing: DockSettings.zoomOutEasing }
            : page.zoomProfile.presets[preset]
        readonly property var app: SettingsWindow.previewApps[0]

        previewHeight: Kirigami.Units.gridUnit * 6
        onChosen: DockSettings.zoomAnimationPreset = preset

        Binding {
            target: motionCard
            property: "checked"
            value: DockSettings.zoomAnimationPreset === motionCard.preset
        }

        Item {
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing

            ZoomCurveEditor.ZoomedIcon {
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                width: height
                height: parent.height * 0.52
                source: motionCard.app.icon
                fallback: motionCard.app.fallback
                zoomFactor: page.sampleZoom
                amount: motionCurve.amount
                running: motionCurve.running
            }

            ZoomCurveEditor.Curve {
                id: motionCurve

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: parent.height * 0.38
                holdWidth: width * 0.2
                span: Math.max(400, motionCard.timing.inDuration, motionCard.timing.outDuration)
                inDuration: motionCard.timing.inDuration
                outDuration: motionCard.timing.outDuration
                inEasing: motionCard.timing.inEasing
                outEasing: motionCard.timing.outEasing
                playing: motionCard.previewActive && page.windowActive && page.zoomEnabled
            }
        }
    }

    SettingsGroup {
        title: i18n("Zoom style")
        enabled: page.zoomEnabled

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Zoom style")
            columns: 2

            ChoiceCard {
                id: parabolicCard
                text: i18n("Neighbors move aside")
                Accessible.name: i18n("Parabolic - neighbors move aside")
                previewHeight: page.styleTileHeight
                badgeCorner: page.styleBadgeCorner
                Binding {
                    target: parabolicCard
                    property: "checked"
                    value: DockSettings.zoomStyle === 0
                }
                onChosen: DockSettings.zoomStyle = 0
                StyleTile { zoomStyle: 0 }
            }

            ChoiceCard {
                id: inPlaceCard
                text: i18n("Icons overlap")
                Accessible.name: i18n("In place - icons overlap")
                previewHeight: page.styleTileHeight
                badgeCorner: page.styleBadgeCorner
                Binding {
                    target: inPlaceCard
                    property: "checked"
                    value: DockSettings.zoomStyle === 1
                }
                onChosen: DockSettings.zoomStyle = 1
                StyleTile { zoomStyle: 1 }
            }
        }
    }

    SettingsGroup {
        title: i18n("Zoom animation")
        enabled: page.zoomEnabled

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Zoom animation")
            columns: 5

            MotionCard {
                preset: 0
                text: i18n("Natural")
            }
            MotionCard {
                preset: 1
                text: i18n("Quick")
            }
            MotionCard {
                preset: 2
                text: i18n("Relaxed")
            }
            MotionCard {
                preset: 3
                text: i18n("Instant")
            }
            MotionCard {
                preset: 4
                text: i18n("Custom")
            }
        }

        Item {
            id: reveal

            property real shown: page.zoomCustom ? 1 : 0
            Behavior on shown {
                NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
            }

            Layout.fillWidth: true
            implicitHeight: curveEditor.implicitHeight * shown
            visible: shown > 0
            opacity: shown
            // The value bubbles may reach past the editor once it is open.
            clip: shown < 1

            ZoomCurveEditor {
                id: curveEditor

                readonly property var app: SettingsWindow.previewApps[0]

                width: parent.width
                height: implicitHeight
                enabled: page.zoomCustom
                active: page.windowActive
                inDuration: DockSettings.zoomInDuration
                outDuration: DockSettings.zoomOutDuration
                inEasing: DockSettings.zoomInEasing
                outEasing: DockSettings.zoomOutEasing
                zoomFactor: page.sampleZoom
                iconSource: app.icon
                iconFallback: app.fallback
                onInDurationPicked: value => DockSettings.zoomInDuration = value
                onOutDurationPicked: value => DockSettings.zoomOutDuration = value
                onInEasingPicked: index => DockSettings.zoomInEasing = index
                onOutEasingPicked: index => DockSettings.zoomOutEasing = index
            }
        }
    }
}
