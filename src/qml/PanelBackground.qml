// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import com.bhyoo.krema 1.0

// The dock panel surface: rounded fill plus the optional border, shared by the
// dock (main.qml) and its settings miniature (MiniDock.qml).
//
// Fill and border are drawn in one pass: stacking an outline item on the fill
// would blend two antialiased edges and leave a fringe of the fill color
// around the rounded corners.
//
// `borderWidth` is drawn as given. Callers that need a crisp line pass a whole
// number of device pixels and align the item to the device pixel grid.
//
// Liquid Glass (`glassMode`) replaces fill and border: the material has its own
// tones and rim, and `cornerRadius` is then the radius of continuous corners.
Rectangle {
    id: panel

    enum GlassMode {
        NoGlass,
        Below, // the glass is under the surface, and this item draws nothing
        Overlay, // the tones and the rim over what KWin shows
        Preview // the whole glass over `glassBackdrop`
    }
    property int glassMode: PanelBackground.NoGlass
    property bool glassLight: false
    property real glassDiffusion: DockSettings.glassDiffusion
    /// Item pixels per dock pixel: a miniature has a smaller lens and rim.
    property real glassUnit: 1
    /// What is behind the panel: a mipmapped ShaderEffectSource or layer that
    /// reaches 24 dock pixels past it on each side.
    property Item glassBackdrop: null
    readonly property bool _glass: glassMode !== PanelBackground.NoGlass

    /// Panel color including the background opacity (transparent for none).
    property color fillColor: "transparent"
    /// Draw the acrylic tint + noise instead of a plain fill.
    property bool acrylic: false
    property real cornerRadius: 0

    property bool borderEnabled: DockSettings.borderEnabled
    property real borderWidth: DockSettings.borderWidth
    /// The chosen border color, before it is blended over the fill.
    property color borderColor

    // Source-over in straight alpha, so a translucent border shows the fill
    // underneath it.
    function _over(top: color, bottom: color): color {
        const under = bottom.a * (1 - top.a)
        const alpha = top.a + under
        if (alpha <= 0) {
            return Qt.rgba(0, 0, 0, 0)
        }
        return Qt.rgba((top.r * top.a + bottom.r * under) / alpha,
                       (top.g * top.a + bottom.g * under) / alpha,
                       (top.b * top.a + bottom.b * under) / alpha,
                       alpha)
    }

    // The shader needs a radius that fits for an even border line.
    radius: borderEnabled && !_glass ? Math.min(cornerRadius, width / 2, height / 2) : cornerRadius
    color: acrylic || _glass ? "transparent" : fillColor
    border.width: borderEnabled && !acrylic && !_glass ? borderWidth : 0
    border.color: _over(borderColor, fillColor)
    border.pixelAligned: false

    // Acrylic overlay: tint + noise + border via GPU shader, composited over
    // KWin blur. The shader handles rounded corners via an SDF mask - no clip
    // wrapper needed.
    ShaderEffect {
        anchors.fill: parent
        visible: panel.acrylic && !panel._glass

        property real tintR: panel.fillColor.r
        property real tintG: panel.fillColor.g
        property real tintB: panel.fillColor.b
        property real tintOpacity: panel.fillColor.a
        property real noiseStrength: 0.02
        property real resX: width
        property real resY: height
        property real cornerRadius: panel.radius
        property real borderWidth: panel.borderEnabled ? panel.borderWidth : 0
        property color borderColor: panel.borderColor

        fragmentShader: "qrc:/qml/shaders/acrylic_overlay.frag.qsb"
    }

    Loader {
        id: glassLoader
        // Room for the antialiased edge and the dark line beside the panel.
        readonly property real overhang: 2
        anchors { fill: parent; margins: -overhang }
        sourceComponent: panel.glassMode === PanelBackground.Overlay ? glassOverlay
            : panel.glassMode === PanelBackground.Preview ? glassPreview : null
    }

    component GlassEffect: ShaderEffect {
        property real panelWidth: panel.width
        property real panelHeight: panel.height
        property real margin: glassLoader.overhang
        property real cornerRadius: panel.cornerRadius
        property real unit: panel.glassUnit
        property real light: panel.glassLight ? 1 : 0
    }

    Component {
        id: glassOverlay
        GlassEffect {
            fragmentShader: "qrc:/qml/shaders/glass_overlay.frag.qsb"
        }
    }

    Component {
        id: glassPreview
        GlassEffect {
            property real diffusion: panel.glassDiffusion
            property real backdropMargin: 24 * panel.glassUnit
            property Item backdrop: panel.glassBackdrop
            fragmentShader: "qrc:/qml/shaders/glass_preview.frag.qsb"
        }
    }
}
