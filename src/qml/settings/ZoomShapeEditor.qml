// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// The Custom zoom curve over the icons it magnifies. Two points shape its
// right side, as in the curve editors of animation tools; the left side is its
// mirror image. Not on the stage: there the full zoom at the pointer is the
// place of the zoom handle, and the stage shrinks while this is in view.
Item {
    id: root

    /// x1, y1, x2, y2 in percent: see krema::ZoomCurve::Points.
    property list<int> points
    property real spread: 1.2
    /// The user moved a point.
    signal pointsPicked(var points)

    readonly property bool dragging: inner.dragging || outer.dragging
    // Where a drag started: a point that was taken along returns with it.
    property var _pressed: []

    readonly property real _knobRoom: Kirigami.Units.gridUnit
    readonly property real _iconRoom: Kirigami.Units.gridUnit * 2.75
    readonly property real _center: width / 2
    readonly property real _reach: Math.min(width / 2 - _knobRoom, Kirigami.Units.gridUnit * 17)
    readonly property real _top: _knobRoom
    readonly property real _base: height - _iconRoom - Kirigami.Units.largeSpacing
    /// Icons from the pointer to where the curve ends.
    readonly property real _iconsInReach: SettingsWindow.zoomCurveDistance(0.001, 2, points) * spread

    function _at(x, y, side) {
        return Qt.point(_center + side * x / 100 * _reach, _base - y / 100 * (_base - _top))
    }

    // The curve must not rise away from the pointer: the point that is moved
    // takes the other one along.
    function _pickInner(x, y) {
        const other = dragging ? _pressed[3] : points[3]
        pointsPicked([x, y, points[2], Math.min(other, y)])
    }
    function _pickOuter(x, y) {
        const other = dragging ? _pressed[1] : points[1]
        pointsPicked([points[0], Math.max(other, y), x, y])
    }

    implicitHeight: Kirigami.Units.gridUnit * 13
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: Kirigami.Theme.alternateBackgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
    }

    // No zoom and full zoom.
    Repeater {
        model: [root._top, root._base]
        Rectangle {
            required property real modelData
            x: root._center - root._reach
            y: Math.round(modelData)
            width: 2 * root._reach
            height: 1
            color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
        }
    }

    // The icons at rest, each as large as the curve above it says.
    Repeater {
        id: icons
        readonly property int each: Math.ceil(root._iconsInReach)
        readonly property var apps: SettingsWindow.previewApps
        model: apps.length > 0 ? 2 * each + 1 : 0

        Kirigami.Icon {
            required property int index
            readonly property real slot: index - icons.each
            readonly property real pitch: root._reach / root._iconsInReach
            readonly property real share: SettingsWindow.zoomCurveHeight(slot / root.spread, 3, root.points)
            readonly property real size: Math.min(root._iconRoom, pitch * 1.4) * (0.6 + 0.4 * share)
            // The middle one is the icon that the stage magnifies.
            readonly property var app: icons.apps[((slot + 2) % icons.apps.length + icons.apps.length) % icons.apps.length]

            x: root._center + slot * pitch - width / 2
            y: root.height - Kirigami.Units.smallSpacing - height
            width: size
            height: size
            visible: x >= 0 && x + width <= root.width
            source: app.icon
            fallback: app.fallback
            // The size says how far this icon grows.
            roundToIconSize: false
            opacity: 0.45 + 0.55 * share
        }
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Kirigami.Theme.highlightColor
            strokeWidth: 2
            fillColor: Qt.alpha(Kirigami.Theme.highlightColor, 0.14)
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            startX: root._center - root._reach
            startY: root._base
            PathCubic {
                control1X: outer.mirrored.x; control1Y: outer.mirrored.y
                control2X: inner.mirrored.x; control2Y: inner.mirrored.y
                x: root._center; y: root._top
            }
            PathCubic {
                control1X: inner.place.x; control1Y: inner.place.y
                control2X: outer.place.x; control2Y: outer.place.y
                x: root._center + root._reach; y: root._base
            }
        }
    }

    // Lines from the ends of the curve to the points.
    Repeater {
        model: [inner, outer]
        Shape {
            required property CurvePoint modelData
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: Qt.alpha(Kirigami.Theme.textColor, 0.55)
                strokeWidth: 1.25
                fillColor: "transparent"
                startX: modelData.end.x
                startY: modelData.end.y
                PathLine { x: modelData.place.x; y: modelData.place.y }
            }
            ShapePath {
                strokeColor: Qt.alpha(Kirigami.Theme.textColor, 0.2)
                strokeWidth: 1.25
                fillColor: "transparent"
                startX: 2 * root._center - modelData.end.x
                startY: modelData.end.y
                PathLine { x: modelData.mirrored.x; y: modelData.mirrored.y }
            }
            Rectangle {
                x: modelData.mirrored.x - width / 2
                y: modelData.mirrored.y - height / 2
                width: 8
                height: 8
                radius: 4
                color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.35)
            }
        }
    }

    CurvePoint {
        id: outer
        pointX: root.points[2]
        pointY: root.points[3]
        end: root._at(100, 0, 1)
        distanceName: i18n("Outer point: distance")
        sizeName: i18n("Outer point: size")
        distanceKey: "zoomCurveX2"
        sizeKey: "zoomCurveY2"
        onPicked: (x, y) => root._pickOuter(x, y)
    }
    CurvePoint {
        id: inner
        pointX: root.points[0]
        pointY: root.points[1]
        end: root._at(0, 100, 1)
        distanceName: i18n("Inner point: distance")
        sizeName: i18n("Inner point: size")
        distanceKey: "zoomCurveX1"
        sizeKey: "zoomCurveY1"
        onPicked: (x, y) => root._pickInner(x, y)
    }

    // A control point: two sliders in one place. The arrow keys along an axis
    // always move the slider of that axis.
    component CurvePoint: Item {
        id: point

        required property int pointX
        required property int pointY
        /// The end of the curve this point belongs to.
        required property point end
        required property string distanceName
        required property string sizeName
        required property string distanceKey
        required property string sizeKey
        readonly property point place: root._at(pointX, pointY, 1)
        readonly property point mirrored: root._at(pointX, pointY, -1)
        readonly property bool dragging: distanceControl.dragging
        readonly property bool focused: distanceControl.visualFocus || sizeControl.visualFocus

        signal picked(real x, real y)

        x: place.x - width / 2
        y: place.y - height / 2
        z: dragging || focused ? 2 : 1
        width: 36
        height: 36

        ValueControl {
            id: distanceControl
            anchors.fill: parent
            settingName: point.distanceName
            currentValue: point.pointX
            maximumValue: 100
            stepSize: 1
            exactKey: point.distanceKey
            exactText: i18nc("@label percentage", "%1%", currentValue)
            verticalKeys: sizeControl
            onRequested: value => point.picked(value, point.pointY)
        }
        ValueControl {
            id: sizeControl
            anchors.fill: parent
            settingName: point.sizeName
            currentValue: point.pointY
            maximumValue: 100
            stepSize: 1
            exactKey: point.sizeKey
            exactText: i18nc("@label percentage", "%1%", currentValue)
            horizontalKeys: distanceControl
            onRequested: value => point.picked(point.pointX, value)
            // This one has the focus during a drag, so Escape reaches it
            // alone; a normal release ends the other one first.
            onDraggingChanged: {
                if (!dragging && distanceControl.dragging) {
                    distanceControl.dragging = false
                    root.pointsPicked(root._pressed)
                }
            }
        }

        Rectangle {
            anchors.centerIn: parent
            visible: point.focused
            width: 32
            height: 32
            radius: 16
            color: Qt.alpha(Kirigami.Theme.focusColor, 0.15)
            border.width: 2
            border.color: Kirigami.Theme.focusColor
        }
        Kirigami.ShadowedRectangle {
            anchors.centerIn: parent
            width: point.dragging ? 22 : grab.containsMouse || point.focused ? 20 : 17
            height: width
            radius: width / 2
            color: Kirigami.Theme.backgroundColor
            border.width: 3
            border.color: Kirigami.Theme.highlightColor
            shadow.size: Kirigami.Units.smallSpacing * 2
            shadow.yOffset: 1
            shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.4)
            Behavior on width {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }
        }

        MouseArea {
            id: grab

            property point offset
            property point pressedAt
            property bool moved: false

            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
            onPressed: mouse => {
                pressedAt = mapToItem(root, mouse.x, mouse.y)
                offset = Qt.point(pressedAt.x - point.place.x, pressedAt.y - point.place.y)
                moved = false
                root._pressed = Array.from(root.points)
                distanceControl.beginDrag()
                sizeControl.beginDrag()
            }
            onPositionChanged: mouse => {
                if (!point.dragging) {
                    return
                }
                const at = mapToItem(root, mouse.x, mouse.y)
                // A plain click never moves the point.
                if (!moved && Math.hypot(at.x - pressedAt.x, at.y - pressedAt.y) < 2) {
                    return
                }
                moved = true
                const x = 100 * (at.x - offset.x - root._center) / root._reach
                const y = 100 * (root._base - at.y + offset.y) / (root._base - root._top)
                point.picked(distanceControl.snapped(x), sizeControl.snapped(y))
            }
            onReleased: letGo()
            onCanceled: letGo()
            onDoubleClicked: distanceControl.openExactValue()

            function letGo() {
                distanceControl.endDrag()
                sizeControl.endDrag()
            }
        }
    }
}
