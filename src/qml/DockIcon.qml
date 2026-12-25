// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Window
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * An app's icon picture: in its dock slot, or following the pointer in a drag.
 */
Image {
    id: icon

    /// App name; its initial stands in for a missing icon.
    property string name: ""

    /// Press feedback: 0 = as is, 1 = black.
    property real darkness: 0

    smooth: true

    layer.enabled: darkness > 0 || DockSettings.iconShadowEnabled
    layer.smooth: true
    // Full zoom resolution: the layer is drawn at the icon's rest size.
    layer.textureSize: Qt.size(sourceSize.width * Screen.devicePixelRatio,
                               sourceSize.height * Screen.devicePixelRatio)
    layer.effect: IconShadow {
        shadowEnabled: DockSettings.iconShadowEnabled
        iconSize: icon.width
        colorization: icon.darkness
        colorizationColor: "black"
    }

    // Fallback placeholder when icon is not available
    Rectangle {
        anchors.fill: parent
        radius: Kirigami.Units.largeSpacing
        color: Kirigami.Theme.highlightColor
        visible: icon.status !== Image.Ready
        Accessible.ignored: true

        QQC2.Label {
            anchors.centerIn: parent
            text: icon.name.length > 0 ? icon.name[0].toUpperCase() : "?"
            font.pixelSize: icon.width * 0.4
            font.bold: true
            color: Kirigami.Theme.highlightedTextColor
            Accessible.ignored: true
        }
    }
}
