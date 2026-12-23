// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// One line of a SettingsGroup: a name with an optional short description on
// the left and the control (default child) on the right.
Item {
    id: row

    property string text
    property string description
    /// The whole row reacts to a click with clicked().
    property bool clickable: false
    default property alias control: trailing.data

    readonly property color _fadedColor: Window.window?.fadedTextColor ?? Kirigami.Theme.disabledTextColor

    signal clicked()

    Layout.fillWidth: true
    implicitWidth: content.implicitWidth
    implicitHeight: Math.max(Math.round(Kirigami.Units.gridUnit * 1.6), content.implicitHeight)

    // Below the control, which keeps its own clicks. Reaches into the gap
    // SettingsGroup leaves around its rows.
    MouseArea {
        anchors.fill: parent
        anchors.topMargin: -Kirigami.Units.smallSpacing
        anchors.bottomMargin: -Kirigami.Units.smallSpacing
        enabled: row.clickable
        visible: row.clickable
        onClicked: row.clicked()
    }

    RowLayout {
        id: content
        anchors.fill: parent
        spacing: Kirigami.Units.largeSpacing * 2

        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 0

            QQC2.Label {
                Layout.fillWidth: true
                text: row.text
                wrapMode: Text.Wrap
                color: row.enabled ? Kirigami.Theme.textColor : row._fadedColor
            }

            QQC2.Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: row.description
                wrapMode: Text.Wrap
                font: Kirigami.Theme.smallFont
                color: row.enabled
                    ? Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)
                    : row._fadedColor
            }
        }

        RowLayout {
            id: trailing
            Layout.fillWidth: false
            Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
            spacing: Kirigami.Units.smallSpacing
        }
    }
}
