// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick

// Soft shadow around the preview popup or a window in it. Fills the item that
// casts it and reaches `reach` past it (PreviewController::shadowRoom).
Item {
    id: root

    readonly property real reach: 20
    property real cornerRadius: 0
    property bool smoothCorners: false
    /// Opacity of what casts the shadow, which is not drawn below it.
    property real coverAlpha: 1

    Accessible.ignored: true

    ShaderEffect {
        anchors { fill: parent; margins: -root.reach }

        // A lamp far above: the shadow is hardly larger and 4 px lower.
        property real panelWidth: root.width
        property real panelHeight: root.height
        property real cornerRadius: root.cornerRadius
        property real smoothCorners: root.smoothCorners ? 1 : 0
        property real elevation: 1
        property real lightX: 0
        property real lightY: -4000
        property real lightZ: 1000
        property real lightRadius: 6
        property real shadowR: 0
        property real shadowG: 0
        property real shadowB: 0
        property real shadowA: 0.35
        property real margin: root.reach
        property real panelAlpha: root.coverAlpha

        fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
    }
}
