// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import "recentcolors.js" as RecentColors

// Colour picker next to the item that opens it: a saturation and brightness
// field, a hue strip, with `showAlphaChannel` a strip for the opacity, and
// the colours picked last. Every change is applied at once through picked().
// The hex value is shown only together with the other exact values.
//
//     ColorPopover {
//         title: i18n("Choose tint color")
//         current: DockSettings.tintColor
//         onPicked: (color) => DockSettings.tintColor = color
//     }
QQC2.Popup {
    id: root

    property string title
    property color current
    property bool showAlphaChannel: false
    /// (color) => name of a recent colour, for its tooltip and screen readers.
    property var nameFor: color => color.toString()

    signal picked(color color)

    // Kept apart from the colour: gray has no hue and black no saturation,
    // and both must survive a drag through them.
    property real _hue: 0
    property real _saturation: 0
    property real _brightness: 0
    property real _alpha: 1
    readonly property color _color: Qt.hsva(_hue, _saturation, _brightness, showAlphaChannel ? _alpha : 1)

    readonly property real _gap: Kirigami.Units.smallSpacing
    property bool _below: true
    property bool _byKeyboard: false

    // Refreshed only while closed, so that the row stays put under the
    // pointer and the popover knows its height when it opens.
    property var _recentColors: []
    property bool _changed: false
    property string _openedWith

    function _loadRecentColors() {
        // An opacity from another setting may not apply here.
        const keys = RecentColors.colors.map(color => _key(Qt.color(color)))
        _recentColors = keys.filter((key, index) => keys.indexOf(key) === index)
    }

    Component.onCompleted: _loadRecentColors()
    onAboutToHide: {
        // The colour settled on, not every one a drag passed through.
        if (_changed && _key(_color) !== _openedWith) {
            RecentColors.remember(_key(_color))
        }
    }
    onClosed: _loadRecentColors()

    // In 8 bits per channel, as the settings store it.
    function _key(c) {
        return (showAlphaChannel ? c : Qt.alpha(c, 1)).toString()
    }

    function _load(c) {
        if (c.hsvHue >= 0) {
            _hue = c.hsvHue
        }
        if (c.hsvValue > 0) {
            _saturation = c.hsvSaturation
        }
        _brightness = c.hsvValue
        _alpha = c.a
    }

    function _follow() {
        if (_key(current) !== _key(_color)) {
            _load(current)
        }
    }

    function _pick() {
        _changed = true
        picked(_color)
    }

    // Undo or another control changed the setting.
    onCurrentChanged: {
        if (visible && !field.dragging) {
            _follow()
        }
    }

    onAboutToShow: {
        _follow()
        _changed = false
        _openedWith = _key(_color)
        const window = parent.Window.window
        const bottom = parent.mapToItem(null, 0, parent.height).y
        _below = !window || bottom + _gap + implicitHeight + margins <= window.height
        _byKeyboard = parent.visualFocus === true
    }
    onOpened: saturationControl.forceActiveFocus(_byKeyboard ? Qt.TabFocusReason : Qt.PopupFocusReason)

    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? (_below ? parent.height + _gap : -height - _gap) : 0
    margins: 8
    padding: Kirigami.Units.largeSpacing * 1.5
    focus: true
    // A press on the opener is the opener's: it closes the popover.
    closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent

    // Over the whole window: closes the popover on any press outside,
    // whatever takes that press below. The closePolicy alone misses some.
    // It may be stacked above the popover and then sees the presses inside
    // first, so it tells them apart by position.
    readonly property MouseArea _outside: MouseArea {
        // Only while open: any child keeps the window's overlay visible.
        parent: root.visible ? root.parent.QQC2.Overlay.overlay : null
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: mouse => {
            const inside = item => item.contains(mapToItem(item, mouse.x, mouse.y))
            // The background fills the popover, padding included.
            if (!inside(root.background) && !inside(root.parent)) {
                root.close()
            }
            // The press still reaches the popover or the control below.
            mouse.accepted = false
        }
    }

    background: Kirigami.ShadowedRectangle {
        radius: 12
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
        shadow.size: Kirigami.Units.gridUnit
        shadow.yOffset: 3
        shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.35)
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Accessible.role: Accessible.Grouping
        Accessible.name: root.title

        QQC2.Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.title
            elide: Text.ElideRight
            font.weight: Font.DemiBold
            color: Kirigami.Theme.textColor
            Accessible.ignored: true
        }

        Item {
            id: field

            readonly property bool dragging: saturationControl.dragging || brightnessControl.dragging

            Layout.fillWidth: true
            implicitWidth: Kirigami.Units.gridUnit * 14
            implicitHeight: Kirigami.Units.gridUnit * 9

            Rectangle {
                anchors.fill: parent
                radius: 8
                color: Qt.hsva(root._hue, 1, 1, 1)
            }
            Rectangle {
                anchors.fill: parent
                radius: 8
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 1) }
                    GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0) }
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 8
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0) }
                    GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 1) }
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: 8
                color: "transparent"
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: -4
                visible: saturationControl.visualFocus || brightnessControl.visualFocus
                radius: 12
                color: "transparent"
                border.width: 2
                border.color: Kirigami.Theme.focusColor
            }

            // One field, two sliders: the arrow keys along an axis always
            // move the slider of that axis.
            ValueControl {
                id: saturationControl
                anchors.fill: parent
                settingName: i18nc("@label:slider color", "Saturation")
                currentValue: root._saturation
                stepSize: 0.01
                exactText: i18nc("@label percentage", "%1%", Math.round(currentValue * 100))
                verticalKeys: brightnessControl
                onRequested: value => {
                    root._saturation = value
                    root._pick()
                }
            }
            ValueControl {
                id: brightnessControl
                anchors.fill: parent
                settingName: i18nc("@label:slider color", "Brightness")
                currentValue: root._brightness
                stepSize: 0.01
                exactText: i18nc("@label percentage", "%1%", Math.round(currentValue * 100))
                horizontalKeys: saturationControl
                onRequested: value => {
                    root._brightness = value
                    root._pick()
                }
                // This one has the focus during a drag, so Escape reaches it
                // alone; a normal release ends the other one first.
                onDraggingChanged: {
                    if (!dragging && saturationControl.dragging) {
                        saturationControl.cancelDrag()
                    }
                }
            }

            // Lies on the picture, so it is white with a dark outline.
            Rectangle {
                x: root._saturation * field.width - width / 2
                y: (1 - root._brightness) * field.height - height / 2
                width: 22
                height: 22
                radius: 11
                color: Qt.rgba(0, 0, 0, 0.65)
                scale: field.dragging ? 1.15 : 1
                Behavior on scale {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: width / 2
                    color: Qt.alpha(root._color, 1)
                    border.width: 3
                    border.color: "white"
                }
            }

            MouseArea {
                function drag(mouse) {
                    root._saturation = Math.max(0, Math.min(1, mouse.x / width))
                    root._brightness = 1 - Math.max(0, Math.min(1, mouse.y / height))
                    root._pick()
                }

                anchors.fill: parent
                preventStealing: true
                cursorShape: Qt.CrossCursor
                onPressed: mouse => {
                    saturationControl.beginDrag()
                    brightnessControl.beginDrag()
                    drag(mouse)
                }
                onPositionChanged: mouse => {
                    if (field.dragging) {
                        drag(mouse)
                    }
                }
                onReleased: {
                    saturationControl.endDrag()
                    brightnessControl.endDrag()
                }
                onCanceled: {
                    saturationControl.endDrag()
                    brightnessControl.endDrag()
                }
            }
        }

        VisualTrack {
            settingName: i18nc("@label:slider color", "Hue")
            value: root._hue * 360
            from: 0
            to: 360
            stepSize: 1
            exactText: i18nc("@label angle in degrees", "%1°", Math.round(value))
            onMoved: value => {
                root._hue = value / 360
                root._pick()
            }
            track: Component {
                Rectangle {
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: Qt.hsva(0, 1, 1, 1) }
                        GradientStop { position: 1 / 6; color: Qt.hsva(1 / 6, 1, 1, 1) }
                        GradientStop { position: 2 / 6; color: Qt.hsva(2 / 6, 1, 1, 1) }
                        GradientStop { position: 3 / 6; color: Qt.hsva(3 / 6, 1, 1, 1) }
                        GradientStop { position: 4 / 6; color: Qt.hsva(4 / 6, 1, 1, 1) }
                        GradientStop { position: 5 / 6; color: Qt.hsva(5 / 6, 1, 1, 1) }
                        GradientStop { position: 1; color: Qt.hsva(0, 1, 1, 1) }
                    }
                }
            }
        }

        VisualTrack {
            visible: root.showAlphaChannel
            settingName: i18nc("@label:slider color", "Opacity")
            value: root._alpha
            stepSize: 0.01
            exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
            onMoved: value => {
                root._alpha = value
                root._pick()
            }
            track: Component {
                Item {
                    id: alphaTrack

                    readonly property real cell: 7

                    // Checkerboard: the usual sign for see-through.
                    Repeater {
                        model: Math.ceil(alphaTrack.width / alphaTrack.cell) * 2

                        Rectangle {
                            required property int index

                            readonly property int column: index >> 1

                            x: column * alphaTrack.cell
                            y: ((index & 1) * 2 + (column & 1)) * alphaTrack.cell
                            width: alphaTrack.cell
                            height: alphaTrack.cell
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
                        }
                    }
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.alpha(root._color, 0) }
                            GradientStop { position: 1; color: Qt.alpha(root._color, 1) }
                        }
                    }
                }
            }
        }

        Row {
            visible: root._recentColors.length > 0
            spacing: Kirigami.Units.largeSpacing

            Accessible.role: Accessible.Grouping
            Accessible.name: i18nc("@label group of color buttons", "Recent colors")

            Repeater {
                model: root._recentColors

                QQC2.AbstractButton {
                    id: recentButton

                    required property string modelData
                    readonly property color swatch: modelData

                    function pick() {
                        root._load(swatch)
                        root._pick()
                    }

                    implicitWidth: 26
                    implicitHeight: 26
                    activeFocusOnTab: true
                    focusPolicy: Qt.StrongFocus
                    hoverEnabled: true
                    text: root.nameFor(swatch)

                    Accessible.role: Accessible.Button
                    Accessible.name: text
                    Accessible.onPressAction: pick()

                    onClicked: pick()
                    Keys.onReturnPressed: pick()
                    Keys.onEnterPressed: pick()

                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                    contentItem: null
                    background: Item {
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: -4
                            visible: recentButton.visualFocus
                            radius: width / 2
                            color: "transparent"
                            border.width: 2
                            border.color: Kirigami.Theme.focusColor
                        }
                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: recentButton.swatch
                            border.width: 1
                            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
                            scale: recentButton.down ? 0.94 : recentButton.hovered ? 1.08 : 1
                            Behavior on scale {
                                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                            }
                        }
                    }
                }
            }
        }

        QQC2.TextField {
            id: hexField

            Layout.fillWidth: true
            visible: Window.window ? Window.window.exactValuesShown === true : false
            font.features: ({ "tnum": 1 })
            validator: RegularExpressionValidator {
                regularExpression: root.showAlphaChannel ? /#?([0-9a-fA-F]{6}|[0-9a-fA-F]{8})/ : /#?[0-9a-fA-F]{6}/
            }
            Accessible.name: i18nc("@label:textbox color as hexadecimal number", "Hex value")

            Binding on text {
                when: !hexField.activeFocus
                value: root._color.toString().toUpperCase()
                restoreMode: Binding.RestoreNone
            }

            // Return or leaving the field; the validator lets only whole
            // values through.
            onEditingFinished: {
                const typed = Qt.color(text.startsWith("#") ? text : "#" + text)
                if (root._key(typed) !== root._key(root._color)) {
                    root._load(typed)
                    root._pick()
                }
            }
        }
    }
}
