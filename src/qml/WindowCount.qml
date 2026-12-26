// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "decorationlayout.js" as Layout

// Open-window count drawn in the running-indicator area ("Running indicator:
// Number"): a small opaque pill, so the digits stay readable on every panel
// style, wallpaper and icon. It uses only the text and background colors; the
// accent color belongs to notification badges. The window state is carried by
// the fill: solid text color (active), muted (inactive), outlined
// (minimized), or the theme's negative color ("Dot color" attention).
//
// The indicator area is thinner than a readable digit, so the pill extends
// over the icon's edge-facing rim. Position it with `edgeMargin` from the
// panel's edge; `rimOverlap` is how far it then reaches over the icon cell.
Rectangle {
    id: pill

    /// The Decoration whose size, font and colors the count has.
    required property var look

    property int count: 1
    property bool active: false
    property bool minimized: false
    property bool attention: false
    /// Pulse of the attention animation (0.3..1, DockItem._dotBlinkOpacity).
    property real blinkOpacity: 1.0
    /// Icon cell size and icon scale the pill is drawn for.
    property real iconSize: 48
    property real iconScale: 1.0
    /// Thickness of the indicator area between the icon cell and the edge.
    property real indicatorSpace: 8

    /// Gap to the panel edge. Follows the visible icon when the icon scale
    /// leaves padding inside its cell, as the dots do.
    readonly property real edgeMargin: 1 + Math.round(iconSize * (1.0 - iconScale) / 2)
    /// Reach over the icon cell on the top and bottom edges.
    readonly property real rimOverlap: Math.max(0, edgeMargin + height - indicatorSpace)

    readonly property color _attentionTextColor:
        Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.negativeTextColor) === Kirigami.ColorUtils.Light
            ? "#000000" : "#ffffff"

    // The fill of the active window's count.
    readonly property bool _customFill: look.backgroundColor.length > 0
    readonly property bool bare: look.background === Decoration.NoBackground
    readonly property bool _hollow: minimized && !active && !attention
    readonly property color _fill: {
        if (attention) return Kirigami.Theme.negativeTextColor
        const full = _customFill ? look.backgroundColor : Kirigami.Theme.textColor
        return active ? full
            : minimized ? Kirigami.Theme.backgroundColor
            : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, full, _customFill ? 0.6 : 0.35)
    }
    readonly property color _ink: {
        if (attention) return bare ? Kirigami.Theme.negativeTextColor : _attentionTextColor
        if (look.contentColor.length > 0) return look.contentColor
        if (bare || (minimized && !active)) return active ? Kirigami.Theme.textColor
            : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.85)
        if (_customFill) return Layout.ink(_fill, Kirigami.ColorUtils.brightnessForColor(_fill) === Kirigami.ColorUtils.Light)
        return active ? Kirigami.Theme.backgroundColor : Kirigami.Theme.textColor
    }

    /// Width the count has where nothing limits it.
    readonly property real naturalWidth: look.background === Decoration.Circle ? implicitHeight
        : Math.max(implicitHeight, 2 * Math.ceil((label.implicitWidth + implicitHeight * 0.4) / 2))

    // Even sizes (12 px at 24 px icons to 16 px at 96 px) keep the pill
    // centered on whole pixels below even icon sizes.
    implicitHeight: Math.max(12, 2 * Math.round((10 + iconSize / 16) * look.size / 2))
    implicitWidth: naturalWidth
    radius: height / 2
    // Not animated: the digits would be unreadable midway between two states.
    color: bare ? "transparent" : _fill
    border.width: _hollow && !bare ? 1 : 0
    border.color: _customFill ? look.backgroundColor
        : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.5)
    // Half the dots' blink depth: the digits stay readable while pulsing.
    opacity: attention ? (1.0 + blinkOpacity) / 2 : 1.0
    Accessible.ignored: true

    TextMetrics {
        id: digitMetrics
        font: label.font
        text: "0"
    }

    // Not a Label: that has a HoverHandler, which takes the hover from the dock.
    Text {
        id: label
        objectName: "windowCountLabel"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.horizontalCenterOffset: {
            const room = Math.max(0, (pill.width - width) / 2 - pill.height * 0.2)
            return pill.look.alignment === Decoration.AlignStart ? -room
                : pill.look.alignment === Decoration.AlignEnd ? room : 0
        }
        // Three characters are wider than the circle.
        scale: pill.look.background === Decoration.Circle ? Math.min(1, (pill.width - 2) / implicitWidth) : 1
        // Center the digits themselves: the line box has uneven room above
        // and below them.
        y: Math.round((pill.height - digitMetrics.tightBoundingRect.height) / 2
                      - digitMetrics.tightBoundingRect.y - baselineOffset)
        text: pill.count > 99 ? "99+" : pill.count
        font.pixelSize: Math.max(10, Math.round(pill.implicitHeight * 0.85))
        font.weight: pill.look.weight
        Binding on font.family {
            when: pill.look.font.length > 0
            value: pill.look.font
        }
        // Outlines stay sharp while the dock zoom scales the item.
        renderType: Text.CurveRendering
        color: pill._ink
        style: pill.bare ? Text.Outline : Text.Normal
        styleColor: pill.bare ? Layout.ink(pill._ink, Kirigami.ColorUtils.brightnessForColor(pill._ink) === Kirigami.ColorUtils.Light)
            : "transparent"
        Accessible.ignored: true
    }
}
