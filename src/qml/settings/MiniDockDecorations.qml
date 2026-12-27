// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

// The dock's own decorations around one MiniDock icon, scaled to the
// miniature. Place it at the icon's zoomed bounds (`iconX`, `iconY`); a page
// that draws its own copy of an icon (MiniDock.hiddenIconIndex) puts one above
// that copy.
DecorationLayer {
    id: decorations

    required property Item miniDock
    property real zoomScale: 1.0
    /// "active", "inactive", "minimized" or "launcher" (no windows).
    property string windowState: "launcher"
    property int windowCount: 1
    property real iconX: 0
    property real iconY: 0

    look: miniDock.look
    edge: miniDock.edge
    iconSize: miniDock.iconSize
    iconScale: miniDock.iconScale
    spacing: miniDock.iconSpacing
    maxZoom: miniDock.maxZoomFactor
    // The miniature has only the panel's padding between the icon and the
    // edge, whatever the zoom: the indicators in it keep their size. Nothing
    // that decides the arrangement follows the zoom.
    indicatorSpace: Kirigami.Units.largeSpacing
    indicatorScale: 1 / zoomScale
    borderReach: miniDock.borderReach
    pitch: iconSize + spacing - 1
    windows: windowState === "launcher" ? 0 : windowCount
    active: windowState === "active"
    minimized: windowState === "minimized"

    // Kept readable on any panel; a miniature has no room for faint dots.
    dotInk: minimized ? miniDock._minimizedDotColor : miniDock._dotColor
    dotOpacity: 1
    minimumDot: 2 / miniDock.unit
    dotRoom: Math.max(1, iconSize + spacing - Kirigami.Units.smallSpacing)
    // On a mostly clear panel the wallpaper decides the contrast: a faint halo
    // in the opposite tone, thin enough for the dot itself to stay dominant.
    // A calling app's dots glow instead.
    dotHalo: attention ? Qt.alpha(Kirigami.Theme.negativeTextColor, 0.35)
        : !miniDock._clearPanel ? "transparent"
        : miniDock._luminance(dotInk) > 0.179 ? "#59000000" : "#40ffffff"

    width: iconSize + (vertical ? indicatorSpace : 0)
    height: iconSize + (vertical ? 0 : indicatorSpace)
    transformOrigin: Item.TopLeft
    detail: Math.max(1, miniDock.unit * miniDock.maxZoomFactor)
    scale: miniDock.unit * zoomScale
    x: iconX - cellX * scale
    y: iconY - cellY * scale
}
