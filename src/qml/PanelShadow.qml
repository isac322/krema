// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import com.bhyoo.krema 1.0
import "shadowgeometry.js" as ShadowGeometry

/**
 * The dock's drop shadow (Appearance > Shadow settings) for a rounded
 * rectangle: the dock's background, and the open stack's grid, list and fan
 * labels.
 *
 * Projective SDF shadow: each pixel projects a ray from the light source
 * through the ground plane to determine shadow intensity, so no blur or
 * offset is needed. The shadow is masked out under the panel itself.
 *
 * Place it so that the panel sits at (margin, margin), for example
 * x: panel.x - margin.
 */
ShaderEffect {
    id: shadow

    required property real panelWidth
    required property real panelHeight
    required property real cornerRadius
    /// How far the shadow can reach beyond the panel on each side.
    readonly property real margin: _margin

    visible: DockSettings.shadowEnabled
    width: panelWidth + _margin * 2
    height: panelHeight + _margin * 2
    Accessible.ignored: true

    // Shader uniforms (names must match outer_shadow.frag UBO fields)
    property real elevation: DockSettings.shadowElevation
    property real lightX: DockSettings.shadowLightX
    property real lightY: DockSettings.shadowLightY
    property real lightZ: DockSettings.shadowLightZ
    property real lightRadius: DockSettings.shadowLightRadius
    property color _shadowColor: DockSettings.shadowColor
    property real shadowR: _shadowColor.r
    property real shadowG: _shadowColor.g
    property real shadowB: _shadowColor.b
    property real shadowA: DockSettings.shadowIntensity
    property real _margin: ShadowGeometry.projectedMargin(
        panelWidth, panelHeight, elevation, lightX, lightY, lightZ, lightRadius)

    fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
}
