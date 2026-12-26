// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Progress of an application's task: a bar that fills up.
Rectangle {
    id: bar

    /// The Decoration whose size and colors the bar has.
    required property var look
    /// 0..100
    property real progress: 0
    property bool upright: false
    property real length: 0

    readonly property real thickness: Math.max(2, 3 * look.size)

    width: upright ? thickness : length
    height: upright ? length : thickness
    radius: thickness / 2
    color: look.background === Decoration.NoBackground ? "transparent"
        : look.backgroundColor.length > 0 ? look.backgroundColor
        : Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
    Accessible.ignored: true

    Rectangle {
        objectName: "progressFill"

        // Only the progress is animated: the fill never leaves a bar that gets
        // shorter to make room.
        property real fraction: bar.progress / 100.0
        readonly property real reach: bar.length * fraction

        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: bar.upright ? parent.width : reach
        height: bar.upright ? reach : parent.height
        radius: parent.radius
        color: bar.look.contentColor.length > 0 ? bar.look.contentColor : Kirigami.Theme.highlightColor

        Behavior on fraction {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }
    }
}
