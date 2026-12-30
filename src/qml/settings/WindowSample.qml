// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami

/// A minimized window in a picture of the dock: a small window with the icon
/// of its app, as WindowTile draws a real one.
Item {
    id: sample

    property string icon
    property string fallback

    Rectangle {
        id: frame

        anchors.centerIn: parent
        width: parent.width * 0.96
        height: width * 0.7
        radius: width * 0.05
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.4)

        Rectangle { // title bar
            anchors { top: parent.top; left: parent.left; right: parent.right; margins: 1 }
            height: Math.max(2, parent.height * 0.18)
            topLeftRadius: frame.radius
            topRightRadius: frame.radius
            color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
        }
        Column {
            x: parent.width * 0.12
            y: parent.height * 0.36
            spacing: Math.max(1, parent.height * 0.1)

            Repeater {
                model: [0.6, 0.7, 0.4]

                Rectangle {
                    required property real modelData

                    width: frame.width * modelData
                    height: Math.max(1, frame.height * 0.06)
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
                }
            }
        }
    }
    Kirigami.Icon {
        anchors { right: parent.right; bottom: parent.bottom }
        width: parent.width * 0.5
        height: width
        source: sample.icon
        fallback: sample.fallback
    }
}
