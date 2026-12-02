// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Window

/**
 * A folder shown "as Stack" in the dock's trailing section, as in the macOS
 * Dock: its first item (in the stack's sort order) in front at full size,
 * the next two peeking out behind it, offset up and to either side and
 * slightly rotated (about 3-5 pt for 48 pt icons).
 */
Item {
    id: stack

    /// Icon names of the first items, front item first.
    property var icons: []
    /// Their URLs for previews (macOS shows thumbnails); "" or missing for a
    /// folder or when no preview exists, which shows the icon.
    property var previews: []
    /// Pixel size icons are rendered at (passed from dock root to keep
    /// constant during resize drags).
    property real iconSourceSize: 0
    /// Icons are rendered at the dock's largest zoomed size to stay sharp.
    property real maxZoomFactor: 1

    readonly property real offset: width * 4 / 48
    readonly property int previewRenderSize: Math.ceil(128 * Screen.devicePixelRatio)
    readonly property int iconRenderSize: Math.ceil((iconSourceSize > 0 ? iconSourceSize : width * maxZoomFactor) * Screen.devicePixelRatio)

    // Back to front, so the first item is drawn on top.
    Repeater {
        model: Math.min(3, stack.icons.length)
        delegate: Item {
            id: pileItem
            required property int index
            // Drawn back to front: index 0 is the furthest back.
            readonly property int depth: Math.min(3, stack.icons.length) - 1 - index
            readonly property string preview: stack.previews[depth] || ""
            width: stack.width * (depth === 0 ? 1 : 0.92)
            height: width
            x: (stack.width - width) / 2 + (depth === 1 ? -stack.offset : depth === 2 ? stack.offset : 0)
            y: (stack.height - height) / 2 - depth * stack.offset * 0.75
            rotation: depth === 1 ? -6 : depth === 2 ? 6 : 0
            Image {
                id: thumb
                anchors.fill: parent
                visible: status === Image.Ready
                source: pileItem.preview ? "image://filepreview/" + encodeURIComponent(pileItem.preview) : ""
                sourceSize: Qt.size(stack.previewRenderSize, stack.previewRenderSize)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true
                mipmap: true
                antialiasing: true
            }
            Image {
                anchors.fill: parent
                visible: !thumb.visible
                source: "image://icon/" + stack.icons[pileItem.depth]
                sourceSize: Qt.size(stack.iconRenderSize, stack.iconRenderSize)
                smooth: true
                mipmap: true
                antialiasing: true
            }
        }
    }
}
