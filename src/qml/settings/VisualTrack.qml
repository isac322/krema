// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A sweep whose track shows the result. `track` fills the rounded track and
// is drawn under the knob; a press anywhere jumps there and drags.
//
//     VisualTrack {
//         settingName: i18n("Background opacity")
//         exactKey: "backgroundOpacity"
//         exactText: i18n("%1%", Math.round(value * 100))
//         value: DockSettings.backgroundOpacity; from: 0; to: 1; stepSize: 0.05
//         track: Component { Rectangle { ... } }
//         startLabel: i18n("Clear"); endLabel: i18n("Solid")
//         onMoved: (value) => DockSettings.backgroundOpacity = value
//     }
FocusScope {
    id: root

    property string settingName
    property real value: 0
    property real from: 0
    property real to: 1
    property real stepSize: 0
    property Component track: null
    property string startLabel
    property string endLabel
    /// The value in words, for assistive technology.
    property string valueText
    /// Unit of the exact value, or the whole text for scaled values.
    property string suffix
    property string exactText: suffix.length > 0
        ? i18nc("@label number and unit", "%1 %2", control.numberText(value), suffix)
        : control.numberText(value)
    property string exactKey

    readonly property bool pressed: control.dragging
    readonly property bool hovered: control.pointerOver
    readonly property bool active: pressed || hovered || activeFocus

    signal moved(real value)

    // The track content is a picture that runs from left to right.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    implicitWidth: Kirigami.Units.gridUnit * 16
    implicitHeight: control.height + (labels.visible ? labels.implicitHeight + Kirigami.Units.smallSpacing : 0)
    Layout.fillWidth: true

    ValueControl {
        id: control

        // The knob's centre stays half a track height inside the ends.
        readonly property real travel: Math.max(1, width - height)
        readonly property real position: root.to > root.from
            ? Math.max(0, Math.min(1, (root.value - root.from) / (root.to - root.from))) : 0
        readonly property real knobCenter: height / 2 + position * travel

        width: root.width
        height: 28
        settingName: root.settingName
        currentValue: root.value
        minimumValue: root.from
        maximumValue: root.to
        stepSize: root.stepSize
        valueText: root.valueText
        exactText: root.exactText
        exactKey: root.exactKey
        onRequested: value => root.moved(value)

        Rectangle {
            anchors.fill: parent
            anchors.margins: -4
            visible: control.visualFocus
            radius: height / 2
            color: Qt.alpha(Kirigami.Theme.focusColor, 0)
            border.width: 2
            border.color: Kirigami.Theme.focusColor
        }

        Item {
            anchors.fill: parent
            opacity: root.enabled ? 1 : 0.5
            layer.enabled: true
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: trackMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }

            Rectangle {
                anchors.fill: parent
                color: Kirigami.Theme.alternateBackgroundColor
            }
            Loader {
                anchors.fill: parent
                sourceComponent: root.track
            }
        }

        Rectangle {
            id: trackMask
            anchors.fill: parent
            radius: height / 2
            visible: false
            layer.enabled: true
        }

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Qt.alpha(Kirigami.Theme.backgroundColor, 0)
            border.width: 1
            // Strong enough to end a pale track on a pale card.
            border.color: Qt.alpha(control.textColor, 0.4)
        }

        // Ring knob: white with a dark outline in every theme, because it
        // lies on the track's picture and not on a theme surface.
        Rectangle {
            x: control.knobCenter - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: 26
            height: 26
            radius: 13
            color: "transparent"
            // Shows on both sides of the white ring.
            border.width: 6
            border.color: Qt.rgba(0, 0, 0, 0.65)
            opacity: root.enabled ? 1 : 0.6
            scale: root.pressed ? 1.08 : root.hovered || control.visualFocus ? 1.04 : 0.96
            Behavior on scale {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1.5
                radius: width / 2
                color: "transparent"
                border.width: 3
                border.color: "white"
            }
        }

        MouseArea {
            // Pointer distance from the knob's centre, kept while dragging.
            property real grabOffset: 0

            function drag(x) {
                control.commit(root.from + (x - grabOffset - control.height / 2) / control.travel * (root.to - root.from))
            }

            anchors.fill: parent
            preventStealing: true
            cursorShape: Qt.PointingHandCursor
            onPressed: mouse => {
                const offset = mouse.x - control.knobCenter
                const onKnob = Math.abs(offset) <= 14
                grabOffset = onKnob ? offset : 0
                control.beginDrag()
                if (!onKnob) {
                    drag(mouse.x)
                }
            }
            onPositionChanged: mouse => {
                if (control.dragging) {
                    drag(mouse.x)
                }
            }
            onReleased: control.endDrag()
            onCanceled: control.endDrag()
            onDoubleClicked: control.openExactValue()
        }
    }

    RowLayout {
        id: labels
        anchors.top: control.bottom
        anchors.topMargin: Kirigami.Units.smallSpacing
        width: root.width
        visible: root.startLabel.length > 0 || root.endLabel.length > 0
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            text: root.startLabel
            elide: Text.ElideRight
            font: Kirigami.Theme.smallFont
            color: control.secondaryTextColor
            Accessible.ignored: true
        }
        QQC2.Label {
            Layout.fillWidth: true
            Layout.rightMargin: Kirigami.Units.smallSpacing
            text: root.endLabel
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignRight
            font: Kirigami.Theme.smallFont
            color: control.secondaryTextColor
            Accessible.ignored: true
        }
    }
}
