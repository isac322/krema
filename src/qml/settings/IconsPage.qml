// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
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
    hint: sideDock ? i18n("Drag the corner, gap, curve or icon edge")
        : DockSettings.edge === 0 ? i18n("Drag the corner, the gap, the curve or the bottom of the big icon")
        : i18n("Drag the corner, the gap, the curve or the top of the big icon")
    settingKeys: ["IconSize", "IconSpacing", "ShrinkToFit", "MaxZoomFactor", "ZoomStyle", "ZoomSpreadFactor", "ZoomAnimationPreset",
        "ZoomInDuration", "ZoomOutDuration", "ZoomInEasing", "ZoomOutEasing", "ZoomFollowDelay"]

    hiddenSettingHints: ({ [i18n("Zoom spread")]: { group: i18n("Zoom factor"), text: i18n("Turn on zoom to edit") } })

    readonly property ZoomAnimationProfile zoomProfile: ZoomAnimationProfile {}
    /// The screens that zoom by a factor of their own, the strongest first.
    readonly property var zoomingScreens: SettingsWindow.zoomOverrides.filter(screen => screen.factor > 1)
        .sort((a, b) => b.factor - a.factor)
    /// Some dock magnifies its icons: the style, spread and animation matter.
    readonly property bool zoomEnabled: DockSettings.maxZoomFactor > 1.0 || zoomingScreens.length > 0
    /// Which zoom the stage shows, while a screen has its own.
    readonly property string zoomNote: DockSettings.maxZoomFactor <= 1.0 && zoomingScreens.length > 0
        ? i18nc("@info on the zoom curve, %1 is a screen", "Curve as on %1 · zoom is off in these settings", zoomingScreens[0].name)
        : SettingsWindow.zoomOverrides.length > 0
        ? i18nc("@info %1 is a list of screens", "Not shown: the own zoom of %1", SettingsWindow.zoomOverrides.map(screen => screen.name).join(", "))
        : ""
    readonly property bool zoomCustom: DockSettings.zoomAnimationPreset === zoomProfile.customPreset
    /// Zoom played by the animation tiles: at least clearly visible, and at
    /// most as strong as leaves something to see of the resting icon.
    readonly property real sampleZoom: Math.max(1.5, Math.min(DockSettings.maxZoomFactor, 3))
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
        { key: "maxZoomFactor", label: i18n("Zoom factor"), from: 1.0, to: SettingsWindow.highestZoomFactor, step: 0.05, decimals: 2, scale: 1, suffix: i18nc("@label multiplication sign after a factor", "×") },
        { key: "zoomSpreadFactor", label: i18n("Zoom spread"), from: 0.6, to: 2.4, step: 0.05, decimals: 2, scale: 1, suffix: i18nc("@label unit, a width measured in icons", "icons"), enabled: zoomEnabled, disabledReason: i18n("Turn on zoom to edit") },
        { key: "zoomInDuration", label: i18n("Zoom-in duration"), from: 0, to: 1000, step: 10, decimals: 0, scale: 1, suffix: i18n("ms"), enabled: zoomEnabled && zoomCustom, disabledReason: durationHint },
        { key: "zoomOutDuration", label: i18n("Zoom-out duration"), from: 0, to: 1000, step: 10, decimals: 0, scale: 1, suffix: i18n("ms"), enabled: zoomEnabled && zoomCustom, disabledReason: durationHint },
        { key: "zoomFollowDelay", label: i18n("Follow delay"), from: 0, to: 1000, step: 10, decimals: 0, scale: 1, suffix: i18n("ms"),
          enabled: zoomEnabled && zoomCustom, disabledReason: durationHint }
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
            : factor < 2.5 ? i18n("Double size")
            : factor < 3.5 ? i18n("Triple size")
            : factor < 4.5 ? i18n("Four times the size")
            : factor < 5.5 ? i18n("Five times the size")
            : factor < 6.5 ? i18n("Six times the size")
            : factor < 7.5 ? i18n("Seven times the size")
            : i18n("Eight times the size")
    }

    function spreadWords(spread) {
        return spread < 0.9 ? i18n("Narrow")
            : spread < 1.5 ? i18n("Medium")
            : spread < 2.0 ? i18n("Wide")
            : i18n("Very wide")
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
                : 1.6 * Math.min(...limitsFor(layoutFor(96, 4, 1.6, 1.2), 96, 1.6))

            // Scales that keep the dock inside the stage along and across the
            // edge. They fall more slowly than the dock grows, so a handle
            // moves outwards with its value, and the largest dock at the
            // highest zoom ends at the margins. A side dock has width to
            // spare, but a wide curve is longer than its three icons.
            function limitsFor(layout, icon, zoom) {
                const eased = (room, extent, largest, ease) => room * (1 + ease / largest) / (extent + ease)
                if (vertical) {
                    return [eased(cornerRoom, layout.corner, largestLayout.corner, 60),
                        eased(cornerRoom, layout.flank, largestLayout.flank, 60)]
                }
                const largest = cornerHandle.maximumValue * crownHandle.maximumValue
                const room = Math.min(crownRoom * largest / (pad + largest + floatReal), (crownRoom - lift) * largest / (pad + largest))
                return [eased(cornerRoom, layout.corner, largestLayout.corner, 110), eased(room, icon * zoom, largest, 110)]
                    .map(limit => Math.max(0.02, limit))
            }
            // The longest dock and the widest curve, with the icons touching
            // or, in the style that does not grow, far apart.
            readonly property var largestLayout: {
                const layouts = [gapHandle.minimumValue, gapHandle.maximumValue].map(gap =>
                    layoutFor(cornerHandle.maximumValue, gap, crownHandle.maximumValue, flankHandle.maximumValue))
                return { corner: Math.max(...layouts.map(layout => layout.corner)),
                    flank: Math.max(...layouts.map(layout => layout.flank)) }
            }

            // The zoom of the curve: without a zoom in these settings, that of
            // the screen with the strongest one. The icons keep theirs.
            readonly property real curveZoom: dock.maxZoomFactor > 1 ? dock.maxZoomFactor : page.zoomingScreens[0]?.factor ?? 1

            // Scale at which the dock and the curve of any screen fit.
            function fittingUnit(layout, icon, gap, zoom, spread) {
                const strongest = Math.max(zoom, page.zoomingScreens[0]?.factor ?? 1)
                return unitFor(strongest > zoom ? layoutFor(icon, gap, strongest, spread) : layout, icon, strongest)
            }

            // Smooth minimum of the free scale and the limits.
            function unitFor(layout, icon, zoom) {
                const sharpness = vertical ? 10 : 5
                const sum = limitsFor(layout, icon, zoom)
                    .reduce((total, limit) => total + Math.pow(limit, -sharpness), Math.pow(freeUnit, -sharpness))
                return Math.pow(sum, -1 / sharpness)
            }

            // --- Geometry with the front icon magnified ---

            // Half the width of the zoom curve at `depth` Gaussian widths from
            // its middle, in real pixels. Neighbours that move aside stretch
            // the curve by the integral of the zoom.
            function reachAt(depth, icon, gap, zoom, spread) {
                const growth = dock.zoomStyle === 1 ? 0 : (zoom - 1) * icon / (icon + gap)
                return icon * spread * (depth + growth * Math.sqrt(Math.PI) / 2 * erf(depth))
            }

            // Inverse of reachAt().
            function depthAt(reach, icon, gap, zoom, spread) {
                let low = 0
                let high = 8
                for (let i = 0; i < 24; ++i) {
                    const middle = (low + high) / 2
                    if (reachAt(middle, icon, gap, zoom, spread) < reach) {
                        low = middle
                    } else {
                        high = middle
                    }
                }
                return low
            }

            // Abramowitz and Stegun 7.1.25, for x >= 0; off by 2.5e-5 at most.
            function erf(x) {
                const t = 1 / (1 + 0.47047 * x)
                return 1 - t * (0.3480242 + t * (-0.0958798 + t * 0.7478556)) * Math.exp(-x * x)
            }

            // In real pixels: the zoom layout, the padding at the panel's
            // ends, the distance of the front icon from the leading end (left
            // or top), that of the corner from the origin and that of the
            // curve's flank from the front icon.
            function layoutFor(icon, gap, zoom, spread) {
                const content = dock.count * icon + (dock.count - 1) * gap
                const cursor = front * (icon + gap) + icon / 2
                const zoomed = SettingsWindow.zoomLayout(dock.count, 0, icon, gap, -1, 0, -pad, content + pad, zoom,
                    dock.zoomStyle, spread, zoom > 1.0, cursor, -Infinity, Infinity)
                // A short dock keeps the minimum length of MiniDock.restLengthReal.
                const end = Math.max(pad, (Kirigami.Units.gridUnit * 6 - content) / 2)
                return {
                    zoomed: zoomed,
                    end: end,
                    crown: end + cursor + (zoomed.offsets[front] ?? 0) + zoomed.leadingGrowth,
                    corner: (content + zoomed.leadingGrowth + zoomed.trailingGrowth) / 2 + end,
                    flank: reachAt(flankDepth, icon, gap, zoom, spread)
                }
            }

            // Where on the curve its handle sits: at 40% of its height.
            readonly property real flankDepth: 0.957
            // Handles whose centres are this far apart on one axis do not
            // cover each other's grab areas.
            readonly property real handleRoom: 34

            // 1 while handles `apart` on one axis have to be kept apart on
            // the other one, 0 when they are clear of each other.
            function crowding(apart) {
                return Math.max(0, Math.min(1, (handleRoom + 10 - apart) / 10))
            }

            // How far the flank's handle moves down the curve, where a small
            // zoom would bring the narrowest curve too close to the zoom
            // handle. Independent of the spread, so that a drag is not affected.
            function flankPush(icon, gap, zoom) {
                const narrowest = layoutFor(icon, gap, zoom, flankHandle.minimumValue)
                const unit = fittingUnit(narrowest, icon, gap, zoom, flankHandle.minimumValue)
                const below = Kirigami.Units.gridUnit / 2 + icon * (zoom - 1) * (1 - Math.exp(-flankDepth * flankDepth)) * unit
                return Math.max(0, handleRoom - narrowest.flank * unit) * crowding(below)
            }

            // In stage pixels. Distances along the edge count from the origin
            // towards the corner, distances across it from the dock's side of
            // the stage.
            function shapeFor(icon, gap, zoom, spread) {
                const layout = layoutFor(icon, gap, zoom, spread)
                const zoomed = layout.zoomed
                const unit = fittingUnit(layout, icon, gap, zoom, spread)
                const inset = vertical ? page.sideDockCentre(width) - (icon / 2 + pad) * unit
                    : Math.max(floatReal * unit, lift)
                const along = distance => (vertical ? layout.corner - distance : distance - layout.corner) * unit
                // The outermost icon at the corner's end and the gap on its
                // inner side.
                const outer = vertical ? 0 : dock.count - 1
                const inner = vertical ? 1 : dock.count - 2
                const inwards = vertical ? 1 : -1
                // Side of an icon as drawn, `side` -1 leading or 1 trailing.
                const edgeOf = (index, side) => layout.end + index * (icon + gap) + icon / 2 + (zoomed.offsets[index] ?? 0)
                    + zoomed.leadingGrowth + side * icon * (dock.zoomStyle === 1 ? 1 : zoomed.scales[index] ?? 1) / 2
                const gapEdge = edgeOf(outer, inwards)
                // The gap may be drawn a little off its set size.
                const drawnGap = Math.max(0, (edgeOf(inner, -inwards) - gapEdge) * inwards)
                const tallest = Math.max(zoomed.scales[outer] ?? 1, zoomed.scales[inner] ?? 1)
                const crownInset = inset + (pad + icon * zoom) * unit
                const corner = layout.corner * unit
                const thickness = (icon + 2 * pad) * unit
                // The grip stands beside the icons at the gap, and farther out
                // where a small dock brings it close to the zoom handle or the
                // corner.
                const grid = Kirigami.Units.gridUnit
                const beside = inset + Math.max(icon + 2 * pad, pad + icon * tallest) * unit + grid
                // The zoom handle stands just clear of the icon, or farther out
                // where a short dock brings the corner close.
                const crownHandleInset = crownInset + grid / 2
                    + Math.max(0, inset + thickness + handleRoom - crownInset - grid / 2) * crowding(corner)
                const overCrown = crownHandleInset + handleRoom - beside
                const overCorner = inset + thickness + handleRoom - beside
                const gripInset = beside + Math.max(0,
                    overCrown * crowding(Math.abs(gapEdge - layout.crown) * unit),
                    overCorner * crowding(corner - along(gapEdge)))
                return {
                    unit: unit,
                    inset: inset,
                    corner: corner,
                    thickness: thickness,
                    gap: along(gapEdge + inwards * drawnGap / 2),
                    gapBreadth: drawnGap * unit,
                    // Its outer side, the inner edge of the outermost icon.
                    gapEdge: along(gapEdge),
                    gripInset: gripInset,
                    crown: along(layout.crown),
                    crownInset: crownInset,
                    crownHandleInset: crownHandleInset,
                    // Leading end of the resting panel, from the origin.
                    restStart: (zoomed.leadingGrowth - layout.corner) * unit
                }
            }

            readonly property var shape: shapeFor(dock.iconSize, dock.iconSpacing, dock.maxZoomFactor, dock.zoomSpreadFactor)

            // How far out from the front icon the flank's handle is, in stage
            // pixels.
            readonly property real flankReach: reachAt(flankDepth, dock.iconSize, dock.iconSpacing, curveZoom,
                dock.zoomSpreadFactor) * shape.unit + flankPush(dock.iconSize, dock.iconSpacing, curveZoom)

            // How far from the dock's side the curve is `depth` widths from
            // its middle, and its point there on `side` 1, towards the corner,
            // or -1.
            function curveInset(depth) {
                return shape.inset + (pad + dock.iconSize * (1 + (curveZoom - 1) * Math.exp(-depth * depth))) * shape.unit
            }
            function curvePoint(depth, side) {
                const reach = reachAt(depth, dock.iconSize, dock.iconSpacing, curveZoom, dock.zoomSpreadFactor)
                return pointAt(shape.crown + side * reach * shape.unit, curveInset(depth))
            }
            function curveDepthAt(reach) {
                return depthAt(reach / shape.unit, dock.iconSize, dock.iconSpacing, curveZoom, dock.zoomSpreadFactor)
            }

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
            // At the highest zooms the scale gives way almost as fast as the
            // dock grows, and a pixel would be worth many steps: `slack` adds
            // that many pixels per unit, by which the handle leaves its place
            // until it is released (see `strain`). A value close to `detent`
            // snaps to it.
            property var drag: null
            /// How far the held handle is pulled off its place along its axis.
            property real strain: 0
            readonly property real zoomSlack: 0.25 * Math.max(0, dock.maxZoomFactor - 2)

            function beginDrag(handle, axis, measure, write, slack = 0, detent = NaN) {
                const slackened = value => measure(value) + slack * (value - handle.minimumValue)
                relax.stop()
                strain = 0
                drag = {
                    handle: handle, axis: axis, measure: slackened, write: write, slack: slack,
                    detent: detent, detentAt: isNaN(detent) ? NaN : slackened(detent),
                    value: handle.value, start: slackened(handle.value), pressed: -1
                }
                drag.pressed = stepAt(drag.start)
                drag.lowest = slackened(handle.minimumValue)
                drag.highest = slackened(handle.maximumValue)
            }

            function strainOf(handle) {
                return drag?.handle === handle ? strain : 0
            }

            NumberAnimation {
                id: relax

                target: hero
                property: "strain"
                to: 0
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
            Connections {
                target: hero.drag?.handle ?? null
                function onPressedChanged() {
                    if (!hero.drag.handle.pressed) {
                        relax.restart()
                    }
                }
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
                const atDetent = Math.abs(distance - drag.detentAt) < Kirigami.Units.gridUnit / 3
                const step = atDetent ? Math.round((drag.detent - drag.handle.minimumValue) / drag.handle.stepSize) : stepAt(distance)
                const value = step === drag.pressed ? drag.value : drag.handle.minimumValue + step * drag.handle.stepSize
                const beyond = distance - Math.max(drag.lowest, Math.min(drag.highest, distance))
                strain = drag.slack * (value - drag.value)
                    + (drag.handle === gapHandle ? Kirigami.Units.gridUnit * beyond / (Math.abs(beyond) + Kirigami.Units.gridUnit * 3) : 0)
                // A plain click never rounds a value between two steps.
                if (step === drag.pressed) {
                    return
                }
                drag.pressed = -1
                drag.write(value)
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
                    badges: false
                    unit: hero.shape.unit
                    backdrop: stage.backdrop
                    active: stage.active
                    // Poses with its front icon magnified, also under the
                    // pointer: the handles belong to this pose.
                    hoveredIndex: hero.front
                    followsPointer: false
                    x: dock.vertical ? hero.acrossAt(hero.shape.inset, dock.width) - stage.desktop.x
                        : hero.originAlong + hero.shape.restStart - stage.desktop.x
                    y: dock.vertical ? hero.originAlong + hero.shape.restStart - stage.desktop.y
                        : hero.acrossAt(hero.shape.inset, dock.height) - stage.desktop.y
                }
            }

            // The gap between two guides that lead to its grip beside the
            // icons. Faint until the grip is in use.
            Rectangle {
                id: gapLight

                readonly property real breadth: Math.max(1, hero.shape.gapBreadth)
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

            // The bell curve that magnifies the icons, over their tops. Quiet
            // until the zoom or its spread is in use.
            Shape {
                id: curve

                readonly property bool lit: flankHandle.active || curveGrab.near || crownHandle.pressed || crownHandle.hovered
                    || (crownHandle.activeFocus && hero.keyboardFocus)
                readonly property var points: {
                    if (!visible) {
                        return []
                    }
                    // 2.2 Gaussian widths: down to 1% of its height.
                    const result = []
                    for (let i = -44; i <= 44; ++i) {
                        result.push(hero.curvePoint(Math.abs(i) / 20, i < 0 ? -1 : 1))
                    }
                    return result
                }

                anchors.fill: parent
                visible: opacity > 0
                opacity: !page.zoomEnabled ? 0 : lit ? 1 : 0.6
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
                preferredRendererType: Shape.CurveRenderer

                // Sets the curve off from any wallpaper.
                ShapePath {
                    strokeColor: Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
                    strokeWidth: 4
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathPolyline { path: curve.points }
                }
                ShapePath {
                    strokeColor: Kirigami.Theme.highlightColor
                    strokeWidth: 2
                    fillColor: Qt.alpha(Kirigami.Theme.highlightColor, curve.lit ? 0.12 : 0)
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathPolyline { path: curve.points }
                }
            }

            // Takes hold of the curve anywhere on its flanks.
            MouseArea {
                id: curveGrab

                /// The pointer is on a flank.
                property bool near: false

                // The depth of the curve under a point, or NaN beside it and
                // at its ends, which hardly move with the spread.
                function depthAt(x, y) {
                    const along = (hero.vertical ? hero.originAlong - y : x - hero.originAlong) - hero.shape.crown
                    const inset = dock.edge === 1 || dock.edge === 3
                        ? hero.acrossSize - (hero.vertical ? x : y) : (hero.vertical ? x : y)
                    const depth = hero.curveDepthAt(Math.abs(along))
                    if (depth < 0.4 || depth > 1.7) {
                        return NaN
                    }
                    // Distance from the tangent.
                    const a = hero.curvePoint(depth - 0.05, 1)
                    const b = hero.curvePoint(depth + 0.05, 1)
                    const slope = hero.vertical ? (b.x - a.x) / (b.y - a.y) : (b.y - a.y) / (b.x - a.x)
                    const distance = Math.abs(inset - hero.curveInset(depth)) / Math.sqrt(1 + slope * slope)
                    return distance <= Kirigami.Units.gridUnit / 2 ? depth : NaN
                }

                anchors.fill: parent
                enabled: page.zoomEnabled
                hoverEnabled: true
                preventStealing: true
                cursorShape: !near ? Qt.ArrowCursor : hero.vertical ? Qt.SizeVerCursor : Qt.SizeHorCursor
                onPositionChanged: mouse => {
                    if (!pressed) {
                        near = !isNaN(depthAt(mouse.x, mouse.y))
                    }
                }
                onExited: near = false
                onPressed: mouse => {
                    const depth = depthAt(mouse.x, mouse.y)
                    if (isNaN(depth)) {
                        mouse.accepted = false
                        return
                    }
                    near = true
                    flankHandle.grabDepth = depth
                    flankHandle.grabSide = (hero.vertical ? hero.originAlong - mouse.y : mouse.x - hero.originAlong) > hero.shape.crown ? 1 : -1
                    flankHandle.grab()
                }
                onReleased: letGo()
                onCanceled: letGo()

                function letGo() {
                    flankHandle.release()
                    flankHandle.grabDepth = hero.flankDepth
                    flankHandle.grabSide = -1
                }
            }

            // Says which zoom this is while a screen has its own.
            Rectangle {
                id: zoomNotePill

                readonly property real margin: Kirigami.Units.largeSpacing

                // Clear of the dock, the curve's crown and the hint.
                x: dock.edge === 2 ? parent.width - width - margin : margin
                y: dock.edge === 0 ? parent.height - height - Math.max(margin, page.hintInset) : margin
                width: zoomNoteLabel.width + Kirigami.Units.largeSpacing * 2
                height: zoomNoteLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                radius: height / 2
                visible: page.zoomNote.length > 0
                color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.82)
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.1)

                QQC2.Label {
                    id: zoomNoteLabel
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, hero.width - 2 * (zoomNotePill.margin + Kirigami.Units.largeSpacing))
                    text: page.zoomNote
                    elide: Text.ElideRight
                    font: Kirigami.Theme.smallFont
                    color: Kirigami.Theme.textColor
                }
            }

            // --- Handles ---
            // While one is pressed followPointer() sets the value; onMoved
            // serves the keyboard, the wheel, assistive technology and Escape.

            StageHandle {
                id: cornerHandle

                readonly property real strain: hero.strainOf(cornerHandle) / 2
                readonly property point spot: hero.pointAt(hero.shape.corner + strain,
                    hero.shape.inset + hero.shape.thickness + strain)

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
                            const shape = hero.shapeFor(value, dock.iconSpacing, dock.maxZoomFactor, dock.zoomSpreadFactor)
                            return shape.corner + shape.inset + shape.thickness
                        }, write, hero.zoomSlack + (hero.vertical ? 0.25 : 0))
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
                readonly property point spot: hero.pointAt(hero.shape.gapEdge + hero.strainOf(gapHandle),
                    hero.shape.gripInset)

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
                        hero.beginDrag(gapHandle, axis,
                            value => hero.shapeFor(dock.iconSize, value, dock.maxZoomFactor, dock.zoomSpreadFactor).gapEdge,
                            write, hero.zoomSlack)
                    }
                }
                onMoved: value => {
                    if (!pressed) {
                        write(value)
                    }
                }
            }

            StageHandle {
                id: crownHandle

                readonly property point spot: hero.pointAt(hero.shape.crown, hero.shape.crownHandleInset)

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
                maximumValue: SettingsWindow.highestZoomFactor
                stepSize: 0.05
                axis: hero.acrossAxis
                valueText: page.zoomWords(DockSettings.maxZoomFactor)
                onPressedChanged: {
                    if (pressed) {
                        hero.beginDrag(crownHandle, axis,
                            value => hero.shapeFor(dock.iconSize, dock.iconSpacing, value, dock.zoomSpreadFactor).crownInset, write)
                    }
                }
                onMoved: value => {
                    if (!pressed) {
                        write(value)
                    }
                }
            }

            // On the flank of the curve that faces away from the corner and the
            // gap grip. The rest of the curve is its grab area as well.
            StageHandle {
                id: flankHandle

                readonly property point spot: hero.pointAt(hero.shape.crown - hero.flankReach,
                    hero.curveInset(hero.curveDepthAt(hero.flankReach)))
                // Where the curve is held, see hero.reachAt(), and on which
                // side: 1 towards the corner, else -1.
                property real grabDepth: hero.flankDepth
                property int grabSide: -1

                function write(value) {
                    DockSettings.zoomSpreadFactor = Math.round(value * 100) / 100
                }

                centerX: spot.x
                centerY: spot.y
                visible: page.zoomEnabled
                settingName: i18n("Zoom spread")
                exactKey: "zoomSpreadFactor"
                suffix: i18nc("@label unit, a width measured in icons", "icons")
                kind: hero.vertical ? StageHandle.VerticalGrip : StageHandle.HorizontalGrip
                value: DockSettings.zoomSpreadFactor
                minimumValue: 0.6
                maximumValue: 2.4
                stepSize: 0.05
                axis: hero.alongAxis.times(grabSide)
                bubbleBelow: DockSettings.edge === 0
                valueText: page.spreadWords(DockSettings.zoomSpreadFactor)
                onPressedChanged: {
                    if (pressed) {
                        hero.beginDrag(flankHandle, axis, value => hero.shapeFor(dock.iconSize, dock.iconSpacing, dock.maxZoomFactor, value).unit
                            * hero.reachAt(grabDepth, dock.iconSize, dock.iconSpacing, hero.curveZoom, value), write, 0, 1.2)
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
    // framed alike in every tile of a row: five icons, or three on a side edge.
    component StyleTile: DesktopStage {
        id: styleTile

        property alias zoomStyle: tileDock.zoomStyle
        readonly property int count: page.sideDock ? 3 : 5

        anchors.fill: parent
        framed: false
        active: page.windowActive
        Accessible.ignored: true

        MiniDock {
            id: tileDock

            // Strong enough to tell pushed from overlapped neighbours, and not
            // so strong that the magnified icon hides them.
            readonly property real zoom: Math.max(1.8, Math.min(DockSettings.maxZoomFactor, 3))
            /// Room for the neighbours that move aside, in real pixels.
            readonly property real grownReal: {
                const grown = SettingsWindow.zoomLayout(count, 0, iconSize, iconSpacing, -1, 0, 0, restLengthReal, zoom,
                    0, zoomSpreadFactor, true, middleIndex * (iconSize + iconSpacing) + iconSize / 2, -Infinity, Infinity)
                return grown.leadingGrowth + grown.trailingGrowth
            }
            readonly property real sideCentre: page.sideDockCentre(styleTile.width)

            apps: page.sampleApps(styleTile.count, Math.floor(styleTile.count / 2))
            floating: false
            iconSize: 48
            iconSpacing: 4
            maxZoomFactor: zoom
            badges: false
            hoveredIndex: tileDock.middleIndex
            unit: Math.min((tileDock.vertical ? 0.95 * styleTile.height : 0.9 * styleTile.width)
                    / (tileDock.restLengthReal + grownReal),
                0.85 * (tileDock.vertical ? styleTile.width : styleTile.height)
                    / (tileDock.iconSize * zoom + 2 * Kirigami.Units.largeSpacing))
            x: (tileDock.vertical
                ? (tileDock.edge === 2 ? sideCentre : styleTile.width - sideCentre) - styleTile.desktop.x
                : styleTile.desktop.width / 2) - tileDock.width / 2
            backdrop: styleTile.backdrop
            active: styleTile.active
        }
    }

    // A dock with more icons than its screen edge has room for, at their set
    // size or shrunk to fit.
    component FullTile: DesktopStage {
        id: fullTile

        property bool shrunk: false

        anchors.fill: parent
        framed: false
        active: page.windowActive
        Accessible.ignored: true

        MiniDock {
            id: fullDock

            // The edge has room for two thirds of the icons at their set size.
            readonly property int shown: page.sideDock ? 9 : 15
            readonly property real edgeLength: shown * 2 / 3 * (48 + iconSpacing)
            readonly property real sideCentre: page.sideDockCentre(fullTile.width)
            readonly property var sample: page.sampleApps(shown, Math.floor(shown / 2))

            apps: Array.from({ length: sample.length > 0 ? shown : 0 }, (_, i) => sample[i % sample.length])
            floating: false
            iconSpacing: 4
            iconSize: fullTile.shrunk
                ? (0.92 * edgeLength - 2 * Kirigami.Units.largeSpacing - (shown - 1) * iconSpacing) / shown : 48
            badges: false
            followsPointer: false
            unit: (vertical ? fullTile.height : fullTile.width) / edgeLength
            x: (vertical
                ? (edge === 2 ? sideCentre : fullTile.width - sideCentre) - fullTile.desktop.x
                : fullTile.desktop.width / 2) - width / 2
            backdrop: fullTile.backdrop
            active: fullTile.active
        }
    }

    // A zoom animation as its curve, all drawn on one time scale. Plays while
    // the card is hovered or focused in the active window.
    component MotionCard: ChoiceCard {
        id: motionCard

        readonly property bool inActiveWindow: Window.active

        required property int preset
        readonly property bool custom: preset === page.zoomProfile.customPreset
        readonly property var timing: custom
            ? { inDuration: DockSettings.zoomInDuration, outDuration: DockSettings.zoomOutDuration,
                inEasing: DockSettings.zoomInEasing, outEasing: DockSettings.zoomOutEasing,
                glideDuration: DockSettings.zoomFollowDelay }
            : page.zoomProfile.presets[preset]

        previewHeight: Kirigami.Units.gridUnit * 6
        onChosen: DockSettings.zoomAnimationPreset = preset

        Binding {
            target: motionCard
            property: "checked"
            value: DockSettings.zoomAnimationPreset === motionCard.preset
        }

        Item {
            id: motionPicture

            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing

            // While the zoom is held, the pointer flicks across the row and
            // back. The zoom stays on it or glides after it and arrives the
            // follow delay later, as in the dock. Same scaling as
            // ZoomAnimationProfile.effectiveGlideDuration, for all of it.
            readonly property real speed: Kirigami.Units.shortDuration / 100
            // Milliseconds into the hold at normal animation speed.
            readonly property real heldTime: speed > 0 ? motionCurve.held / speed : 0
            // The pointer sets off again once a late zoom has arrived, and the
            // hold ends after it is back.
            readonly property int glideDuration: motionCard.timing.glideDuration
            readonly property int turnTime: Math.max(950, 750 + glideDuration)
            readonly property int holdTime: Math.max(1500, turnTime + 350 + glideDuration)

            function slotAt(duration) {
                const crossed = start => motionCurve.ease(4, Math.max(0, Math.min(1, (heldTime - start) / duration)))
                return (motionSample.count - 1) * (crossed(350) - crossed(turnTime))
            }

            ZoomCurveEditor.FollowSample {
                id: motionSample

                anchors.left: parent.left
                anchors.right: parent.right
                height: parent.height * 0.52
                zoomFactor: page.sampleZoom
                amount: motionCurve.amount
                running: motionCurve.running
                pointerSlot: motionPicture.slotAt(120)
                waveSlot: motionPicture.slotAt(120 + motionPicture.glideDuration)
            }

            ZoomCurveEditor.Curve {
                id: motionCurve

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: parent.height * 0.38
                holdWidth: width * 0.2
                holdDuration: Math.round(motionPicture.holdTime * motionPicture.speed)
                span: Math.max(400, motionCard.timing.inDuration, motionCard.timing.outDuration)
                inDuration: motionCard.timing.inDuration
                outDuration: motionCard.timing.outDuration
                inEasing: motionCard.timing.inEasing
                outEasing: motionCard.timing.outEasing
                playing: motionCard.previewActive && page.windowActive && motionCard.inActiveWindow && page.zoomEnabled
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
                Accessible.description: i18n("The zoom glides after the pointer")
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

                width: parent.width
                height: implicitHeight
                enabled: page.zoomCustom
                active: page.windowActive
                inDuration: DockSettings.zoomInDuration
                outDuration: DockSettings.zoomOutDuration
                inEasing: DockSettings.zoomInEasing
                outEasing: DockSettings.zoomOutEasing
                followDelay: DockSettings.zoomFollowDelay
                zoomFactor: page.sampleZoom
                onInDurationPicked: value => DockSettings.zoomInDuration = value
                onOutDurationPicked: value => DockSettings.zoomOutDuration = value
                onInEasingPicked: index => DockSettings.zoomInEasing = index
                onOutEasingPicked: index => DockSettings.zoomOutEasing = index
                onFollowDelayPicked: value => DockSettings.zoomFollowDelay = value
            }
        }
    }

    SettingsGroup {
        title: i18n("Too many icons")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Too many icons")
            columns: 2

            ChoiceCard {
                id: shrinkCard
                text: i18n("Shrink to fit the screen")
                previewHeight: page.styleTileHeight
                badgeCorner: page.styleBadgeCorner
                Binding {
                    target: shrinkCard
                    property: "checked"
                    value: DockSettings.shrinkToFit
                }
                onChosen: DockSettings.shrinkToFit = true
                FullTile { shrunk: true }
            }

            ChoiceCard {
                id: keepSizeCard
                text: i18n("Keep their size")
                Accessible.name: i18n("Keep their size - the ends of the dock leave the screen")
                previewHeight: page.styleTileHeight
                badgeCorner: page.styleBadgeCorner
                Binding {
                    target: keepSizeCard
                    property: "checked"
                    value: !DockSettings.shrinkToFit
                }
                onChosen: DockSettings.shrinkToFit = false
                FullTile {}
            }
        }
    }
}
