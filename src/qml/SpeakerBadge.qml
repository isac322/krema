// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami

/// Round badge with a speaker, on the icon of an application that plays audio.
Rectangle {
    id: badge

    /// Width of the application icon the badge sits on.
    required property real iconWidth
    property bool muted: false
    /// Largest scale the badge is shown at; the speaker stays sharp up to it.
    property real maxScale: 1

    implicitWidth: Math.round(iconWidth * 0.38)
    implicitHeight: implicitWidth
    radius: height / 2
    color: Kirigami.Theme.backgroundColor
    border {
        width: 1
        color: Kirigami.ColorUtils.linearInterpolation(
            Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
    }

    Kirigami.Icon {
        readonly property real side: Math.round(badge.width * 0.7 * badge.maxScale)
        x: (badge.width - side) / 2
        y: (badge.height - side) / 2
        implicitWidth: side
        implicitHeight: side
        scale: 1 / badge.maxScale
        isMask: true
        source: badge.muted ? "audio-volume-muted-symbolic" : "audio-volume-high-symbolic"
        Accessible.ignored: true
    }
}
