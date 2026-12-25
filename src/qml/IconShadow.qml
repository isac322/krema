// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick

/**
 * Soft shadow of an icon of this item's size, drawn separately so that the
 * icon itself is not touched. IconShadowProvider renders it once, small, at the
 * same size for every icon size, zoom and display scale.
 */
Item {
    id: iconShadow

    /// The picture from IconShadowProvider, or "" for no shadow.
    property alias source: picture.source
    /// The icon as drawn (a texture provider): the shadow is cut out under it.
    required property Item icon

    Image {
        id: picture
        visible: false
    }

    ShaderEffect {
        id: effect

        // krema::iconShadowMargin
        readonly property real margin: 0.25
        readonly property Item shadow: picture
        property Item icon: iconShadow.icon

        anchors.fill: parent
        anchors.margins: -iconShadow.width * margin
        visible: picture.status === Image.Ready
        fragmentShader: "qrc:/qml/shaders/icon_shadow.frag.qsb"
    }

    // A layer (press feedback) that comes or goes replaces the icon's texture,
    // which the effect looks up only when told to.
    Connections {
        target: iconShadow.icon.layer
        function onEnabledChanged() { effect.iconChanged() }
    }
}
