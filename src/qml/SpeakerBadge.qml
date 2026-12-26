// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "decorationlayout.js" as Layout

/// Badge with a speaker, on the icon of an application that plays audio.
Item {
    id: badge

    /// The Decoration whose size and colors the badge has.
    required property var look
    /// Width of the application icon the badge sits on.
    required property real iconWidth
    property bool muted: false
    /// Largest scale the badge is shown at; the speaker stays sharp up to it.
    property real maxScale: 1

    readonly property bool _circle: look.background === Decoration.Circle
    readonly property color _fill: look.backgroundColor.length > 0 ? look.backgroundColor : Kirigami.Theme.backgroundColor

    implicitWidth: Math.max(7, Math.round(iconWidth * 0.38 * look.size))
    implicitHeight: implicitWidth

    Rectangle {
        // A circle has corners when enlarged far past the size it is made for.
        readonly property real detail: badge.maxScale > 2 ? badge.maxScale : 1

        visible: badge._circle
        width: badge.width * detail
        height: badge.height * detail
        scale: 1 / detail
        transformOrigin: Item.TopLeft
        radius: height / 2
        color: badge._fill
        border {
            width: detail
            color: Kirigami.ColorUtils.linearInterpolation(
                Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
        }
    }

    Kirigami.Icon {
        readonly property real side: Math.round(badge.width * 0.7 * badge.maxScale)

        x: (badge.width - side) / 2
        y: (badge.height - side) / 2
        implicitWidth: side
        implicitHeight: side
        scale: 1 / badge.maxScale
        isMask: true
        color: badge.look.contentColor.length > 0 ? badge.look.contentColor
            : badge._circle && badge.look.backgroundColor.length > 0
                ? Layout.ink(badge._fill, Kirigami.ColorUtils.brightnessForColor(badge._fill) === Kirigami.ColorUtils.Light)
            : Kirigami.Theme.textColor
        source: badge.muted ? "audio-volume-muted-symbolic" : "audio-volume-high-symbolic"
        Accessible.ignored: true

        // Without a circle the symbol lies on the application icon.
        layer.enabled: !badge._circle
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Kirigami.Theme.backgroundColor
            shadowBlur: 0.15
            shadowScale: 1.1
        }
    }
}
