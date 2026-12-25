// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

SettingsPage {
    id: page

    title: i18n("Position")
    subtitle: i18n("Where the dock lives on your screen")
    hint: i18n("Carry the dock to another edge, or lift it off the edge")
    settingKeys: ["Edge", "Floating", "FloatingMargin", "FloatingMarginReference", "AppMenuEnabled", "AppMenuPosition"]
    stageHeight: Kirigami.Units.gridUnit * 21

    // Edge indices follow the kcfg Edge enum: 0 Top, 1 Bottom, 2 Left, 3 Right.
    readonly property var edgeNames: [
        i18n("Top"),
        i18n("Bottom"),
        i18n("Left"),
        i18n("Right")
    ]

    // Taller for a vertical dock, which is shown whole.
    readonly property real tileHeight: Kirigami.Units.gridUnit * (DockSettings.edge > 1 ? 9 : 6)
    // Checkmark on the side of the tile across from the dock's edge.
    readonly property int tileBadgeCorner: [Qt.BottomRightCorner, Qt.TopRightCorner, Qt.TopRightCorner, Qt.TopLeftCorner][DockSettings.edge]

    // Where the dock shows the app menu button (MiniDock.appMenuPosition).
    readonly property int appMenuPosition: DockSettings.appMenuEnabled ? DockSettings.appMenuPosition : -1

    function setAppMenuPosition(position) {
        // Never moves a button that is about to go or yet to come. Off takes the
        // default position along, as no control shows it.
        if (position < 0) {
            DockSettings.appMenuEnabled = false
        }
        DockSettings.appMenuPosition = Math.max(0, position)
        DockSettings.appMenuEnabled = position >= 0
    }

    function gapWords(value) {
        if (value <= 4) {
            return i18nc("@label size of the gap under the dock", "Barely lifted")
        }
        if (value <= 12) {
            return i18nc("@label size of the gap under the dock", "Close")
        }
        if (value <= 32) {
            return i18nc("@label size of the gap under the dock", "Airy")
        }
        if (value <= 72) {
            return i18nc("@label size of the gap under the dock", "High")
        }
        return i18nc("@label size of the gap under the dock", "Far away")
    }

    exactValues: [
        {
            key: "floatingMargin",
            label: i18n("Floating margin"),
            from: 1,
            to: 128,
            step: 1,
            decimals: 0,
            scale: 1,
            suffix: i18n("px"),
            enabled: DockSettings.floating,
            disabledReason: i18n("Choose Floating to edit")
        }
    ]

    stage: Component {
        Item {
            id: stageRoot

            readonly property real pad: Kirigami.Units.gridUnit
            // The page draws its hint over the bottom of the stage. The
            // compact stage of a scrolled page (below 13 grid units) has no
            // hint and gives that space to the pictures.
            readonly property real hintSpace: Math.max(pad / 2,
                page.hintInset - Math.max(0, Kirigami.Units.gridUnit * 13 - height))
            readonly property real areaWidth: Math.max(1, width - 3 * pad)
            readonly property real switchSpace: floatingSwitch.height + Kirigami.Units.largeSpacing
            readonly property real areaHeight: Math.max(1, height - pad - hintSpace - switchSpace)

            // Both pictures share their top and bottom.
            readonly property real pictureHeight: Math.min(areaHeight, areaWidth * 0.62 / screen.screenAspect)
            readonly property real screenWidth: pictureHeight * screen.screenAspect
            readonly property real loupeWidth: Math.min(areaWidth - screenWidth, pictureHeight * 1.6)
            readonly property real pictureX: Math.round((width - screenWidth - pad - loupeWidth) / 2)
            readonly property real pictureY: Math.round(pad + (areaHeight - pictureHeight) / 2)
            readonly property real pictureRadius: 12

            Rectangle {
                anchors.fill: parent
                color: Qt.alpha(Kirigami.Theme.textColor, 0.04)
            }

            // Holds the focus during a drag, so that Escape cancels the drag
            // instead of closing the window.
            Item {
                id: dragKeys

                Keys.onShortcutOverride: event => {
                    event.accepted = event.key === Qt.Key_Escape && (carrier.carrying || lift.dragging)
                }
                Keys.onEscapePressed: event => {
                    if (carrier.carrying) {
                        carrier.drop(DockSettings.edge)
                    } else if (lift.dragging) {
                        lift.cancel()
                    } else {
                        event.accepted = false
                    }
                }
            }

            // --- The whole screen: carry the dock to an edge ---

            Item {
                id: screenArea

                x: stageRoot.pictureX
                y: stageRoot.pictureY
                // Exactly the screen's shape, so the frame is the screen edge.
                width: stageRoot.screenWidth
                height: stageRoot.pictureHeight

                DesktopStage {
                    id: screen

                    anchors.fill: parent
                    fitScreen: true
                    elevated: true
                    radius: stageRoot.pictureRadius
                    active: page.windowActive

                    // Screen edge picker: four radio buttons over the screen
                    // edges. Tab enters at the selected edge; arrow keys move
                    // the selection spatially.
                    Item {
                        id: edgeGroup

                        property int focusedEdge: -1

                        anchors.fill: parent
                        Accessible.role: Accessible.Grouping
                        Accessible.name: i18n("Screen edge")

                        function select(edgeIdx, focusReason) {
                            if (carrier.carrying) {
                                return
                            }
                            DockSettings.edge = edgeIdx
                            if (focusReason !== undefined) {
                                edgeZones.itemAt(edgeIdx).forceActiveFocus(focusReason)
                            }
                        }

                        Repeater {
                            id: edgeZones
                            model: 4

                            QQC2.AbstractButton {
                                id: zone

                                required property int index
                                readonly property bool isSelected: DockSettings.edge === index
                                readonly property bool isHorizontalEdge: index < 2

                                text: page.edgeNames[index]
                                checkable: false
                                checked: isSelected
                                hoverEnabled: true
                                focusPolicy: Qt.StrongFocus
                                // Radio-group convention: only the selected edge is a Tab stop.
                                activeFocusOnTab: isSelected

                                // Top and bottom quarter strips across the full
                                // width, left and right ones in the middle half.
                                x: index === 3 ? edgeGroup.width * 0.75 : 0
                                y: index === 0 ? 0 : (index === 1 ? edgeGroup.height * 0.75 : edgeGroup.height * 0.25)
                                width: isHorizontalEdge ? edgeGroup.width : edgeGroup.width * 0.25
                                height: isHorizontalEdge ? edgeGroup.height * 0.25 : edgeGroup.height * 0.5

                                Accessible.role: Accessible.RadioButton
                                Accessible.name: text
                                Accessible.checkable: true
                                Accessible.checked: isSelected
                                Accessible.onPressAction: edgeGroup.select(index)
                                Accessible.onToggleAction: edgeGroup.select(index)

                                onClicked: edgeGroup.select(index)
                                Keys.onReturnPressed: edgeGroup.select(index)
                                Keys.onEnterPressed: edgeGroup.select(index)
                                Keys.onUpPressed: edgeGroup.select(0, Qt.TabFocusReason)
                                Keys.onDownPressed: edgeGroup.select(1, Qt.TabFocusReason)
                                Keys.onLeftPressed: edgeGroup.select(2, Qt.TabFocusReason)
                                Keys.onRightPressed: edgeGroup.select(3, Qt.TabFocusReason)

                                onVisualFocusChanged: {
                                    if (visualFocus) {
                                        edgeGroup.focusedEdge = index
                                    } else if (edgeGroup.focusedEdge === index) {
                                        edgeGroup.focusedEdge = -1
                                    }
                                }

                                HoverHandler {
                                    cursorShape: Qt.PointingHandCursor
                                }

                                background: null
                                contentItem: null
                            }
                        }

                        // Landing strips: the light along the edge that takes the dock.
                        Repeater {
                            model: 4

                            Rectangle {
                                id: strip

                                required property int index
                                readonly property bool isHorizontalEdge: index < 2
                                readonly property bool startsAtOrigin: index === 0 || index === 2
                                readonly property Item zone: edgeZones.count > index ? edgeZones.itemAt(index) : null
                                readonly property real depth: dock.thickness + carrier.gap + Kirigami.Units.gridUnit
                                readonly property color glow: Qt.alpha(Kirigami.Theme.highlightColor, 0.7)
                                readonly property color clear: Qt.alpha(Kirigami.Theme.highlightColor, 0)

                                x: index === 3 ? edgeGroup.width - width : 0
                                y: index === 1 ? edgeGroup.height - height : 0
                                width: isHorizontalEdge ? edgeGroup.width : depth
                                height: isHorizontalEdge ? depth : edgeGroup.height
                                gradient: Gradient {
                                    orientation: strip.isHorizontalEdge ? Gradient.Vertical : Gradient.Horizontal
                                    GradientStop { position: 0; color: strip.startsAtOrigin ? strip.glow : strip.clear }
                                    GradientStop { position: 1; color: strip.startsAtOrigin ? strip.clear : strip.glow }
                                }

                                opacity: {
                                    if (carrier.carrying) {
                                        return carrier.shownEdge === index ? 1 : 0
                                    }
                                    return zone && zone.hovered && !zone.isSelected ? 0.6 : 0
                                }
                                visible: opacity > 0
                                Behavior on opacity {
                                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                                }

                                Rectangle {
                                    x: strip.index === 3 ? parent.width - width : 0
                                    y: strip.index === 1 ? parent.height - height : 0
                                    width: strip.isHorizontalEdge ? parent.width : 3
                                    height: strip.isHorizontalEdge ? 3 : parent.height
                                    color: Kirigami.Theme.highlightColor
                                }
                            }
                        }
                    }

                    // The dock rests on `shownEdge` or is on its way there:
                    // `settle` blends from the carried position (0) to the
                    // resting one (1).
                    Item {
                        id: carrier

                        property bool carrying: false
                        // Written by code only: a glide has to start from the
                        // old position when DockSettings.edge changes.
                        property int shownEdge: 1
                        property real carriedX: 0
                        property real carriedY: 0
                        property real settle: 1

                        property real pressX: 0
                        property real pressY: 0
                        property real pressOffsetX: 0
                        property real pressOffsetY: 0
                        property bool pressVertical: false

                        // Drawn larger than the miniature screen's scale: at
                        // true scale the dock is too small to take hold of.
                        readonly property real enlargement: Math.min(2.4,
                            0.62 * Math.min(screen.screenSize.width, screen.screenSize.height) / Math.max(1, dock.restLengthReal))
                        readonly property real dockUnit: screen.unit * enlargement
                        readonly property real gap: DockSettings.floating
                            ? Math.min(DockSettings.floatingMargin * dockUnit, Math.min(width, height) * 0.25) : 0
                        readonly property real restInset: gap + dock.thickness / 2
                        readonly property real restX: shownEdge === 2 ? restInset : (shownEdge === 3 ? width - restInset : width / 2)
                        readonly property real restY: shownEdge === 0 ? restInset : (shownEdge === 1 ? height - restInset : height / 2)
                        readonly property real centerX: restX * settle + inside(carriedX, dock.width * dock.scale, width) * (1 - settle)
                        readonly property real centerY: restY * settle + inside(carriedY, dock.height * dock.scale, height) * (1 - settle)

                        anchors.fill: parent

                        Component.onCompleted: shownEdge = DockSettings.edge

                        /// Centre closest to `center` that keeps `size` within 0..`extent`.
                        function inside(center, size, extent) {
                            return Math.max(size / 2, Math.min(extent - size / 2, center))
                        }

                        // The landing place attracts the dock on each axis:
                        // within `magnetReach` the distance shrinks smoothly to
                        // zero, without a jump and without ever moving back.
                        readonly property real magnetReach: dock.thickness * 1.25

                        function attracted(position, rest) {
                            const distance = position - rest
                            return Math.abs(distance) < magnetReach
                                ? rest + distance * Math.abs(distance) / magnetReach : position
                        }
                        /// Inverse of attracted().
                        function released(position, rest) {
                            const distance = position - rest
                            return Math.abs(distance) < magnetReach
                                ? rest + Math.sign(distance) * Math.sqrt(Math.abs(distance) * magnetReach) : position
                        }

                        function showEdge(edge) {
                            const turned = (edge < 2) !== (shownEdge < 2)
                            shownEdge = edge
                            if (turned) {
                                turnAnimation.restart()
                            }
                        }

                        function glideTo(edge) {
                            const fromX = centerX
                            const fromY = centerY
                            settleAnimation.stop()
                            showEdge(edge)
                            carriedX = fromX
                            carriedY = fromY
                            settle = 0
                            settleAnimation.start()
                        }

                        function pickUp(px, py) {
                            const fromX = centerX
                            const fromY = centerY
                            settleAnimation.stop()
                            carriedX = fromX
                            carriedY = fromY
                            settle = 0
                            pressX = px
                            pressY = py
                            pressOffsetX = px - released(fromX, restX)
                            pressOffsetY = py - released(fromY, restY)
                            pressVertical = shownEdge > 1
                            carrying = true
                        }

                        function carryTo(pointerX, pointerY) {
                            const px = Math.max(0, Math.min(width, pointerX))
                            const py = Math.max(0, Math.min(height, pointerY))
                            // The dock's centre decides at first, the pointer
                            // once it has travelled: a dock held at its end
                            // must not flip to the neighbouring edge at once.
                            const travel = Math.hypot(px - pressX, py - pressY)
                            const keep = Math.max(0, 1 - travel / (0.25 * Math.max(1, Math.min(width, height))))
                            const edge = nearestEdge(px - pressOffsetX * keep, py - pressOffsetY * keep)
                            if (edge !== shownEdge) {
                                showEdge(edge)
                            }
                            // A turned dock is held at the same spot along its length.
                            const turned = (shownEdge > 1) !== pressVertical
                            carriedX = attracted(px - (turned ? pressOffsetY : pressOffsetX), restX)
                            carriedY = attracted(py - (turned ? pressOffsetX : pressOffsetY), restY)
                        }

                        function nearestEdge(px, py) {
                            const distances = [py / height, 1 - py / height, px / width, 1 - px / width]
                            // Prefer the current edge a little, so the diagonals don't flicker.
                            let best = shownEdge
                            let bestDistance = distances[best] - 0.04
                            for (let i = 0; i < 4; ++i) {
                                if (distances[i] < bestDistance) {
                                    best = i
                                    bestDistance = distances[i]
                                }
                            }
                            return best
                        }

                        function drop(edge) {
                            carrying = false
                            glideTo(edge)
                            DockSettings.edge = edge
                            edgeZones.itemAt(edge).forceActiveFocus(Qt.MouseFocusReason)
                        }

                        Connections {
                            target: DockSettings
                            function onEdgeChanged() {
                                if (!carrier.carrying && carrier.shownEdge !== DockSettings.edge) {
                                    carrier.glideTo(DockSettings.edge)
                                }
                            }
                        }

                        NumberAnimation {
                            id: settleAnimation
                            target: carrier
                            property: "settle"
                            to: 1
                            duration: Kirigami.Units.longDuration * 2
                            easing.type: Easing.OutCubic
                        }

                        // Where the dock will land.
                        Rectangle {
                            x: carrier.restX - width / 2
                            y: carrier.restY - height / 2
                            width: dock.width
                            height: dock.height
                            radius: Math.min(dock.thickness / 2, Math.max(4, DockSettings.cornerRadius * carrier.dockUnit))
                            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.2)
                            border.width: 2
                            border.color: Kirigami.Theme.highlightColor
                            opacity: carrier.carrying ? 1 : 0
                            visible: opacity > 0
                            Behavior on opacity {
                                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                            }
                        }

                        MiniDock {
                            id: dock

                            property real liftScale: carrier.carrying ? 1.04 : 1
                            property real turnScale: 1

                            edge: carrier.shownEdge
                            unit: carrier.dockUnit
                            backdrop: screen.backdrop
                            active: screen.active
                            appMenuPosition: page.appMenuPosition
                            // The dock is an object to carry here; its icons stay calm.
                            maxZoomFactor: 1
                            x: carrier.centerX - width / 2
                            y: carrier.centerY - height / 2
                            scale: liftScale * turnScale
                            opacity: turnScale

                            Behavior on liftScale {
                                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                            }
                            NumberAnimation {
                                id: turnAnimation
                                target: dock
                                property: "turnScale"
                                from: 0.8
                                to: 1
                                duration: Kirigami.Units.longDuration
                                easing.type: Easing.OutCubic
                            }

                            // Grabber on the side facing the screen's middle.
                            Rectangle {
                                readonly property real longSide: Kirigami.Units.gridUnit * 1.75
                                readonly property real shortSide: 5
                                readonly property real distance: Kirigami.Units.smallSpacing

                                width: dock.vertical ? shortSide : longSide
                                height: dock.vertical ? longSide : shortSide
                                radius: shortSide / 2
                                x: dock.vertical ? (dock.edge === 2 ? dock.width + distance : -width - distance)
                                                 : (dock.width - width) / 2
                                y: dock.vertical ? (dock.height - height) / 2
                                                 : (dock.edge === 0 ? dock.height + distance : -height - distance)
                                color: dockGrab.containsMouse || carrier.carrying ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
                                border.width: 1
                                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.6)
                            }

                            // Keyboard focus on the selected edge.
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -3
                                radius: Math.min(height, width) / 4
                                color: "transparent"
                                border.width: 2
                                border.color: Kirigami.Theme.focusColor
                                visible: edgeGroup.focusedEdge === DockSettings.edge
                            }
                        }

                        // The part the close-up shows, in the same frame.
                        CloseUpFrame {
                            readonly property real ratio: carrier.dockUnit / lift.unit

                            width: lift.width * ratio
                            height: lift.height * ratio
                            readonly property real inset: lift.pan * ratio

                            x: carrier.shownEdge === 2 ? inset : (carrier.shownEdge === 3 ? parent.width - width - inset : (parent.width - width) / 2)
                            y: carrier.shownEdge === 0 ? inset : (carrier.shownEdge === 1 ? parent.height - height - inset : (parent.height - height) / 2)
                            radius: Math.min(6, width / 4, height / 4)
                            lit: lift.dragging || marginHandle.active
                            opacity: carrier.carrying || settleAnimation.running ? 0 : 1
                            visible: opacity > 0
                            Behavior on opacity {
                                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                            }
                        }

                        MouseArea {
                            id: dockGrab

                            anchors.fill: dock
                            anchors.margins: -Kirigami.Units.largeSpacing
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                            onPressed: mouse => {
                                const point = mapToItem(carrier, mouse.x, mouse.y)
                                dragKeys.forceActiveFocus(Qt.MouseFocusReason)
                                carrier.pickUp(point.x, point.y)
                            }
                            onPositionChanged: mouse => {
                                if (carrier.carrying) {
                                    const point = mapToItem(carrier, mouse.x, mouse.y)
                                    carrier.carryTo(point.x, point.y)
                                }
                            }
                            onReleased: {
                                if (carrier.carrying) {
                                    carrier.drop(carrier.shownEdge)
                                }
                            }
                            onCanceled: {
                                if (carrier.carrying) {
                                    carrier.drop(DockSettings.edge)
                                }
                            }
                        }
                    }
                }
            }

            // --- Close-up of the dock's edge: lift the dock off it ---

            Item {
                id: lift

                readonly property int edge: DockSettings.edge
                readonly property bool vertical: edge > 1
                readonly property real extent: vertical ? width : height
                readonly property real alongLength: vertical ? height : width

                property bool dragging: false
                // Real pixels from the dock's near face to the grabbed point.
                property real grabDepth: 0
                property point pointer
                property bool pressFloating: false
                property int pressMargin: 0
                property real attachBelow: 0
                property real liveGap: 0

                readonly property real maximumGap: 128
                readonly property real dockDepth: DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing
                // Depth for the dock and its gap. The rest holds the outer half
                // of the handle and, on the bottom edge, the bubble above it.
                readonly property real room: extent - Math.min(extent * 0.25,
                    Kirigami.Units.gridUnit * (edge === 1 ? 2.75 : 1.25))
                // Up to about twice the actual size, and small enough that gaps
                // up to `steadyGap` never rescale the view: there, a lift shows
                // as distance alone.
                readonly property real steadyGap: 48
                readonly property real steadyUnit: Math.min(2, fittedUnit(steadyGap))

                // A drag keeps the scale of its press: the view pans instead,
                // and eases to the new fit after the release. 1 = held.
                property real hold: 0
                property real heldUnit: 1
                readonly property real unit: heldUnit * hold + unitFor(gap) * (1 - hold)

                // Panning, in preview pixels: up to `kneeGap` the dock moves by
                // the whole gap, beyond it by a part, so that it reaches the end
                // of the room at the widest gap while still under the pointer.
                property real kneeGap: 1
                property real kneeShown: 1
                readonly property real widestGapPx: maximumGap * heldUnit
                readonly property real farthestShown: Math.max(kneeShown + 1, room - dockDepth * heldUnit)
                /// How far the screen edge has moved out of the view.
                readonly property real pan: {
                    const full = gap * heldUnit
                    return hold * (full - shownFor(full))
                }

                function shownFor(full) {
                    return full <= kneeGap ? full * kneeShown / kneeGap
                        : kneeShown + (full - kneeGap) * (farthestShown - kneeShown) / (widestGapPx - kneeGap)
                }

                // Scale at which the dock's far face reaches the end of the room
                // at the widest gap. Below that the face still moves outwards
                // with the gap, so that every gap has its own pointer position.
                function fittedUnit(gap) {
                    const depth = dockDepth + gap
                    return room * Math.pow(depth / (dockDepth + maximumGap), 1 / 3) / depth
                }
                function unitFor(gap) {
                    return Math.min(steadyUnit, fittedUnit(gap))
                }

                // Gap that puts the grabbed point `distance` away from the
                // view's edge during a drag; the inverse of shownFor().
                function gapAt(distance) {
                    const shown = distance - grabDepth * heldUnit
                    const full = shown <= kneeShown ? shown * kneeGap / kneeShown
                        : kneeGap + (shown - kneeShown) * (widestGapPx - kneeGap) / (farthestShown - kneeShown)
                    return Math.max(0, Math.min(maximumGap, full / heldUnit))
                }

                function holdView() {
                    reframe.stop()
                    const scale = unit
                    const full = gap * scale
                    const shown = full - pan
                    const reach = room - dockDepth * scale
                    if (pan > 0.01) {
                        // Caught while still easing back.
                        kneeGap = full
                        kneeShown = shown
                    } else {
                        // Without any need to pan the knee is never reached.
                        kneeGap = maximumGap * scale <= reach ? maximumGap * scale : Math.max(full, reach * 0.6)
                        kneeShown = kneeGap
                    }
                    heldUnit = scale
                    hold = 1
                }

                onDraggingChanged: {
                    if (!dragging) {
                        reframe.restart()
                    }
                }

                NumberAnimation {
                    id: reframe
                    target: lift
                    property: "hold"
                    to: 0
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutCubic
                }

                property real baseGap: dragging ? liveGap : DockSettings.floatingMargin
                Behavior on baseGap {
                    enabled: !lift.dragging
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
                // 1 = pulled onto the edge.
                property real attachment: DockSettings.floating ? 0 : 1
                Behavior on attachment {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
                /// Shown gap in real pixels.
                readonly property real gap: baseGap * (1 - attachment)
                readonly property real gapPx: gap * unit
                /// Distances of the dock's two faces from the view's edge.
                readonly property real nearFace: gapPx - pan
                readonly property real farFace: nearFace + slice.thickness

                x: screenArea.x + screenArea.width + stageRoot.pad
                y: stageRoot.pictureY
                width: Math.max(1, stageRoot.loupeWidth)
                height: stageRoot.pictureHeight

                // Position across the edge of something `size` long that
                // starts `distance` away from the screen edge.
                function acrossX(distance, size) {
                    return edge === 2 ? distance : width - distance - size
                }
                function acrossY(distance, size) {
                    return edge === 0 ? distance : height - distance - size
                }

                function pointerDistance(px, py) {
                    switch (edge) {
                    case 0: return py
                    case 1: return height - py
                    case 2: return px
                    default: return width - px
                    }
                }

                function begin(px, py) {
                    pointer = Qt.point(px, py)
                    pressFloating = DockSettings.floating
                    pressMargin = DockSettings.floatingMargin
                    // A dock that is already very close must not snap at the first touch.
                    attachBelow = pressFloating ? Math.min(3, pressMargin / 2) : 3
                    holdView()
                    liveGap = gap
                    grabDepth = (pointerDistance(px, py) - nearFace) / unit
                    dragging = true
                }

                function move(px, py) {
                    pointer = Qt.point(px, py)
                    const raw = gapAt(pointerDistance(px, py))
                    if (DockSettings.floating) {
                        if (raw < attachBelow) {
                            DockSettings.floating = false
                            // Attaching keeps the gap from before the drag for next time.
                            DockSettings.floatingMargin = pressMargin
                            return
                        }
                    } else if (raw <= 5) {
                        return
                    }
                    liveGap = raw
                    DockSettings.floatingMargin = Math.max(1, Math.round(raw))
                    if (!DockSettings.floating) {
                        attachBelow = 3
                        DockSettings.floating = true
                    }
                }

                function finish() {
                    dragging = false
                    if (DockSettings.floating) {
                        marginHandle.forceActiveFocus(Qt.MouseFocusReason)
                    } else {
                        floatingSwitch.forceActiveFocus(Qt.MouseFocusReason)
                    }
                }

                function cancel() {
                    DockSettings.floatingMargin = pressMargin
                    DockSettings.floating = pressFloating
                    finish()
                }

                onEdgeChanged: turnIn.restart()
                NumberAnimation {
                    id: turnIn
                    target: loupeView
                    property: "opacity"
                    from: 0.2
                    to: 1
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.OutCubic
                }

                Kirigami.ShadowedRectangle {
                    anchors.fill: parent
                    radius: stageRoot.pictureRadius
                    color: Kirigami.Theme.backgroundColor
                    shadow.size: Kirigami.Units.gridUnit * 0.75
                    shadow.yOffset: 2
                    shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.35)
                }

                Rectangle {
                    id: loupeMask
                    anchors.fill: parent
                    radius: stageRoot.pictureRadius
                    visible: false
                    layer.enabled: true
                }

                Item {
                    id: loupeView

                    anchors.fill: parent
                    clip: true
                    layer.enabled: true
                    layer.effect: MultiEffect {
                        autoPaddingEnabled: false
                        maskEnabled: true
                        maskSource: loupeMask
                        maskThresholdMin: 0.5
                        maskSpreadAtMin: 1.0
                    }

                    DesktopStage {
                        id: loupe

                        // Grows past the view on the side of the screen edge:
                        // that is the pan.
                        x: lift.edge === 2 ? -lift.pan : 0
                        y: lift.edge === 0 ? -lift.pan : 0
                        width: lift.width + (lift.vertical ? lift.pan : 0)
                        height: lift.height + (lift.vertical ? 0 : lift.pan)
                        active: page.windowActive
                        // The wallpaper is magnified as much as the dock, so
                        // this is the framed part of the screen picture. Not
                        // from screen.unit / dockUnit: while the page is laid
                        // out one of them can be stale, and the wallpaper
                        // would be decoded at hundreds of times its size.
                        unit: lift.unit / carrier.enlargement

                        MiniDock {
                            id: slice

                            unit: lift.unit
                            backdrop: loupe.backdrop
                            active: loupe.active
                            appMenuPosition: page.appMenuPosition
                            maxZoomFactor: 1
                            // The page positions the slice: the gap follows the
                            // pointer between whole pixels.
                            floating: false
                            x: lift.vertical ? (lift.edge === 2 ? lift.gapPx : parent.width - width - lift.gapPx)
                                             : (parent.width - width) / 2
                            y: lift.vertical ? (parent.height - height) / 2
                                             : (lift.edge === 0 ? lift.gapPx : parent.height - height - lift.gapPx)
                        }
                    }
                }

                CloseUpFrame {
                    anchors.fill: parent
                    radius: stageRoot.pictureRadius
                    lit: lift.dragging || marginHandle.active
                }

                // The gap itself, with a ruler that moves along when the view
                // pans.
                Rectangle {
                    id: gapArea

                    readonly property real size: Math.max(0, Math.min(lift.nearFace, lift.extent))

                    x: lift.vertical ? lift.acrossX(0, width) : 0
                    y: lift.vertical ? 0 : lift.acrossY(0, height)
                    width: lift.vertical ? size : lift.width
                    height: lift.vertical ? lift.height : size
                    radius: Math.min(stageRoot.pictureRadius, size / 2)
                    color: Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
                    opacity: lift.dragging || marginHandle.active || marginHandle.hovered ? 1 : 0
                    visible: opacity > 0
                    Behavior on opacity {
                        NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                    }

                    Repeater {
                        // Every 8 real pixels, a longer one every 32.
                        model: lift.maximumGap / 8

                        Rectangle {
                            required property int index
                            readonly property real distance: (index + 1) * 8 * lift.unit - lift.pan
                            readonly property real length: Kirigami.Units.gridUnit * (index % 4 === 3 ? 1.5 : 0.75)

                            visible: distance > 3 && distance < gapArea.size - 2
                            width: lift.vertical ? 3 : length
                            height: lift.vertical ? length : 3
                            x: lift.vertical ? (lift.edge === 2 ? distance : gapArea.width - distance) - 1.5
                                             : (gapArea.width - width) / 2
                            y: lift.vertical ? (gapArea.height - height) / 2
                                             : (lift.edge === 0 ? distance : gapArea.height - distance) - 1.5
                            // Light and dark, to read on any wallpaper.
                            color: Kirigami.Theme.textColor
                            border.width: 1
                            border.color: Kirigami.Theme.backgroundColor
                            opacity: 0.6
                        }
                    }
                }

                // The screen edge; it lights up when the dock holds on to it.
                Rectangle {
                    readonly property real length: lift.alongLength - 2 * stageRoot.pictureRadius

                    x: lift.vertical ? lift.acrossX(0, width) : stageRoot.pictureRadius
                    y: lift.vertical ? stageRoot.pictureRadius : lift.acrossY(0, height)
                    width: lift.vertical ? 3 : length
                    height: lift.vertical ? length : 3
                    radius: 1.5
                    color: Kirigami.Theme.highlightColor
                    // Gone once the view has panned away from it.
                    opacity: (0.35 + 0.65 * lift.attachment) * Math.max(0, 1 - lift.pan / 6)
                }

                StageHandle {
                    id: marginHandle

                    settingName: i18n("Floating margin")
                    exactKey: "floatingMargin"
                    enabled: DockSettings.floating || lift.dragging
                    // Attached, the slider is off but the dock can still be
                    // pulled away here.
                    grabbable: true
                    held: lift.dragging
                    heldPoint: lift.pointer
                    value: DockSettings.floatingMargin
                    minimumValue: 1
                    maximumValue: 128
                    stepSize: 1
                    axis: [Qt.vector2d(0, 1), Qt.vector2d(0, -1), Qt.vector2d(1, 0), Qt.vector2d(-1, 0)][lift.edge]
                    pixelsPerUnit: lift.unit
                    valueText: DockSettings.floating ? page.gapWords(DockSettings.floatingMargin) : i18n("Attached")
                    exactText: DockSettings.floating
                        ? i18nc("@label pixels", "%1 px", DockSettings.floatingMargin) : i18n("Attached")
                    kind: lift.vertical ? StageHandle.HorizontalGrip : StageHandle.VerticalGrip
                    centerX: lift.vertical ? lift.acrossX(lift.farFace, 0) : lift.width / 2
                    centerY: lift.vertical ? lift.height / 2 : lift.acrossY(lift.farFace, 0)
                    onMoved: value => DockSettings.floatingMargin = value
                }

                // Lies over the handle: the whole slice, handle included, is
                // one thing to grab, and only this drag can snap to the edge.
                Item {
                    anchors.fill: parent
                    // StageHandle raises itself up to 2.
                    z: 3
                    clip: true

                    MouseArea {
                        id: sliceGrab

                        readonly property real reach: slice.thickness + Kirigami.Units.gridUnit

                        x: lift.vertical ? lift.acrossX(lift.nearFace, width) : 0
                        y: lift.vertical ? 0 : lift.acrossY(lift.nearFace, height)
                        width: lift.vertical ? reach : lift.width
                        height: lift.vertical ? lift.height : reach
                        preventStealing: true
                        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                        onPressed: mouse => {
                            const point = mapToItem(lift, mouse.x, mouse.y)
                            dragKeys.forceActiveFocus(Qt.MouseFocusReason)
                            lift.begin(point.x, point.y)
                        }
                        onPositionChanged: mouse => {
                            if (lift.dragging) {
                                const point = mapToItem(lift, mouse.x, mouse.y)
                                lift.move(point.x, point.y)
                            }
                        }
                        onReleased: {
                            if (lift.dragging) {
                                lift.finish()
                            }
                        }
                        onCanceled: {
                            if (lift.dragging) {
                                lift.cancel()
                            }
                        }
                        onDoubleClicked: {
                            // Ends the drag first: its release would take the
                            // focus back from the exact value field.
                            lift.dragging = false
                            if (DockSettings.floating) {
                                Window.window.focusExactValue("floatingMargin")
                            }
                        }
                    }
                }
            }

            // Attached | Floating. One switch for assistive technology and the
            // keyboard; the pointer picks a segment.
            QQC2.AbstractButton {
                id: floatingSwitch

                property real thumbPosition: DockSettings.floating ? 1 : 0
                Behavior on thumbPosition {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                function toggleFloating() {
                    DockSettings.floating = !DockSettings.floating
                }

                x: lift.x + (lift.width - width) / 2
                y: lift.y + lift.height + Kirigami.Units.largeSpacing
                width: Math.min(lift.width, Kirigami.Units.gridUnit * 13)
                height: Math.round(Kirigami.Units.gridUnit * 1.75)
                padding: 2
                text: i18n("Floating")
                checkable: false
                checked: DockSettings.floating
                focusPolicy: Qt.StrongFocus

                Accessible.role: Accessible.CheckBox
                Accessible.name: text
                Accessible.description: i18n("Detach the dock from the screen edge")
                Accessible.checkable: true
                Accessible.checked: DockSettings.floating
                Accessible.onPressAction: toggleFloating()
                Accessible.onToggleAction: toggleFloating()

                onClicked: toggleFloating()
                Keys.onReturnPressed: toggleFloating()
                Keys.onEnterPressed: toggleFloating()
                Keys.onLeftPressed: DockSettings.floating = false
                Keys.onRightPressed: DockSettings.floating = true

                background: Rectangle {
                    radius: height / 2
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.1)

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -3
                        radius: height / 2
                        color: "transparent"
                        border.width: 2
                        border.color: Kirigami.Theme.focusColor
                        visible: floatingSwitch.visualFocus
                    }
                }

                contentItem: Item {
                    id: segments

                    Rectangle {
                        x: floatingSwitch.thumbPosition * segments.width / 2
                        width: segments.width / 2
                        height: segments.height
                        radius: height / 2
                        color: Kirigami.Theme.backgroundColor
                        border.width: 1
                        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
                    }

                    Repeater {
                        model: [i18n("Attached"), i18n("Floating")]

                        QQC2.Label {
                            id: segment

                            required property int index
                            required property string modelData
                            readonly property bool current: DockSettings.floating === (index === 1)

                            x: index * segments.width / 2
                            width: segments.width / 2
                            height: segments.height
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                            text: modelData
                            color: current ? Kirigami.Theme.textColor : page.secondaryTextColor
                            font.weight: current ? Font.DemiBold : Font.Normal
                            Accessible.ignored: true

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    floatingSwitch.forceActiveFocus(Qt.MouseFocusReason)
                                    DockSettings.floating = segment.index === 1
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Frame shared by the close-up and the part of the screen it shows. A
    // light and a dark tone keep it readable on any wallpaper.
    component CloseUpFrame: Rectangle {
        id: closeUpFrame

        property bool lit: false

        color: "transparent"
        border.width: 3
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.45)

        Rectangle {
            anchors.fill: parent
            anchors.margins: 0.5
            radius: Math.max(0, closeUpFrame.radius - 0.5)
            color: "transparent"
            border.width: 2
            border.color: closeUpFrame.lit ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
            Behavior on border.color {
                ColorAnimation { duration: Kirigami.Units.shortDuration }
            }
        }
    }

    // One option of "Measure gap from": the dock, the line its gap starts at
    // and, for panels, the Plasma panel that line belongs to.
    component GapTile: DesktopStage {
        id: tile

        property bool showPanel: false

        readonly property bool vertical: edge > 1
        // Real sizes of the drawn panel: its depth, the row of its items and
        // the widest gap drawn.
        readonly property real panelDepth: 44
        readonly property real panelItemsLength: 4.5 * panelDepth
        readonly property real widestGap: 24
        // The whole dock and the panel's items fit in the tile; a horizontal
        // dock can reach as far up as the checkmark and stays between the
        // corners. Same scale with and without panel.
        readonly property real cornerSpace: vertical ? 10 : 28
        readonly property real dockUnit: Math.max(0.01, Math.min(
            ((vertical ? height : width) - 2 * cornerSpace) / Math.max(tileDock.restLengthReal, panelItemsLength),
            (vertical ? width : height) * 0.85
                / (panelDepth + widestGap + DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing)))
        readonly property real panelPx: showPanel ? panelDepth * dockUnit : 0
        // Kept in a range that is readable at this size.
        readonly property real gapPx: DockSettings.floating
            ? Math.max(10, Math.min(widestGap, DockSettings.floatingMargin)) * dockUnit : 0

        function acrossX(distance, size) {
            return edge === 2 ? distance : desktop.width - distance - size
        }
        function acrossY(distance, size) {
            return edge === 0 ? distance : desktop.height - distance - size
        }

        framed: false
        // The wallpaper always covers the tile.
        unit: Math.max(framingUnit, dockUnit)
        active: false

        Rectangle {
            id: panel

            visible: tile.showPanel
            x: tile.vertical ? tile.acrossX(0, width) : 0
            y: tile.vertical ? 0 : tile.acrossY(0, height)
            width: tile.vertical ? tile.panelPx : tile.desktop.width
            height: tile.vertical ? tile.desktop.height : tile.panelPx
            color: Kirigami.Theme.backgroundColor

            Repeater {
                model: 5

                Rectangle {
                    required property int index
                    readonly property real size: tile.panelPx * 0.5
                    readonly property real along: (index - 2) * size * 2 - size / 2

                    x: tile.vertical ? (panel.width - width) / 2 : panel.width / 2 + along
                    y: tile.vertical ? panel.height / 2 + along : (panel.height - height) / 2
                    width: size
                    height: size
                    radius: size / 4
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
                }
            }
        }

        // The gap and the line it is measured from.
        Rectangle {
            x: tile.vertical ? tile.acrossX(tile.panelPx, width) : tileDock.x
            y: tile.vertical ? tileDock.y : tile.acrossY(tile.panelPx, height)
            width: tile.vertical ? tile.gapPx : tileDock.width
            height: tile.vertical ? tileDock.height : tile.gapPx
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.45)
        }
        Rectangle {
            x: tile.vertical ? tile.acrossX(tile.panelPx, width) : 0
            y: tile.vertical ? 0 : tile.acrossY(tile.panelPx, height)
            width: tile.vertical ? 2 : tile.desktop.width
            height: tile.vertical ? tile.desktop.height : 2
            color: Kirigami.Theme.highlightColor
        }

        MiniDock {
            id: tileDock

            // A few icons are enough here and stay readable.
            apps: {
                const own = SettingsWindow.previewApps
                return (own && own.length > 0 ? own : tileDock.fallbackApps).slice(0, 4)
            }
            unit: tile.dockUnit
            backdrop: tile.backdrop
            active: false
            maxZoomFactor: 1
            floating: false
            x: tile.vertical ? tile.acrossX(tile.panelPx + tile.gapPx, width) : (tile.desktop.width - width) / 2
            y: tile.vertical ? (tile.desktop.height - height) / 2 : tile.acrossY(tile.panelPx + tile.gapPx, height)
        }
    }

    // One option of "App menu button": the dock and, beside its button, the
    // open menu.
    component AppMenuTile: DesktopStage {
        id: menuTile

        /// As MiniDock.appMenuPosition.
        property int position: -1

        readonly property bool vertical: edge > 1
        // Every tile keeps room for the button, so all docks have one scale.
        readonly property real dockUnit: Math.max(0.01, Math.min(
            ((vertical ? height : width) - Kirigami.Units.gridUnit * 2) / (menuDock.restLengthReal
                + (position < 0 ? DockSettings.iconSize + DockSettings.iconSpacing : 0)),
            (vertical ? width : height) * 0.36 / (DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing)))

        framed: false
        // The wallpaper always covers the tile.
        unit: Math.max(framingUnit, dockUnit)
        active: false

        MiniDock {
            id: menuDock

            // A few icons are enough here and stay readable.
            apps: {
                const own = SettingsWindow.previewApps
                return (own && own.length > 0 ? own : fallbackApps).slice(0, 4)
            }
            appMenuPosition: menuTile.position
            unit: menuTile.dockUnit
            backdrop: menuTile.backdrop
            active: false
            maxZoomFactor: 1
            floating: false
        }

        Rectangle {
            id: menu

            readonly property real gap: Kirigami.Units.smallSpacing
            readonly property real cell: Math.max(4, Math.round(height / 6))
            readonly property real along: menuTile.position === 0 ? menuDock.restStart + menuDock.iconPx / 2
                                                                  : menuDock.length - menuDock.restStart - menuDock.iconPx / 2

            /// Keeps the menu in the tile, a window onto the desktop from -origin.
            function inside(start, size, extent, origin) {
                return Math.max(gap - origin, Math.min(extent - origin - size - gap, start))
            }

            visible: menuTile.position >= 0
            height: Math.min(Kirigami.Units.gridUnit * 3,
                             menuTile.vertical ? Kirigami.Units.gridUnit * 3
                                               : menuTile.height - menuDock.thickness - 3 * gap)
            width: Math.round(height * 1.25)
            x: Math.round(menuTile.vertical ? (menuTile.edge === 2 ? menuDock.width + gap : menuDock.x - width - gap)
                                            : inside(menuDock.x + along - width / 2, width, menuTile.width, menuTile.desktop.x))
            y: Math.round(menuTile.vertical ? inside(menuDock.y + along - height / 2, height, menuTile.height, menuTile.desktop.y)
                                            : (menuTile.edge === 0 ? menuDock.height + gap : menuDock.y - height - gap))
            radius: 4
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)

            // Search field
            Rectangle {
                x: menu.cell / 2
                y: menu.cell / 2
                width: parent.width - menu.cell
                height: menu.cell
                radius: 2
                color: "transparent"
                border.width: 1
                border.color: Kirigami.Theme.highlightColor
            }
            // Apps
            Grid {
                anchors.horizontalCenter: parent.horizontalCenter
                y: menu.cell * 2
                columns: 4
                spacing: menu.cell / 2
                Repeater {
                    model: 8
                    Rectangle {
                        width: menu.cell
                        height: width
                        radius: width / 4
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("Measure gap from")

        // Indices follow the kcfg FloatingMarginReference. Applies with
        // Floating off too: the dock is then flush with the reference.
        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Measure gap from")
            columns: 2

            ChoiceCard {
                id: screenEdgeCard

                text: i18n("Screen edge")
                // KWin places an always-visible dock past the space panels
                // reserve, whether or not the dock reserves space itself.
                description: DockSettings.visibilityMode === 0
                    ? i18n("Shares the edge with panels") : i18n("Ignores panels")
                previewHeight: page.tileHeight
                badgeCorner: page.tileBadgeCorner
                onChosen: DockSettings.floatingMarginReference = 0

                Binding {
                    target: screenEdgeCard
                    property: "checked"
                    value: DockSettings.floatingMarginReference === 0
                }
                GapTile {
                    anchors.fill: parent
                }
            }

            ChoiceCard {
                id: panelsCard

                text: i18n("Panels")
                description: i18n("Keeps clear of an always-visible panel")
                previewHeight: page.tileHeight
                badgeCorner: page.tileBadgeCorner
                onChosen: DockSettings.floatingMarginReference = 1

                Binding {
                    target: panelsCard
                    property: "checked"
                    value: DockSettings.floatingMarginReference === 1
                }
                GapTile {
                    anchors.fill: parent
                    showPanel: true
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("App menu button")
        description: i18n("Opens a searchable menu of all your apps")

        // One control for AppMenuEnabled and AppMenuPosition (kcfg: 0 Start,
        // 1 End).
        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("App menu button")

            ChoiceCard {
                id: noMenuCard

                text: i18n("Off")
                description: i18n("Only your apps")
                previewHeight: page.tileHeight
                badgeCorner: page.tileBadgeCorner
                onChosen: page.setAppMenuPosition(-1)

                Binding {
                    target: noMenuCard
                    property: "checked"
                    value: page.appMenuPosition < 0
                }

                AppMenuTile {
                    anchors.fill: parent
                }
            }

            ChoiceCard {
                id: startMenuCard

                text: i18n("At the start")
                description: DockSettings.edge > 1 ? i18n("Above your apps") : i18n("Left of your apps")
                previewHeight: page.tileHeight
                badgeCorner: page.tileBadgeCorner
                onChosen: page.setAppMenuPosition(0)

                Binding {
                    target: startMenuCard
                    property: "checked"
                    value: page.appMenuPosition === 0
                }

                AppMenuTile {
                    anchors.fill: parent
                    position: 0
                }
            }

            ChoiceCard {
                id: endMenuCard

                text: i18n("At the end")
                description: DockSettings.edge > 1 ? i18n("Below your apps") : i18n("Right of your apps")
                previewHeight: page.tileHeight
                // Across from the menu, which takes the usual corner here.
                badgeCorner: [Qt.BottomLeftCorner, Qt.TopLeftCorner, Qt.TopRightCorner, Qt.TopLeftCorner][DockSettings.edge]
                onChosen: page.setAppMenuPosition(1)

                Binding {
                    target: endMenuCard
                    property: "checked"
                    value: page.appMenuPosition === 1
                }

                AppMenuTile {
                    anchors.fill: parent
                    position: 1
                }
            }
        }
    }
}
