// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Window
import org.kde.kirigami as Kirigami

/**
 * An app's icon picture: in its dock slot, or following the pointer in a drag.
 */
Image {
    id: icon

    /// App name; its initial stands in for a missing icon.
    property string name: ""

    /// Size to load the icon at.
    property int pixels: 0

    /// Press feedback: 0 = as is, 1 = black.
    property real darkness: 0

    /// QML file of an Item drawn over the icon, which may then have no source.
    /// It fills the icon at rest size and gets its dock item as `dockItem`, a
    /// property it has to declare; null once that item is gone.
    property url face
    property Item faceOwner: null
    /// Picture of the shape that casts the shadow: the icon, or what a face
    /// names in its `outlineSource`. A face that fades takes its shadow along.
    readonly property string outlineSource: faceLoader.item?.outlineSource ?? source
    readonly property real solidity: faceLoader.item?.opacity ?? 1

    sourceSize: Qt.size(pixels, pixels)
    smooth: true
    // Drawn at less than half the size of its image, linear filtering alone
    // skips pixels and leaves jagged edges.
    mipmap: pixels > 2 * width

    layer.enabled: darkness > 0
    layer.smooth: true
    layer.mipmap: mipmap
    // Full zoom resolution: the layer is drawn at the icon's rest size.
    layer.textureSize: Qt.size(pixels * Screen.devicePixelRatio, pixels * Screen.devicePixelRatio)
    layer.effect: MultiEffect {
        colorization: icon.darkness
        colorizationColor: "black"
    }

    // Fallback placeholder when icon is not available
    Rectangle {
        anchors.fill: parent
        radius: Kirigami.Units.largeSpacing
        color: Kirigami.Theme.highlightColor
        visible: icon.status !== Image.Ready && !faceLoader.item
        Accessible.ignored: true

        QQC2.Label {
            anchors.centerIn: parent
            text: icon.name.length > 0 ? icon.name[0].toUpperCase() : "?"
            font.pixelSize: icon.width * 0.4
            font.bold: true
            color: Kirigami.Theme.highlightedTextColor
            Accessible.ignored: true
            // Native glyphs are bitmaps of the size at rest.
            Binding on renderType {
                when: icon.mipmap
                value: Text.CurveRendering
            }
        }
    }

    Loader {
        id: faceLoader
        anchors.fill: parent
        active: icon.face.toString() !== ""
        source: icon.face
        onLoaded: item.dockItem = Qt.binding(() => icon.faceOwner)
    }
}
