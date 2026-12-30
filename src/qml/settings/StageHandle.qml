// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Grab handle on a stage. Dragging it along `axis` changes `value`; the
// handle itself may move with the value. Hover and keyboard focus show the
// setting's name, a drag shows the value. Escape during a drag restores the
// value from the press; Enter or a double click opens the exact value.
//
//     StageHandle {
//         settingName: i18n("Icon size")
//         exactKey: "iconSize"; suffix: i18n("px")
//         value: DockSettings.iconSize
//         minimumValue: 24; maximumValue: 96; stepSize: 1
//         axis: Qt.vector2d(0, -1)
//         pixelsPerUnit: stage.unit
//         valueText: i18n("Large")
//         kind: StageHandle.Corner
//         centerX: dock.x + dock.width; centerY: dock.y
//         onMoved: (value) => DockSettings.iconSize = value
//     }
FocusScope {
    id: root

    /// Dot: ring. Corner: L-bracket. Grips: a bar between two arrows that
    /// point along `axis`.
    enum Kind { Dot, HorizontalGrip, VerticalGrip, Corner }

    property string settingName
    property real value: 0
    /// The setting itself, where it is not always `value` (see ValueControl).
    property real storedValue: value
    property real minimumValue: 0
    property real maximumValue: 1
    property real stepSize: 0
    /// Direction, in parent coordinates, in which the value grows.
    property vector2d axis: Qt.vector2d(1, 0)
    /// Drag distance per value unit; read once at the press, so a stage that
    /// rescales during the drag does not disturb it.
    property real pixelsPerUnit: 1
    /// For a handle whose path bends: where it is at a value, as a function
    /// value => point in parent coordinates (any origin). A drag then takes
    /// the step closest to the pointer, and `axis` only shapes the handle.
    property var path: null
    /// The value in words.
    property string valueText
    /// Unit of the exact value, or the whole text for scaled values.
    property string suffix
    property string exactText: suffix.length > 0
        ? i18nc("@label number and unit", "%1 %2", control.numberText(value), suffix)
        : control.numberText(value)
    property string exactKey
    property int kind: StageHandle.Dot
    /// Corner the bracket hugs (Qt.TopRightCorner, ...). Set it when the
    /// value does not grow outwards, as for a corner radius.
    property int bracketCorner: axis.x < 0
        ? (axis.y > 0 ? Qt.BottomLeftCorner : Qt.TopLeftCorner)
        : (axis.y > 0 ? Qt.BottomRightCorner : Qt.TopRightCorner)
    /// The owner drags the handle itself, through a larger grab area.
    property bool held: false
    /// Where the pointer is while `held`, in parent coordinates; the bubble
    /// keeps clear of it.
    property point heldPoint: Qt.point(NaN, NaN)
    /// The owner's own grab area works while the slider is disabled: keep the
    /// normal contrast.
    property bool grabbable: enabled
    /// Puts the bubble below the handle, where a dock at the top edge has
    /// free space. Set it for a handle whose value does not grow downwards.
    property bool bubbleBelow: DockSettings.edge === 0 && axis.y > 0
    /// Centre of the handle in its parent.
    property real centerX: 0
    property real centerY: 0

    readonly property bool pressed: held || control.dragging
    readonly property bool hovered: control.pointerOver
    readonly property bool active: pressed || hovered || activeFocus

    /// The user moved the handle; clamped and snapped to stepSize.
    signal moved(real value)

    /// Start and end a drag from a larger grab area of the owner, as if the
    /// handle itself was pressed: with focus and Escape. The owner sets the
    /// value while `pressed`.
    function grab() {
        control.beginDrag()
    }
    function release() {
        control.endDrag()
    }

    // Last pointer position of a drag, in parent coordinates. At a limit the
    // pointer leaves the handle behind and may run into the bubble.
    property point _pointer: Qt.point(NaN, NaN)
    // After the handle has followed the pointer.
    // Not when it is forgotten: that happens as the page is destroyed, too.
    on_PointerChanged: {
        if (!isNaN(_pointer.x)) {
            Qt.callLater(bubble.dodge)
        }
    }
    onHeldPointChanged: if (held) _pointer = heldPoint
    onHeldChanged: if (held) _pointer = heldPoint

    width: 36
    height: 36
    x: centerX - width / 2
    y: centerY - height / 2
    z: active ? 2 : 1
    opacity: grabbable ? 1 : 0.6

    // The Theme colours of a disabled item are faded; the window's content is
    // never disabled.
    readonly property Item _themeItem: !enabled && grabbable && Window.contentItem ? Window.contentItem : root
    readonly property color _baseColor: _themeItem.Kirigami.Theme.backgroundColor
    readonly property color _accentColor: _themeItem.Kirigami.Theme.highlightColor
    readonly property bool _darkTheme: Kirigami.ColorUtils.brightnessForColor(_baseColor) === Kirigami.ColorUtils.Dark
    readonly property color _lightTone: _darkTheme ? _themeItem.Kirigami.Theme.textColor : _baseColor
    readonly property color _darkTone: Qt.alpha(_darkTheme ? _baseColor : _themeItem.Kirigami.Theme.textColor, 0.55)

    // Diameter of the dot; the other kinds scale along with it.
    property real _knobSize: pressed ? 20 : hovered || control.visualFocus ? 18 : 14
    Behavior on _knobSize {
        NumberAnimation {
            duration: Kirigami.Units.shortDuration * 1.5
            easing.type: Easing.OutBack
        }
    }

    ValueControl {
        id: control
        anchors.fill: parent
        settingName: root.settingName
        currentValue: root.value
        storedValue: root.storedValue
        minimumValue: root.minimumValue
        maximumValue: root.maximumValue
        stepSize: root.stepSize
        valueText: root.valueText
        exactText: root.exactText
        exactKey: root.exactKey
        onRequested: value => root.moved(value)

        MouseArea {
            id: mouseArea

            // Sampled at the press.
            property point pressScene
            property vector2d pressAxis
            property real pressScale: 1
            // Nothing is written until the pointer leaves the pressed step,
            // so a plain click never rounds an off-step value.
            property bool changed: false

            anchors.fill: parent
            preventStealing: true
            cursorShape: {
                const ax = Math.abs(root.axis.x)
                const ay = Math.abs(root.axis.y)
                if (ax > 2 * ay) {
                    return Qt.SizeHorCursor
                }
                if (ay > 2 * ax) {
                    return Qt.SizeVerCursor
                }
                return root.axis.x * root.axis.y > 0 ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            }

            function closestStep(dx, dy) {
                const start = root.path(control.pressValue)
                let best = control.pressValue
                let bestDistance = Math.hypot(dx, dy)
                for (let v = root.minimumValue; v <= root.maximumValue; v += root.stepSize) {
                    const at = root.path(v)
                    const distance = Math.hypot(at.x - start.x - dx, at.y - start.y - dy)
                    if (distance < bestDistance) {
                        best = v
                        bestDistance = distance
                    }
                }
                return best
            }

            onPressed: mouse => {
                pressScene = mapToItem(null, mouse.x, mouse.y)
                control.scenePointer = pressScene
                root._pointer = root.parent.mapFromItem(null, pressScene.x, pressScene.y)
                pressAxis = root.axis.normalized()
                pressScale = Math.max(1e-6, Math.abs(root.pixelsPerUnit))
                changed = false
                control.beginDrag()
            }
            onPositionChanged: mouse => {
                if (!control.dragging) {
                    return
                }
                // Scene coordinates do not move with the handle. Mapping both
                // points now cancels any movement of the parent as well.
                const now = mapToItem(null, mouse.x, mouse.y)
                control.scenePointer = now
                const from = root.parent.mapFromItem(null, pressScene.x, pressScene.y)
                const to = root.parent.mapFromItem(null, now.x, now.y)
                root._pointer = to
                const distance = (to.x - from.x) * pressAxis.x + (to.y - from.y) * pressAxis.y
                const next = root.path ? closestStep(to.x - from.x, to.y - from.y)
                    : control.pressValue + distance / pressScale
                if (changed || !control.same(control.snapped(next), control.snapped(control.pressValue))) {
                    changed = true
                    control.commit(next)
                }
            }
            onReleased: control.endDrag()
            onCanceled: control.endDrag()
            onDoubleClicked: control.openExactValue()
        }
    }

    // Keyboard focus ring.
    Rectangle {
        anchors.centerIn: parent
        visible: control.visualFocus
        width: root.kind === StageHandle.Dot ? root._knobSize + 12 : root.width
        height: width
        radius: root.kind === StageHandle.Dot ? width / 2 : Kirigami.Units.cornerRadius
        color: Qt.alpha(Kirigami.Theme.focusColor, 0.15)
        border.width: 2
        border.color: Kirigami.Theme.focusColor
    }

    // Dot: a light and a dark outline keep it visible on any wallpaper.
    Kirigami.ShadowedRectangle {
        anchors.centerIn: parent
        visible: root.kind === StageHandle.Dot
        width: root._knobSize + 5
        height: width
        radius: width / 2
        color: root._lightTone
        border.width: 1
        border.color: root._darkTone
        shadow.size: Kirigami.Units.smallSpacing * 2
        shadow.yOffset: 1
        shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.4)

        Rectangle {
            anchors.centerIn: parent
            width: root._knobSize
            height: width
            radius: width / 2
            color: root._baseColor
            border.width: 3
            border.color: root._accentColor
        }
    }

    // Bracket and grips: one outline stroked dark, light and in the accent.
    Shape {
        id: outlineShape
        anchors.fill: parent
        visible: root.kind !== StageHandle.Dot
        preferredRendererType: Shape.CurveRenderer
        scale: 1 + (root._knobSize - 14) * 0.035
        rotation: {
            if (root.kind !== StageHandle.Corner) {
                return Math.abs(root.axis.y) > Math.abs(root.axis.x) ? 90 : 0
            }
            switch (root.bracketCorner) {
            case Qt.BottomRightCorner: return 90
            case Qt.BottomLeftCorner: return 180
            case Qt.TopLeftCorner: return 270
            default: return 0
            }
        }

        // 36 x 36 box, centre 18,18; drawn for the top right corner and for
        // a horizontal axis.
        readonly property string outline: root.kind === StageHandle.Corner
            ? "M 5 18 L 12 18 A 6 6 0 0 1 18 24 L 18 31"
            : "M 18 11 L 18 25 M 11 14 L 7 18 L 11 22 M 25 14 L 29 18 L 25 22"

        ShapePath {
            strokeColor: root._darkTone
            strokeWidth: 8
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: outlineShape.outline }
        }
        ShapePath {
            strokeColor: root._lightTone
            strokeWidth: 6
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: outlineShape.outline }
        }
        ShapePath {
            strokeColor: root._accentColor
            strokeWidth: 3
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: outlineShape.outline }
        }
    }

    // The part of the parent that no ancestor cuts off, in parent
    // coordinates; the whole parent when none does. A stage's miniature
    // screen is larger than what the stage shows of it, and the page rounds
    // its stage with a layer, which cuts like a clip.
    function _visibleArea() {
        let left = -Infinity
        let top = -Infinity
        let right = Infinity
        let bottom = Infinity
        for (let item = root.parent; item; item = item.parent) {
            // mapFromItem() is not observable: read the geometry of every
            // ancestor, so that the binding follows it.
            const geometry = [item.x, item.y, item.width, item.height, item.scale]
            if (item.clip || item.layer.enabled) {
                const area = root.parent.mapFromItem(item, 0, 0, geometry[2], geometry[3])
                left = Math.max(left, area.x)
                top = Math.max(top, area.y)
                right = Math.min(right, area.x + area.width)
                bottom = Math.min(bottom, area.y + area.height)
            }
        }
        if (left === -Infinity) {
            return root.parent ? Qt.rect(0, 0, root.parent.width, root.parent.height) : Qt.rect(0, 0, 0, 0)
        }
        return Qt.rect(left, top, Math.max(0, right - left), Math.max(0, bottom - top))
    }

    // Name or value: above the handle (below it with `bubbleBelow`), or
    // beside it where the visible area ends or the pointer is in the way.
    // Otherwise below is the last resort, because the pointer's arrow hangs
    // down there.
    Kirigami.ShadowedRectangle {
        id: bubble

        readonly property real gap: 14 + Kirigami.Units.smallSpacing
        readonly property real margin: 8
        readonly property rect area: root._visibleArea()
        readonly property bool shown: root.pressed || root.hovered || control.visualFocus
        // Extent of the pointer's arrow from its tip.
        readonly property real arrowSize: 26
        // The pointer ran into the bubble. Kept until the bubble has
        // faded out, so that it does not jump back and forth.
        property bool dodging: false

        // Places in parent coordinates.
        readonly property real centredX: Math.max(area.x + margin,
            Math.min(area.x + area.width - margin - width, root.centerX - width / 2))
        readonly property real besideY: Math.max(area.y + margin,
            Math.min(area.y + area.height - margin - height, root.centerY - height / 2))
        readonly property point abovePlace: Qt.point(centredX, root.centerY - gap - height)
        readonly property point belowPlace: Qt.point(centredX,
            root.centerY + gap + (root.pressed || root.hovered ? arrowSize : 0))
        readonly property point preferredPlace: root.bubbleBelow ? belowPlace : abovePlace
        readonly property bool preferredFits: root.bubbleBelow
            ? belowPlace.y + height <= area.y + area.height - margin
            : abovePlace.y >= area.y + margin
        readonly property point leftPlace: Qt.point(root.centerX - root.width / 2 - 4 - width, besideY)
        // Leaves room for the arrow of a pointer on the handle.
        readonly property point rightPlace: Qt.point(root.centerX + root.width / 2 + 4
            + (root.pressed || root.hovered ? arrowSize : 0), besideY)
        readonly property point place: {
            if (preferredFits && !dodging) {
                return preferredPlace
            }
            if (leftPlace.x >= area.x + margin && !underPointer(leftPlace)) {
                return leftPlace
            }
            if (rightPlace.x + width <= area.x + area.width - margin && !underPointer(rightPlace)) {
                return rightPlace
            }
            return Qt.point(centredX, Math.max(area.y + margin,
                Math.min(area.y + area.height - margin - height, belowPlace.y)))
        }

        // False while the pointer is unknown (NaN).
        function underPointer(place) {
            const tip = root._pointer
            return tip.x + arrowSize > place.x && tip.x - 2 < place.x + width
                && tip.y + arrowSize > place.y && tip.y - 2 < place.y + height
        }

        function dodge() {
            if (underPointer(preferredPlace)) {
                dodging = true
            }
        }

        onVisibleChanged: {
            if (!visible) {
                dodging = false
                root._pointer = Qt.point(NaN, NaN)
            }
        }
        readonly property string shownValue: control.exactValuesShown ? root.exactText : root.valueText
        readonly property string wanted: {
            if (shownValue.length === 0) {
                return root.settingName
            }
            return root.pressed ? shownValue
                : control.visualFocus ? i18nc("@info setting name and its value", "%1 · %2", root.settingName, shownValue)
                : root.settingName
        }

        x: place.x - root.x
        y: place.y - root.y
        width: bubbleLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
        height: bubbleLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
        radius: height / 2
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
        shadow.size: Kirigami.Units.largeSpacing
        shadow.yOffset: 2
        shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.35)

        opacity: shown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }

        QQC2.Label {
            id: bubbleLabel
            anchors.centerIn: parent
            // Keeps the last text while fading out.
            Binding on text {
                when: bubble.shown
                value: bubble.wanted
                restoreMode: Binding.RestoreNone
            }
            textFormat: Text.PlainText
            font.pointSize: Kirigami.Theme.smallFont.pointSize
            font.weight: Font.DemiBold
            font.features: ({ "tnum": 1 })
            color: Kirigami.Theme.textColor
            Accessible.ignored: true
        }
    }
}
