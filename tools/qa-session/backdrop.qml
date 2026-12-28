// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Window
import org.kde.layershell as LayerShell

// Stand-in for the Plasma desktop, so that blur and transparency have
// something behind them. Its argument is the file URL of an image, or a colour.
Window {
    id: root

    readonly property string backdrop: Qt.application.arguments[Qt.application.arguments.length - 1]
    property bool shown: false

    visible: true
    color: "black"
    LayerShell.Window.layer: LayerShell.Window.LayerBackground
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    Component.onCompleted: {
        if (image.status === Image.Error) {
            Qt.exit(1);
        } else if (image.status === Image.Null) {
            try {
                color = Qt.color(backdrop);
            } catch (error) {
                console.error(error);
                Qt.exit(1);
            }
        }
    }
    // server.py waits for this line.
    onFrameSwapped: {
        if (!shown) {
            shown = true;
            console.info("backdrop shown");
        }
    }

    Image {
        id: image

        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        source: root.backdrop.startsWith("file:") ? root.backdrop : ""
    }
}
