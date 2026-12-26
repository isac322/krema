// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// The icon an application adds to its tray item, over its dock icon.
Item {
    id: status

    /// The Decoration whose size and background the icon has.
    required property var look
    property real cell: 48
    /// Largest scale the icon is shown at: it is loaded at that size.
    property real maxScale: 1
    property alias source: icon.source

    readonly property bool _circle: look.background === Decoration.Circle

    implicitWidth: Math.max(8, Math.round(cell * 0.28 * look.size))
    implicitHeight: implicitWidth
    Accessible.ignored: true

    Rectangle {
        // As in SpeakerBadge
        readonly property real detail: status.maxScale > 2 ? status.maxScale : 1

        visible: status._circle
        width: status.width * detail
        height: status.height * detail
        scale: 1 / detail
        transformOrigin: Item.TopLeft
        radius: height / 2
        color: status.look.backgroundColor.length > 0 ? status.look.backgroundColor : Kirigami.Theme.backgroundColor
        border.width: detail
        border.color: Kirigami.ColorUtils.linearInterpolation(
            Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
    }

    Kirigami.Icon {
        id: icon
        readonly property real side: status._circle ? Math.round(status.width * 0.7) : status.width

        x: (status.width - side) / 2
        y: x
        width: side * status.maxScale
        height: width
        scale: 1 / status.maxScale
        transformOrigin: Item.TopLeft
        Accessible.ignored: true
    }
}
