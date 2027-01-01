// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Window
import org.kde.kirigami as Kirigami
import org.kde.pipewire as PipeWire
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0

/**
 * What a dock does for the minimized windows among its items: it tells how
 * many fit, and takes their pictures. Exists while the setting is on.
 */
Item {
    id: tiles

    /// Items the dock has room for.
    property int capacity: 0
    /// Largest size of an icon.
    property real iconSize: 0
    /// Items must not move now.
    property bool held: false

    readonly property var _state: [DockView.shown, capacity, Math.ceil(iconSize * Screen.devicePixelRatio),
                                   Kirigami.Units.longDuration * 2, held]

    function _report() {
        const [shown, ...state] = _state
        if (shown) {
            DockModel.minimizedWindows.setDock(tiles, ...state)
        } else {
            DockModel.minimizedWindows.removeDock(tiles)
        }
    }

    on_StateChanged: _report()
    Component.onCompleted: _report()
    Component.onDestruction: DockModel.minimizedWindows.removeDock(tiles)

    // KWin renders a minimized window for as long as it is captured, so one
    // frame after minimizing does, and also for windows minimized long ago.
    // Nothing is captured otherwise.
    Loader {
        id: capture

        readonly property bool wanted: DockModel.minimizedWindows.captureDock === tiles
            && DockModel.minimizedWindows.captureWindow.length > 0
        readonly property int serial: DockModel.minimizedWindows.captureSerial

        active: wanted
        // Another picture needs another stream.
        onSerialChanged: {
            active = false
            active = Qt.binding(() => wanted)
        }
        sourceComponent: Item {
            id: shot

            function skip() {
                DockModel.minimizedWindows.skipPicture(capture.serial)
            }

            // It has to be rendered, but not seen.
            x: -100000

            TaskManager.ScreencastingRequest {
                id: request
                uuid: DockModel.minimizedWindows.captureWindow
            }

            PipeWire.PipeWireSourceItem {
                id: stream

                // The texture below has this size, whatever a window asks for.
                readonly property real _scale: Math.min(0.5, 2048 / Math.max(1, streamSize.width, streamSize.height))

                // In the window's proportions, or it is letterboxed.
                width: Math.max(1, Math.ceil(streamSize.width * _scale))
                height: Math.max(1, Math.ceil(streamSize.height * _scale))
                nodeId: request.nodeId
                allowDmaBuf: DockView.importsDmaBufs
                onReadyChanged: if (ready) half.scheduleUpdate()
            }

            // Halved first, then mipmapped: small text would turn into noise.
            ShaderEffectSource {
                id: half

                width: stream.width
                height: stream.height
                sourceItem: stream
                live: false
                mipmap: true
                smooth: true
                textureSize: Qt.size(width, height)
                onScheduledUpdateCompleted: {
                    // It also draws once without being asked.
                    if (!stream.ready) return
                    const from = stream.streamSize
                    const scale = Math.min(1, DockModel.minimizedWindows.pictureSize / Math.max(1, from.width, from.height))
                    const size = Qt.size(Math.max(1, Math.round(from.width * scale)), Math.max(1, Math.round(from.height * scale)))
                    // The capture may have moved on to another picture by then.
                    const serial = capture.serial
                    if (!DockView.grabItemImage(half, image => DockModel.minimizedWindows.setPicture(serial, image), size)) shot.skip()
                }
            }

            // A window that cannot be captured keeps its icon.
            Timer {
                interval: 2000
                running: true
                onTriggered: shot.skip()
            }
        }
    }
}
