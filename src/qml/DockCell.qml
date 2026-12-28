// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * A slot of the dock: an icon and, at the screen edge, the strip of its
 * indicator dots. Zoom magnifies it away from that edge.
 */
Item {
    id: cell

    property int iconSize: 48
    /// Icon size the pictures are loaded for; the same, but for a resize.
    property int loadSize: iconSize
    property real maxZoomFactor: 1.6
    /// Magnification as drawn.
    property real currentScale: 1.0
    /// Shift along the dock as drawn.
    property real primaryTranslate: 0

    /// How far a running animation lifts the icon away from the screen edge at
    /// most, at rest scale. Constant while the animation runs.
    property real animationReach: 0
    /// The same as drawn right now, and how far each side of the icon is out.
    property real drawnReach: 0
    property real drawnSwell: 0

    /// Size to load icons at: sharp at the highest zoom. Past double size in
    /// half steps, so that pulling the zoom does not reload every icon at every
    /// step.
    readonly property int iconPixels: Math.ceil(loadSize
        * (maxZoomFactor <= 2 ? maxZoomFactor : Math.ceil(maxZoomFactor * 2) / 2))

    // Always reserved (max dot size + spacing), so the icon stays in place when
    // dots appear or disappear.
    readonly property int _indicatorSpace: 4 + Kirigami.Units.smallSpacing

    // The indicator space under a magnified icon grows to double its size at
    // most, so that the icons of a stronger zoom stay close to the panel.
    readonly property real maxIndicatorScale: 2

    /// Extent of the cell magnified by @p scale, away from the screen edge.
    function secondaryExtent(scale) {
        return iconSize * scale + _indicatorSpace * Math.min(scale, maxIndicatorScale)
    }

    // The bindings on _pastDouble and on what follows from it run in every
    // frame of the zoom, so only for a dock that zooms that far.
    readonly property real _pastDouble: maxZoomFactor <= 2 ? 0 : Math.max(0, currentScale - 2)
    /// Keeps indicator dots within the indicator space.
    readonly property real indicatorScale: _pastDouble > 0 ? maxIndicatorScale / currentScale : 1

    /// Icon opacity at the current zoom. Past double size neighbours overlap
    /// widely and would show through a translucent icon.
    function opaqueWhenLarge(opacity) {
        return opacity + (1 - opacity) * Math.min(1, _pastDouble)
    }

    // The fixed point of the zoom: the side at the screen edge, or as far
    // inside as limits the indicator space.
    readonly property real _originInset: _pastDouble <= 0 ? 0 : _originInsetAt(currentScale)
    readonly property real _originX: _originXAt(_originInset)
    readonly property real _originY: _originYAt(_originInset)
    function _originInsetAt(scale) {
        return scale <= maxIndicatorScale ? 0
            : _indicatorSpace * (1 - (maxIndicatorScale - 1) / (scale - 1))
    }
    function _originXAt(inset) {
        return DockView.edge === 2 ? inset       // Left: grow right
            : DockView.edge === 3 ? width - inset // Right: grow left
            : width / 2
    }
    function _originYAt(inset) {
        return DockView.edge === 0 ? inset        // Top: grow down
            : DockView.edge === 1 ? height - inset // Bottom: grow up
            : height / 2
    }

    /// Point (@p x, @p y) of @p item in this cell at rest size, with the cell
    /// drawn at @p scale and @p shift farther along the dock than it is now.
    function pointAt(item, x, y, scale, shift) {
        const point = parent.mapFromItem(item, x, y)
        const along = primaryTranslate + shift
        const inset = _originInsetAt(scale)
        const originX = _originXAt(inset)
        const originY = _originYAt(inset)
        return Qt.point((point.x - cell.x - (DockView.isVertical ? 0 : along) - originX) / scale + originX,
                        (point.y - cell.y - (DockView.isVertical ? along : 0) - originY) / scale + originY)
    }

    /// IconShadowLayer under all icons of the dock; null while they cast none.
    property IconShadowLayer shadowLayer: null
    /// The icon (a DockIcon) and how solid it is as drawn.
    property Item shadowedIcon: null
    property real shadowOpacity: 1
    /// Shift of the icon within the cell, its own scale and angle (degrees).
    property real iconShiftX: 0
    property real iconShiftY: 0
    property real iconSwell: 1
    property real iconAngle: 0

    Loader {
        parent: cell.shadowLayer
        active: cell.shadowLayer !== null && cell.shadowedIcon !== null
        sourceComponent: IconShadow {
            lighting: cell.shadowLayer
            icon: Qt.vector4d(cell.x + cell.shadowedIcon.x + cell.shadowedIcon.width / 2 + cell.iconShiftX,
                              cell.y + cell.shadowedIcon.y + cell.shadowedIcon.height / 2 + cell.iconShiftY,
                              cell.shadowedIcon.width * cell.iconSwell, cell.iconAngle * Math.PI / 180)
            origin: Qt.point(cell.x + cell._originX, cell.y + cell._originY)
            vertical: DockView.isVertical
            zoom: cell.currentScale
            shift: cell.primaryTranslate
            source: cell.shadowedIcon.source
            pixels: cell.shadowedIcon.pixels
            iconOpacity: cell.shadowOpacity
        }
    }

    width: DockView.isVertical ? iconSize + _indicatorSpace : iconSize
    height: DockView.isVertical ? iconSize : iconSize + _indicatorSpace

    // Transforms apply in list order: the shift is not itself scaled.
    transform: [
        Scale {
            origin.x: cell._originX
            origin.y: cell._originY
            xScale: cell.currentScale
            yScale: cell.currentScale
        },
        Translate {
            x: DockView.isVertical ? 0 : cell.primaryTranslate
            y: DockView.isVertical ? cell.primaryTranslate : 0
        }
    ]
}
