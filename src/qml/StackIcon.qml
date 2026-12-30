// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami

/**
 * An entry of a folder popup: the preview of the file, else the icon of its type.
 */
Item {
    id: root

    property real size: Kirigami.Units.iconSizes.large
    property string iconName
    /// Id for image://filepreview, empty if there is no preview.
    property string preview

    implicitWidth: size
    implicitHeight: size

    Kirigami.Icon {
        anchors.fill: parent
        visible: !thumbnail.found
        source: root.iconName
        fallback: "unknown"
        animated: false
        roundToIconSize: false
        Accessible.ignored: true
    }
    Image {
        id: thumbnail
        readonly property bool found: status === Image.Ready && implicitWidth > 1
        anchors.fill: parent
        source: root.preview.length > 0 ? "image://filepreview/" + root.preview : ""
        sourceSize: Qt.size(Math.ceil(root.size * Screen.devicePixelRatio), Math.ceil(root.size * Screen.devicePixelRatio))
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        // The provider has a bounded cache of its own.
        cache: false
        Accessible.ignored: true
    }
    // White pictures on a light popup need an edge.
    Rectangle {
        anchors.centerIn: parent
        visible: thumbnail.found
        width: thumbnail.paintedWidth
        height: thumbnail.paintedHeight
        color: "transparent"
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
    }
}
