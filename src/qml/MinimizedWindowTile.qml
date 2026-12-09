// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Effects
import QtQuick.Window
import org.kde.kirigami as Kirigami
import org.kde.pipewire as PipeWire
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0

/**
 * A minimized window in the dock's trailing section, as in the macOS Dock:
 * a live thumbnail that keeps the window's aspect ratio inside the icon box,
 * with the window's application icon as a badge at the bottom right.
 *
 * KWin keeps streaming minimized windows, so the thumbnail stays live.
 */
Item {
    id: tile

    property string windowId: ""
    /// Whether this tile should keep a live PipeWire screencast active.
    property bool streamActive: true
    /// Window width / height; 0 falls back to a 16:10 frame.
    property real aspect: 0
    property string badgeIcon: ""
    property real maxZoomFactor: 1
    property real zoomScale: 1

    readonly property real frameAspect: aspect > 0 ? aspect : 1.6
    // macOS fills about 45 of 48 pt across; tall windows are height-bound.
    readonly property real frameWidth: frameAspect >= 1
        ? width * 0.94 : height * 0.94 * frameAspect
    readonly property real frameHeight: frameAspect >= 1
        ? width * 0.94 / frameAspect : height * 0.94
    /// Badge size as a percentage of the icon size (macOS: 15 of 48 pt).
    property int badgePercent: 31
    readonly property real badgeSize: Math.round(width * badgePercent / 100)

    TaskManager.ScreencastingRequest {
        id: screencast
        uuid: tile.streamActive ? tile.windowId : ""
    }

    Rectangle {
        id: frame
        anchors.centerIn: parent
        width: tile.frameWidth
        height: tile.frameHeight
        radius: Math.max(2, width * 0.04)
        color: Kirigami.Theme.backgroundColor
        clip: true

        PipeWire.PipeWireSourceItem {
            id: stream
            anchors.fill: parent
            nodeId: tile.streamActive ? screencast.nodeId : 0
            allowDmaBuf: true
            smooth: true
            // Must stay visible while streaming: a hidden item renders no frame,
            // so it would never become ready. The placeholder below covers it until then.
            visible: tile.streamActive
            // Render into a GPU-mipmapped offscreen texture sized for max zoom so
            // high-DPI window text does not alias or shimmer while magnifying.
            layer.enabled: tile.streamActive && stream.ready
            layer.smooth: true
            layer.mipmap: true
            layer.textureSize: Qt.size(
                Math.max(128, Math.min(512, Math.round(frame.width * tile.maxZoomFactor * Screen.devicePixelRatio * 2))),
                Math.max(128, Math.min(512, Math.round(frame.height * tile.maxZoomFactor * Screen.devicePixelRatio * 2)))
            )
            Accessible.ignored: true
        }

        // Subtle GPU pre-filter + mipmap pyramid over the live stream to soften
        // crisp 1 px text strokes and eliminate shimmering during magnification.
        MultiEffect {
            id: softStream
            anchors.fill: stream
            source: stream
            visible: tile.streamActive && stream.ready
            blurEnabled: true
            blur: 0.14
            blurMax: 8
            autoPaddingEnabled: false
            layer.enabled: visible
            layer.smooth: true
            layer.mipmap: true
            Accessible.ignored: true
        }

        // Until the stream delivers its first frame (or when stream-capped/hidden).
        Rectangle {
            anchors.fill: parent
            color: Kirigami.Theme.backgroundColor
            visible: !tile.streamActive || !stream.ready
        }
        Image {
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) * 0.6
            height: width
            source: tile.badgeIcon.length > 0 ? "image://icon/" + tile.badgeIcon : ""
            sourceSize: Qt.size(Math.ceil(64 * Screen.devicePixelRatio), Math.ceil(64 * Screen.devicePixelRatio))
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            visible: !tile.streamActive || !stream.ready
        }
    }

    // Soft edge so light windows stay distinct on light glass.
    Rectangle {
        anchors.fill: frame
        radius: frame.radius
        color: "transparent"
        border.width: 1
        border.color: Qt.rgba(0, 0, 0, 0.18)
    }

    // Application badge: overlaps the thumbnail's corner and hangs below it,
    // kept inside the icon box.
    Item {
        id: badgeSlot
        width: tile.badgeSize
        height: tile.badgeSize
        x: Math.round(Math.min(tile.width - width, frame.x + frame.width - width * 0.7))
        y: Math.round(Math.min(tile.height - height, frame.y + frame.height - height * 0.55))
        visible: tile.badgeIcon.length > 0

        Image {
            anchors.fill: parent
            source: tile.badgeIcon.length > 0 ? "image://icon/" + tile.badgeIcon : ""
            sourceSize: Qt.size(Math.ceil(64 * Screen.devicePixelRatio), Math.ceil(64 * Screen.devicePixelRatio))
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            Accessible.ignored: true
        }
    }
}
