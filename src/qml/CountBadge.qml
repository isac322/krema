// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "decorationlayout.js" as Layout

// A short text on a circle, on a pill or outlined on nothing, or a plain dot:
// the notification badge and the progress number.
Rectangle {
    id: badge

    /// The Decoration whose size, font and background the badge has.
    required property var look
    property string text
    property bool isDot: false
    /// Diameter of the plain dot that takes over when there is no room for the
    /// text, or 0.
    property real simpleSize: 0
    /// Height of the badge at the size factor 1.
    property real baseSize: 18
    /// Pixels per unit of a badge that is shown enlarged; it has no shadow.
    property real detail: 1
    /// Largest zoom the badge is shown at in the dock.
    property real maxZoom: 1
    /// Qt draws the text from distance fields: at a fractional display scale.
    property bool fieldText: true
    property color fill: Kirigami.Theme.highlightColor
    /// Automatic color of the text on `fill`.
    property color ink: Layout.ink(fill, Kirigami.ColorUtils.brightnessForColor(fill) === Kirigami.ColorUtils.Light)

    readonly property bool bare: !isDot && look.background === Decoration.NoBackground
    readonly property bool _wide: !isDot && look.background === Decoration.Pill
    readonly property color _contentColor: look.contentColor.length > 0 ? look.contentColor : bare ? fill : ink

    readonly property bool _plain: isDot || simpleSize > 0
    /// Size it has where nothing limits it.
    readonly property real naturalHeight: Math.max(Math.round(baseSize * look.size), Math.min(Math.round(baseSize), isDot ? 4 : 11))
    readonly property real naturalWidth: bare ? Math.ceil(metrics.advanceWidth) + 2
        : _wide ? Math.max(Math.round(naturalHeight * 1.35), Math.ceil(metrics.advanceWidth + naturalHeight * 0.55))
        : naturalHeight

    height: simpleSize > 0 ? simpleSize : naturalHeight
    width: simpleSize > 0 ? simpleSize : naturalWidth
    radius: height / 2
    color: bare && !_plain ? "transparent" : fill
    Accessible.ignored: true

    // A layer has one texture pixel per unit, so an enlarged badge would blur.
    layer.enabled: !_plain && !bare && detail <= 1
    layer.effect: MultiEffect {
        shadowEnabled: true
        shadowColor: Qt.alpha("black", 0.4)
        shadowBlur: 0.3
        shadowVerticalOffset: 1
        // Known, because the texture covers it, too.
        autoPaddingEnabled: badge.maxZoom <= 2
        paddingRect: Qt.rect(badge._shadowRoom, badge._shadowRoom, badge._shadowRoom, badge._shadowRoom)
    }
    layer.mipmap: maxZoom > 2 // smooth at rest, too
    // Up to double size the texture of the size at rest is sharp enough.
    readonly property real _shadowRoom: 12
    Binding on layer.textureSize {
        when: badge.maxZoom > 2
        value: Qt.size(Math.ceil((badge.width + 2 * badge._shadowRoom) * badge.maxZoom * Screen.devicePixelRatio),
                       Math.ceil((badge.height + 2 * badge._shadowRoom) * badge.maxZoom * Screen.devicePixelRatio))
    }

    TextMetrics {
        id: metrics
        font: label.font
        // Measured only where the text decides the width.
        text: badge.bare || badge._wide ? badge.text : ""
    }

    // Not a Label: that has a HoverHandler, which takes the hover from the dock.
    Text {
        id: label
        objectName: "badgeLabel"

        readonly property real inset: badge.look.alignment === Decoration.AlignCenter || badge.bare ? 1
            : badge.height * (badge._wide ? 0.25 : 0.2)

        visible: !badge._plain
        anchors.centerIn: parent
        text: badge.text
        color: badge._contentColor
        font.pixelSize: Math.max(1, badge.naturalHeight * 0.55)
        font.weight: badge.look.weight
        Binding on font.family {
            when: badge.look.font.length > 0
            value: badge.look.font
        }
        // Native glyphs are bitmaps of the size at rest. Up to double size
        // they look right; past it their pixels would show.
        Binding on renderType {
            when: !badge.layer.enabled || badge.maxZoom > 2
            value: Text.CurveRendering
        }
        fontSizeMode: Text.Fit
        minimumPixelSize: 5
        horizontalAlignment: badge.look.alignment === Decoration.AlignStart ? Text.AlignLeft
            : badge.look.alignment === Decoration.AlignEnd ? Text.AlignRight : Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        width: parent.width - 2 * inset
        height: parent.height - 2
        // Distance field text starts with colored subpixels, whose fringes look
        // wrong in the layer. A raised text is always grayscale; its shadow is
        // transparent.
        style: badge.bare ? Text.Outline
            : badge.layer.enabled && badge.fieldText && badge.maxZoom <= 2 ? Text.Raised : Text.Normal
        styleColor: badge.bare ? Layout.ink(badge._contentColor, Kirigami.ColorUtils.brightnessForColor(badge._contentColor) === Kirigami.ColorUtils.Light)
            : "transparent"
        Accessible.ignored: true
    }
}
