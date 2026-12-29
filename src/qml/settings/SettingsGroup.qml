// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A titled group of settings: the default children are stacked in a rounded
// card that pads them and draws a hairline between the visible ones.
// `flat` drops the card, its padding and the hairlines.
ColumnLayout {
    id: group

    property string title
    /// A quiet word beside the title.
    property string note
    property string description
    property bool flat: false
    default property alias content: column.data

    // Headings share one inset, whether a card follows or not.
    readonly property real _headingInset: Math.round(Kirigami.Units.largeSpacing * 1.5)
    readonly property real _padding: flat ? 0 : _headingInset
    // The only fade of a disabled group; its controls fade themselves.
    readonly property color _fadedColor: Window.window?.fadedTextColor ?? Kirigami.Theme.disabledTextColor

    Layout.fillWidth: true
    spacing: Kirigami.Units.smallSpacing

    QQC2.Label {
        Layout.fillWidth: true
        Layout.leftMargin: group._headingInset
        Layout.rightMargin: group._headingInset
        visible: text.length > 0
        text: group.title
        wrapMode: Text.Wrap
        rightPadding: noteLabel.visible ? noteLabel.width + Kirigami.Units.largeSpacing : 0
        font.weight: Font.DemiBold
        color: group.enabled ? Kirigami.Theme.textColor : group._fadedColor
        Accessible.role: Accessible.Heading

        QQC2.Label {
            id: noteLabel
            anchors.right: parent.right
            anchors.baseline: parent.baseline
            visible: text.length > 0
            text: group.note
            font: Kirigami.Theme.smallFont
            color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)
        }
    }

    QQC2.Label {
        Layout.fillWidth: true
        Layout.leftMargin: group._headingInset
        Layout.rightMargin: group._headingInset
        visible: text.length > 0
        text: group.description
        wrapMode: Text.Wrap
        font: Kirigami.Theme.smallFont
        color: group.enabled
            ? Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)
            : group._fadedColor
    }

    Item {
        id: card

        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.smallSpacing
        implicitWidth: column.implicitWidth + 2 * group._padding
        implicitHeight: column.implicitHeight + 2 * column.y

        Rectangle {
            anchors.fill: parent
            visible: !group.flat
            radius: 12
            color: Qt.alpha(Kirigami.Theme.textColor, 0.035)
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.08)
        }

        ColumnLayout {
            id: column
            x: group._padding
            y: group.flat ? 0 : Kirigami.Units.largeSpacing
            width: card.width - 2 * group._padding
            spacing: group.flat ? Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing * 2
        }

        Repeater {
            model: group.flat ? 0 : column.children.length

            // Hairline in the gap above every visible child but the first.
            // Zero-height children (e.g. Repeaters) are not rows.
            Rectangle {
                required property int index
                readonly property Item row: column.children[index] ?? null

                function followsRow() {
                    for (let i = 0; i < index; ++i) {
                        const other = column.children[i]
                        if (other && other.visible && other.height > 0) {
                            return true
                        }
                    }
                    return false
                }

                x: column.x
                y: row ? Math.round(column.y + row.y - column.spacing / 2) : 0
                width: column.width
                height: 1
                visible: row !== null && row.visible && row.height > 0 && followsRow()
                color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
            }
        }
    }
}
