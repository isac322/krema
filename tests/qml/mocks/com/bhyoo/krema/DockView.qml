// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockView (production: per-engine context property).
pragma Singleton
import QtQuick
import krema.test

QtObject {
    // 0=Top, 1=Bottom, 2=Left, 3=Right
    property int edge: 1
    // Production shrinks the icons of a dock that is too long; 0: it fits.
    property int fittedIconSize: 0
    readonly property int wantedIconSize: DockSettings.iconSize
    readonly property int iconSize: fittedIconSize || wantedIconSize
    readonly property real maxZoomFactor: DockSettings.maxZoomFactor
    readonly property bool isVertical: edge === 2 || edge === 3
    property int backgroundStyleType: 0
    property bool glassLight: false
    // KWin or Krema draws Liquid Glass or Acrylic below the surface.
    property bool materialBelow: false
    property color backgroundColor: "#99000000"
    property color borderColor: "#80ffffff"
    property int floatingPadding: 8
    property real displayedEdgeDistance: 0
    property int shadowOverflow: 0
    property int iconCacheVersion: 0
    property real displayScale: 1
    // Compositor pointer focus (DockView::pointerInside).
    property bool pointerInside: false
    // False while the dock is about to hide (DockView::shown).
    property bool shown: true
    // Never mapped here: the drag ghost stays on the dock surface.
    readonly property Item dragLayer: null
    property bool importsDmaBufs: true
    signal dragLayerPainted()
    function showDragLayer() {}
    function hideDragLayer() {}

    property rect fillRect
    property real fillRadius: 0
    function setFillRect(rect, radius) { fillRect = rect; fillRadius = radius }
    function beginFloatingPaddingTransition() {}
    function releaseFloatingPaddingEnvelope() {}

    // With more slots than this, 0 for any number, iconSizeFor() is 32.
    property int fittingSlots: 0
    property int fitLength: 800
    function iconSizeFor(slots, spacing, dividers, endPadding) { return fittingSlots > 0 && slots > fittingSlots ? 32 : iconSize }
    function rowCapacity(spacing, dividers, endPadding) {
        return Math.floor((fitLength - dividers.reduce((sum, percent) => sum + 1 + 2 * Math.round(iconSize * percent / 100), 0))
                          / (iconSize + spacing))
    }
    property var row: null
    function setRow(slots, spacing, dividers, endPadding) { row = { slots: slots, spacing: spacing, dividers: dividers, endPadding: endPadding } }
    function readDrag() { return null }
    function grabItemImage(item, callback, size) { return item.grabToImage(result => callback(result.image), size ?? Qt.size(-1, -1)) }

    // Production DockView::zoomLayout (krema::computeDockZoom), not a copy.
    function zoomLayout(count, restStart, iconSize, spacing, boundary, boundaryGap,
                        restBackgroundStart, restBackgroundEnd, maxZoomFactor, style, spread, shape, points,
                        active, cursor, minEdge, maxEdge, endBoundary = -1, endGap = 0) {
        return ZoomLayoutEngine.zoomLayout(count, restStart, iconSize, spacing, boundary,
                                           boundaryGap, restBackgroundStart, restBackgroundEnd,
                                           maxZoomFactor, style, spread, shape, points, active, cursor,
                                           minEdge, maxEdge, endBoundary, endGap)
    }

    function surfaceHeight(iconSize, padding, maxZoomFactor, tooltipReserve, floatingPadding) {
        return ZoomLayoutEngine.surfaceHeight(iconSize, padding, maxZoomFactor, tooltipReserve, floatingPadding)
    }

    function animationOverflowHeight() {
        return surfaceHeight(DockSettings.iconSize, 8, DockSettings.maxZoomFactor, 0, 0)
            - DockSettings.iconSize - 16
    }

    // Restores every property listed in _resettable to its declared value.
    readonly property var _resettable: ["edge", "fittedIconSize", "fittingSlots", "fitLength", "backgroundStyleType", "glassLight", "materialBelow", "backgroundColor", "borderColor", "floatingPadding", "displayedEdgeDistance", "shadowOverflow", "iconCacheVersion", "displayScale", "fillRect", "fillRadius", "pointerInside", "shown"]
    property var _defaults: ({})
    Component.onCompleted: {
        for (const k of _resettable) _defaults[k] = this[k]
    }
    function reset() {
        for (const k of _resettable) this[k] = _defaults[k]
    }
}
