// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import com.bhyoo.krema 1.0

/**
 * Soft shadow of an icon of this item's size, drawn separately so that the
 * icon itself is not touched. IconShadowProvider renders it once, small, at the
 * same size for every icon size, zoom and display scale.
 */
IconShadowItem {
    id: iconShadow

    /// The picture from IconShadowProvider, or "" for no shadow.
    property alias source: picture.source
    property alias cache: picture.cache

    Image {
        id: picture
        visible: false
    }

    ShaderEffect {
        id: effect

        // krema::iconShadowMargin
        readonly property real margin: 0.25
        readonly property Item shadow: picture
        readonly property Item icon: iconShadow.mask
        readonly property Item firstIcon: iconShadow.firstMask
        readonly property Item secondIcon: iconShadow.secondMask
        readonly property rect firstRect: iconShadow.firstRect
        readonly property rect secondRect: iconShadow.secondRect

        anchors.fill: parent
        anchors.margins: -iconShadow.width * margin
        visible: picture.status === Image.Ready
        fragmentShader: "qrc:/qml/shaders/icon_shadow.frag.qsb"
    }

    // A layer (press feedback) that comes or goes replaces the icon's texture.
    Connections {
        target: iconShadow.icon.layer
        function onEnabledChanged() { iconShadow.refreshMask() }
    }
}
