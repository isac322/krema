// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import ".."

/// The dock's icon shadow for a Kirigami.Icon of a preview. Goes under the
/// icon, centred on it.
IconShadow {
    id: shadow

    required property Kirigami.Icon sampleIcon

    // The icon may be painted smaller than its item.
    width: sampleIcon.paintedWidth
    height: sampleIcon.paintedHeight
    source: "image://iconshadow/" + sampleIcon.source + "?fallback=" + sampleIcon.fallback
    // The URL stays the same when the icon theme changes.
    cache: false
    icon: cutout

    ShaderEffectSource {
        id: cutout
        opacity: 0 // invisible, but kept up to date
        sourceItem: shadow.sampleIcon
        sourceRect: Qt.rect((shadow.sampleIcon.width - shadow.width) / 2, (shadow.sampleIcon.height - shadow.height) / 2,
                            shadow.width, shadow.height)
    }
}
