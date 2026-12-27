// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * The shadow one icon casts on the panel and on the desktop around it. The icon
 * itself is not touched: its outline is a small picture of its own.
 */
IconShadowItem {
    id: shadow

    /// The icon's picture ("image://icon/..."), and the size it is loaded at.
    property string source
    property int pixels: 0
    /// How solid the icon is; its shadow is as faint as the icon.
    property real iconOpacity: 1

    outline: picture
    placeholderRadius: Kirigami.Units.largeSpacing
    // A see-through icon does not get darker by its own shadow.
    cutout: Math.min(1, (1 - iconOpacity) * 5)
    opacity: iconOpacity
    visible: opacity > 0
    Accessible.ignored: true

    Image {
        id: picture

        // The query makes it a picture apart from the icon's, which would get
        // mipmaps too and lose its sharpness.
        source: shadow.source.length > 0 ? shadow.source + "&outline" : ""
        sourceSize: shadow.pixels > 128 ? Qt.size(256, 256) : Qt.size(128, 128)
        mipmap: true
        visible: false
    }
}
