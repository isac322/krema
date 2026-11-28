// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * An item dragged from the dock, drawn over the whole screen (see
 * DragOverlayController): its icon at full size, "Remove" above it while
 * releasing would remove it, and macOS's puff of smoke when it is removed.
 *
 * DockDragOverlay (context property): the DragOverlayController.
 */
Item {
    id: root

    readonly property var overlay: DockDragOverlay

    Item {
        id: icon
        visible: root.overlay.active && !poof.running
        width: root.overlay.iconSize
        height: width
        x: root.overlay.posX - width / 2
        y: root.overlay.posY - height / 2
        Image {
            anchors.fill: parent
            visible: root.overlay.stackIcons.length === 0
            source: visible && root.overlay.iconName ? "image://icon/" + root.overlay.iconName : ""
            sourceSize: Qt.size(256, 256)
            smooth: true
            mipmap: true
        }
        FolderStackTile {
            anchors.fill: parent
            visible: root.overlay.stackIcons.length > 0
            icons: root.overlay.stackIcons
            maxZoomFactor: 2
        }
    }

    // macOS: "Remove" above the icon, like a hover label (a capsule with an
    // arrow), fading in while releasing would remove it.
    Rectangle {
        id: removePill
        visible: icon.visible && opacity > 0
        opacity: root.overlay.removing ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 150 } }
        Kirigami.Theme.colorSet: Kirigami.Theme.Tooltip
        Kirigami.Theme.inherit: false
        x: icon.x + (icon.width - width) / 2
        y: Math.max(0, icon.y - height - 12 - 6)
        width: removeLabel.implicitWidth + 28
        height: Math.max(26, removeLabel.implicitHeight + 8)
        radius: height / 2
        color: Kirigami.Theme.backgroundColor
        Rectangle {
            width: 6 * 2 * Math.SQRT1_2 * 1.4
            height: width
            rotation: 45
            color: removePill.color
            z: -1
            x: (removePill.width - width) / 2
            y: removePill.height - height / 2
        }
        QQC2.Label {
            id: removeLabel
            anchors.centerIn: parent
            text: i18nc("@info:tooltip dragging an item off the dock", "Remove")
        }
    }

    // The puff of smoke where a removed item vanished.
    Item {
        id: poof
        readonly property bool running: poofAnimation.running
        width: root.overlay.iconSize
        height: width
        x: root.overlay.posX - width / 2
        y: root.overlay.posY - height / 2
        visible: running
        property real t: 0
        NumberAnimation {
            id: poofAnimation
            target: poof
            property: "t"
            from: 0
            to: 1
            duration: 350
            easing.type: Easing.OutQuad
            onFinished: root.overlay.finish()
        }
        Repeater {
            model: 7
            delegate: Rectangle {
                required property int index
                readonly property real angle: index * 2 * Math.PI / 7 + 0.4
                readonly property real reach: poof.width * 0.45 * poof.t
                width: poof.width * (0.34 + 0.18 * (index % 3) / 2) * (0.6 + 0.6 * poof.t)
                height: width
                radius: width / 2
                x: poof.width / 2 + Math.cos(angle) * reach - width / 2
                y: poof.height / 2 + Math.sin(angle) * reach - height / 2
                color: Qt.rgba(1, 1, 1, 0.9)
                border.color: Qt.rgba(0, 0, 0, 0.15)
                opacity: 1 - poof.t
            }
        }
    }

    Connections {
        target: DockDragOverlay
        function onPoofRequested() { poofAnimation.restart() }
    }
}
