// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Window
import org.kde.layershell as LayerShell

// Stand-in for the Plasma desktop, so that blur and transparency have
// something behind them.
Window {
    visible: true
    color: "black"
    LayerShell.Window.layer: LayerShell.Window.LayerBackground
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop | LayerShell.Window.AnchorBottom | LayerShell.Window.AnchorLeft | LayerShell.Window.AnchorRight
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone

    Image {
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        source: "file:///usr/share/wallpapers/Next/contents/images/5120x2880.png"
    }
}
