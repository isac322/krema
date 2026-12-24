// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Shapes
import QtQuick.Templates as T
import org.kde.kirigami as Kirigami

// Colour choice as a row of swatches: optional named options (system colour,
// accent), fixed colours, and a colour wheel that opens a ColorPopover and
// is selected while `current` is none of `colors`. Without `colors` only the
// options are shown. Radio buttons in a group named `settingName`.
//
//     SwatchRow {
//         settingName: i18n("Tint color")
//         options: [{ id: "accent", text: i18n("Accent"), color: Kirigami.Theme.highlightColor }]
//         currentOption: DockSettings.useAccentColor ? "accent" : ""
//         colors: [{ color: "#1e3a5f", name: i18n("Navy") }, "#e93a40"]
//         current: DockSettings.tintColor
//         onOptionPicked: (id) => DockSettings.useAccentColor = true
//         onPicked: (color) => DockSettings.tintColor = color
//     }
Flow {
    id: root

    property string settingName
    /// Colours, or { color, name } where the derived name would not fit.
    property var colors: []
    property color current
    property bool showAlphaChannel: false
    /// List of { id, text, color }.
    property var options: []
    /// `id` of the selected option; "" while a colour is selected.
    property var currentOption: ""
    property string dialogTitle: settingName

    signal picked(color color)
    signal optionPicked(var id)

    readonly property var _selectedOption: options.find(option => option.id === currentOption) ?? null
    readonly property bool _optionSelected: _selectedOption !== null
    // What the setting looks like now; `current` is unused while an option
    // is selected.
    readonly property color _colorInUse: _optionSelected
        ? (_selectedOption.color ?? Kirigami.Theme.highlightColor) : current
    readonly property int _colorIndex: {
        if (_optionSelected) {
            return -1
        }
        const key = _colorKey(current)
        return colors.findIndex(entry => _colorKey(_colorOf(entry)) === key)
    }

    function _colorOf(entry) {
        return entry.color ?? entry
    }

    // In 8 bits per channel, as the settings store it: a colour written with
    // fractions is not equal to its stored value.
    function _colorKey(c) {
        return Qt.alpha(c, showAlphaChannel ? Qt.color(c).a : 1).toString()
    }

    // Spoken and hover name of a swatch.
    function colorName(c) {
        if (c.hslSaturation < 0.12 || c.hslHue < 0) {
            return c.hslLightness < 0.12 ? i18nc("@item color", "Black")
                : c.hslLightness > 0.92 ? i18nc("@item color", "White")
                : i18nc("@item color", "Gray")
        }
        const names = [
            i18nc("@item color", "Red"), i18nc("@item color", "Orange"), i18nc("@item color", "Yellow"),
            i18nc("@item color", "Green"), i18nc("@item color", "Turquoise"), i18nc("@item color", "Blue"),
            i18nc("@item color", "Purple"), i18nc("@item color", "Pink"), i18nc("@item color", "Red")
        ]
        const limits = [15, 45, 70, 160, 195, 255, 290, 345, 361]
        const name = names[limits.findIndex(limit => c.hslHue * 360 < limit)]
        return c.hslLightness < 0.3 ? i18nc("@item dark shade of a color", "Dark %1", name)
            : c.hslLightness > 0.75 ? i18nc("@item light shade of a color", "Light %1", name)
            : name
    }

    spacing: Kirigami.Units.smallSpacing
    Layout.fillWidth: true

    // Only the colours fade; labels keep half their strength. The Theme
    // colours of a disabled item are already faded, so the text colour comes
    // from the window's content, which is never disabled.
    readonly property real _fade: enabled ? 1 : 0.5
    readonly property color _textColor: enabled || !Window.contentItem ? Kirigami.Theme.textColor
        : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor,
            Window.contentItem.Kirigami.Theme.textColor, 0.5)

    Accessible.role: Accessible.Grouping
    Accessible.name: settingName

    // One radio button: the face (default children) in a selection ring.
    component SwatchItem: T.Control {
        id: item

        property string label
        property bool selected: false
        property bool showToolTip: true
        property real faceWidth: 26
        default property alias face: faceItem.data

        signal activated()

        function moveFocus(direction) {
            const items = []
            for (let i = 0; i < parent.children.length; ++i) {
                const child = parent.children[i]
                if (child.visible && child.faceWidth !== undefined) {
                    items.push(child)
                }
            }
            const next = items[items.indexOf(item) + direction]
            if (next) {
                next.forceActiveFocus(Qt.TabFocusReason)
            }
        }

        // 2 px ring and 3 px gap around the face.
        implicitWidth: faceWidth + 10
        implicitHeight: 36
        activeFocusOnTab: true
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true

        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checkable: true
        Accessible.checked: selected
        Accessible.focusable: true
        Accessible.onPressAction: activated()
        Accessible.onToggleAction: activated()

        Keys.onSpacePressed: activated()
        Keys.onReturnPressed: activated()
        Keys.onEnterPressed: activated()
        Keys.onLeftPressed: moveFocus(mirrored ? 1 : -1)
        Keys.onRightPressed: moveFocus(mirrored ? -1 : 1)

        QQC2.ToolTip.visible: showToolTip && hovered
        QQC2.ToolTip.text: label
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            visible: item.selected || item.visualFocus
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0)
            border.width: 2
            border.color: item.visualFocus ? Kirigami.Theme.focusColor : Kirigami.Theme.highlightColor
        }

        Item {
            id: faceItem
            anchors.fill: parent
            anchors.margins: 5
            scale: pointerArea.pressed ? 0.94 : 1
            transform: Translate {
                y: item.hovered && !item.selected && !pointerArea.pressed ? -2 : 0
                Behavior on y {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
            }
            Behavior on scale {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }
        }

        MouseArea {
            id: pointerArea
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onPressed: item.forceActiveFocus(Qt.MouseFocusReason)
            onClicked: item.activated()
        }
    }

    Repeater {
        model: root.options

        SwatchItem {
            id: optionItem
            required property var modelData

            label: modelData.text
            showToolTip: false
            selected: modelData.id === root.currentOption
            faceWidth: optionContent.implicitWidth + Kirigami.Units.largeSpacing * 2
            onActivated: root.optionPicked(modelData.id)

            Rectangle {
                anchors.fill: parent
                radius: height / 2
                color: Kirigami.Theme.alternateBackgroundColor
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
            }
            Row {
                id: optionContent
                anchors.centerIn: parent
                spacing: Kirigami.Units.smallSpacing

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14
                    height: 14
                    radius: 7
                    opacity: root._fade
                    color: optionItem.modelData.color ?? Kirigami.Theme.highlightColor
                    border.width: 1
                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
                }
                QQC2.Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: optionItem.modelData.text
                    color: root._textColor
                    Accessible.ignored: true
                }
            }
        }
    }

    Repeater {
        model: root.colors

        SwatchItem {
            id: colorItem
            required property var modelData
            required property int index
            readonly property color swatch: root._colorOf(modelData)

            label: modelData.name ?? root.colorName(swatch)
            selected: index === root._colorIndex
            onActivated: root.picked(swatch)

            // Checkers cut to the round face: the usual sign for see-through.
            Shape {
                id: checkers
                anchors.fill: parent
                visible: root.showAlphaChannel && colorItem.swatch.a < 1
                opacity: root._fade
                preferredRendererType: Shape.CurveRenderer

                component Quadrant: ShapePath {
                    id: quadrant
                    property real start: 0
                    strokeColor: "transparent"
                    fillColor: Qt.alpha(Kirigami.Theme.textColor, 0.5)
                    startX: checkers.width / 2
                    startY: checkers.height / 2
                    PathAngleArc {
                        moveToStart: false
                        centerX: checkers.width / 2
                        centerY: checkers.height / 2
                        radiusX: checkers.width / 2
                        radiusY: checkers.height / 2
                        startAngle: quadrant.start
                        sweepAngle: 90
                    }
                }
                Quadrant { start: 0 }
                Quadrant { start: 180 }
            }
            Rectangle {
                anchors.fill: parent
                radius: height / 2
                opacity: root._fade
                color: colorItem.swatch
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            }
        }
    }

    SwatchItem {
        id: well

        label: i18nc("@option:radio pick any color", "More…")
        visible: root.colors.length > 0
        selected: !root._optionSelected && root._colorIndex < 0
        showToolTip: !popover.visible
        onActivated: popover.visible ? popover.close() : popover.open()
        onVisibleChanged: if (!visible) popover.close()

        ColorPopover {
            id: popover
            parent: well
            title: root.dialogTitle
            current: root._colorInUse
            showAlphaChannel: root.showAlphaChannel
            nameFor: color => root.colorName(color)
            onPicked: color => root.picked(color)
        }

        Shape {
            id: wheel
            anchors.fill: parent
            opacity: root._fade
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeColor: "transparent"
                fillGradient: ConicalGradient {
                    centerX: wheel.width / 2
                    centerY: wheel.height / 2
                    GradientStop { position: 0; color: Qt.hsva(0, 0.75, 0.95, 1) }
                    GradientStop { position: 1 / 6; color: Qt.hsva(1 / 6, 0.75, 0.95, 1) }
                    GradientStop { position: 2 / 6; color: Qt.hsva(2 / 6, 0.75, 0.95, 1) }
                    GradientStop { position: 3 / 6; color: Qt.hsva(3 / 6, 0.75, 0.95, 1) }
                    GradientStop { position: 4 / 6; color: Qt.hsva(4 / 6, 0.75, 0.95, 1) }
                    GradientStop { position: 5 / 6; color: Qt.hsva(5 / 6, 0.75, 0.95, 1) }
                    GradientStop { position: 1; color: Qt.hsva(0, 0.75, 0.95, 1) }
                }
                PathAngleArc {
                    centerX: wheel.width / 2
                    centerY: wheel.height / 2
                    radiusX: wheel.width / 2
                    radiusY: wheel.height / 2
                    startAngle: 0
                    sweepAngle: 360
                }
            }
        }

        // The custom colour in use.
        Rectangle {
            anchors.centerIn: parent
            visible: well.selected
            width: 16
            height: 16
            radius: 8
            opacity: root._fade
            color: root.current
            border.width: 2
            border.color: Kirigami.Theme.backgroundColor
        }
    }
}
