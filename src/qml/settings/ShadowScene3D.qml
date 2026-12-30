// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick3D
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "../shadowgeometry.js" as ShadowGeometry

// Interactive 3D stage of the shadow page: the dock floats over the user's
// wallpaper and a lamp the user can take hold of casts its shadow.
//
// World units are real pixels with the panel's centre on the floor at the
// origin: x = screen right, z = screen down, y = height above the screen.
//
// The shadows are the dock's own, drawn into the textures of the floor and of
// the panel with the exact settings, so they equal the real dock's. Only
// the objects around it are schematic, to stay readable and in frame:
//  - the dock is lifted by `liftScale` world units per elevation pixel, and its
//    icons off it by `iconLiftScale`,
//  - the lamp's offset is scaled so that its range spans the stage
//    (`lampSpreadX`, `lampReachZ`), its height is on a logarithmic scale.
//
// The camera projection is mirrored in JavaScript (project(), rayAtHeight())
// so the 2D overlay and the hit areas are plain bindings that move in the
// same frame as the scene.
FocusScope {
    id: root

    // The stage is on screen: parallax may follow the pointer.
    property bool active: true
    // True while parked on SettingsDialog's hidden container between mounts.
    property bool parked: false
    // Bubbles show numbers instead of words.
    property bool exactValuesShown: false

    onParkedChanged: {
        if (parked) {
            focus = false
            sceneMouse.mode = ""
            sceneMouse.hoverMode = ""
            parallaxYaw = 0
            parallaxPitch = 0
            stretchX = 0
            stretchZ = 0
        }
    }

    implicitWidth: Kirigami.Units.gridUnit * 16
    implicitHeight: Kirigami.Units.gridUnit * 9
    visible: !parked
    enabled: !parked
    clip: true

    // --- Settings ---

    readonly property bool lampOn: DockSettings.shadowEnabled
    readonly property bool controlsShown: lampOn && !parked
    // Transparent shows the icons alone: no panel, so nothing to lift.
    readonly property bool noPanel: DockSettings.backgroundStyle === 1

    function clamp(value, low, high) {
        return Math.max(low, Math.min(high, value))
    }
    function setLightPosition(lx, ly) {
        DockSettings.shadowLightX = Math.round(clamp(lx, -300, 300))
        DockSettings.shadowLightY = Math.round(clamp(ly, -300, 300))
    }
    function setLightHeight(lz) {
        DockSettings.shadowLightZ = Math.round(clamp(lz, 100, 2000) / 10) * 10
    }
    function setLightRadius(r) {
        DockSettings.shadowLightRadius = clamp(Math.round(r * 2) / 2, 0.5, 20)
    }
    function setElevation(e) {
        DockSettings.shadowElevation = Math.round(clamp(e, 0, 50))
    }

    function setIconElevation(e) {
        DockSettings.shadowIconElevation = Math.round(clamp(e, 0, 30))
    }
    function setIntensity(i) {
        DockSettings.shadowIntensity = Math.round(clamp(i, 0, 1) * 100) / 100
    }
    function showExactValue(key) {
        const win = Window.window
        if (win && win.focusExactValue) {
            win.focusExactValue(key)
        }
    }

    // --- Displayed values ---
    // The setting is written once; the scene glides to it. While dragging,
    // the unrounded drag value is shown so nothing steps.

    readonly property string dragMode: sceneMouse.mode
    readonly property bool dragging: dragMode === "light" || dragMode === "height"
        || dragMode === "softness" || dragMode === "elevation" || dragMode === "icons"
    property real dragX: 0
    property real dragY: 0
    property real dragZ: 500
    property real dragRadius: 5
    property real dragElevation: 15
    property real dragIconElevation: 0

    // How far the lamp gives way (world units) when pulled past its range.
    // Only the drawn lamp moves; the light stays at its limit.
    property real stretchX: 0
    property real stretchZ: 0
    // `beyond` is how far the pointer is past the end, in world units.
    function stretchFor(beyond) {
        return Math.sign(beyond) * 14 * (1 - Math.exp(-Math.abs(beyond) * sceneScale / 60)) / sceneScale
    }
    ParallelAnimation {
        id: stretchBack
        NumberAnimation { target: root; property: "stretchX"; to: 0; duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        NumberAnimation { target: root; property: "stretchZ"; to: 0; duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
    }

    // 0 when animations are disabled system-wide.
    readonly property int glideDuration: Math.round(Kirigami.Units.longDuration * 2.25)
    readonly property bool gliding: !dragging && !parked

    property real shownX: dragMode === "light" ? dragX : DockSettings.shadowLightX
    property real shownY: dragMode === "light" ? dragY : DockSettings.shadowLightY
    property real shownZ: dragMode === "height" ? dragZ : DockSettings.shadowLightZ
    property real shownRadius: dragMode === "softness" ? dragRadius : DockSettings.shadowLightRadius
    property real shownElevation: noPanel ? 0 : dragMode === "elevation" ? dragElevation : DockSettings.shadowElevation
    property real shownIconElevation: dragMode === "icons" ? dragIconElevation : DockSettings.shadowIconElevation
    property real shownIntensity: DockSettings.shadowIntensity
    property color shownColor: DockSettings.shadowColor
    // 0 = lamp off, 1 = lit.
    property real power: lampOn ? 1 : 0

    Behavior on shownX {
        enabled: root.gliding
        NumberAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on shownY {
        enabled: root.gliding
        NumberAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on shownZ {
        enabled: root.gliding
        NumberAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on shownRadius {
        enabled: root.gliding
        NumberAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on shownElevation {
        enabled: root.gliding
        NumberAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on shownIconElevation {
        enabled: root.gliding
        NumberAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on shownIntensity {
        id: intensityBehavior
        enabled: root.gliding
        NumberAnimation {
            // Small steps come from a drag or the wheel and must keep up.
            duration: Math.abs(intensityBehavior.targetValue - root.shownIntensity) < 0.08
                ? Math.min(80, root.glideDuration) : root.glideDuration
            easing.type: Easing.OutCubic
        }
    }
    Behavior on shownColor {
        enabled: root.gliding
        ColorAnimation { duration: root.glideDuration; easing.type: Easing.OutCubic }
    }
    Behavior on power {
        enabled: !root.parked
        NumberAnimation { duration: Kirigami.Units.longDuration * 3; easing.type: Easing.OutCubic }
    }

    // --- Scene geometry ---

    readonly property real viewW: Math.max(1, width)
    readonly property real viewH: Math.max(1, height)

    // Real panel size (main.qml: icons plus largeSpacing on each side).
    readonly property real panelThickness: DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing
    readonly property real panelW: dockMiniature.vertical ? panelThickness : dockMiniature.restLengthReal
    readonly property real panelH: dockMiniature.vertical ? dockMiniature.restLengthReal : panelThickness
    readonly property real panelRadius: Math.min(dockMiniature.cornerRadius, panelW / 2, panelH / 2)
    // Thinner under the risen camera, for the same reason as liftScale.
    // Without a panel the icons, and a border, lie just above the ground's layers.
    readonly property real bodyThickness: noPanel ? 1.2 : Math.max(3, frameW * 0.009) * (1 - 0.5 * cameraRise)

    // World size of the view at the floor's origin. A horizontal dock spans
    // 62% of the width. A vertical one lies diagonally in the view (see
    // defaultYaw) and leaves room for the lamp beyond its top end, which is
    // limited by the height in a flat stage.
    readonly property bool uprightDock: dockMiniature.vertical
    readonly property real frameW: uprightDock
        ? Math.max(360, panelH * 2.5, panelH * 0.426 / Math.max(0.04, 0.69 * viewH / viewW - 0.08))
        : Math.max(360, panelW / 0.62, panelH * 1.56 * viewW / viewH)
    readonly property real frameH: frameW * viewH / viewW
    readonly property real sceneScale: viewW / frameW

    // World units per elevation pixel; the lamp always stays above the dock.
    // Seen from the risen camera the full lift would still cover the shadow
    // that falls behind the dock.
    readonly property real liftScale: (uprightDock ? 0.15 : 0.21) * frameH / 50 * (1 - 0.5 * cameraRise)
    readonly property real lift: shownElevation * liftScale
    // The icons' own layer, above the panel's top.
    readonly property real iconLiftScale: (uprightDock ? 0.05 : 0.09) * frameH / 30 * (1 - 0.5 * cameraRise)
    readonly property real iconLift: shownIconElevation * iconLiftScale
    readonly property real iconTop: lift + bodyThickness + iconLift

    // At X = 300 the largest halo just fits beside the stage's edge, also
    // where perspective enlarges it most.
    // In the diagonal view of a vertical dock X also moves the lamp up the
    // stage, so the height limits it, more so on the side of the camera.
    readonly property real lampSpreadX: uprightDock
        ? Math.max(0.05 * frameW, Math.min(0.22 * frameW, 0.9 * frameH - 0.221 * frameW)) / 300
        : Math.max(0.2 * viewW, viewW / 2 - haloLow - haloSpan - 16) / sceneScale / 300
            * (1 - 0.36 * frameH / cameraDistance)
    function lampSpreadXFor(x) {
        return uprightDock && x * defaultYaw > 0 ? lampSpreadX * 0.68 : lampSpreadX
    }
    // Y runs along a vertical dock. The lamp's default (-150) stands on free
    // floor past the panel's end, so the first half of the range takes
    // `lampKnee` of the way and the second half the rest.
    readonly property real lampKnee: uprightDock ? 0.78 : 0.5
    readonly property real lampReachZ: uprightDock ? (panelH / 2 + 0.055 * frameW) / lampKnee : 0.26 * frameH
    // Towards the camera of the diagonal view the stage's bottom is nearer.
    // The reach clears the panel, so the lamp in front covers no icon.
    readonly property real lampReachFront: uprightDock
        ? Math.min(1.15, 0.85 + 0.75 * viewH / viewW) * Math.min(lampReachZ, 0.458 * frameH + 0.035 * frameW)
        : 0.38 * frameH
    function lampOffsetForY(y) {
        const t = Math.abs(y) / 150
        return Math.sign(y) * (y > 0 ? lampReachFront : lampReachZ)
            * (t <= 1 ? t * lampKnee : lampKnee + (t - 1) * (1 - lampKnee))
    }
    function yForLampOffset(offset) {
        const part = Math.abs(offset) / (offset > 0 ? lampReachFront : lampReachZ)
        return Math.sign(offset) * 150 * (part <= lampKnee ? part / lampKnee : 1 + (part - lampKnee) / (1 - lampKnee))
    }
    readonly property real lampLow: (uprightDock ? 0.20 : 0.28) * frameH
    readonly property real lampSpan: (uprightDock ? 0.14 : 0.24) * frameH
    function heightFraction(lz) {
        return Math.log(lz / 100) / Math.log(20)
    }
    // The drawn stem gets shorter as the camera rises: from above, a tall
    // lamp in front would lean back over the icons.
    function stemFactorFor(rise) {
        return 1 - (uprightDock ? 0.5 : 0.3) * rise * riseShare
    }
    function lampHeightFor(rise) {
        return (lampLow + lampSpan * heightFraction(shownZ)) * stemFactorFor(rise)
    }
    readonly property real lampHeight: lampHeightFor(cameraRise)
    readonly property real lampX: shownX * lampSpreadXFor(shownX) + stretchX
    readonly property real lampZ: lampOffsetForY(shownY) + stretchZ

    // --- Camera ---

    readonly property real defaultPitch: uprightDock ? 35 : 30
    // A vertical dock is seen diagonally from its screen edge, with the
    // desktop behind it: the lamp stands beside the panel's top end instead
    // of in line with the icons.
    readonly property real defaultYaw: !uprightDock ? 0 : dockMiniature.edge === 2 ? -45 : 45
    // The top of the view looks at least 12 degrees down (after 1 degree of
    // parallax) at every stage shape, so the ground always fills the view.
    readonly property real minimumPitch: 13 + Math.atan(Math.tan(fieldOfView * Math.PI / 360) * viewH / viewW) * 180 / Math.PI
    readonly property real maximumPitch: 58
    // Orbit set by the user, relative to the default view.
    property real orbitYaw: 0
    property real orbitPitch: 0
    readonly property real basePitch: clamp(defaultPitch + orbitPitch, minimumPitch, maximumPitch)
    // A light in front of the dock throws the shadow behind it. The camera
    // rises to `risenPitch` as the light comes forward, to look over the
    // dock at the shadow. This depends on the light alone, without an
    // animation of its own, so that a drag can solve for it (lightAt()).
    readonly property real risenPitch: uprightDock ? 54 : 68
    readonly property real cameraRise: riseFor(shownX, shownY)
    function riseFor(lx, ly) {
        const yaw = defaultYaw * Math.PI / 180
        const forward = lx * Math.sin(yaw) + ly * Math.cos(yaw)
        const t = clamp(forward / (uprightDock ? 424 : 200), 0, 1)
        return t * t * (3 - 2 * t)
    }
    // Fades as the user turns or lowers the view: that is their angle, and
    // there one place on the stage could belong to two lights, which would
    // make a dragged lamp jump.
    readonly property real riseShare: clamp((risenPitch - basePitch) / (risenPitch - defaultPitch), 0, 1)
        * (1 - Math.abs(orbitYaw) / 30)
        * clamp((basePitch - minimumPitch) / (defaultPitch - minimumPitch), 0, 1)
    function pitchFor(rise) {
        return basePitch + rise * riseShare * (risenPitch - defaultPitch)
    }
    property real parallaxYaw: 0
    property real parallaxPitch: 0
    Behavior on parallaxYaw {
        NumberAnimation { duration: Kirigami.Units.longDuration * 2; easing.type: Easing.OutCubic }
    }
    Behavior on parallaxPitch {
        NumberAnimation { duration: Kirigami.Units.longDuration * 2; easing.type: Easing.OutCubic }
    }
    readonly property real viewYaw: defaultYaw + orbitYaw + parallaxYaw
    readonly property real viewPitch: pitchFor(cameraRise) + parallaxPitch

    readonly property real fieldOfView: 30
    readonly property real cameraDistance: frameW / 2 / Math.tan(fieldOfView * Math.PI / 360)
    // Looks above the floor, which puts the dock low and the lamp in frame.
    readonly property real targetY: (uprightDock ? 0.26 + clamp((0.4 - viewH / viewW) * 0.2, 0, 0.03) : 0.30) * frameH
    // The point the camera looks at. It comes forward with a rising camera
    // to keep the lamp of a vertical dock in the view; less in a flat stage,
    // where more would make lightAt() ambiguous.
    function targetFor(rise) {
        const yaw = defaultYaw * Math.PI / 180
        const forward = uprightDock ? Math.min(0.22, 0.56 * viewH / viewW) * frameH * rise * riseShare : 0
        return Qt.vector3d(Math.sin(yaw) * forward, targetY, Math.cos(yaw) * forward)
    }
    readonly property vector3d cameraTarget: targetFor(cameraRise)
    // View pixels per unit of (offset / depth).
    readonly property real focal: viewW / 2 / Math.tan(fieldOfView * Math.PI / 360)

    // Camera axes: r = right, u = up, b = from the target to the camera.
    readonly property var cameraAxes: axesFor(viewPitch)
    function axesFor(pitchDegrees) {
        const yaw = viewYaw * Math.PI / 180
        const pitch = pitchDegrees * Math.PI / 180
        const sy = Math.sin(yaw)
        const cy = Math.cos(yaw)
        const sp = Math.sin(pitch)
        const cp = Math.cos(pitch)
        return {
            r: Qt.vector3d(cy, 0, -sy),
            u: Qt.vector3d(-sp * sy, cp, -sp * cy),
            b: Qt.vector3d(sy * cp, sp, cy * cp)
        }
    }

    // View position of a scene point; z = view pixels per world unit there.
    function project(px, py, pz) {
        const axes = cameraAxes
        const q = Qt.vector3d(px, py, pz).minus(cameraTarget)
        const scale = focal / Math.max(1, cameraDistance - q.dotProduct(axes.b))
        return Qt.vector3d(viewW / 2 + q.dotProduct(axes.r) * scale,
                           viewH / 2 - q.dotProduct(axes.u) * scale,
                           scale)
    }

    // Where the view ray through (mx, my) meets the plane y = planeY, or
    // null, for the camera risen by `rise`.
    function rayAtHeight(mx, my, planeY, rise) {
        const axes = axesFor(pitchFor(rise) + parallaxPitch)
        const dir = axes.r.times((mx - viewW / 2) / focal)
            .plus(axes.u.times((viewH / 2 - my) / focal))
            .minus(axes.b)
        const origin = axes.b.times(cameraDistance).plus(targetFor(rise))
        if (dir.y > -1e-3) {
            return null
        }
        const t = (planeY - origin.y) / dir.y
        return t > 0 ? origin.plus(dir.times(t)) : null
    }

    // The light whose lamp appears at (mx, my), or null. Moving the light
    // moves the camera, so this searches the rise at which both agree; the
    // lamp then stays under the pointer.
    function lightAt(mx, my) {
        const at = rise => {
            const point = rayAtHeight(mx, my, lampHeightFor(rise), rise)
            if (!point) {
                return null
            }
            const spreadX = lampSpreadXFor(point.x)
            const lx = clamp(point.x / spreadX, -300, 300)
            const ly = clamp(yForLampOffset(point.z), -300, 300)
            return {
                x: lx,
                y: ly,
                // How far the pointer is past the range, in world units.
                beyondX: point.x - lx * spreadX,
                beyondZ: point.z - lampOffsetForY(ly)
            }
        }
        let low = 0
        let high = 1
        // 16 halvings: far below a pixel.
        for (let i = 0; i < 16; ++i) {
            const middle = (low + high) / 2
            const light = at(middle)
            if (light && riseFor(light.x, light.y) > middle) {
                low = middle
            } else {
                high = middle
            }
        }
        return at((low + high) / 2)
    }

    // --- Projected landmarks ---

    readonly property vector3d lampPoint: project(lampX, lampHeight, lampZ)
    readonly property vector3d footPoint: project(lampX, 0, lampZ)
    readonly property vector3d dockPoint: project(0, lift + bodyThickness, 0)
    readonly property var dockCorners: cornersAt(panelW, panelH, lift + bodyThickness)
    // The icons without the padding around them.
    readonly property real iconInsetX: dockMiniature.vertical ? Kirigami.Units.largeSpacing : dockMiniature.endPadding
    readonly property real iconInsetY: dockMiniature.vertical ? dockMiniature.endPadding : Kirigami.Units.largeSpacing
    readonly property var iconCorners: cornersAt(panelW - 2 * iconInsetX, panelH - 2 * iconInsetY, iconTop)
    function cornersAt(w, h, top) {
        const hw = w / 2
        const hd = h / 2
        return [project(-hw, top, -hd), project(hw, top, -hd), project(hw, top, hd), project(-hw, top, hd)]
    }
    // Same projection as outer_shadow.frag.
    function shadowCoordinate(panelCoordinate, light) {
        return light + (panelCoordinate - light) * shownZ / Math.max(1, shownZ - shownElevation)
    }
    // What the rays pass and where they end: the dock and its shadow on the
    // floor, or the icons and theirs on the panel.
    readonly property bool raysToIcons: noPanel || activeTarget === "icons"
    readonly property var rayCorners: raysToIcons ? iconCorners : dockCorners
    readonly property var shadowCorners: {
        const onIcons = raysToIcons
        const hw = panelW / 2 - (onIcons ? iconInsetX : 0)
        const hd = panelH / 2 - (onIcons ? iconInsetY : 0)
        const lampHeight = shownZ - shownElevation
        const coordinate = onIcons
            ? (c, light) => light + (c - light) * lampHeight / Math.max(1, lampHeight - shownIconElevation)
            : shadowCoordinate
        const top = onIcons ? lift + bodyThickness : 0
        const left = coordinate(-hw, shownX)
        const right = coordinate(hw, shownX)
        const back = coordinate(-hd, shownY)
        const front = coordinate(hd, shownY)
        return [project(left, top, back), project(right, top, back), project(right, top, front), project(left, top, front)]
    }
    readonly property vector3d shadowPoint: project(shadowCoordinate(0, shownX), 0, shadowCoordinate(0, shownY))

    // Lamp and halo sizes in view pixels.
    readonly property real sphereRadius: (8 + 6 * (shownRadius - 0.5) / 19.5) * lampPoint.z / sceneScale
    readonly property real haloLow: 26
    // The largest halo fits above the lamp's highest, farthest place.
    readonly property real haloSpan: clamp(viewH * 0.19 - haloLow, 12, 40)
    readonly property real haloRadius: haloLow + haloSpan * (shownRadius - 0.5) / 19.5

    readonly property point stemGripCenter: Qt.point(lampPoint.x + (footPoint.x - lampPoint.x) * 0.62,
                                                     lampPoint.y + (footPoint.y - lampPoint.y) * 0.62)
    // Beside the panel's right end, or on the rim of a vertical dock's
    // desktop side, at any view angle.
    readonly property point dockGripCenter: uprightDock && defaultYaw > 0
        ? gripBeside(dockCorners[3], dockCorners[0], -3) : gripBeside(dockCorners[1], dockCorners[2], uprightDock ? -3 : 8)
    // At the other end of a horizontal dock, on the other side of a vertical
    // one, as high as the icons.
    readonly property point iconGripCenter: {
        const c = cornersAt(panelW, panelH, iconTop)
        return uprightDock && defaultYaw > 0 ? gripBeside(c[1], c[2], 8) : gripBeside(c[3], c[0], 8)
    }
    // Centre of a grip past the edge from `a` to `b` of the dock.
    function gripBeside(a, b, gap) {
        const length = Math.max(1, Math.hypot(b.x - a.x, b.y - a.y))
        // The corners run clockwise on screen: this normal points outwards.
        const nx = (b.y - a.y) / length
        const ny = (a.x - b.x) / length
        // Half the extent of the grip (a 16 x 28 capsule) along the normal,
        // plus a gap; on the long side it overlaps the rim instead, by less
        // than the padding around the icons.
        const distance = 8 + 6 * Math.abs(ny) + gap
        const margin = Kirigami.Units.gridUnit
        return Qt.point(clamp((a.x + b.x) / 2 + nx * distance, margin, viewW - margin),
                        clamp((a.y + b.y) / 2 + ny * distance, margin, viewH - margin))
    }

    // --- Colours ---

    readonly property color lampColor: Qt.tint("white", Qt.alpha(Kirigami.Theme.neutralTextColor, 0.22))
    readonly property color glowColor: Qt.tint("white", Qt.alpha(Kirigami.Theme.neutralTextColor, 0.55))
    // The darker theme colour: outlines around light strokes, which lie on
    // the wallpaper and must read whatever its brightness.
    readonly property color inkColor: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Light
        ? Kirigami.Theme.textColor : Kirigami.Theme.backgroundColor
    readonly property color unlitColor: Kirigami.ColorUtils.linearInterpolation(
        Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.35)
    readonly property color sphereColor: Kirigami.ColorUtils.linearInterpolation(unlitColor, lampColor, power)

    // --- What is lit up and named ---

    // Set for a moment by the wheel, which acts without a handle, and after
    // a drag.
    property string flashTarget: ""
    readonly property string focusTarget: lightXSlider.ringShown || lightYSlider.ringShown ? "light"
        : heightSlider.ringShown ? "height"
        : radiusSlider.ringShown ? "softness"
        : elevationSlider.ringShown ? "elevation"
        : iconElevationSlider.ringShown ? "icons"
        : intensitySlider.ringShown ? "strength"
        : powerButton.activeFocus && !sceneMouse.pressed ? "power" : ""
    readonly property string activeTarget: dragging ? dragMode
        : dragMode !== "" ? ""
        : flashTarget !== "" ? flashTarget
        : sceneMouse.hoverMode !== "" ? sceneMouse.hoverMode : focusTarget

    SequentialAnimation {
        id: flash
        property string target: ""
        PropertyAction { target: root; property: "flashTarget"; value: flash.target }
        PauseAnimation { duration: 1000 }
        PropertyAction { target: root; property: "flashTarget"; value: "" }
    }
    function endFlash() {
        flash.stop()
        flashTarget = ""
    }
    function flashFor(name) {
        flash.stop()
        flash.target = name
        flash.start()
    }

    function pixels(value) {
        return i18nc("@label pixels", "%1 px", value)
    }
    function percent(value) {
        return i18nc("@label percentage", "%1%", Math.round(value * 100))
    }
    function directionWords() {
        const lx = DockSettings.shadowLightX
        const ly = DockSettings.shadowLightY
        const side = lx < -50 ? -1 : lx > 50 ? 1 : 0
        const depth = ly < -50 ? -1 : ly > 50 ? 1 : 0
        if (depth < 0) {
            return side < 0 ? i18n("Light: from the top left") : side > 0 ? i18n("Light: from the top right") : i18n("Light: from the top")
        }
        if (depth > 0) {
            return side < 0 ? i18n("Light: from the bottom left") : side > 0 ? i18n("Light: from the bottom right") : i18n("Light: from the bottom")
        }
        return side < 0 ? i18n("Light: from the left") : side > 0 ? i18n("Light: from the right") : i18n("Light: straight above")
    }
    function valueText(target) {
        const z = DockSettings.shadowLightZ
        const r = DockSettings.shadowLightRadius
        const e = DockSettings.shadowElevation
        const icons = DockSettings.shadowIconElevation
        const i = DockSettings.shadowIntensity
        switch (target) {
        case "light":
            return exactValuesShown
                ? i18nc("@label light position in pixels", "Light: %1, %2 px", DockSettings.shadowLightX, DockSettings.shadowLightY)
                : directionWords()
        case "height":
            return exactValuesShown ? pixels(z)
                : z < 250 ? i18nc("@label height of the light", "Low light") : z < 700 ? i18nc("@label height of the light", "Medium height") : z < 1400 ? i18nc("@label height of the light", "High light") : i18nc("@label height of the light", "Very high light")
        case "softness":
            return exactValuesShown ? pixels(r.toLocaleString(Qt.locale(), "f", 1))
                : r < 3 ? i18nc("@label edge of the shadow", "Crisp") : r < 8 ? i18nc("@label edge of the shadow", "Soft") : r < 14 ? i18nc("@label edge of the shadow", "Very soft") : i18nc("@label edge of the shadow", "Hazy")
        case "elevation":
            return exactValuesShown ? pixels(e)
                : e === 0 ? i18n("Flat on the desktop") : e < 8 ? i18n("Close to the desktop") : e < 25 ? i18nc("@label height above what is below", "Floating") : i18n("High above the desktop")
        case "icons":
            return exactValuesShown ? pixels(icons)
                : icons === 0 ? i18n("Flat on the dock") : icons < 6 ? i18n("Close to the dock")
                : icons < 16 ? i18nc("@label height above what is below", "Floating") : i18n("High above the dock")
        case "strength":
            return exactValuesShown ? percent(i)
                : i < 0.02 ? i18nc("@label strength of the shadow", "No shadow") : i < 0.2 ? i18nc("@label strength of the shadow", "Faint") : i < 0.45 ? i18nc("@label strength of the shadow", "Gentle") : i < 0.75 ? i18nc("@label strength of the shadow", "Strong") : i18nc("@label strength of the shadow", "Dark")
        }
        return ""
    }
    function actionText(target) {
        switch (target) {
        case "light": return i18nc("@action drag the handle", "Move the light")
        case "height": return i18nc("@action drag the handle", "Raise the light")
        case "softness": return i18nc("@action drag the handle", "Soften")
        case "elevation": return i18nc("@action drag the handle", "Lift the dock")
        case "noPanel": return i18n("Transparent has no panel")
        case "icons": return i18nc("@action drag the handle", "Lift the icons")
        case "power": return i18n("Turn on the light")
        }
        return ""
    }
    // Focus for the handle under the pointer: the arrow keys work on it, but
    // the ring and its bubble wait for the first key.
    function takeFocus(slider) {
        slider.forceActiveFocus(Qt.MouseFocusReason)
        slider.ringShown = false
        if (!slider.activeFocus) {
            // The focus arrives once the window is activated.
            slider.leftWithWindow = true
            slider.ringBeforeLeaving = false
        }
    }
    // From the keyboard or a screen reader.
    function turnOnLamp() {
        DockSettings.shadowEnabled = true
        lightXSlider.forceActiveFocus(Qt.TabFocusReason)
    }
    function focusName() {
        for (const slider of [lightXSlider, lightYSlider, heightSlider, radiusSlider, elevationSlider, iconElevationSlider, intensitySlider]) {
            if (slider.ringShown) {
                return slider.settingName
            }
        }
        return ""
    }

    // --- Inline components (they can't see this file's ids) ---

    // The dock's shadow shader as a soft round spot of light.
    component SoftDisc: ShaderEffect {
        property real discRadius: 10
        property real softness: 5
        property color discColor
        property real strength: 1

        property real panelWidth: discRadius * 2
        property real panelHeight: discRadius * 2
        property real cornerRadius: discRadius
        property real smoothCorners: 0
        property real elevation: 0
        property real lightX: 0
        property real lightY: 0
        property real lightZ: 1000
        property real lightRadius: softness
        property real shadowR: discColor.r
        property real shadowG: discColor.g
        property real shadowB: discColor.b
        property real shadowA: strength
        property real margin: Math.ceil(softness * 3 + 2)
        property real panelAlpha: -1

        width: panelWidth + margin * 2
        height: panelHeight + margin * 2
        visible: strength > 0
        fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
        Accessible.ignored: true
    }

    // The dock at rest, lit as shown. Its parts are separate textures.
    component LayerDock: MiniDock {
        required property var scene

        floating: false
        backdrop: null
        active: false
        maxZoomFactor: 1.0
        lightX: scene.shownX
        lightY: scene.shownY
        lightZ: scene.shownZ
        lightRadius: scene.shownRadius
        shadowColor: scene.shownColor
        // Fades in with the first pixel instead of popping up during a drag.
        shadowIntensity: scene.shownIntensity * scene.power * Math.min(1, scene.shownIconElevation)
        panelElevation: scene.shownElevation
        iconElevation: scene.shownIconElevation
    }

    // Straight 2D light ray with a dark outline between two projected points.
    component RayLine: Item {
        id: ray
        required property vector3d start
        required property vector3d end
        required property color rayColor
        required property color outlineColor
        property real startAlpha: 0.8
        property real endAlpha: 0.8
        x: start.x
        y: start.y - height / 2
        width: Math.hypot(end.x - start.x, end.y - start.y)
        height: 4
        transformOrigin: Item.Left
        rotation: Math.atan2(end.y - start.y, end.x - start.x) * 180 / Math.PI
        Rectangle {
            anchors.fill: parent
            antialiasing: true
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.alpha(ray.outlineColor, ray.startAlpha * 0.4) }
                GradientStop { position: 1; color: Qt.alpha(ray.outlineColor, ray.endAlpha * 0.4) }
            }
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 2
            antialiasing: true
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.alpha(ray.rayColor, ray.startAlpha) }
                GradientStop { position: 1; color: Qt.alpha(ray.rayColor, ray.endAlpha) }
            }
        }
    }

    // Always visible "moves up and down" grip.
    component VerticalGrip: Rectangle {
        id: grip
        required property point center
        required property bool lit
        x: center.x - width / 2
        y: center.y - height / 2
        width: 16
        height: 28
        radius: width / 2
        color: lit ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.45)
        scale: lit ? 1.15 : 1
        Behavior on scale {
            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }
        Column {
            anchors.centerIn: parent
            Repeater {
                model: ["go-up-symbolic", "go-down-symbolic"]
                Kirigami.Icon {
                    required property string modelData
                    width: 12
                    height: 12
                    source: modelData
                    isMask: true
                    color: grip.lit ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                }
            }
        }
    }

    // Keyboard and screen reader side of a handle; the pointer is handled by
    // the scene's one mouse area.
    component SceneSlider: Item {
        id: slider
        required property string settingName
        required property string exactKey
        required property real source
        required property string description
        required property real minimumValue
        required property real maximumValue
        required property real stepSize
        required property vector3d center
        required property bool shown
        // Why the handle cannot be used; empty if it can.
        property string disabledReason: ""
        // Steps the Down key adds; 0 leaves Up and Down to `nudged`.
        property int downSteps: -1
        property real extent: 32
        property real value: 0
        // Focus ring: only while the keyboard is used. Pointer actions on
        // the stage clear it (takeFocus(), clearFocusRings()).
        property bool ringShown: false
        // The window was deactivated while this had focus: coming back is
        // not keyboard use, so the ring returns as it was.
        property bool leftWithWindow: false
        property bool ringBeforeLeaving: false

        signal moved(real newValue)
        // Arrow keys, in steps right and down (ten per press with Shift).
        signal nudged(int right, int down)
        signal exactRequested(string key)

        // Assistive technology writes `value`, which would break a plain
        // binding on it.
        Binding {
            target: slider
            property: "value"
            value: slider.source
        }
        onValueChanged: {
            if (Math.abs(value - source) > 1e-6) {
                moved(value)
            }
        }
        onNudged: (right, down) => {
            const steps = right + down * downSteps
            if (steps !== 0) {
                moved(source + steps * stepSize)
            }
        }

        x: center.x - width / 2
        y: center.y - height / 2
        width: extent
        height: extent
        visible: shown
        enabled: disabledReason === ""
        activeFocusOnTab: shown
        onActiveFocusChanged: {
            if (activeFocus) {
                ringShown = !leftWithWindow || ringBeforeLeaving
                leftWithWindow = false
            } else {
                leftWithWindow = Window.window !== null && !Window.window.active
                ringBeforeLeaving = ringShown
                ringShown = false
            }
        }

        Accessible.ignored: !shown
        Accessible.role: Accessible.Slider
        Accessible.name: settingName
        Accessible.description: disabledReason || description
        Accessible.focusable: shown
        Accessible.focused: activeFocus
        Accessible.onIncreaseAction: moved(source + stepSize)
        Accessible.onDecreaseAction: moved(source - stepSize)

        Keys.onPressed: (event) => {
            const steps = (event.modifiers & Qt.ShiftModifier) ? 10 : 1
            let handled = true
            switch (event.key) {
            case Qt.Key_Left: nudged(-steps, 0); break
            case Qt.Key_Right: nudged(steps, 0); break
            case Qt.Key_Up: nudged(0, -steps); break
            case Qt.Key_Down: nudged(0, steps); break
            case Qt.Key_PageUp: moved(source + 10 * stepSize); break
            case Qt.Key_PageDown: moved(source - 10 * stepSize); break
            case Qt.Key_Home: moved(minimumValue); break
            case Qt.Key_End: moved(maximumValue); break
            case Qt.Key_Return:
            case Qt.Key_Enter: exactRequested(exactKey); break
            default: handled = false
            }
            if (handled) {
                ringShown = true
            }
            event.accepted = handled
        }

        Rectangle {
            anchors.fill: parent
            anchors.margins: -2
            radius: Math.min(width, height) / 2
            color: "transparent"
            border.width: 2
            border.color: Kirigami.Theme.focusColor
            visible: slider.ringShown
        }
    }

    // --- Texture sources ---

    // Behind the scene until its first frame; the ground then covers it.
    Rectangle {
        anchors.fill: parent
        color: Kirigami.Theme.backgroundColor
    }

    // Offscreen 2D texture sources parented to `root` so QQuickItemLayer's
    // sibling QQuickShaderEffectSource shares this QQuickWindow from frame 0
    // and QQuick3DTexture uses QSGTextureProvider instead of creating its own
    // m_layer (avoiding Qt 6.10.2's GUI-thread delete m_layer in QTBUG-142663).
    //
    // They stay visible and sit outside the clipped stage: inside an item
    // with `visible: false`, a child that becomes visible later (an image
    // that finished loading, a badge) never reaches the layer.

    // The whole screen's wallpaper; the ground repeats it mirrored.
    Item {
        id: wallpaperSource

        readonly property size screenSize: SettingsWindow.screenSize
        // Texture pixels per world unit, in steps so that resizing the window
        // rarely reallocates; the texture stays below 4096 device pixels.
        readonly property real unit: Math.min(Math.ceil(root.sceneScale * 1.1 * 4) / 4,
                                              4096 / Screen.devicePixelRatio / Math.max(1, screenSize.width, screenSize.height))
        // Screen centre relative to the panel's centre in world units.
        readonly property real gap: DockSettings.floating ? DockSettings.floatingMargin : 0
        readonly property real centerX: {
            const reach = screenSize.width / 2 - gap - root.panelW / 2
            return DockSettings.edge === 2 ? reach : DockSettings.edge === 3 ? -reach : 0
        }
        readonly property real centerZ: {
            const reach = screenSize.height / 2 - gap - root.panelH / 2
            return DockSettings.edge === 0 ? reach : DockSettings.edge === 1 ? -reach : 0
        }

        x: -width - 16
        width: Math.max(1, Math.round(screenSize.width * unit))
        height: Math.max(1, Math.round(screenSize.height * unit))
        layer.enabled: true
        layer.smooth: true
        layer.mipmap: true
        layer.live: !root.parked
        Accessible.ignored: true

        // Theme-derived stand-in while no wallpaper image is known.
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.darker(Kirigami.Theme.highlightColor, 2.2) }
                GradientStop { position: 0.6; color: Kirigami.Theme.highlightColor }
                GradientStop { position: 1.0; color: Qt.lighter(Kirigami.Theme.highlightColor, 1.35) }
            }
        }

        Image {
            anchors.fill: parent
            // The picture DesktopStage shows, decoded once for both.
            source: SettingsWindow.wallpaperUrl
            asynchronous: true
            // Another wallpaper swaps the picture without a flash.
            retainWhileLoading: true
            fillMode: Image.PreserveAspectCrop
            mipmap: true
        }
    }

    // Pool of light under the lamp. The texture never changes; the scene
    // moves, sizes and fades it.
    Item {
        id: poolSource
        readonly property real discRadius: 88
        x: -width - 16
        width: 512
        height: 512
        layer.enabled: true
        layer.smooth: true
        layer.live: !root.parked
        Accessible.ignored: true
        SoftDisc {
            anchors.centerIn: parent
            discRadius: poolSource.discRadius
            softness: 55
            discColor: root.glowColor
            strength: 0.8
        }
        SoftDisc {
            anchors.centerIn: parent
            discRadius: 34
            softness: 26
            discColor: root.lampColor
            strength: 0.5
        }
    }

    // The real shadow: dockShadow in main.qml, in real pixels.
    Item {
        id: shadowSource

        // Room for the largest shadow of the panel, so the texture keeps its
        // size while the light moves. Icons high above a high panel can throw
        // theirs several times as far under a low lamp. Room for that at all
        // times would make every shadow coarse, so it is added when needed.
        readonly property real panelMargin: ShadowGeometry.projectedMargin(root.panelW, root.panelH, 50, 300, 300, 100, 20)
        readonly property real iconMargin: root.shownIconElevation > 0
            ? ShadowGeometry.projectedMargin(root.panelW, root.panelH, root.shownElevation + root.shownIconElevation,
                                             root.shownX, root.shownY, root.shownZ, root.shownRadius) : 0
        readonly property real neededMargin: ShadowGeometry.steppedMargin(panelMargin, iconMargin)
        // A new size also changes how fine the shadow is drawn. During a drag
        // it only grows, so that the shadow does not flicker at a step.
        property real margin: 0
        function updateMargin() {
            margin = root.dragging ? Math.max(margin, neededMargin) : neededMargin
        }
        onNeededMarginChanged: updateMargin()
        Component.onCompleted: updateMargin()
        Connections {
            target: root
            function onDraggingChanged() { shadowSource.updateMargin() }
        }
        readonly property real worldW: root.panelW + margin * 2
        readonly property real worldH: root.panelH + margin * 2
        readonly property real unit: Math.min(Math.ceil(root.sceneScale * 1.1 * 4) / 4,
                                              4096 / Screen.devicePixelRatio / Math.max(worldW, worldH))
        x: -width - 16
        width: worldW * unit
        height: worldH * unit
        layer.enabled: true
        layer.smooth: true
        layer.live: !root.parked
        Accessible.ignored: true

        ShaderEffect {
            property real panelWidth: root.panelW
            property real panelHeight: root.panelH
            property real cornerRadius: root.panelRadius
            property real smoothCorners: 0
            visible: root.shownElevation > 0
            property real elevation: root.shownElevation
            property real lightX: root.shownX
            property real lightY: root.shownY
            property real lightZ: root.shownZ
            property real lightRadius: root.shownRadius
            property real shadowR: root.shownColor.r
            property real shadowG: root.shownColor.g
            property real shadowB: root.shownColor.b
            property real shadowA: root.shownIntensity * root.power * Math.min(1, root.shownElevation)
            property real margin: ShadowGeometry.projectedMargin(
                panelWidth, panelHeight, elevation, lightX, lightY, lightZ, lightRadius)
            // The dock floats here: the floor under it shows its shadow.
            property real panelAlpha: -1

            width: panelWidth + margin * 2
            height: panelHeight + margin * 2
            anchors.centerIn: parent
            scale: shadowSource.unit
            fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
            Accessible.ignored: true
        }

        // The part of the icons' shadows that misses the panel.
        Loader {
            anchors.centerIn: parent
            active: root.shownIconElevation > 0
            sourceComponent: LayerDock {
                scene: root
                unit: shadowSource.unit
                panelShown: false
                iconsShown: false
                panelCatches: false
                panelCasts: true
                shadedUnderPanel: true
                // A panel that lies on the floor catches what falls there.
                footprintShown: root.shownElevation > 0 || !dockMiniature.panelCatches
            }
        }
    }

    // Where the lamp stands: a light ring with a dark outline.
    Item {
        id: ringSource
        x: -width - 16
        width: 64
        height: 64
        layer.enabled: true
        layer.smooth: true
        layer.live: !root.parked
        Accessible.ignored: true
        Rectangle {
            anchors.fill: parent
            anchors.margins: 2
            radius: width / 2
            antialiasing: true
            color: "transparent"
            border.width: 7
            border.color: Qt.alpha(root.inkColor, 0.55)
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1.5
                radius: width / 2
                antialiasing: true
                color: Qt.alpha(root.sphereColor, 0.25)
                border.width: 4
                border.color: root.activeTarget === "height" ? Kirigami.Theme.highlightColor : root.sphereColor
            }
        }
    }

    Item {
        id: dockSource
        // Room around the panel for badges and smooth edges.
        readonly property real padding: 12
        readonly property real unit: Math.min(Math.ceil(root.sceneScale * 1.1 * 4) / 4,
                                              4096 / Screen.devicePixelRatio / (Math.max(root.panelW, root.panelH) + padding * 2))
        x: -width - 16
        width: (root.panelW + padding * 2) * unit
        height: (root.panelH + padding * 2) * unit
        layer.enabled: true
        layer.smooth: true
        layer.live: !root.parked
        Accessible.ignored: true

        Item {
            x: dockSource.padding * dockSource.unit
            y: x
            width: root.panelW * dockSource.unit
            height: root.panelH * dockSource.unit

            LayerDock {
                id: dockMiniature
                scene: root
                unit: dockSource.unit
                iconsShown: false
                desktopCatches: false
            }
            // Lit rim of the glass; accent coloured while the dock is held.
            // A panel border lies in the same place and keeps its own colour
            // until the dock is dragged; the grip shows hover and focus.
            Rectangle {
                anchors.fill: parent
                visible: !root.noPanel && (!dockMiniature.borderEnabled || root.dragMode === "elevation")
                radius: root.panelRadius * dockSource.unit
                color: "transparent"
                border.width: root.activeTarget === "elevation" ? 2.5 : 1.5
                border.color: root.activeTarget === "elevation"
                    ? Kirigami.Theme.highlightColor
                    : Qt.alpha(root.sphereColor, 0.35 + 0.35 * root.power)
            }
        }
    }

    // The icons, apart from the panel they float over.
    Item {
        id: iconSource
        x: -width - 16
        width: dockSource.width
        height: dockSource.height
        layer.enabled: true
        layer.smooth: true
        layer.live: !root.parked
        Accessible.ignored: true

        Item {
            x: dockSource.padding * dockSource.unit
            y: x
            width: root.panelW * dockSource.unit
            height: root.panelH * dockSource.unit

            LayerDock {
                scene: root
                unit: dockSource.unit
                panelShown: false
                iconElevation: 0
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.largeSpacing * dockSource.unit / 2
                visible: root.activeTarget === "icons"
                radius: Math.max(0, root.panelRadius * dockSource.unit - anchors.margins)
                color: "transparent"
                border.width: 2.5
                border.color: Kirigami.Theme.highlightColor
            }
        }
    }
    // One slice of the dock's side wall.
    Item {
        id: wallSource
        x: -width - 16
        width: dockSource.width
        height: dockSource.height
        layer.enabled: true
        layer.smooth: true
        layer.live: !root.parked
        Accessible.ignored: true
        Rectangle {
            anchors.fill: parent
            anchors.margins: dockSource.padding * dockSource.unit
            radius: root.panelRadius * dockSource.unit
            color: "transparent"
            border.width: 2
            border.color: Qt.alpha(Kirigami.ColorUtils.linearInterpolation(
                Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.3), 0.8)
        }
    }

    // --- 3D scene ---

    View3D {
        id: view
        anchors.fill: parent
        camera: sceneCamera

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Transparent
            antialiasingMode: SceneEnvironment.MSAA
            antialiasingQuality: SceneEnvironment.High
            // Linear = plain sRGB output encode, so unlit colors match the
            // 2D wallpaper exactly (None skips the encode: too dark).
            tonemapMode: SceneEnvironment.TonemapModeLinear
        }

        // Yaw node, then pitch node, then the camera on +Z looking down -Z at
        // the target. cameraAxes must describe the same rotation.
        Node {
            position: root.cameraTarget
            eulerRotation.y: root.viewYaw
            Node {
                eulerRotation.x: -root.viewPitch
                PerspectiveCamera {
                    id: sceneCamera
                    z: root.cameraDistance
                    fieldOfView: root.fieldOfView
                    fieldOfViewOrientation: PerspectiveCamera.Horizontal
                    clipNear: root.cameraDistance * 0.05
                    clipFar: root.cameraDistance * 5
                }
            }
        }

        // #Rectangle lies in XY facing +Z; -90 about X lays it face up with
        // the image top towards the far (top) edge of the screen.
        //
        // The ground: the screen in the middle of 4n + 1 mirrored copies each
        // way. That count puts an unmirrored copy in the middle without a
        // texture offset. It reaches 6 frameW from the dock; minimumPitch
        // keeps the view within 4.5.
        Model {
            id: ground
            source: "#Rectangle"
            readonly property real copiesX: 4 * Math.ceil(3 * root.frameW / Math.max(1, wallpaperSource.screenSize.width)) + 1
            readonly property real copiesZ: 4 * Math.ceil(3 * root.frameW / Math.max(1, wallpaperSource.screenSize.height)) + 1
            // The room is dim without the lamp; a high lamp lights all of it,
            // a low one mostly its pool.
            readonly property real ambient: 0.66 + root.power * (0.08 + 0.16 * root.heightFraction(root.shownZ))
            eulerRotation.x: -90
            position: Qt.vector3d(wallpaperSource.centerX, 0, wallpaperSource.centerZ)
            scale: Qt.vector3d(wallpaperSource.screenSize.width * copiesX / 100, wallpaperSource.screenSize.height * copiesZ / 100, 1)
            pickable: false
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                baseColor: Qt.rgba(ground.ambient, ground.ambient, ground.ambient, 1)
                baseColorMap: Texture {
                    sourceItem: wallpaperSource
                    tilingModeHorizontal: Texture.MirroredRepeat
                    tilingModeVertical: Texture.MirroredRepeat
                    scaleU: ground.copiesX
                    scaleV: ground.copiesZ
                    mipFilter: Texture.Linear
                }
            }
        }

        // Layers on the ground. Blended models are drawn by distance, so the
        // depth bias fixes their order: light, shadow over it, ring, and the
        // dock above all of them.
        Model {
            readonly property real spread: root.frameW * (0.13 + 0.17 * root.heightFraction(root.shownZ))
            readonly property real size: spread * poolSource.width / poolSource.discRadius
            source: "#Rectangle"
            eulerRotation.x: -90
            position: Qt.vector3d(root.lampX, 0.3, root.lampZ)
            scale: Qt.vector3d(size / 100, size / 100, 1)
            opacity: root.power * (0.5 - 0.22 * root.heightFraction(root.shownZ))
            visible: root.power > 0
            depthBias: root.cameraDistance * 30
            pickable: false
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                alphaMode: PrincipledMaterial.Blend
                // Adds light instead of covering the wallpaper.
                blendMode: PrincipledMaterial.Screen
                baseColorMap: Texture { sourceItem: poolSource }
            }
        }
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            position: Qt.vector3d(0, 0.6, 0)
            scale: Qt.vector3d(shadowSource.worldW / 100, shadowSource.worldH / 100, 1)
            depthBias: root.cameraDistance * 20
            pickable: false
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                alphaMode: PrincipledMaterial.Blend
                baseColorMap: Texture { sourceItem: shadowSource }
            }
        }
        Model {
            readonly property real size: root.frameW * 0.053
            source: "#Rectangle"
            eulerRotation.x: -90
            position: Qt.vector3d(root.lampX, 0.9, root.lampZ)
            scale: Qt.vector3d(size / 100, size / 100, 1)
            depthBias: root.cameraDistance * 10
            pickable: false
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                alphaMode: PrincipledMaterial.Blend
                baseColorMap: Texture { sourceItem: ringSource }
            }
        }

        // The dock's body: stacked outlines read as a rounded glass wall.
        Repeater3D {
            model: root.noPanel ? 0 : 8
            Model {
                required property int index
                source: "#Rectangle"
                eulerRotation.x: -90
                position: Qt.vector3d(0, root.lift + root.bodyThickness * index / 8, 0)
                scale: Qt.vector3d((root.panelW + dockSource.padding * 2) / 100, (root.panelH + dockSource.padding * 2) / 100, 1)
                pickable: false
                castsShadows: false
                receivesShadows: false
                materials: PrincipledMaterial {
                    lighting: PrincipledMaterial.NoLighting
                    alphaMode: PrincipledMaterial.Blend
                    baseColorMap: Texture { sourceItem: wallSource }
                }
            }
        }
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            position: Qt.vector3d(0, root.lift + root.bodyThickness, 0)
            scale: Qt.vector3d((root.panelW + dockSource.padding * 2) / 100, (root.panelH + dockSource.padding * 2) / 100, 1)
            pickable: false
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                alphaMode: PrincipledMaterial.Blend
                baseColorMap: Texture { sourceItem: dockSource }
            }
        }

        // Drawn after the panel also when they lie on it.
        Model {
            source: "#Rectangle"
            eulerRotation.x: -90
            position: Qt.vector3d(0, root.iconTop, 0)
            scale: Qt.vector3d((root.panelW + dockSource.padding * 2) / 100, (root.panelH + dockSource.padding * 2) / 100, 1)
            depthBias: -root.cameraDistance * 10
            pickable: false
            castsShadows: false
            receivesShadows: false
            materials: PrincipledMaterial {
                lighting: PrincipledMaterial.NoLighting
                alphaMode: PrincipledMaterial.Blend
                baseColorMap: Texture { sourceItem: iconSource }
            }
        }

        // The lamp's stem: a light core in front of a wider dark one, which
        // reads on any wallpaper. In 3D so that the dock can cover it.
        Repeater3D {
            model: 2
            Model {
                id: stem
                required property int index
                readonly property bool outline: index === 1
                readonly property real thickness: (outline ? 4 : 2) / root.sceneScale
                    * (root.activeTarget === "height" ? 1.5 : 1)
                readonly property vector3d behind: root.cameraAxes.b.times(outline ? -thickness : 0)
                source: "#Cylinder"
                position: Qt.vector3d(root.lampX + behind.x, root.lampHeight / 2, root.lampZ + behind.z)
                scale: Qt.vector3d(thickness / 100, root.lampHeight / 100, thickness / 100)
                pickable: false
                castsShadows: false
                receivesShadows: false
                materials: PrincipledMaterial {
                    lighting: PrincipledMaterial.NoLighting
                    baseColor: stem.outline
                        ? root.inkColor
                        : root.activeTarget === "height" ? Kirigami.Theme.highlightColor : root.sphereColor
                }
            }
        }
    }

    // Distance falls into shade, which also calms the mirrored wallpaper.
    Rectangle {
        width: parent.width
        height: parent.height * 0.4
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.alpha(root.inkColor, 0.3) }
            GradientStop { position: 0.5; color: Qt.alpha(root.inkColor, 0.1) }
            GradientStop { position: 1; color: Qt.alpha(root.inkColor, 0) }
        }
    }

    // --- 2D overlay at projected positions ---

    // Rays past the dock's corners to the shadow's corners, while dragging.
    Item {
        anchors.fill: parent
        opacity: root.dragging ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Repeater {
            model: 4
            Item {
                id: cornerRay
                required property int index
                RayLine {
                    start: root.lampPoint
                    end: root.rayCorners[cornerRay.index]
                    rayColor: root.lampColor
                    outlineColor: root.inkColor
                    startAlpha: 0.9
                    endAlpha: 0.6
                }
                RayLine {
                    start: root.rayCorners[cornerRay.index]
                    end: root.shadowCorners[cornerRay.index]
                    rayColor: root.lampColor
                    outlineColor: root.inkColor
                    startAlpha: 0.6
                    endAlpha: 0.45
                }
            }
        }
    }

    // The lamp.
    Item {
        id: lamp
        readonly property bool lit: root.activeTarget === "light" || root.activeTarget === "power"
        x: root.lampPoint.x
        y: root.lampPoint.y
        scale: lit ? 1.12 : 1
        Behavior on scale {
            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }

        // Bloom, growing as the lamp comes on.
        SoftDisc {
            anchors.centerIn: parent
            discRadius: root.sphereRadius * 3 * (0.6 + 0.4 * root.power)
            softness: discRadius / 2
            discColor: root.glowColor
            strength: 0.2 * root.power
        }
        SoftDisc {
            anchors.centerIn: parent
            discRadius: root.sphereRadius * 1.4
            softness: discRadius / 2
            discColor: root.glowColor
            strength: 0.6 * root.power
        }

        // The sphere: a dark hairline for bright wallpapers, body, warm core.
        Rectangle {
            anchors.centerIn: parent
            width: root.sphereRadius * 2
            height: width
            radius: width / 2
            antialiasing: true
            color: Kirigami.ColorUtils.linearInterpolation(root.unlitColor, root.glowColor, root.power)
            border.width: 1
            border.color: lamp.lit ? Kirigami.Theme.highlightColor : Qt.alpha(root.inkColor, 0.5)
        }
        SoftDisc {
            anchors.centerIn: parent
            discRadius: root.sphereRadius * 0.55
            softness: root.sphereRadius * 0.2
            discColor: Qt.tint(root.sphereColor, Qt.rgba(1, 1, 1, 0.6 * root.power))
        }
    }

    // Halo: the lamp's softness, dragged by its rim.
    Item {
        id: halo
        readonly property bool lit: root.activeTarget === "softness"
        x: root.lampPoint.x - root.haloRadius
        y: root.lampPoint.y - root.haloRadius
        width: root.haloRadius * 2
        height: width
        opacity: root.power
        visible: opacity > 0
        // Dark outline on both sides of the light stroke.
        Rectangle {
            anchors.fill: parent
            anchors.margins: -1
            radius: width / 2
            antialiasing: true
            color: "transparent"
            border.width: halo.lit ? 4.5 : 3.5
            border.color: Qt.alpha(root.inkColor, 0.5)
        }
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            antialiasing: true
            color: "transparent"
            border.width: halo.lit ? 2.5 : 1.5
            border.color: halo.lit ? Kirigami.Theme.highlightColor : root.lampColor
        }
        // Grab point on the rim, away from the stem.
        Rectangle {
            readonly property real reach: root.haloRadius * Math.SQRT1_2
            x: root.haloRadius + reach - width / 2
            y: root.haloRadius - reach - height / 2
            width: halo.lit ? 12 : 9
            height: width
            radius: width / 2
            antialiasing: true
            color: halo.lit ? Kirigami.Theme.highlightColor : root.lampColor
            border.width: 1
            border.color: Qt.alpha(root.inkColor, 0.7)
        }
    }

    VerticalGrip {
        center: root.stemGripCenter
        lit: root.activeTarget === "height"
        opacity: root.power
        visible: opacity > 0
    }
    VerticalGrip {
        center: root.dockGripCenter
        lit: root.activeTarget === "elevation"
        opacity: root.power * (root.noPanel ? 0.4 : 1)
        visible: opacity > 0
    }
    VerticalGrip {
        center: root.iconGripCenter
        lit: root.activeTarget === "icons"
        opacity: root.power
        visible: opacity > 0
    }

    // --- Pointer ---

    ParallelAnimation {
        id: orbitReset
        NumberAnimation { target: root; property: "orbitYaw"; to: 0; duration: root.glideDuration; easing.type: Easing.OutCubic }
        NumberAnimation { target: root; property: "orbitPitch"; to: 0; duration: root.glideDuration; easing.type: Easing.OutCubic }
    }

    MouseArea {
        id: sceneMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true

        // While pressed: "light", "height", "softness", "elevation", "power",
        // "orbit", or "cancelled" after Escape.
        property string mode: ""
        property string hoverMode: ""
        property real grabX: 0
        property real grabY: 0
        property real startYaw: 0
        property real startPitch: 0
        property real startValue: 0
        // View pixels per world unit of height at the grabbed object.
        property real pressScale: 1
        // Settings at the press, restored by Escape.
        property var pressValues: null
        property real wheelRest: 0

        cursorShape: {
            switch (pressed ? mode : hoverMode) {
            case "light": return pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            case "height":
            case "elevation":
            case "icons": return Qt.SizeVerCursor
            case "softness": return Qt.SizeBDiagCursor
            case "power": return Qt.PointingHandCursor
            case "orbit": return Qt.SizeAllCursor
            }
            return Qt.ArrowCursor
        }

        function segmentDistance(mx, my, a, b) {
            const dx = b.x - a.x
            const dy = b.y - a.y
            const lengthSquared = dx * dx + dy * dy
            const t = lengthSquared > 0 ? root.clamp(((mx - a.x) * dx + (my - a.y) * dy) / lengthSquared, 0, 1) : 0
            return Math.hypot(mx - a.x - t * dx, my - a.y - t * dy)
        }

        function within(mx, my, corners) {
            for (let i = 0; i < 4; ++i) {
                const a = corners[i]
                const b = corners[(i + 1) % 4]
                if ((b.x - a.x) * (my - a.y) - (b.y - a.y) * (mx - a.x) < 0) {
                    return false
                }
            }
            return true
        }

        function overDock(mx, my) {
            const c = root.dockCorners
            if (within(mx, my, c)) {
                return true
            }
            // At least 32 px across, however flat the dock appears.
            const mid = (p, q) => Qt.point((p.x + q.x) / 2, (p.y + q.y) / 2)
            const vertical = dockMiniature.vertical
            return segmentDistance(mx, my,
                                   vertical ? mid(c[0], c[1]) : mid(c[0], c[3]),
                                   vertical ? mid(c[2], c[3]) : mid(c[1], c[2])) <= 16
        }

        function hitTest(mx, my) {
            const fromLamp = Math.hypot(mx - root.lampPoint.x, my - root.lampPoint.y)
            if (!root.lampOn) {
                return fromLamp <= 24 ? "power" : ""
            }
            if (fromLamp <= Math.max(16, root.sphereRadius + 2)) {
                return "light"
            }
            const near = (p) => Math.hypot(mx - p.x, my - p.y) <= 18
            if (near(root.stemGripCenter)) {
                return "height"
            }
            if (near(root.dockGripCenter)) {
                return root.noPanel ? "noPanel" : "elevation"
            }
            if (near(root.iconGripCenter)) {
                return "icons"
            }
            if (Math.abs(fromLamp - root.haloRadius) <= 16) {
                return "softness"
            }
            const onStem = fromLamp > root.haloRadius
                && segmentDistance(mx, my, root.lampPoint, root.footPoint) <= 16
            const onIcons = within(mx, my, root.iconCorners)
            const onDock = onIcons || (!root.noPanel && overDock(mx, my))
            // The one in front wins.
            const towardsCamera = root.lampX * root.cameraAxes.b.x + root.lampZ * root.cameraAxes.b.z
            if (onStem && (!onDock || towardsCamera > 0)) {
                return "height"
            }
            return onIcons ? "icons" : onDock ? "elevation" : ""
        }

        // The handles also move under a resting pointer: undo, presets,
        // keyboard, parallax.
        function refreshHover() {
            if (!pressed) {
                hoverMode = containsMouse && !root.parked ? hitTest(mouseX, mouseY) : ""
            }
        }
        Connections {
            target: root
            function onLampPointChanged() { Qt.callLater(sceneMouse.refreshHover) }
            function onFootPointChanged() { Qt.callLater(sceneMouse.refreshHover) }
            function onDockCornersChanged() { Qt.callLater(sceneMouse.refreshHover) }
        function onIconCornersChanged() { Qt.callLater(sceneMouse.refreshHover) }
            function onHaloRadiusChanged() { Qt.callLater(sceneMouse.refreshHover) }
            function onLampOnChanged() { Qt.callLater(sceneMouse.refreshHover) }
        }

        function followPointer(mx, my) {
            const moves = root.active && !root.parked && Kirigami.Units.longDuration > 0
            root.parallaxYaw = moves ? root.clamp(mx / root.viewW * 2 - 1, -1, 1) * 2 : 0
            root.parallaxPitch = moves ? root.clamp(my / root.viewH * 2 - 1, -1, 1) * -1 : 0
        }

        // View pixels per world unit of a lift. From above, lifting hardly moves
        // the dock on screen. Half the travel of the normal view keeps the range
        // usable.
        function liftPressScale() {
            return root.dockPoint.z * Math.max(root.cameraAxes.u.y, 0.5 * Math.cos(root.basePitch * Math.PI / 180) / (1 - 0.5 * root.cameraRise))
        }

        function clearFocusRings() {
            for (const slider of [lightXSlider, lightYSlider, heightSlider, radiusSlider, elevationSlider, iconElevationSlider, intensitySlider]) {
                slider.ringShown = false
            }
        }

        function cancelDrag() {
            const v = pressValues
            mode = "cancelled"
            stretchBack.restart()
            root.setLightPosition(v.x, v.y)
            DockSettings.shadowLightZ = v.z
            DockSettings.shadowLightRadius = v.radius
            DockSettings.shadowElevation = v.elevation
            DockSettings.shadowIconElevation = v.iconElevation
        }

        onPressed: (mouse) => {
            const hit = hitTest(mouse.x, mouse.y)
            orbitReset.stop()
            clearFocusRings()
            pressValues = {
                x: DockSettings.shadowLightX,
                y: DockSettings.shadowLightY,
                z: DockSettings.shadowLightZ,
                radius: DockSettings.shadowLightRadius,
                elevation: DockSettings.shadowElevation,
                iconElevation: DockSettings.shadowIconElevation
            }
            grabX = mouse.x
            grabY = mouse.y
            // Drag values are set before `mode`, which starts showing them.
            switch (hit) {
            case "light": {
                stretchBack.stop()
                root.stretchX = 0
                root.stretchZ = 0
                // From the pointer to the lamp's centre, in view pixels.
                grabX = root.lampPoint.x - mouse.x
                grabY = root.lampPoint.y - mouse.y
                root.dragX = root.shownX
                root.dragY = root.shownY
                root.takeFocus(lightXSlider)
                break
            }
            case "height":
                startValue = root.heightFraction(root.shownZ)
                pressScale = root.lampPoint.z * root.cameraAxes.u.y * root.stemFactorFor(root.cameraRise)
                root.dragZ = root.shownZ
                root.takeFocus(heightSlider)
                break
            case "softness":
                startValue = root.shownRadius
                grabX = Math.hypot(mouse.x - root.lampPoint.x, mouse.y - root.lampPoint.y)
                root.dragRadius = root.shownRadius
                root.takeFocus(radiusSlider)
                break
            case "elevation":
                startValue = root.shownElevation
                pressScale = liftPressScale()
                root.dragElevation = root.shownElevation
                root.takeFocus(elevationSlider)
                break
            case "icons":
                startValue = root.shownIconElevation
                pressScale = liftPressScale()
                root.dragIconElevation = root.shownIconElevation
                root.takeFocus(iconElevationSlider)
                break
            case "":
                startYaw = root.orbitYaw
                startPitch = root.basePitch
                break
            }
            mode = hit === "" ? "orbit" : hit
        }

        onPositionChanged: (mouse) => {
            if (!pressed) {
                const hit = hitTest(mouse.x, mouse.y)
                if (hit !== "" && hit !== hoverMode) {
                    root.endFlash()
                }
                hoverMode = hit
                followPointer(mouse.x, mouse.y)
                return
            }
            switch (mode) {
            case "light": {
                const light = root.lightAt(mouse.x + grabX, mouse.y + grabY)
                if (light) {
                    root.dragX = light.x
                    root.dragY = light.y
                    root.stretchX = root.stretchFor(light.beyondX)
                    root.stretchZ = root.stretchFor(light.beyondZ)
                    root.setLightPosition(light.x, light.y)
                }
                break
            }
            case "height": {
                const fraction = startValue + (grabY - mouse.y) / pressScale / root.lampSpan
                root.dragZ = 100 * Math.pow(20, root.clamp(fraction, 0, 1))
                root.setLightHeight(root.dragZ)
                break
            }
            case "softness": {
                const distance = Math.hypot(mouse.x - root.lampPoint.x, mouse.y - root.lampPoint.y)
                root.dragRadius = root.clamp(startValue + (distance - grabX) / root.haloSpan * 19.5, 0.5, 20)
                root.setLightRadius(root.dragRadius)
                break
            }
            case "elevation":
                root.dragElevation = root.clamp(startValue + (grabY - mouse.y) / pressScale / root.liftScale, 0, 50)
                root.setElevation(root.dragElevation)
                break
            case "icons":
                root.dragIconElevation = root.clamp(startValue + (grabY - mouse.y) / pressScale / root.iconLiftScale, 0, 30)
                root.setIconElevation(root.dragIconElevation)
                break
            case "orbit":
                root.orbitYaw = root.clamp(startYaw - (mouse.x - grabX) * 0.2, -30, 30)
                root.orbitPitch = root.clamp(startPitch + (mouse.y - grabY) * 0.15, root.minimumPitch, root.maximumPitch)
                    - root.defaultPitch
                break
            }
        }

        onReleased: (mouse) => {
            const turnOn = mode === "power" && hitTest(mouse.x, mouse.y) === "power"
            if (root.dragging) {
                // The value stays readable for a moment.
                root.flashFor(mode)
            }
            mode = ""
            stretchBack.restart()
            if (turnOn) {
                DockSettings.shadowEnabled = true
                root.takeFocus(lightXSlider)
            }
            hoverMode = containsMouse ? hitTest(mouse.x, mouse.y) : ""
            if (!containsMouse) {
                followPointer(root.viewW / 2, root.viewH / 2)
            }
        }
        onCanceled: {
            mode = ""
            stretchBack.restart()
        }
        onExited: {
            hoverMode = ""
            if (!pressed) {
                followPointer(root.viewW / 2, root.viewH / 2)
            }
        }

        onDoubleClicked: (mouse) => {
            const hit = hitTest(mouse.x, mouse.y)
            const keys = {
                "light": "shadowLightX",
                "height": "shadowLightZ",
                "softness": "shadowLightRadius",
                "elevation": "shadowElevation",
                "icons": "shadowIconElevation"
            }
            if (hit === "") {
                mode = "cancelled"
                orbitReset.restart()
            } else if (keys[hit] && root.power === 1) {
                // While the lamp still comes on, the first click lit it.
                mode = "cancelled"
                root.showExactValue(keys[hit])
            }
        }

        onWheel: (wheel) => {
            // Some platforms turn Shift+wheel into horizontal scrolling.
            const delta = wheel.angleDelta.y !== 0 ? wheel.angleDelta.y : wheel.angleDelta.x
            if (!root.lampOn || delta === 0) {
                wheel.accepted = false
                return
            }
            wheel.accepted = true
            clearFocusRings()
            if (wheelRest * delta < 0) {
                wheelRest = 0
            }
            wheelRest += delta
            // A wheel notch (120) is 5 steps; touchpads send finer ones.
            const steps = Math.trunc(wheelRest / 24)
            if (steps === 0 || pressed) {
                return
            }
            wheelRest -= steps * 24
            if (wheel.modifiers & Qt.ShiftModifier) {
                const z = DockSettings.shadowLightZ
                const change = z * (Math.pow(1.03, steps) - 1)
                // At least one 10 px step, or low lights would never move.
                root.setLightHeight(z + (steps > 0 ? Math.max(10, change) : Math.min(-10, change)))
                root.flashFor("height")
            } else {
                root.setIntensity(DockSettings.shadowIntensity + steps * 0.01)
                root.flashFor("strength")
            }
        }
    }

    // --- Keyboard and screen reader ---

    Keys.onEscapePressed: (event) => {
        event.accepted = dragging
        if (dragging) {
            sceneMouse.cancelDrag()
        }
    }

    Item {
        anchors.fill: parent
        visible: root.controlsShown
        Accessible.ignored: !root.controlsShown
        Accessible.role: Accessible.Grouping
        Accessible.name: i18n("Light position")
        Accessible.description: i18nc("@info light source state", "X %1, Y %2, height %3, radius %4",
                                      DockSettings.shadowLightX, DockSettings.shadowLightY,
                                      DockSettings.shadowLightZ, DockSettings.shadowLightRadius.toLocaleString(Qt.locale(), "f", 1))

        SceneSlider {
            id: lightXSlider
            settingName: i18n("Light X")
            exactKey: "shadowLightX"
            source: DockSettings.shadowLightX
            description: root.pixels(DockSettings.shadowLightX)
            minimumValue: -300
            maximumValue: 300
            stepSize: 5
            center: root.lampPoint
            shown: root.controlsShown
            onMoved: (newValue) => root.setLightPosition(newValue, DockSettings.shadowLightY)
            // On the lamp the arrow keys move it in both directions.
            downSteps: 0
            onNudged: (right, down) => {
                if (down !== 0) {
                    root.setLightPosition(DockSettings.shadowLightX, DockSettings.shadowLightY + down * stepSize)
                }
            }
            onExactRequested: (key) => root.showExactValue(key)
        }
        SceneSlider {
            id: lightYSlider
            settingName: i18n("Light Y")
            exactKey: "shadowLightY"
            source: DockSettings.shadowLightY
            description: root.pixels(DockSettings.shadowLightY)
            minimumValue: -300
            maximumValue: 300
            stepSize: 5
            center: root.lampPoint
            shown: root.controlsShown
            // Down moves the lamp down the screen.
            downSteps: 1
            onMoved: (newValue) => root.setLightPosition(DockSettings.shadowLightX, newValue)
            onExactRequested: (key) => root.showExactValue(key)
        }
        SceneSlider {
            id: heightSlider
            settingName: i18n("Light height")
            exactKey: "shadowLightZ"
            source: DockSettings.shadowLightZ
            description: root.pixels(DockSettings.shadowLightZ)
            minimumValue: 100
            maximumValue: 2000
            stepSize: 10
            center: Qt.vector3d(root.stemGripCenter.x, root.stemGripCenter.y, 1)
            shown: root.controlsShown
            onMoved: (newValue) => root.setLightHeight(newValue)
            onExactRequested: (key) => root.showExactValue(key)
        }
        SceneSlider {
            id: radiusSlider
            settingName: i18n("Light radius")
            exactKey: "shadowLightRadius"
            source: DockSettings.shadowLightRadius
            description: root.pixels(DockSettings.shadowLightRadius.toLocaleString(Qt.locale(), "f", 1))
            minimumValue: 0.5
            maximumValue: 20
            stepSize: 0.5
            // On the halo's grab point.
            center: Qt.vector3d(root.lampPoint.x + root.haloRadius * Math.SQRT1_2,
                                root.lampPoint.y - root.haloRadius * Math.SQRT1_2, 1)
            shown: root.controlsShown
            onMoved: (newValue) => root.setLightRadius(newValue)
            onExactRequested: (key) => root.showExactValue(key)
        }
        SceneSlider {
            id: elevationSlider
            settingName: i18n("Panel elevation")
            exactKey: "shadowElevation"
            source: DockSettings.shadowElevation
            description: root.pixels(DockSettings.shadowElevation)
            disabledReason: root.noPanel ? i18n("Transparent has no panel") : ""
            minimumValue: 0
            maximumValue: 50
            stepSize: 1
            center: Qt.vector3d(root.dockGripCenter.x, root.dockGripCenter.y, 1)
            shown: root.controlsShown
            onMoved: (newValue) => root.setElevation(newValue)
            onExactRequested: (key) => root.showExactValue(key)
        }
        SceneSlider {
            id: iconElevationSlider
            settingName: i18n("Icon elevation")
            exactKey: "shadowIconElevation"
            source: DockSettings.shadowIconElevation
            description: root.pixels(DockSettings.shadowIconElevation)
            minimumValue: 0
            maximumValue: 30
            stepSize: 1
            center: Qt.vector3d(root.iconGripCenter.x, root.iconGripCenter.y, 1)
            shown: root.controlsShown
            onMoved: (newValue) => root.setIconElevation(newValue)
            onExactRequested: (key) => root.showExactValue(key)
        }
        SceneSlider {
            id: intensitySlider
            settingName: i18n("Shadow intensity")
            exactKey: "shadowIntensity"
            source: DockSettings.shadowIntensity
            description: root.percent(DockSettings.shadowIntensity)
            minimumValue: 0
            maximumValue: 1
            stepSize: 0.05
            center: root.shadowPoint
            shown: root.controlsShown
            onMoved: (newValue) => root.setIntensity(newValue)
            onExactRequested: (key) => root.showExactValue(key)
        }
    }

    // The unlit lamp is a button.
    Item {
        id: powerButton
        readonly property bool shown: !root.lampOn && !root.parked
        x: root.lampPoint.x - width / 2
        y: root.lampPoint.y - height / 2
        width: 48
        height: 48
        visible: shown
        activeFocusOnTab: shown
        Accessible.ignored: !shown
        Accessible.role: Accessible.Button
        Accessible.name: i18n("Turn on the light")
        Accessible.focusable: shown
        Accessible.focused: activeFocus
        Accessible.onPressAction: root.turnOnLamp()
        Keys.onSpacePressed: root.turnOnLamp()
        Keys.onReturnPressed: root.turnOnLamp()
        Keys.onEnterPressed: root.turnOnLamp()
        Rectangle {
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: Kirigami.Theme.focusColor
            visible: powerButton.activeFocus
        }
    }

    // --- Word bubble ---

    Rectangle {
        id: bubble

        readonly property string target: root.activeTarget
        readonly property string wantedText: {
            if (target === "") {
                return ""
            }
            const value = root.valueText(target)
            if (root.dragging || root.flashTarget !== ""
                    || (target === "light" && sceneMouse.hoverMode === "")) {
                return value
            }
            if (sceneMouse.hoverMode === "" && target !== "power") {
                return i18nc("@info setting name: value", "%1: %2", root.focusName(), value)
            }
            return root.actionText(target)
        }
        // The first place around `center` that is inside the stage and clear
        // of the grips: `preferred` ("above", "side", "away" or "below"), then above,
        // the side towards the middle, the other side, below.
        function placeAround(center, reachX, reachY, preferred) {
            const gap = Kirigami.Units.largeSpacing
            const dx = reachX + gap + width / 2
            const dy = reachY + gap + height / 2
            const side = center.x > root.viewW / 2 ? -1 : 1
            const above = Qt.point(center.x, center.y - dy)
            const inner = Qt.point(center.x + side * dx, center.y)
            const outer = Qt.point(center.x - side * dx, center.y)
            const below = Qt.point(center.x, center.y + dy)
            // From a vertical dock, over the free floor.
            const away = Qt.point(center.x + Math.sign(root.defaultYaw) * dx, center.y)
            const places = preferred === "away" ? [away, below, above]
                : preferred === "side" ? [inner, outer, above, below]
                : preferred === "below" ? [below, above, inner, outer]
                : [above, inner, outer, below]
            const inside = p => p.x - width / 2 >= 8 && p.x + width / 2 <= root.viewW - 8
                && p.y - height / 2 >= 8 && p.y + height / 2 <= root.viewH - 8
            // Half a grip (16 x 28) plus a gap around it.
            const clearOf = (p, grip) => Math.abs(p.x - grip.x) >= width / 2 + 16
                || Math.abs(p.y - grip.y) >= height / 2 + 22
            const free = p => clearOf(p, root.stemGripCenter) && clearOf(p, root.dockGripCenter)
                && clearOf(p, root.iconGripCenter)
            return places.find(p => inside(p) && free(p)) ?? places.find(inside) ?? above
        }
        readonly property point anchorPoint: {
            switch (target) {
            case "light":
            case "softness":
                // Above a lamp in front of the dock are the icons.
                return placeAround(root.lampPoint, root.haloRadius, root.haloRadius,
                                   root.lampPoint.y > root.dockPoint.y ? "side" : "above")
            case "power":
                return placeAround(root.lampPoint, 24, 24, "above")
            case "height":
                return placeAround(root.stemGripCenter, 14, 20, "side")
            case "elevation":
            case "noPanel":
                return placeAround(root.dockGripCenter, 14, 20, "above")
            case "icons":
                return placeAround(root.iconGripCenter, 14, 20, root.uprightDock ? "away" : "above")
            }
            return placeAround(root.shadowPoint, 0, root.panelH * root.sceneScale * 0.35, "below")
        }
        // Text and place are kept while fading out.
        property string shownText
        property point shownPoint
        Binding on shownText {
            when: bubble.target !== ""
            value: bubble.wantedText
            restoreMode: Binding.RestoreNone
        }
        Binding on shownPoint {
            when: bubble.target !== ""
            value: bubble.anchorPoint
            restoreMode: Binding.RestoreNone
        }

        x: Math.round(root.clamp(shownPoint.x - width / 2, 8, Math.max(8, root.viewW - width - 8)))
        y: Math.round(root.clamp(shownPoint.y - height / 2, 8, Math.max(8, root.viewH - height - 8)))
        width: bubbleLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
        height: bubbleLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
        radius: height / 2
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
        opacity: target !== "" ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }

        QQC2.Label {
            id: bubbleLabel
            anchors.centerIn: parent
            text: bubble.shownText
            color: Kirigami.Theme.textColor
            font.features: ({ "tnum": 1 })
            Accessible.ignored: true
        }
    }
}
