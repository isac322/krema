// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Inspector with one numeric field per value of the page (SettingsPage
// places and slides it). `from`, `to` and `step` of an entry are in stored
// units; the field shows stored * scale. An entry with a `target` edits its
// `property` there instead of the DockSettings property `key`. `value` is what
// to show where the stored value stands for another one.
Rectangle {
    id: panel

    property var exactValues: []

    signal closeRequested()

    readonly property color _fadedColor: Window.window?.fadedTextColor ?? Kirigami.Theme.disabledTextColor

    /// Gives keyboard focus to the field of the DockSettings property @p key
    /// and selects its number.
    function focusField(key) {
        const index = exactValues.findIndex(entry => entry.key === key)
        const row = index >= 0 ? rows.itemAt(index) : null
        if (row) {
            // The rows may have been created just now.
            listColumn.forceLayout()
            row.focusField()
        }
    }

    function reveal(row) {
        const limit = Math.max(0, list.contentHeight - list.height)
        const top = Math.min(list.contentY, row.y)
        list.contentY = Math.min(limit, Math.max(top, row.y + row.height - list.height))
    }

    color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.03)
    Accessible.role: Accessible.Grouping
    Accessible.name: i18n("Exact Values")

    // Keeps the pointer from reaching the page while the panel lies over it.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        onWheel: wheel => wheel.accepted = true
    }

    Rectangle {
        width: 1
        height: parent.height
        color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing * 2
        anchors.rightMargin: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        RowLayout {
            Layout.fillWidth: true

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Exact Values")
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                color: Kirigami.Theme.textColor
                Accessible.role: Accessible.Heading
            }

            QQC2.ToolButton {
                text: i18n("Close Exact Values")
                icon.name: "window-close-symbolic"
                display: QQC2.AbstractButton.IconOnly
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                onClicked: panel.closeRequested()
            }
        }

        Flickable {
            id: list

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: listColumn.height
            boundsBehavior: Flickable.StopAtBounds
            interactive: Kirigami.Settings.hasTransientTouchInput
            QQC2.ScrollBar.vertical: QuietScrollBar {}

            Kirigami.WheelHandler {
                target: list
            }

            Column {
                id: listColumn
                width: list.width - Kirigami.Units.largeSpacing
                spacing: Kirigami.Units.largeSpacing

                Repeater {
                    id: rows

                    // The count, not the array: entries are rebuilt whenever
                    // a setting they read changes, and that must not
                    // recreate the field being edited.
                    model: panel.visible ? panel.exactValues.length : 0

                    GridLayout {
                        id: row

                        required property int index
                        readonly property var entry: panel.exactValues[index] ?? null
                        readonly property var target: entry?.target ?? DockSettings
                        readonly property string name: entry?.property ?? entry?.key ?? ""
                        readonly property var stored: entry?.value ?? (name.length > 0 ? target[name] : 0)
                        readonly property int decimals: entry?.decimals ?? 0
                        readonly property real scaling: entry?.scale ?? 1
                        readonly property string suffix: entry?.suffix ?? ""
                        readonly property bool usable: entry?.enabled ?? true
                        readonly property string reason: usable ? "" : entry?.disabledReason ?? ""
                        // A run of rows disabled for the same reason shows it
                        // once, above the first.
                        readonly property bool repeatsReason: {
                            const previous = panel.exactValues[index - 1]
                            return previous?.enabled === false && previous.disabledReason === reason
                        }
                        // SpinBox counts integers: units of the last decimal.
                        readonly property real factor: scaling * Math.pow(10, decimals)

                        function toField(stored) {
                            return Math.round((stored ?? 0) * factor)
                        }

                        function focusField() {
                            panel.reveal(row)
                            field.forceActiveFocus(Qt.ShortcutFocusReason)
                            field.selectNumber()
                        }

                        width: listColumn.width
                        columns: 2
                        columnSpacing: Kirigami.Units.largeSpacing
                        rowSpacing: Kirigami.Units.smallSpacing

                        QQC2.ToolTip.text: reason
                        QQC2.ToolTip.visible: rowHover.hovered && reason.length > 0
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                        // On the row, since a disabled field gets no hover.
                        HoverHandler {
                            id: rowHover
                        }

                        // At full strength: it is what helps while the
                        // fields below are disabled.
                        QQC2.Label {
                            Layout.columnSpan: 2
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: row.repeatsReason ? "" : row.reason
                            wrapMode: Text.Wrap
                            font: Kirigami.Theme.smallFont
                            color: Kirigami.ColorUtils.linearInterpolation(panel.color, Kirigami.Theme.textColor, 0.7)
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0

                            QQC2.Label {
                                Layout.fillWidth: true
                                text: row.entry?.label ?? ""
                                wrapMode: Text.Wrap
                                color: row.usable ? Kirigami.Theme.textColor : panel._fadedColor
                            }

                            QQC2.Label {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: row.entry?.description ?? ""
                                wrapMode: Text.Wrap
                                font: Kirigami.Theme.smallFont
                                color: row.usable
                                    ? Kirigami.ColorUtils.linearInterpolation(panel.color, Kirigami.Theme.textColor, 0.7)
                                    : panel._fadedColor
                            }
                        }

                        QQC2.SpinBox {
                            id: spin

                            Layout.preferredWidth: Kirigami.Units.gridUnit * 6.5
                            Layout.alignment: Qt.AlignVCenter

                            enabled: row.usable
                            editable: true
                            // Scrolling the list must not change values.
                            wheelEnabled: field.activeFocus
                            from: row.toField(row.entry?.from)
                            to: row.toField(row.entry?.to)
                            stepSize: Math.max(1, row.toField(row.entry?.step))
                            value: row.entry ? row.toField(row.stored) : 0

                            textFromValue: (value, locale) => {
                                const number = Number(value / Math.pow(10, row.decimals)).toLocaleString(locale, "f", row.decimals)
                                return row.suffix.length > 0 ? number + " " + row.suffix : number
                            }
                            valueFromText: (text, locale) => {
                                const number = text.replace(row.suffix, "").trim()
                                if (number.length === 0) {
                                    return spin.value
                                }
                                let parsed = Number(number)
                                try {
                                    parsed = Number.fromLocaleString(locale, number)
                                } catch (error) {
                                    // Not in the locale's format; "1.5" is still a number.
                                }
                                return isNaN(parsed) ? spin.value : Math.round(parsed * Math.pow(10, row.decimals))
                            }

                            onValueModified: {
                                row.target[row.name] = spin.value / row.factor
                                // Show what was stored, even if it differs.
                                spin.value = Qt.binding(() => row.entry ? row.toField(row.stored) : 0)
                            }

                            Accessible.name: row.entry?.label ?? ""
                            Accessible.description: row.reason.length > 0 ? row.reason : row.entry?.description ?? ""

                            // The desktop style's field commits on every
                            // keystroke; this one leaves it to SpinBox, which
                            // commits on Return and when focus leaves.
                            contentItem: TextInput {
                                id: field

                                function selectNumber() {
                                    field.select(0, row.suffix.length > 0 ? field.text.length - row.suffix.length - 1 : field.text.length)
                                }

                                // Drops text SpinBox did not accept.
                                function showValue() {
                                    field.text = Qt.binding(() => spin.displayText)
                                }

                                text: spin.displayText
                                font: spin.font
                                color: row.usable ? Kirigami.Theme.textColor : panel._fadedColor
                                selectionColor: Kirigami.Theme.highlightColor
                                selectedTextColor: Kirigami.Theme.highlightedTextColor
                                horizontalAlignment: Qt.AlignRight
                                verticalAlignment: Qt.AlignVCenter
                                selectByMouse: true
                                clip: true
                                inputMethodHints: Qt.ImhFormattedNumbersOnly

                                Accessible.role: Accessible.EditableText
                                Accessible.name: spin.Accessible.name
                                Accessible.description: spin.Accessible.description

                                // After SpinBox has read the text.
                                onEditingFinished: Qt.callLater(field.showValue)
                                onActiveFocusChanged: {
                                    if (activeFocus) {
                                        panel.reveal(row)
                                    }
                                }

                                // A text field keeps Ctrl+Z for its own text;
                                // with nothing typed it means the setting.
                                Keys.onPressed: event => {
                                    if (field.text !== spin.displayText) {
                                        return
                                    }
                                    // Accepted first: the step may open
                                    // another page and drop this one.
                                    if (event.matches(StandardKey.Undo)) {
                                        event.accepted = true
                                        Window.window.undoChange()
                                    } else if (event.matches(StandardKey.Redo)) {
                                        event.accepted = true
                                        Window.window.redoChange()
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
