// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0
import "externaldrop.js" as ExternalDrop

/**
 * Main dock container.
 *
 * The root item fills the layer-shell surface. The visible dock panel
 * is a centered rounded rectangle that hugs its content.
 * The panel slides in/out based on DockVisibility.dockVisible.
 */
Item {
    id: root
    anchors.fill: parent

    Accessible.role: Accessible.ToolBar
    Accessible.name: i18n("Krema Dock")
    Accessible.description: i18n("Press Menu for application actions or Shift+F10 for dock settings and actions.")

    readonly property var dockView: DockView
    readonly property bool isVertical: dockView.isVertical
    readonly property int dockEdge: dockView.edge
    readonly property var dockVisibility: DockVisibility
    readonly property var previewController: PreviewController
    readonly property var dockStack: typeof DockStack !== "undefined" ? DockStack : null
    readonly property var dockDragOverlay: typeof DockDragOverlay !== "undefined" ? DockDragOverlay : null

    // C++ singletons: DockView, DockModel, DockActions, DockContextMenu, DockVisibility, DockSettings, PreviewController

    // The native surface keeps an allocation envelope while this displayed
    // distance moves. This keeps the old and new bar extents drawable on all
    // edges; setPanelRect/input handling remains immediate in the surface frame.
    property real targetEdgeDistance: root.dockView.floatingPadding
    property real displayedEdgeDistance: targetEdgeDistance
    onTargetEdgeDistanceChanged: {
        root.dockView.beginFloatingPaddingTransition()
        displayedEdgeDistance = targetEdgeDistance
    }
    Behavior on displayedEdgeDistance {
        enabled: dockPanel.animationsReady && Kirigami.Units.longDuration > 0
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
    }
    Binding {
        target: DockView
        property: "displayedEdgeDistance"
        value: root.displayedEdgeDistance
    }

    // Hovered item tracking (for custom tooltip and click targeting)
    property int hoveredIndex: -1
    // A separator is a real primary-axis slot, not an overlay in the normal
    // inter-icon gap. The boundary remains a model-free index so task and
    // keyboard indices are unchanged.
    // Repeater rows are DockItems: task rows [0, taskCount), then recently
    // closed apps, then the trailing section's rows (folders, minimized
    // windows, Trash).
    readonly property int taskCount: DockItems.taskCount
    readonly property int recentCount: DockItems.recentCount
    // Pinned apps | running unpinned and recent apps. Without the pinned
    // split, recents still get a separator after every task.
    // With recents mixed into the middle (unified mode) the pinned apps lead
    // the row, so the boundary is their count either way.
    readonly property int _pinnedRows: (DockItems.pinnedCount ?? -1) >= 0
        ? DockItems.pinnedCount : DockModel.pinnedTaskCount
    readonly property int taskZoneBoundary: DockSettings.separateLaunchers || (DockItems.pinnedCount ?? -1) >= 0
        ? (_pinnedRows > 0 && _pinnedRows < taskCount + recentCount ? _pinnedRows : -1)
        : (recentCount > 0 && taskCount > 0 ? taskCount : -1)
    readonly property real taskZoneSeparatorThickness: 1
    // Extra primary-axis space a separator slot adds to the normal icon gap.
    // Compact: the line gets one icon gap on each side. Spacious (macOS
    // proportions): a quarter of an icon on each side.
    readonly property real zoneSeparatorGap: DockSettings.spaciousSeparators
        ? Math.max(DockSettings.iconSpacing + taskZoneSeparatorThickness,
                   2 * Math.round(root.dockIconSize / 4) + taskZoneSeparatorThickness
                   - DockSettings.iconSpacing)
        : DockSettings.iconSpacing + taskZoneSeparatorThickness
    readonly property real taskZoneGap: taskZoneBoundary >= 0 ? zoneSeparatorGap : 0
    // The trailing section gets its own separator slot, like the task zones.
    readonly property int sectionBoundary: DockItems.sectionCount > 0 && taskCount + recentCount > 0
        ? taskCount + recentCount : -1
    readonly property real sectionGap: sectionBoundary >= 0 ? zoneSeparatorGap : 0
    // --- Too many items for the screen: every icon shrinks to fit (macOS),
    // magnification still reaching its full size. Measured without
    // transient gaps (drags, drops) so icons never resize mid-drag. ---
    // The largest dock stops 44 pt from the screen's ends (macOS); magnified
    // icons may then go past them.
    readonly property real _fitIconSize: {
        const configured = DockSettings.iconSize
        const length = root.dockView.screenLength ?? 0
        const n = dockRepeater.count
        if (!(length > 0) || n <= 0) return configured
        const spacing = DockSettings.iconSpacing
        const separators = (taskZoneBoundary >= 0 ? 1 : 0) + (sectionBoundary >= 0 ? 1 : 0)
        const separatorAt = (size) => DockSettings.spaciousSeparators
            ? Math.max(spacing + taskZoneSeparatorThickness,
                       2 * Math.round(size / 4) + taskZoneSeparatorThickness - spacing)
            : spacing + taskZoneSeparatorThickness
        // Panel = n icons + (n - 1) spacings + separators + its padding.
        // macOS keeps about 44 pt between a full Dock and the screen's ends.
        const fitAt = (size) => (length - 2 * 44 - 2 * Kirigami.Units.largeSpacing
                                 - separators * separatorAt(size) + spacing) / n - spacing
        // Separators scale with the icons: settle in two passes.
        const fit = fitAt(fitAt(configured))
        return Math.max(16, Math.min(configured, fit))
    }
    readonly property bool _iconsFitted: _fitIconSize < DockSettings.iconSize
    readonly property real dockIconSize: _fitIconSize
    // macOS magnification: an absolute magnified size, whatever the icon size.
    readonly property real effectiveMaxZoom: DockSettings.macMagnification
        ? Math.max(1, DockSettings.magnificationSize / dockIconSize) : DockSettings.maxZoomFactor
    // Resizing from a separator suspends magnification (macOS): the bump
    // collapses in about 50 ms on press, the tiles resize flat, and it grows
    // back in about 60 ms after release.
    property real _resizeZoomKeep: 1
    on_ResizingChanged: {
        resizeZoomAnimation.stop()
        resizeZoomAnimation.to = _resizing ? 0 : 1
        resizeZoomAnimation.duration = _resizing ? 50 : 60
        resizeZoomAnimation.start()
    }
    NumberAnimation {
        id: resizeZoomAnimation
        target: root
        property: "_resizeZoomKeep"
        easing.type: Easing.OutQuad
    }
    function _applyFittedIconSize() {
        if (_resizing) return
        if (typeof root.dockView.setFittedIconSize === "function")
            root.dockView.setFittedIconSize(_iconsFitted ? Math.ceil(_fitIconSize) : 0)
    }
    on_FitIconSizeChanged: _applyFittedIconSize()
    // Files dragged over the trailing section open a gap where they would
    // be added (macOS): _externalInsertPos is that entry position.
    property int _externalInsertPos: -1
    readonly property bool _externalDragActive: externalDropArea.containsDrag
    readonly property int _insertGapIndex: _externalInsertPos >= 0 ? taskCount + recentCount + _externalInsertPos : -1
    readonly property real _insertGapSize: _externalInsertPos >= 0 ? root.dockIconSize + DockSettings.iconSpacing : 0
    readonly property real totalZoneGap: taskZoneGap + sectionGap + _insertGapSize - (_dragCollapsed ? _dragPitch : 0)
    readonly property var zoneGaps: {
        let gaps = []
        if (taskZoneBoundary >= 0) gaps.push({ index: taskZoneBoundary, size: taskZoneGap })
        if (sectionBoundary >= 0) gaps.push({ index: sectionBoundary, size: sectionGap })
        // (At the very end the gap just widens the panel.)
        if (_insertGapIndex >= 0) gaps.push({ index: _insertGapIndex, size: _insertGapSize })
        return gaps
    }
    // Fixed separator space before dock row i.
    function restGapBefore(i) {
        return (taskZoneBoundary >= 0 && i >= taskZoneBoundary ? taskZoneGap : 0)
            + (sectionBoundary >= 0 && i >= sectionBoundary ? sectionGap : 0)
            + (_insertGapIndex >= 0 && i >= _insertGapIndex ? _insertGapSize : 0)
    }
    // A trailing-section row the user put there (folder or file): it can be
    // dragged to reorder, or off the dock to remove it.
    function isEntryIndex(i) {
        return DockItems.isSectionRow(i) && DockSections.isEntry(DockItems.sectionRow(i))
    }
    // Rows after the tasks (recent apps, trailing section) have their own
    // models and actions; task APIs never see their indices.
    // --- Resizing from a separator (macOS) ---
    // Hovering a separator shows a resize cursor; dragging away from the
    // screen edge grows the icons, towards it shrinks them.
    // The resize is live, as in macOS. DockView keeps the surface at the
    // largest size and defers saving until the drag ends, icons keep their
    // largest rendering (iconSourceSize) and size animations are paused, so a
    // step only re-lays out the dock.
    property bool _separatorHover: false
    property bool _resizing: false
    // Layout animations stay off from the press until the layout has settled
    // after release (the final size re-lays out a frame later), so icons land
    // in place instead of sliding. Meanwhile the zoom centre glides from the
    // separator to the pointer instead of jumping there.
    property bool _resizeAnimationHold: false
    property bool _zoomCursorGlide: false
    Timer {
        id: resizeSettleTimer
        interval: Kirigami.Units.longDuration
        onTriggered: {
            root._resizeAnimationHold = false
            root._zoomCursorGlide = false
        }
    }
    // With resizing enabled the surface is always sized for the largest icons:
    // resizing the surface under the pointer (on press or on hover) races the
    // pointer coordinates and flashes a wrong size. The extra area is
    // transparent and outside the input region; the exclusive zone still
    // follows the real icon size.
    readonly property int _resizeEnvelope: DockSettings.resizeFromSeparators ? _resizeMaxSize : 0
    on_ResizeEnvelopeChanged: root.dockView.setIconResizeEnvelope(_resizeEnvelope)
    // icon size = pointer distance from the screen edge + this offset, so the
    // dock's outer edge follows the pointer 1:1, like dragging a window edge.
    property real _resizeOffset: 0
    property int _resizePendingSize: 0
    // Hover zoom stays as it was when the separator was pressed: full strength,
    // with its centre at the same icon-size-relative distance from the
    // grabbed separator, so magnified neighbours neither snap to rest nor
    // drift while the dock grows or shrinks around them.
    property int _resizeBoundary: -1
    property real _resizeCursorOffset: 0
    property int _resizeStartSize: 0
    function _resizeZoomCursor() {
        let item = dockRepeater.itemAt(root._resizeBoundary)
        if (!item) return dockPanel.zoomCursor
        let scale = root._resizeStartSize > 0 ? root.dockIconSize / root._resizeStartSize : 1
        // Rest slots and the zoom cursor share dockPanel's frame.
        return root._primaryRestSlotStart(item) + root._resizeCursorOffset * scale
    }
    readonly property int _resizeMinSize: 24
    readonly property int _resizeMaxSize: 96
    // Keep iconSourceSize strictly constant during a live resize (even under
    // macMagnification where effectiveMaxZoom varies inversely with dockIconSize)
    // so dragging never re-rasterizes any dock icon.
    readonly property real _resizeMaxIconPixelSize: DockSettings.macMagnification
        ? Math.max(_resizeMaxSize, DockSettings.magnificationSize)
        : Math.ceil(_resizeMaxSize * DockSettings.maxZoomFactor)
    readonly property real iconSourceSize: _resizing
        ? _resizeMaxIconPixelSize
        : Math.ceil(root.dockIconSize * root.effectiveMaxZoom)

    // True when (x, y) in root coordinates is over a visible separator slot.
    function separatorAt(x, y) {
        return separatorBoundaryAt(x, y) >= 0
    }

    // Boundary (first item after the separator) under (x, y), or -1.
    function separatorBoundaryAt(x, y) {
        for (let i = 0; i < zoneSeparators.count; ++i) {
            let separator = zoneSeparators.itemAt(i)
            if (!separator || !separator.visible) continue
            let cx = dockPanel.x + separator.x + separator.width / 2
            let cy = dockPanel.y + separator.y + separator.height / 2
            // The whole visible gap between the neighbouring icons grabs the
            // separator (it slides with them as they magnify), so a press
            // just beside the line resizes instead of dragging an icon.
            let halfSlot = Math.max(4, (root.zoneSeparatorGap + DockSettings.iconSpacing) / 2)
            let halfSpan = root.dockIconSize / 2 + DockSettings.iconSpacing
            let primary = root.isVertical ? Math.abs(y - cy) : Math.abs(x - cx)
            let secondary = root.isVertical ? Math.abs(x - cx) : Math.abs(y - cy)
            if (primary <= halfSlot && secondary <= halfSpan) return separator.boundary
        }
        return -1
    }

    // Pointer distance from the screen edge the dock sits on. The surface is
    // anchored to that edge, so unlike window coordinates this does not jump
    // when the surface is resized under a held button.
    function _edgeDistance(x, y) {
        switch (root.dockEdge) {
        case 0: return y                  // Top
        case 2: return x                  // Left
        case 3: return root.width - x     // Right
        default: return root.height - y   // Bottom
        }
    }

    function _beginResize(x, y) {
        root._resizing = true
        root._dragWasActive = true  // the release is not a click
        // Nothing is hovered while resizing: no name tooltip, no click target.
        root.hoveredIndex = -1
        root.hoveredName = ""
        resizeSettleTimer.stop()
        root._resizeAnimationHold = true
        root._zoomCursorGlide = false
        root._resizeOffset = root.dockIconSize - root._edgeDistance(x, y)
        root._resizePendingSize = root.dockIconSize
        root._resizeStartSize = root.dockIconSize
        root._resizeBoundary = root.separatorBoundaryAt(x, y)
        let anchorItem = dockRepeater.itemAt(root._resizeBoundary)
        root._resizeCursorOffset = anchorItem
            ? dockPanel.zoomCursor - root._primaryRestSlotStart(anchorItem) : 0
        root.dockView.beginIconResize(root._resizeMaxSize)
        root.dockVisibility.setDragActive(true)  // keep the dock shown
        tooltipItem.show = false
        tooltipTimer.stop()
    }

    function _updateResize(x, y) {
        let size = Math.round((root._edgeDistance(x, y) + root._resizeOffset) / 2) * 2
        root._resizePendingSize = Math.max(root._resizeMinSize, Math.min(root._resizeMaxSize, size))
        // Coalesce: apply at most once per event-loop pass (one relayout per frame).
        Qt.callLater(root._applyResize)
    }

    function _applyResize() {
        if (root._resizing && root._resizePendingSize !== DockSettings.iconSize)
            DockSettings.iconSize = root._resizePendingSize
    }

    function _endResize(x, y) {
        root._applyResize()
        // Hand the zoom centre over at the separator, then let it glide.
        dockPanel.zoomCursor = root._resizeZoomCursor()
        root._zoomCursorGlide = true
        root._resizing = false
        root._applyFittedIconSize()
        root.scheduleDelegateGeometryRefresh()
        resizeSettleTimer.restart()
        root.dockView.endIconResize()
        root.dockVisibility.setDragActive(false)
        // Re-sync hover and zoom with where the pointer actually is now; above
        // the dock this releases the zoom instead of magnifying stale icons.
        root._pointerRootX = x
        root._pointerRootY = y
        root.trackPointer(x, y)
        root._separatorHover = DockSettings.resizeFromSeparators && root.separatorAt(x, y)
    }

    function isSectionIndex(i) {
        return i >= 0 && i < dockRepeater.count && (DockItems.isRecentRow(i) || DockItems.isSectionRow(i))
    }
    function isRecentIndex(i) {
        return DockItems.isRecentRow(i)
    }
    function isTaskPinnedIndex(i) {
        return DockItems.isTaskRow(i) && DockModel.isPinned(DockItems.taskRow(i))
    }
    function activateNonTask(i) {
        if (DockItems.isRecentRow(i)) {
            DockRecents.activate(DockItems.recentRow(i))
            return
        }
        let row = DockItems.sectionRow(i)
        let item = dockRepeater.itemAt(i)
        if (DockSections.kind(row) === 1 && item) {
            // A folder opens its stack (Fan/Grid/List) above its tile.
            tooltipItem.show = false
            let tile = stackTileGeometry(item)
            root.dockStack.toggle(row, DockSections.folderContents(row), item.displayName,
                              item.model.SectionFolderView ?? 0, tile.x, tile.y, tile.extent)
            return
        }
        DockSections.activate(row)
    }
    // Centre (global) and on-screen size of a tile's icon, magnified or not.
    function stackTileGeometry(item) {
        let icon = item.iconVisual
        let a = icon.mapToGlobal(0, 0)
        let b = icon.mapToGlobal(icon.width, icon.height)
        return { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, extent: Math.max(b.x - a.x, b.y - a.y) }
    }
    // While a stack is open its arrow (and a closing fan) follow the tile as
    // the dock magnifies; checked per frame, only while open.
    FrameAnimation {
        running: root.dockStack !== null && root.dockStack.visible && root.dockStack.sectionRow >= 0
        onTriggered: {
            let item = dockRepeater.itemAt(DockItems.taskCount + DockItems.recentCount + root.dockStack.sectionRow)
            if (!item) return
            let tile = root.stackTileGeometry(item)
            root.dockStack.updateTile(tile.x, tile.y, tile.extent)
        }
    }
    function showNonTaskMenu(i) {
        if (DockItems.isRecentRow(i)) {
            let row = DockItems.recentRow(i)
            DockContextMenu.showEntries(DockRecents.menuEntries(row), DockRecents, row)
        } else if (DockItems.isSectionRow(i)) {
            let row = DockItems.sectionRow(i)
            DockContextMenu.showEntries(DockSections.menuEntries(row), DockSections, row)
        }
    }
    property string hoveredName: ""

    // Keyboard navigation state
    property bool keyboardNavigating: false

    focus: true

    // Dock movement and model relayout can emit several geometry changes.
    // Debounce them until the stable slots settle; hover zoom transforms do
    // not participate in this refresh.
    function scheduleDelegateGeometryRefresh() {
        if (_resizing) return
        if (delegateGeometryRefreshTimer)
            delegateGeometryRefreshTimer.restart()
    }

    // Rows removed/moved/reset under a resting pointer leave hoveredIndex on
    // a shifted or missing row with no motion to re-hit-test it. Once the
    // layout has settled (delegateGeometryRefreshTimer), re-run the hit test
    // from the last real pointer sample in root coordinates: the dock
    // re-centres, so the panel-local zoom anchor no longer marks the spot
    // under the pointer. A pending request survives the context menu hold and
    // runs after the menu closes.
    property bool _hoverRehitPending: false
    // Menu closed with the pointer on the dock, reconciliation not yet run:
    // hover stays held (see _hoverHeld) so geometry callbacks, row inserts
    // and timers cannot act on a row that shifted under the pointer.
    property bool _hoverReconciling: false
    // Last real pointer position in root (dock window) coordinates, the
    // space trackPointer() takes. Not updated while hover is held.
    property real _pointerRootX: -1
    property real _pointerRootY: -1
    function scheduleHoverRehit() {
        if (hoveredIndex < 0) return
        _hoverRehitPending = true
        scheduleDelegateGeometryRefresh()
    }
    function _runHoverRehit() {
        if (!_hoverRehitPending || _menuHeld || _resizing) return
        let resuming = _hoverReconciling
        _hoverRehitPending = false
        // Release the hold in the same block as the hit test it lets run.
        _hoverReconciling = false
        if (!_pointerOnDock || keyboardNavigating || (hoveredIndex < 0 && !resuming))
            return
        let before = hoveredIndex
        trackPointer(_pointerRootX, _pointerRootY)
        if (hoveredIndex < 0 || hoveredIndex !== before) return
        // Same index, different row: the hit test only renames on a change.
        hoveredName = dockRepeater.itemAt(hoveredIndex)?.displayName ?? ""
        // A changed index restarted the pipeline in onHoveredIndexChanged;
        // an unchanged one resumes it here, once.
        if (resuming && hoveredIndex < dockRepeater.count)
            tooltipTimer.restart()
    }
    // Deferred from the menu close; waits for a pending layout refresh,
    // which runs the reconcile itself.
    function _reconcileAfterHold() {
        if (!_hoverReconciling || _menuHeld || delegateGeometryRefreshTimer.running) return
        _runHoverRehit()
    }
    // Real pointer input during the reconcile window: reconcile at it now.
    function _reconcileAt(x, y) {
        _pointerRootX = x
        _pointerRootY = y
        _hoverRehitPending = true
        _runHoverRehit()
    }

    Timer {
        id: delegateGeometryRefreshTimer
        interval: 50
        onTriggered: {
            for (let i = 0; i < dockRepeater.count; ++i) {
                let item = dockRepeater.itemAt(i)
                if (item)
                    item.publishDelegateGeometry()
            }
            root._runHoverRehit()
        }
    }

    Connections {
        target: DockVisibility
        function onDockVisibleChanged() {
            root.scheduleDelegateGeometryRefresh()
        }
    }

    onXChanged: scheduleDelegateGeometryRefresh()
    onYChanged: scheduleDelegateGeometryRefresh()
    onWidthChanged: scheduleDelegateGeometryRefresh()
    onHeightChanged: scheduleDelegateGeometryRefresh()
    Component.onCompleted: {
        _applyFittedIconSize()
        scheduleDelegateGeometryRefresh()
        root.dockView.setIconResizeEnvelope(_resizeEnvelope)
    }

    function announceLaunch(name) {
        Accessible.announce(i18n("Starting %1", name), Accessible.Assertive)
    }

    function startKeyboardNavigation() {
        _previewTransferActive = false
        keyboardNavigating = true
        _hoverReconciling = false
        // Suppress tooltip and preview auto-triggers during keyboard nav
        tooltipTimer.stop()
        tooltipItem.show = false
        if (dockRepeater.count > 0) {
            if (hoveredIndex < 0)
                hoveredIndex = 0
            // Set zoom position to the focused item's center
            let item = dockRepeater.itemAt(hoveredIndex)
            if (item) {
                dockPanel.mouseX = item.itemCenterX
                dockPanel.mouseY = dockRow.y + item.height / 2
                _zoomActive = true
            }
        }
        root.forceActiveFocus()
    }

    // Retry forceActiveFocus when the window becomes active from compositor.
    // Layer-shell keyboard interactivity is async (Wayland round-trip),
    // so forceActiveFocus() may fail if called before the window is active.
    Connections {
        target: root.Window.window
        function onXChanged() { root.scheduleDelegateGeometryRefresh() }
        function onYChanged() { root.scheduleDelegateGeometryRefresh() }
        function onWidthChanged() { root.scheduleDelegateGeometryRefresh() }
        function onHeightChanged() { root.scheduleDelegateGeometryRefresh() }
        function onScreenChanged() { root.scheduleDelegateGeometryRefresh() }
        function onVisibleChanged() { root.scheduleDelegateGeometryRefresh() }
        function onActiveChanged() {
            if (root.Window.window && root.Window.window.active
                    && (root.keyboardNavigating || root._dragActive) && !root.activeFocus) {
                root.forceActiveFocus()
            }
        }
    }

    // restoreFocus=false when a task was just activated: that activation
    // already moves focus, returning it would override the user's choice.
    function endKeyboardNavigation(restoreFocus = true) {
        keyboardNavigating = false
        hoveredIndex = -1
        hoveredName = ""
        _zoomActive = false
        dockPanel.mouseX = -1
        dockPanel.mouseY = -1
        root.dockVisibility.setKeyboardActive(false, restoreFocus)
    }

    // Pointer motion anywhere on screen ends keyboard navigation. Motion over
    // the dock is also seen by dockMouseArea.onPositionChanged; motion over
    // other windows reaches the dock only through KWin.
    Connections {
        target: DockVisibility
        function onPointerMovedDuringKeyboardNavigation() {
            if (!root.keyboardNavigating)
                return
            root.previewController.endPreviewKeyboardNav()
            root.endKeyboardNavigation()
        }
    }

    function navigateItem(delta) {
        keyboardNavigating = true
        _hoverReconciling = false
        let count = dockRepeater.count
        if (count === 0) return

        if (hoveredIndex < 0) {
            hoveredIndex = delta > 0 ? 0 : count - 1
        } else {
            hoveredIndex = Math.max(0, Math.min(count - 1, hoveredIndex + delta))
        }
        hoveredName = dockRepeater.itemAt(hoveredIndex)?.displayName ?? ""

        // Reuse zoom logic: move the zoom cursor to the focused item's rest center
        let item = dockRepeater.itemAt(hoveredIndex)
        if (item) {
            dockPanel.mouseX = item.itemCenterX
            dockPanel.mouseY = dockRow.y + item.height / 2
            _zoomActive = true

            // Announce to screen reader
            let msg = item.displayName
            if (item.accessibleDescription)
                msg += ", " + item.accessibleDescription
            msg += ", " + i18n("%1 of %2", hoveredIndex + 1, count)
            Accessible.announce(msg, Accessible.Polite)
        }
    }

    // Announce preview thumbnail navigation (called after C++ state changes)
    function announcePreviewThumbnail() {
        let title = root.previewController.focusedThumbnailTitle()
        if (!title) return
        let msg = title
        if (root.previewController.focusedThumbnailIsActive())
            msg += ", " + i18n("Active")
        if (root.previewController.focusedThumbnailIsMinimized())
            msg += ", " + i18n("Minimized")
        msg += ", " + i18n("%1 of %2",
            root.previewController.focusedThumbnailIndex + 1,
            root.previewController.previewThumbnailCount())
        Accessible.announce(msg, Accessible.Polite)
    }

    Keys.onPressed: function(event) {
        // Escape cancels an internal reorder drag (the dock grabs keyboard
        // interactivity while dragging, see DockVisibility.setDragActive)
        if (_dragActive && event.key === Qt.Key_Escape) {
            cancelDrag()
            event.accepted = true
            return
        }

        if (!keyboardNavigating) return

        // Preview keyboard mode: route keys to PreviewController
        if (root.previewController.previewKeyboardActive) {
            // Thumbnail navigation follows dock axis (Left/Right for horizontal, Up/Down for vertical)
            let thumbPrev = root.isVertical ? Qt.Key_Up : Qt.Key_Left
            let thumbNext = root.isVertical ? Qt.Key_Down : Qt.Key_Right
            // Return to dock: key toward the dock edge
            let backKey = root.isVertical
                ? (root.dockEdge === 2 ? Qt.Key_Left : Qt.Key_Right)
                : (root.dockEdge === 0 ? Qt.Key_Up : Qt.Key_Down)

            switch (event.key) {
            case thumbPrev:
                root.previewController.navigatePreviewThumbnail(-1)
                announcePreviewThumbnail()
                event.accepted = true
                break
            case thumbNext:
                root.previewController.navigatePreviewThumbnail(1)
                announcePreviewThumbnail()
                event.accepted = true
                break
            case Qt.Key_Return:
            case Qt.Key_Enter:
                root.previewController.activatePreviewThumbnail()
                endKeyboardNavigation(false)
                event.accepted = true
                break
            case Qt.Key_Delete:
                root.previewController.closePreviewThumbnail()
                announcePreviewThumbnail()
                event.accepted = true
                break
            case Qt.Key_Escape:
            case backKey:
                // Return to dock navigation (keep preview visible)
                root.previewController.endPreviewKeyboardNav()
                event.accepted = true
                break
            }
            return
        }

        // Normal dock navigation — keys depend on orientation
        let navPrev = root.isVertical ? Qt.Key_Up : Qt.Key_Left
        let navNext = root.isVertical ? Qt.Key_Down : Qt.Key_Right
        // Preview open key: perpendicular to dock axis, away from edge
        let previewKey = root.isVertical
            ? (root.dockEdge === 2 ? Qt.Key_Right : Qt.Key_Left)   // Left→Right, Right→Left
            : (root.dockEdge === 0 ? Qt.Key_Down : Qt.Key_Up)      // Top→Down, Bottom→Up (was Key_Down for bottom)

        switch (event.key) {
        case navPrev:
            navigateItem(-1)
            event.accepted = true
            break
        case navNext:
            navigateItem(1)
            event.accepted = true
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
        case Qt.Key_Space:
            if (isSectionIndex(hoveredIndex)) {
                activateNonTask(hoveredIndex)
                endKeyboardNavigation(false)
            } else if (DockItems.isTaskRow(hoveredIndex)) {
                DockActions.activate(DockItems.taskRow(hoveredIndex))
                endKeyboardNavigation(false)
            }
            event.accepted = true
            break
        case Qt.Key_Escape:
            // If preview is visible, hide it first
            if (root.previewController.visible) {
                root.previewController.hidePreview()
            }
            endKeyboardNavigation()
            event.accepted = true
            break
        case previewKey:
            // Open preview for the focused item (if it has windows); not for
            // a held hover that still awaits its post-menu reconcile.
            if (DockItems.isTaskRow(hoveredIndex) && !_hoverHeld) {
                let tIdx = DockItems.taskRow(hoveredIndex)
                let idx = DockModel.tasksModel.index(tIdx, 0)
                let isWindow = DockModel.tasksModel.data(
                    idx, TaskManager.AbstractTasksModel.IsWindow)
                if (isWindow) {
                    let item = dockRepeater.itemAt(hoveredIndex)
                    if (item) {
                        showPreviewForItem(tIdx, item)
                        root.previewController.startPreviewKeyboardNav()
                        announcePreviewThumbnail()
                    }
                }
            }
            event.accepted = true
            break
        case Qt.Key_Menu:
            if (isSectionIndex(hoveredIndex)) {
                showNonTaskMenu(hoveredIndex)
            } else if (DockItems.isTaskRow(hoveredIndex) && !(event.modifiers & Qt.ShiftModifier)) {
                DockContextMenu.showForTask(DockItems.taskRow(hoveredIndex))
            } else {
                DockContextMenu.showForDock()
            }
            event.accepted = true
            break
        case Qt.Key_F10:
            if (event.modifiers & Qt.ShiftModifier) {
                DockContextMenu.showForDock()
                event.accepted = true
            }
            break
        }
    }

    // Hysteresis flag: once zoom activates (mouse on an icon), it stays active
    // until the mouse leaves the panel zone entirely. This prevents rapid zoom
    // on/off flickering when moving between icons through tiny gaps.
    property bool _zoomActive: false

    // Hover hold while the context menu is open. Its popup grab makes
    // QtWayland send the dock a fake leave (the compositor keeps pointer
    // focus) and no enter when it closes, so dock pointer events must not
    // change hover/zoom until the menu closes and the real focus is checked.
    // Null-safe: the context property goes away first when a dock shell is torn down.
    readonly property bool _menuHeld: DockContextMenu?.open ?? false
    // Also held until the post-menu reconciliation runs (_hoverReconciling).
    readonly property bool _hoverHeld: _menuHeld || _hoverReconciling
    // Pointer on the dock as the dock tracks it. Replaces
    // dockMouseArea.containsMouse, which stays false after the fake leave.
    property bool _pointerOnDock: false

    // --- Internal drag state ---
    property bool _dragActive: false
    property int _dragSourceIndex: -1
    property int _dragTargetIndex: -1
    property real _dragCurrentX: 0
    property real _dragCurrentY: 0
    property real _dragStartX: 0
    property real _dragStartY: 0
    property bool _dragPending: false      // press-hold started but not yet moved enough
    property bool _dragWasActive: false     // was drag active during this press cycle (suppress click)
    // The drag is away from the dock: releasing removes a pinned app, recent
    // app, or a folder/file (macOS), so the ghost says "Remove".
    property bool _dragOff: false
    readonly property bool _dragRemovable: _dragActive && (isEntryIndex(_dragSourceIndex)
        || isRecentIndex(_dragSourceIndex)
        || isTaskPinnedIndex(_dragSourceIndex))
    // Off the dock: past its bar's inner edge, or beyond its ends.
    function _pointerOffDock(px, py) {
        const margin = root.dockIconSize * 0.25
        switch (root.dockEdge) {
        case 0: return py > dockPanel.y + dockPanel.height + margin || px < dockPanel.x - margin || px > dockPanel.x + dockPanel.width + margin
        case 2: return px > dockPanel.x + dockPanel.width + margin || py < dockPanel.y - margin || py > dockPanel.y + dockPanel.height + margin
        case 3: return px < dockPanel.x - margin || py < dockPanel.y - margin || py > dockPanel.y + dockPanel.height + margin
        default: return py < dockPanel.y - margin || px < dockPanel.x - margin || px > dockPanel.x + dockPanel.width + margin
        }
    }
    // "Remove" arms by distance alone (macOS: the pointer about 2.7 tile
    // heights beyond the dock, no delay); released before that, the icon
    // flies back. A little hysteresis keeps it from flickering at the line.
    property bool _dragRemoveArmed: false
    function _dragDistanceFromDock(px, py) {
        switch (root.dockEdge) {
        case 0: return py - (dockPanel.y + dockPanel.height)
        case 2: return px - (dockPanel.x + dockPanel.width)
        case 3: return dockPanel.x - px
        default: return dockPanel.y - py
        }
    }
    function _updateRemoveArmed() {
        if (!_dragActive || !_dragOff) {
            _dragRemoveArmed = false
            return
        }
        const distance = _dragDistanceFromDock(_dragCurrentX, _dragCurrentY)
        const threshold = DockSettings.iconSize * (_dragRemoveArmed ? 2.4 : 2.75)
        _dragRemoveArmed = distance >= threshold
    }
    on_DragRemoveArmedChanged: _syncDragOverlay()
    // Released away from the dock: removed, in a puff of smoke.
    function _removeDragged(px, py) {
        if (isEntryIndex(_dragSourceIndex)) {
            DockSections.removeEntry(DockItems.sectionRow(_dragSourceIndex))
        } else if (isRecentIndex(_dragSourceIndex)) {
            let url = DockRecents.launcherUrl(DockItems.recentRow(_dragSourceIndex))
            if (url.toString().length > 0)
                DockRecents.forget(url)
            else
                return
        } else if (_dragRemovable) {
            DockActions.removeLauncher(DockItems.taskRow(_dragSourceIndex))
        } else {
            return
        }
        if (_overlayDrag)
            _dragPoofed = true
        else
            poof.play(px, py)
    }
    // macOS starts a drag after about 5 pt of movement.
    readonly property real _dragThreshold: 5

    // Armed on press, as in macOS: moving past the threshold starts the drag.
    Timer {
        id: dragHoldTimer
        interval: 0
        onTriggered: {
            let item = dockRepeater.itemAt(root.hoveredIndex)
            if (root.hoveredIndex >= 0 && (!item || !item.stackOpen)
                    && (DockItems.isTaskRow(root.hoveredIndex) || root.isRecentIndex(root.hoveredIndex) || root.isEntryIndex(root.hoveredIndex))) {
                root._dragPending = true
                root._dragSourceIndex = root.hoveredIndex
            }
        }
    }

    // --- Live reorder (macOS): the dragged icon follows the pointer while
    // the others slide apart, opening a gap where it would land (as for files
    // dragged in from elsewhere). The gap is the source's own slot, shifted. ---
    // Pointer offset from the dragged icon's centre, kept while it follows.
    property real _dragGrabX: 0
    property real _dragGrabY: 0
    // The icon gliding into its gap after release (or back on cancel).
    property bool _dragLanding: false
    readonly property real _dragPitch: root.dockIconSize + DockSettings.iconSpacing
    function _dragShift(i) {
        const s = _dragSourceIndex, t = _dragTargetIndex
        if (!(_dragActive || _dragLanding) || s < 0 || i === s) return 0
        // Off the dock the gap closes (macOS): later items move up.
        if (_dragCollapsed) return i > s ? -_dragPitch : 0
        if (t < 0) return 0
        if (s < t && i > s && i <= t) return -_dragPitch
        if (t < s && i >= t && i < s) return _dragPitch
        return 0
    }
    // The slot row i is shown in while dragging (the source is at the gap),
    // so magnification follows the shown order.
    function _dragSlot(i) {
        const s = _dragSourceIndex, t = _dragTargetIndex
        if (!(_dragActive || _dragLanding) || s < 0 || t < 0 || _dragCollapsed) return i
        if (i === s) return t
        if (s < t && i > s && i <= t) return i - 1
        if (t < s && i >= t && i < s) return i + 1
        return i
    }
    // Off the dock for a moment, the gap closes; back on, it reopens.
    property bool _dragCollapsed: false
    Timer {
        id: dragCollapseTimer
        interval: 200
        onTriggered: root._dragCollapsed = root._dragActive && root._dragOff
    }
    on_DragOffChanged: {
        _syncDragOverlay()
        if (_dragOff && _dragActive) {
            dragCollapseTimer.restart()
        } else {
            dragCollapseTimer.stop()
            _dragCollapsed = false
        }
    }
    // The dragged icon's size and centre track live magnified dock geometry
    // during landing so hover magnification remains unlocked while dropping.
    property real _dragFollowGhostSize: root.dockIconSize
    property int _dragLandTarget: -1
    property int _dragOverlayHoldSlot: -1
    property real _dragLandStartX: 0
    property real _dragLandStartY: 0
    property real _dragLandStartSize: root.dockIconSize
    property real _dragLandT: 1
    function _slotGoal(slotIndex) {
        if (slotIndex < 0)
            return { x: _dragLandStartX, y: _dragLandStartY, size: _dragLandStartSize }
        let item = dockRepeater.itemAt(slotIndex)
        if (!item)
            return { x: _dragLandStartX, y: _dragLandStartY, size: _dragLandStartSize }
        const size = root.isVertical ? item.height : item.width
        const scale = dockPanel.zoomLayout.scales?.[slotIndex] ?? 1
        const zoomOffset = dockPanel.zoomLayout.offsets?.[slotIndex] ?? 0
        const primaryCentre = _restSlotStart(slotIndex) + size / 2 + zoomOffset
        const iconSpan = _secondarySpan(item, scale)
        const iconDistFromEdge = (item._indicatorSpace + root.dockIconSize / 2) * scale
        const secCenterInPanel = (root.dockEdge === 1 || root.dockEdge === 3)
            ? (iconSpan.far - iconDistFromEdge)
            : (iconSpan.near + iconDistFromEdge)
        return {
            x: root.isVertical ? dockPanel.x + secCenterInPanel : dockPanel.x + primaryCentre,
            y: root.isVertical ? dockPanel.y + primaryCentre : dockPanel.y + secCenterInPanel,
            size: root.dockIconSize * scale
        }
    }
    readonly property var _dragLandGoal: _dragLanding ? _slotGoal(_dragLandTarget)
        : { x: _dragLandStartX, y: _dragLandStartY, size: _dragLandStartSize }
    readonly property var _dragOverlayHoldGoal: _dragOverlayHoldSlot >= 0 ? _slotGoal(_dragOverlayHoldSlot)
        : { x: _dragLandStartX, y: _dragLandStartY, size: _dragLandStartSize }
    readonly property real _dragGhostSize: _dragOverlayHoldSlot >= 0
        ? _dragOverlayHoldGoal.size
        : (_dragLanding
            ? _dragLandStartSize + (_dragLandGoal.size - _dragLandStartSize) * _dragLandT
            : _dragFollowGhostSize)
    on_DragGhostSizeChanged: if (_overlayDrag && (_dragActive || _dragLanding || _dragOverlayHoldSlot >= 0)) root.dockDragOverlay.setIconSize(_dragGhostSize)
    // Rest slot start of row i ignoring the drag's shifts (dockPanel coordinates).
    function _restSlotStart(i) {
        let item = dockRepeater.itemAt(i)
        if (!item) return 0
        return (root.isVertical ? dockRow.y + item.y : dockRow.x + item.x) + restGapBefore(i)
    }
    // Centre of the dragged icon (its ghost) in root coordinates.
    readonly property real _dragIconX: _dragOverlayHoldSlot >= 0
        ? _dragOverlayHoldGoal.x
        : (_dragLanding
            ? _dragLandStartX + (_dragLandGoal.x - _dragLandStartX) * _dragLandT
            : _dragCurrentX - _dragGrabX)
    readonly property real _dragIconY: _dragOverlayHoldSlot >= 0
        ? _dragOverlayHoldGoal.y
        : (_dragLanding
            ? _dragLandStartY + (_dragLandGoal.y - _dragLandStartY) * _dragLandT
            : _dragCurrentY - _dragGrabY)
    // The dragged icon is drawn over the whole screen (DragOverlayController);
    // without it (tests), inside the dock.
    readonly property bool _overlayDrag: root.dockDragOverlay !== null
    property bool _dragPoofed: false
    on_DragIconXChanged: _syncDragOverlay()
    on_DragIconYChanged: _syncDragOverlay()
    function _syncDragOverlay() {
        if (!_overlayDrag || !(_dragActive || _dragLanding || _dragOverlayHoldSlot >= 0)) return
        root.dockDragOverlay.moveTo(_dragIconX, _dragIconY)
        root.dockDragOverlay.removing = _dragRemoveArmed && _dragRemovable
    }
    function _beginDragOverlay() {
        if (!_overlayDrag) return
        overlayCloseTimer.stop()
        _dragOverlayHoldSlot = -1
        let item = dockRepeater.itemAt(_dragSourceIndex)
        if (!item) return
        let stack = item.showsFolderStack ? (item.model.SectionStackIcons || []) : []
        let name = isSectionIndex(_dragSourceIndex) ? (item.model.SectionIcon || "")
                                                    : DockModel.iconName(DockItems.taskRow(_dragSourceIndex))
        root.dockDragOverlay.begin(name, stack, _dragGhostSize)
        _syncDragOverlay()
    }
    // Keep the overlay mapped for one frame after committing so DockView
    // paints the item in its new slot before the overlay disappears.
    Timer {
        id: overlayCloseTimer
        interval: 16
        onTriggered: {
            root._dragOverlayHoldSlot = -1
            if (!root._dragActive && !root._dragLanding && root._overlayDrag)
                root.dockDragOverlay.end(false)
        }
    }
    // Glide the ghost to row `index`'s slot, then run `done`.
    property var _dragLandingDone: null
    function _landAt(index, done) {
        let item = dockRepeater.itemAt(index)
        if (!item) { done(); return }
        _dragLandStartX = _dragCurrentX - _dragGrabX
        _dragLandStartY = _dragCurrentY - _dragGrabY
        _dragLandStartSize = _dragFollowGhostSize
        _dragLandT = 0
        _dragLandTarget = index
        landingAnimation.duration = index === _dragSourceIndex && _dragTargetIndex === _dragSourceIndex ? 340 : 290
        _dragLandingDone = done
        _dragLanding = true
        landingAnimation.restart()
    }
    // macOS: about 290 ms into the gap, 340 ms flying back, ease-in-out.
    NumberAnimation {
        id: landingAnimation
        target: root
        property: "_dragLandT"
        from: 0
        to: 1
        duration: 290
        easing.type: Easing.InOutCubic
        onFinished: {
            let done = root._dragLandingDone
            root._dragLandingDone = null
            if (done) done()
        }
    }
    // Layout animations off while a finished drag is applied to the model, so
    // icons already shown in their new places stay put.
    property bool _dragCommitHold: false
    Timer {
        id: dragCommitHoldTimer
        interval: Kirigami.Units.longDuration
        onTriggered: root._dragCommitHold = false
    }
    function _endDrag(holdOverlay = false) {
        // Read before it is reset: a removal ends in a puff of smoke.
        const poofed = _dragPoofed
        const holdSlot = (holdOverlay && _overlayDrag && !poofed)
            ? (_dragTargetIndex >= 0 ? _dragTargetIndex : _dragSourceIndex)
            : -1
        _dragPoofed = false
        _dragCommitHold = true
        dragCommitHoldTimer.restart()
        _dragLanding = false
        _dragLandTarget = -1
        _dragLandT = 1
        _dragLandingDone = null
        _dragOff = false
        _dragCollapsed = false
        _dragRemoveArmed = false
        _dragActive = false
        _dragPending = false
        _dragSourceIndex = -1
        _dragTargetIndex = -1
        _dragOverlayHoldSlot = holdSlot
        if (_overlayDrag) {
            if (holdSlot >= 0) {
                _syncDragOverlay()
                root.dockDragOverlay.setIconSize(_dragGhostSize)
                overlayCloseTimer.restart()
            } else {
                overlayCloseTimer.stop()
                root.dockDragOverlay.end(poofed)
            }
        }
        root.dockVisibility.setDragActive(false)
    }
    // Apply the reorder (the gap's position) BEFORE clearing drag state so
    // the moved item replaces the hidden slot without snapping back first.
    function _commitDrag() {
        const s = _dragSourceIndex, t = _dragTargetIndex
        let entry = isEntryIndex(s)
        let recent = isRecentIndex(s)
        let name = dockRepeater.itemAt(s) ? dockRepeater.itemAt(s).displayName : ""
        _dragCommitHold = true
        dragCommitHoldTimer.restart()
        if (s >= 0 && t >= 0 && s !== t) {
            if (entry) {
                DockSections.moveEntry(DockItems.sectionRow(s), DockItems.sectionRow(t))
            } else if (recent) {
                if (!DockSettings.separateLaunchers ? DockItems.isTaskRow(t) : isTaskPinnedIndex(t)) {
                    let url = DockRecents.launcherUrl(DockItems.recentRow(s))
                    let tTask = DockItems.taskRow(t)
                    if (url.toString().length > 0 && DockActions.pinUrlAt(url, tTask >= 0 ? tTask : t)) {
                        DockRecents.forget(url)
                        Accessible.announce(i18n("Kept %1 in the dock", name), Accessible.Polite)
                    }
                }
            } else {
                let sTask = DockItems.taskRow(s)
                let tTask = DockItems.taskRow(t)
                if (sTask >= 0 && tTask >= 0) {
                    if (DockSettings.separateLaunchers && !DockModel.isPinned(sTask) && DockModel.isPinned(tTask)) {
                        // A running app dropped among the pinned apps is kept in the dock.
                        if (DockActions.pinTaskAt(sTask, tTask))
                            Accessible.announce(i18n("Kept %1 in the dock", name), Accessible.Polite)
                    } else if (DockActions.moveTask(sTask, tTask)) {
                        Accessible.announce(i18n("Moved %1 to position %2", name, tTask + 1), Accessible.Polite)
                    }
                }
            }
        }
        _endDrag(true)
    }

    // Cancel an active internal drag without reordering (Escape). The button is
    // still held: _dragWasActive stays set so the eventual release is not a click.
    function cancelDrag() {
        if (root._dragActive && !root._dragLanding && root._dragSourceIndex >= 0) {
            // The gap returns to the icon's own slot and the icon glides back.
            root._dragOff = false
            root._dragCollapsed = false
            root._dragTargetIndex = root._dragSourceIndex
            root._landAt(root._dragSourceIndex, function() { root._endDrag(true) })
            return
        }
        root._endDrag(false)
        root._dragCommitHold = false
    }
    // Return an item's unscaled rest-slot start in dockPanel coordinates.
    // The primary axis includes the allocated separator slot; the secondary
    // axis intentionally remains the Flow coordinate.
    function _primaryRestSlotStart(item) {
        return root.isVertical
            ? dockRow.y + item.y + item.restOffset
            : dockRow.x + item.x + item.restOffset
    }


    // Compute the target index where the dragged item would be inserted.
    // Compares mouse primary position with each eligible icon's center.
    function computeDropIndex(globalMousePos) {
        const vertical = root.isVertical
        const panelRel = globalMousePos - (vertical ? dockPanel.y : dockPanel.x)
        const itemExtent = (item) => vertical ? item.height : item.width

        // A folder or file moves among the other folders and files.
        const sectionSource = root.isEntryIndex(root._dragSourceIndex)
        const first = sectionSource ? root.taskCount + root.recentCount : 0
        const last = sectionSource ? first + DockSections.entryCount() : root.taskCount + root.recentCount
        const separate = !sectionSource && DockSettings.separateLaunchers
        const sourcePinned = separate && isTaskPinnedIndex(root._dragSourceIndex)

        // When recent apps are shown, items in the middle section (running
        // unpinned + recently closed apps) do not dodge each other on hover:
        // dragging them stays at _dragSourceIndex unless crossing left of the
        // zone separator into the pinned/task zone.
        if (!sectionSource && !sourcePinned && DockSettings.showRecentApps) {
            const leftLimit = root.taskZoneBoundary
            if (leftLimit <= 0)
                return root._dragSourceIndex
            let lastLeft = dockRepeater.itemAt(leftLimit - 1)
            let firstRight = dockRepeater.itemAt(leftLimit)
            if (lastLeft && firstRight) {
                let sepMid = (_restSlotStart(leftLimit - 1) + itemExtent(lastLeft) + _restSlotStart(leftLimit)) / 2
                let currentlyPinned = root._dragTargetIndex >= 0 && root._dragTargetIndex < leftLimit
                let threshold = currentlyPinned ? sepMid + root._dragPitch * 0.6 : sepMid
                if (panelRel > threshold)
                    return root._dragSourceIndex
            }
            let pinnedItems = []
            for (let i = 0; i < leftLimit; i++) {
                let item = dockRepeater.itemAt(i)
                if (!item) continue
                if (separate && !isTaskPinnedIndex(i)) continue
                pinnedItems.push({ idx: i, cx: _restSlotStart(i) + itemExtent(item) / 2 + (dockPanel.zoomLayout.offsets?.[i] ?? 0) })
            }
            if (pinnedItems.length === 0) return root._dragSourceIndex
            let bestIdx = pinnedItems[0].idx
            let bestDist = Math.abs(panelRel - pinnedItems[0].cx)
            for (let j = 1; j < pinnedItems.length; j++) {
                let d = Math.abs(panelRel - pinnedItems[j].cx)
                if (d < bestDist) { bestDist = d; bestIdx = pinnedItems[j].idx }
            }
            return bestIdx
        }

        let items = []
        for (let i = first; i < last; i++) {
            let item = dockRepeater.itemAt(i)
            if (!item) continue
            if (!sectionSource && !DockItems.isTaskRow(i)) continue
            if (separate && sourcePinned && !isTaskPinnedIndex(i)) continue
            items.push({ idx: i, cx: _restSlotStart(i) + itemExtent(item) / 2 + (dockPanel.zoomLayout.offsets?.[i] ?? 0) })
        }
        if (items.length === 0) return -1
        let bestIdx = items[0].idx
        let bestDist = Math.abs(panelRel - items[0].cx)
        for (let j = 1; j < items.length; j++) {
            let d = Math.abs(panelRel - items[j].cx)
            if (d < bestDist) { bestDist = d; bestIdx = items[j].idx }
        }
        return bestIdx
    }

    // An external drag at primary-axis position p (dockPanel coordinates):
    // { target: the row it would be dropped on (an app, a folder's middle,
    // the Trash) or -1, insert: the entry position where files would be
    // added to the trailing section, or -1 }. Hit tests use the rest layout
    // without the insertion gap, so opening the gap does not move the target.
    function externalDropAt(p, files, current) {
        const vertical = root.isVertical
        // dockPanel grows centered while animatedContentWidth/Height eases;
        // subtract half the live animated gap so pRest stays frame-invariant.
        const animatedGap = Math.max(0,
            (vertical ? dockRow.animatedContentHeight - dockRow.implicitHeight
                      : dockRow.animatedContentWidth - dockRow.implicitWidth)
            - root.taskZoneGap - root.sectionGap)
        const pRest = p - animatedGap / 2
        const slot = (i) => {
            let item = dockRepeater.itemAt(i)
            if (!item) return null
            let start = _primaryRestSlotStart(item)
                - (_insertGapIndex >= 0 && i >= _insertGapIndex ? _insertGapSize : 0)
            return { start: start, size: vertical ? item.height : item.width }
        }
        for (let i = 0; i < dockRepeater.count; i++) {
            let s = slot(i)
            if (!s) continue
            if (DockItems.isTaskRow(i)) {
                if (pRest >= s.start && pRest <= s.start + s.size) return { target: i, insert: -1 }
                continue
            }
            if (!DockItems.isSectionRow(i)) continue
            let row = DockItems.sectionRow(i)
            if (!DockSections.acceptsDrop(row)) continue
            if (DockSections.isEntry(row) && files) {
                // Inner core drops files *into* the folder; outer edges and
                // spacing gaps open an insertion slot to pin into the 3rd section.
                let inset = Math.max(0, Math.min(s.size * 0.22, 12) + (i === current ? -4 : (root._externalInsertPos >= 0 ? 4 : 0)))
                if (pRest >= s.start + inset && pRest <= s.start + s.size - inset) return { target: i, insert: -1 }
            } else {
                // Non-entry drop targets (Trash) claim their full slot + spacing
                // so hovering Trash targets Trash and never dodges folders.
                let reach = DockSettings.iconSpacing * (i === current ? 1 : 0.5)
                if (pRest >= s.start - reach && pRest <= s.start + s.size + reach) return { target: i, insert: -1 }
            }
        }
        if (!files) return { target: -1, insert: -1 }
        // Beyond the apps: added only inside the 3rd-section file/folder zone,
        // strictly before minimized window previews and Trash.
        const first = root.taskCount + root.recentCount
        const entryCount = DockSections.entryCount()
        const margin = DockSettings.iconSpacing * 0.5
        const afterIndex = first + entryCount
        let afterSlot = afterIndex < dockRepeater.count ? slot(afterIndex) : null
        if (afterSlot && pRest >= afterSlot.start - margin) {
            return { target: -1, insert: -1 }
        }
        let lastApp = first > 0 ? slot(first - 1) : null
        if (lastApp && pRest <= lastApp.start + lastApp.size) {
            return { target: -1, insert: -1 }
        }
        let pos = 0
        for (let e = 0; e < entryCount; e++) {
            let s = slot(first + e)
            if (s && pRest > s.start + s.size / 2) pos = e + 1
        }
        return { target: -1, insert: pos }
    }
    // Local files and folders (not app launchers) can be added to the dock.
    function droppableFiles(urls) {
        return urls.filter(u => ExternalDrop.isLocalFile(u) && !DockModel.isDesktopFile(u))
    }

    function isDesktopFileUrl(url) {
        let str = url.toString()
        return str.endsWith(".desktop") || str.startsWith("applications:")
    }

    function _tryAutoPreview() {
        if (_hoverHeld) return
        if (!DockSettings.previewEnabled) return
        if (hoveredIndex < 0 || root.previewController.visible) return
        let tIdx = DockItems.taskRow(hoveredIndex)
        if (tIdx < 0) return
        let idx = DockModel.tasksModel.index(tIdx, 0)
        let isWindow = DockModel.tasksModel.data(
            idx, TaskManager.AbstractTasksModel.IsWindow)
        if (isWindow) {
            tooltipItem.show = false
            tooltipTimer.stop()
            let item = dockRepeater.itemAt(hoveredIndex)
            if (item) showPreviewForItem(tIdx, item)
        }
    }

    // Show the preview popup centred on the item's VISUAL (zoomed, pushed)
    // centre; mapToGlobal includes the item's transforms. The extent passed is
    // the base icon extent so the popup anchors symmetrically around the icon.
    function showPreviewForItem(index, item) {
        let centre = item.mapToGlobal(item.width / 2, item.height / 2)
        let ext = root.isVertical ? item.height : item.width
        let pos = (root.isVertical ? centre.y : centre.x) - ext / 2
        root.previewController.showPreview(index, pos, ext)
    }

    // Scaled extent of an item on the SECONDARY axis, in dockPanel coords.
    // dockPanel.mouseY is the secondary-axis cursor (y for horizontal docks,
    // x for vertical docks). Icons grow away from the screen edge — the Scale
    // transform origin pins the edge-facing side (DockItem.qml):
    // Bottom: bottom fixed, grows up; Top: top fixed, grows down;
    // Left: left fixed, grows right; Right: right fixed, grows left.
    // Returns {near, far} in ascending secondary-axis coordinates.
    function _secondarySpan(item, scale) {
        let restNear, extent
        if (root.isVertical) {
            restNear = dockRow.x + item.x
            extent = item.width
        } else {
            restNear = dockRow.y + item.y
            extent = item.height
        }
        // Edge 1 = Bottom, 3 = Right: far side pinned to the screen edge.
        let farPinned = root.dockEdge === 1 || root.dockEdge === 3
        if (farPinned) {
            let far = restNear + extent
            return { near: far - extent * scale, far: far }
        }
        return { near: restNear, far: restNear + extent * scale }
    }

    property bool _previewTransferActive: false

    // Keep the existing preview alive while crossing the transparent reserve.
    // This is separate from item hover: blank space must never activate a task.
    function _inPreviewTransfer(x, y) {
        if (!root.previewController.visible || keyboardNavigating || _dragPending || _dragActive
                || x < 0 || x >= width || y < 0 || y >= height)
            return false
        let owner = dockRepeater.itemAt(DockItems.dockRowForTask(root.previewController.parentIndex))
        if (!owner) return false
        let primary = root.isVertical ? y : x
        let center = (root.isVertical ? dockPanel.y : dockPanel.x)
            + owner.itemCenterX + owner.currentOffset
        let half = root.dockIconSize * owner.currentScale / 2 + DockSettings.iconSpacing / 2
        let popupStart = root.isVertical ? root.previewController.contentY : root.previewController.contentX
        let popupExtent = root.isVertical ? root.previewController.contentHeight : root.previewController.contentWidth
        if (primary < Math.min(center - half, popupStart)
                || primary > Math.max(center + half, popupStart + popupExtent))
            return false
        let secondary = root.isVertical ? x - dockPanel.x : y - dockPanel.y
        let restSpan = _secondarySpan(owner, 1)
        let panelExtent = root.isVertical ? dockPanel.width : dockPanel.height
        let overflow = root.dockView.animationOverflowHeight()
        // A diagonal approach can leave the shrinking primary slot before
        // the rough depth gate. Beyond the resting cell, retain the preview
        // on a real hit-test miss while leaving every actual item clickable.
        return root.dockEdge === 1 || root.dockEdge === 3
            ? secondary < restSpan.near && secondary >= -overflow
            : secondary > restSpan.far && secondary <= panelExtent + overflow
    }

    property bool _inTrackPointer: false

    // Map root coordinates onto primary (along dock) and secondary (depth)
    // coordinates for the shared hover/zoom hit test; -1 is outside its zone.
    function trackPointer(x, y) {
        // The context menu holds the zoom anchor (see _hoverHeld).
        if (_hoverHeld) return
        _inTrackPointer = true
        try {
            let anchorX = dockPanel.mouseX
            let anchorY = dockPanel.mouseY
            let zoomActive = _zoomActive
            let wasTransfer = _previewTransferActive
            _previewTransferActive = false
            let zoomExtension = root.dockIconSize * (root.effectiveMaxZoom - 1.0)

            if (root.isVertical) {
                // Vertical: primary = Y screen axis, secondary = X screen axis
                let panelNear = dockPanel.x
                let panelFar = dockPanel.x + dockPanel.width
                let inZone = (root.dockEdge === 2)
                    ? (x >= 0 && x <= panelFar + zoomExtension)           // Left
                    : (x >= panelNear - zoomExtension && x <= root.width) // Right
                if (inZone) {
                    dockPanel.mouseX = y - dockPanel.y   // primary = Y
                    let rawY = x - dockPanel.x           // secondary = X
                    dockPanel.mouseY = (root.dockEdge === 2)
                        ? Math.max(rawY, dockRow.x + 0.5)
                        : Math.min(rawY, dockRow.x + dockRow.width - 0.5)
                } else {
                    dockPanel.mouseX = -1
                    dockPanel.mouseY = -1
                }
            } else {
                // Horizontal: primary = X screen axis, secondary = Y screen axis
                let panelTop = dockPanel.y
                let panelBottom = dockPanel.y + dockPanel.height
                let inZone = (root.dockEdge === 0)
                    ? (y >= 0 && y <= panelBottom + zoomExtension)         // Top
                    : (y >= panelTop - zoomExtension && y <= root.height)  // Bottom
                if (inZone) {
                    dockPanel.mouseX = x - dockPanel.x
                    let rawY = y - dockPanel.y
                    dockPanel.mouseY = (root.dockEdge === 0)
                        ? Math.max(rawY, dockRow.y + 0.5)
                        : Math.min(rawY, dockRow.y + dockRow.height - 0.5)
                } else {
                    dockPanel.mouseX = -1
                    dockPanel.mouseY = -1
                }
            }
            updateHoveredItem()
            if (hoveredIndex < 0 && _inPreviewTransfer(x, y)) {
                _previewTransferActive = true
                dockPanel.mouseX = anchorX
                dockPanel.mouseY = anchorY
                _zoomActive = zoomActive
                root.previewController.cancelHide()
                return
            }
            if (wasTransfer)
                root.previewController.hidePreviewDelayed()
            if (root.previewController.visible && hoveredIndex === DockItems.dockRowForTask(root.previewController.parentIndex))
                root.previewController.cancelHide()
        } finally {
            _inTrackPointer = false
        }
    }

    function updateHoveredItem() {
        // Geometry/scale callbacks must not move the held hover. During a live
        // resize icons move under the pointer's press position, which must not
        // hover them (the resize re-syncs from the real pointer when it ends).
        if (_hoverHeld || _previewTransferActive || _resizing) return
        if (dockPanel.mouseX < 0) {
            hoveredIndex = -1
            hoveredName = ""
            _zoomActive = false
            return
        }
        // Hit-test only a pointer the dock has. After the pointer left for the
        // preview, onExited keeps mouseX/mouseY as the zoom anchor; icons that
        // move under that stale position (re-centring for a new task row) must
        // not re-hover an item, or its preview reopens with the pointer away.
        if (!_pointerOnDock)
            return

        // Rough secondary-axis check: outside the dockRow + zoom extension on
        // the side icons grow toward (away from the screen edge) → reset zoom.
        let maxExt = root.dockIconSize * (root.effectiveMaxZoom - 1.0)
        let rowNear, rowFar
        if (root.isVertical) {
            rowNear = dockRow.x
            rowFar = dockRow.x + dockRow.width
        } else {
            rowNear = dockRow.y
            rowFar = dockRow.y + dockRow.height
        }
        // Edge 1 = Bottom, 3 = Right: far side pinned; icons grow toward "near".
        // Edge 0 = Top, 2 = Left: near side pinned; icons grow toward "far".
        if (root.dockEdge === 0 || root.dockEdge === 2) {
            rowFar += maxExt
        } else {
            rowNear -= maxExt
        }
        if (dockPanel.mouseY < rowNear || dockPanel.mouseY > rowFar) {
            hoveredIndex = -1
            hoveredName = ""
            _zoomActive = false
            return
        }

        if (dockPanel.zoomStyle !== 1) {
            // Parabolic: the item whose VISIBLE slot contains the cursor on the
            // primary axis — rest centre + current offset, current scale — so
            // tooltip and click follow what is on screen, including while
            // zoomAmount eases in or out.
            let slot = -1
            let bestDist = Infinity
            for (let i = 0; i < dockRepeater.count; i++) {
                let it = dockRepeater.itemAt(i)
                if (!it) continue
                let dist = Math.abs(dockPanel.mouseX - (it.itemCenterX + it.currentOffset))
                let half = root.dockIconSize * it.currentScale / 2 + DockSettings.iconSpacing / 2
                if (dist <= half && dist < bestDist) { slot = i; bestDist = dist }
            }
            let slotItem = slot >= 0 ? dockRepeater.itemAt(slot) : null
            let hit = false
            if (slotItem) {
                // Secondary axis: scaled extent honours the edge-pinned Scale origin
                let span = _secondarySpan(slotItem, slotItem.currentScale)
                hit = dockPanel.mouseY >= span.near && dockPanel.mouseY <= span.far
            }
            if (hit) {
                _zoomActive = true  // Activate zoom; stays until mouse leaves panel
                if (hoveredIndex !== slot) {
                    hoveredIndex = slot
                    hoveredName = slotItem.displayName
                    tooltipTimer.restart()
                }
            } else {
                // _zoomActive kept, same hysteresis as in-place mode below.
                hoveredIndex = -1
                hoveredName = ""
            }
            return
        }

        // In-place mode: find the closest icon whose SCALED 2D bounds contain the mouse.
        // Uses Schmitt-trigger hysteresis: the currently-hovered icon has a wider
        // effective claim radius (exit threshold), so small mouse movements toward
        // a neighbor don't immediately switch the selection. This prevents
        // accidental clicks on the wrong icon when the hovered icon is largest.
        // Ref: Grossman & Balakrishnan (CHI 2005, Bubble Cursor), Amazon mega-menu.
        let bestIndex = -1
        let bestNormDist = Infinity
        // Hysteresis factor: 0.15 (light) – 0.35 (strong). Default 0.25.
        let hysteresisFactor = 0.25
        for (let i = 0; i < dockRepeater.count; i++) {
            let item = dockRepeater.itemAt(i)
            if (!item) continue

            // Primary axis: normalized distance (0 = center, 1 = edge of scaled
            // icon). Primary extent is item.width (horizontal) / item.height
            // (vertical); itemCenterX is already axis-aware.
            let dist = Math.abs(dockPanel.mouseX - item.itemCenterX)
            let scaledHalfWidth = ((root.isVertical ? item.height : item.width)
                                   * item.currentScale) / 2
            let normDist = dist / scaledHalfWidth

            // Hysteresis: currently-hovered icon uses wider exit threshold
            let maxNorm = (i === hoveredIndex) ? (1.0 + hysteresisFactor) : 1.0
            if (normDist >= maxNorm) continue

            // Secondary-axis check: scaled extent honours the edge-pinned
            // Scale origin (grows away from the screen edge)
            let span = _secondarySpan(item, item.currentScale)
            if (dockPanel.mouseY < span.near || dockPanel.mouseY > span.far) continue

            // Comparison: currently-hovered icon gets distance bonus (sticky)
            let effectiveDist = (i === hoveredIndex) ? normDist * (1.0 - hysteresisFactor) : normDist
            if (effectiveDist < bestNormDist) { bestIndex = i; bestNormDist = effectiveDist }
        }

        if (bestIndex >= 0) {
            _zoomActive = true  // Activate zoom; stays until mouse leaves panel
            if (hoveredIndex !== bestIndex) {
                hoveredIndex = bestIndex
                hoveredName = dockRepeater.itemAt(bestIndex).displayName
                tooltipTimer.restart()
            }
        } else {
            hoveredIndex = -1
            hoveredName = ""
            // _zoomActive intentionally NOT reset here for primary-axis gap hysteresis.
            // When mouse crosses tiny gaps between icons, zoom stays active to prevent
            // flickering. Zoom deactivates only when mouse leaves the depth zone
            // (rough check above) or the panel zone entirely (mouseX becomes -1).
        }
    }

    // Pointer left the dock: release zoom and hover unless the preview keeps
    // them (dock→preview transition), and end a drag as a drag-out.
    function _pointerLeft() {
        _previewTransferActive = false
        _pointerOnDock = false
        _hoverReconciling = false
        // Keep zoom state when preview is visible (dock→preview mouse transition)
        if (!root.previewController.visible) {
            dockPanel.mouseX = -1
            dockPanel.mouseY = -1
            _zoomActive = false
        }
        hoveredIndex = -1
        hoveredName = ""
        // Hide preview with delay (allows mouse to move to preview surface)
        root.previewController.hidePreviewDelayed()
        // Drag-out: if an active drag leaves the dock, unpin the launcher
        if (_dragActive) {
            // Dragged off the dock: removed only on release (macOS), which
            // the dock still receives while the button is held.
            _dragOff = true
        } else if (_dragPending) {
            _dragPending = false
            _dragSourceIndex = -1
            _dragTargetIndex = -1
            dragHoldTimer.stop()
        }
        // preview visible이면 dock hover 상태 유지 (입력 영역 축소 방지)
        if (!root.previewController.visible) {
            root.dockVisibility.setHovered(false)
        }
    }

    // Hold hover state while the context menu is open; on close, reconcile
    // with the compositor's pointer focus since Qt's hover is stale.
    Connections {
        target: DockContextMenu
        function onOpenChanged() {
            if (DockContextMenu.open) {
                root._hoverReconciling = false
                tooltipTimer.stop()
                tooltipItem.show = false
                return
            }
            if (root.keyboardNavigating) {
                // Keep the keyboard selection and its zoom. Only release the
                // pointer hover a mouse-opened preview was keeping: the menu
                // hid that preview while hover was held, so nothing else
                // releases it and the dock could never auto-hide again.
                if (!root.dockView.pointerInside) {
                    root._pointerOnDock = false
                    if (!root.previewController.visible)
                        root.dockVisibility.setHovered(false)
                }
                return
            }
            if (root.dockView.pointerInside) {
                // Next real motion arrives as enter + move and resumes tracking.
                // Until then, keep hover held and re-hit-test the last real
                // pointer sample (rows may have shifted under it while held)
                // before restarting the hover pipeline.
                root._pointerOnDock = true
                root._hoverRehitPending = true
                root._hoverReconciling = true
                Qt.callLater(root._reconcileAfterHold)
            } else {
                root._pointerLeft()
            }
        }
    }

    // After a popup grab Qt's hover is stale (it thinks the pointer is
    // outside), so a real compositor leave reaches no onExited; end hover here.
    Connections {
        target: DockView
        function onPointerInsideChanged() {
            if (!root.dockView.pointerInside && !root._menuHeld && root._pointerOnDock
                    && !dockMouseArea.containsMouse)
                root._pointerLeft()
        }
    }

    MouseArea {
        id: dockMouseArea
        Accessible.ignored: true
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
        cursorShape: root._separatorHover || root._resizing
            ? (root.isVertical ? Qt.SizeHorCursor : Qt.SizeVerCursor)
            : Qt.ArrowCursor

        // Track hover state for visibility controller. Ignored while the
        // context menu holds hover; real input ends a pending reconcile.
        onEntered: {
            if (root._menuHeld) return
            // A drag whose release never arrived ends here, removing nothing.
            if (root._dragActive && !(pressedButtons & Qt.LeftButton))
                root.cancelDrag()
            root._pointerOnDock = true
            root.dockVisibility.setHovered(true)
            if (root._hoverReconciling)
                root._reconcileAt(mouseX, mouseY)
        }
        onExited: {
            if (root._menuHeld) return
            root._pointerLeft()
        }

        // Start drag hold timer on left-button press.
        // The item under a resting pointer can change without any motion
        // event (an item appears, the centred dock re-lays out), leaving
        // hoveredIndex stale: resolve it from the press position first so the
        // press, drag and click target the item actually under the pointer.
        // Keyboard navigation keeps its focused item as the target.
        onPressed: function(mouse) {
            // Preserve drag suppression while any other button remains held.
            if (mouse.buttons === mouse.button)
                root._dragWasActive = false
            // MouseArea fills root: mouse.x/y are root coordinates.
            if (!root._menuHeld) {
                root._pointerRootX = mouse.x
                root._pointerRootY = mouse.y
            }
            if (root._hoverReconciling && !root._menuHeld)
                root._reconcileAt(mouse.x, mouse.y)
            else if (!root.keyboardNavigating || mouse.button === Qt.RightButton)
                root.trackPointer(mouse.x, mouse.y)
            if (mouse.button === Qt.LeftButton && root._separatorHover) {
                root._beginResize(mouse.x, mouse.y)
                return
            }
            if (mouse.button === Qt.LeftButton && root.hoveredIndex >= 0 && !root._dragLanding) {
                let item = dockRepeater.itemAt(root.hoveredIndex)
                if (item && item.stackOpen)
                    return
                root._dragStartX = mouse.x
                root._dragStartY = mouse.y
                dragHoldTimer.restart()
            }
        }

        // A lost grab (e.g. the compositor cancels the press) ends a resize or drag.
        onCanceled: {
            if (root._resizing)
                root._endResize(root._pointerRootX, root._pointerRootY)
            if (root._dragActive) {
                root.cancelDrag()
            } else if (root._dragPending) {
                root._dragPending = false
                root._dragSourceIndex = -1
                root._dragTargetIndex = -1
                dragHoldTimer.stop()
            }
        }

        onReleased: function(mouse) {
            dragHoldTimer.stop()

            if (root._resizing) {
                root._endResize(mouse.x, mouse.y)
                return
            }

            if (root._dragLanding) {
                // Still gliding (Escape): let it finish.
            } else if (root._dragActive) {
                if (root._dragOff || root._pointerOffDock(mouse.x, mouse.y)) {
                    if (root._dragRemovable && root._dragRemoveArmed) {
                        // Released away from the dock: removed in a puff of smoke.
                        root._removeDragged(root._dragIconX, root._dragIconY)
                        root._endDrag()
                    } else {
                        // Not removable (a running app), or "Remove" not
                        // shown yet: it flies back.
                        root.cancelDrag()
                    }
                } else {
                    // The icon glides into its gap, then the order changes.
                    root._landAt(root._dragTargetIndex, root._commitDrag)
                }
            } else {
                root._dragPending = false
            }
        }

        // Click handling: uses hoveredIndex from scaled hit testing
        // so clicks work correctly on zoomed icons
        onClicked: function(mouse) {
            // Suppress clicks for the entire held-button cycle after a drag.
            if (root._dragWasActive) return
            if (mouse.button === Qt.RightButton) {
                if (root.isSectionIndex(root.hoveredIndex)) {
                    root.showNonTaskMenu(root.hoveredIndex)
                    return
                }
                let tIdx = DockItems.taskRow(root.hoveredIndex)
                if (tIdx >= 0)
                    DockContextMenu.showForTask(tIdx)
                else
                    DockContextMenu.showForDock()
                return
            }
            if (root.hoveredIndex < 0) return
            if (root.isSectionIndex(root.hoveredIndex)) {
                if (mouse.button === Qt.LeftButton)
                    root.activateNonTask(root.hoveredIndex)
                return
            }
            let tIdx = DockItems.taskRow(root.hoveredIndex)
            if (tIdx < 0) return
            if (mouse.button === Qt.LeftButton) {
                let idx = DockModel.tasksModel.index(tIdx, 0)
                let isWindow = DockModel.tasksModel.data(
                    idx, TaskManager.AbstractTasksModel.IsWindow)
                let isGroup = DockModel.tasksModel.data(
                    idx, TaskManager.AbstractTasksModel.IsGroupParent)
                if (isWindow && isGroup && DockSettings.groupedWindowClickAction === 1) {
                    tooltipItem.show = false
                    tooltipTimer.stop()
                    let item = dockRepeater.itemAt(root.hoveredIndex)
                    if (item) root.showPreviewForItem(tIdx, item)
                } else if (isWindow && (isGroup
                           ? DockSettings.groupedWindowClickAction === 2
                           : DockSettings.singleWindowClickAction === 1)) {
                    DockActions.activateOrMinimize(tIdx)
                } else {
                    DockActions.activate(tIdx)
                }
            } else if (mouse.button === Qt.MiddleButton) {
                DockActions.newInstance(tIdx)
            }
        }

        // Mouse wheel: cycle through child windows of the hovered app
        onWheel: function(wheel) {
            if (root._hoverHeld) return
            let tIdx = DockItems.taskRow(root.hoveredIndex)
            if (tIdx < 0) return
            if (wheel.angleDelta.y > 0) {
                DockActions.cycleWindows(tIdx, false)
            } else if (wheel.angleDelta.y < 0) {
                DockActions.cycleWindows(tIdx, true)
            }
        }

        // Track mouse position for parabolic zoom + drag handling
        onPositionChanged: function(mouse) {
            if (root._menuHeld) return
            root._pointerOnDock = true
            root._pointerRootX = mouse.x
            root._pointerRootY = mouse.y

            // Mouse movement cancels keyboard navigation mode
            if (root.keyboardNavigating) {
                root.keyboardNavigating = false
                root.dockVisibility.setKeyboardActive(false)
            }

            if (root._resizing) {
                root._updateResize(mouse.x, mouse.y)
                return
            }

            // --- Drag handling ---
            if (root._dragPending && !root._dragActive) {
                let dx = mouse.x - root._dragStartX
                let dy = mouse.y - root._dragStartY
                if (Math.sqrt(dx * dx + dy * dy) > root._dragThreshold) {
                    let src = dockRepeater.itemAt(root._dragSourceIndex)
                    if (src) {
                        let c = src.iconVisual.mapToItem(root, src.iconVisual.width / 2, src.iconVisual.height / 2)
                        root._dragGrabX = root._dragStartX - c.x
                        root._dragGrabY = root._dragStartY - c.y
                        // It keeps the size it had when grabbed (macOS).
                        let corner = src.iconVisual.mapToItem(root, src.iconVisual.width, src.iconVisual.height)
                        root._dragFollowGhostSize = Math.max(corner.x - c.x, corner.y - c.y) * 2
                    }
                    root._dragTargetIndex = root._dragSourceIndex
                    root._dragActive = true
                    root._beginDragOverlay()
                    root._dragWasActive = true
                    root.dockVisibility.setDragActive(true)  // Prevent dock hide + grab keyboard for Escape
                    tooltipItem.show = false
                    tooltipTimer.stop()
                }
            }

            if (root._dragLanding) {
                root.trackPointer(mouse.x, mouse.y)
                return
            }
            if (root._dragActive) {
                root._dragCurrentX = mouse.x
                root._dragCurrentY = mouse.y
                // Magnification goes on following the pointer (macOS).
                root.trackPointer(mouse.x, mouse.y)
                root._dragOff = root._pointerOffDock(mouse.x, mouse.y)
                root._updateRemoveArmed()
                // The gap follows only near the icon row (macOS); above it
                // the gap stays where it was.
                const rowCentre = root.isVertical ? dockPanel.x + dockPanel.width / 2 : dockPanel.y + dockPanel.height / 2
                const nearRow = Math.abs((root.isVertical ? mouse.x : mouse.y) - rowCentre) <= root.dockIconSize * 0.6
                if (!root._dragOff && nearRow) {
                    let at = computeDropIndex(root.isVertical ? root._dragIconY : root._dragIconX)
                    if (at >= 0) root._dragTargetIndex = at
                }
                root._syncDragOverlay()
                return  // Skip normal zoom handling during drag
            }

            if (root._hoverReconciling)
                root._reconcileAt(mouse.x, mouse.y)
            else
                root.trackPointer(mouse.x, mouse.y)
            // The separator slot wins over a magnified neighbour whose hover
            // area reaches into the gap.
            root._separatorHover = DockSettings.resizeFromSeparators
                && root.separatorAt(mouse.x, mouse.y)
        }
    }

    // The dock's drop shadow; the surface reserves room for its projection.
    PanelShadow {
        id: dockShadow
        z: dockPanel.z - 1
        opacity: dockPanel.opacity
        panelWidth: dockBackground.width
        panelHeight: dockBackground.height
        cornerRadius: dockBackground.radius
        // Centred on the visible background, expanded by margin on each side
        x: dockPanel.x + dockBackground.x - margin
        y: dockPanel.y + dockBackground.y - margin
    }

    // The dock panel: rest-size container (positioned per edge, fits content).
    // The visible background is dockBackground, which also covers zoom growth.
    Rectangle {
        id: dockPanel

        // Panel size: primary axis stretches to content, secondary axis = icon + padding
        width: root.isVertical
            ? (root.dockIconSize + Kirigami.Units.largeSpacing * 2)
            : Math.max(dockRow.implicitWidth + root.totalZoneGap + Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 6)
        height: root.isVertical
            ? Math.max(dockRow.implicitHeight + root.totalZoneGap + Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 6)
            : (root.dockIconSize + Kirigami.Units.largeSpacing * 2)
        color: "transparent"

        // Rest slot coordinates stay at the visible panel position even
        // while the actual panel is slid off-screen for AutoHide/Dodge.
        readonly property real restEdgePos: {
            // The visible gap is independent of shadow containment. Keep the
            // panel at the requested floating margin; the surface still
            // includes shadow overflow for containment.
            let fp = root.displayedEdgeDistance
            switch (root.dockEdge) {
            case 0: // Top
                return fp
            case 1: // Bottom
                return parent.height - height - fp
            case 2: // Left
                return fp
            case 3: // Right
                return parent.width - width - fp
            }
            return 0
        }
        readonly property real restX: root.isVertical ? restEdgePos : (parent.width - width) / 2
        readonly property real restY: root.isVertical ? (parent.height - height) / 2 : restEdgePos

        // Position: center on the non-edge axis, slide on the edge axis
        x: root.isVertical ? _panelEdgePos : restX
        y: root.isVertical ? restY : _panelEdgePos

        property real revealFraction: root.dockVisibility.dockVisible ? 1.0 : 0.0

        readonly property real _panelEdgePos: {
            let sp = Kirigami.Units.largeSpacing
            let hiddenEdgePos
            switch (root.dockEdge) {
            case 0: // Top
                hiddenEdgePos = -height - sp
                break
            case 1: // Bottom
                hiddenEdgePos = parent.height + sp
                break
            case 2: // Left
                hiddenEdgePos = -width - sp
                break
            case 3: // Right
                hiddenEdgePos = parent.width + sp
                break
            default:
                return 0
            }
            return hiddenEdgePos + (restEdgePos - hiddenEdgePos) * revealFraction
        }

        Behavior on revealFraction {
            enabled: dockPanel.animationsReady
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }

        // Visible background. Rests on the panel extent and grows by the
        // zoom layout's edge-clamped growth on each side (Parabolic only;
        // InPlace never grows it). Tracks the layout directly: the growth is
        // already smoothed by dockPanel.zoomAmount.
        Rectangle {
            id: dockBackground
            z: -1
            readonly property real leadingGrowth: dockPanel.zoomLayout.leadingGrowth ?? 0
            readonly property real trailingGrowth: dockPanel.zoomLayout.trailingGrowth ?? 0

            x: root.isVertical ? 0 : -leadingGrowth
            y: root.isVertical ? -leadingGrowth : 0
            width: parent.width + (root.isVertical ? 0 : leadingGrowth + trailingGrowth)
            height: parent.height + (root.isVertical ? leadingGrowth + trailingGrowth : 0)
            radius: DockSettings.cornerRadius
            color: root.dockView.backgroundStyleType === 3
                   ? "transparent"
                   : root.dockView.backgroundColor

            onXChanged: dockPanel.reportPanelRect()
            onYChanged: dockPanel.reportPanelRect()
            onWidthChanged: dockPanel.reportPanelRect()
            onHeightChanged: dockPanel.reportPanelRect()

            // Acrylic overlay: tint + noise via GPU shader, composited over KWin blur.
            // Shader handles rounded corners via SDF mask — no clip wrapper needed.
            ShaderEffect {
                anchors.fill: parent
                visible: root.dockView.backgroundStyleType === 3
                property real tintR: root.dockView.backgroundColor.r
                property real tintG: root.dockView.backgroundColor.g
                property real tintB: root.dockView.backgroundColor.b
                property real tintOpacity: root.dockView.backgroundColor.a
                property real noiseStrength: 0.02
                property real resX: width
                property real resY: height
                property real cornerRadius: dockBackground.radius
                fragmentShader: "qrc:/qml/shaders/acrylic_overlay.frag.qsb"
            }
        }

        // Delay enabling animations until after initial layout to avoid startup flicker
        property bool animationsReady: false
        Component.onCompleted: {
            // Guaranteed initial panel-rect report; coalesces with any already-queued call.
            reportPanelRect()
            Qt.callLater(function() { animationsReady = true })
        }

        // Size changes follow the pointer directly during a live resize.
        Behavior on width {
            enabled: dockPanel.animationsReady && !root._resizeAnimationHold && !root._dragCommitHold
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }

        Behavior on height {
            enabled: dockPanel.animationsReady && root.isVertical && !root._resizeAnimationHold && !root._dragCommitHold
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }


        // Fade animation
        opacity: root.dockVisibility.dockVisible ? 1.0 : 0.0

        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.longDuration }
        }

        // Mouse position relative to the panel, -1 when outside
        property real mouseX: -1
        property real mouseY: -1
        // Zoom activates when mouse hits an icon (_zoomActive=true) and stays
        // active until mouse leaves the panel zone (mouseX=-1). This hysteresis
        // prevents zoom flickering when crossing tiny gaps between icons.
        // Standard Krema drag snaps icons back to rest, whereas macOS
        // magnification stays live while dragging along the dock.
        // A live resize keeps the zoom engaged even when the pointer leaves
        // the dock while dragging away from the screen edge.
        property bool mouseInside: (mouseX >= 0 && root._zoomActive) || root._resizing

        // --- Hover zoom ---
        // ZoomStyle (krema.kcfg): 0 = Parabolic (Gaussian magnification;
        // neighbours move aside and the background grows), 1 = InPlace (icons
        // scale over their neighbours, nothing moves).
        // 2 = macOS (Parabolic along the macOS Dock's curve).
        readonly property int zoomStyle: DockSettings.macMagnification ? 2 : DockSettings.zoomStyle

        // Last valid primary-axis cursor. Kept when mouseX becomes -1 so the
        // zoom-out animation collapses around the point the cursor left from.
        property real zoomCursor: 0
        onMouseXChanged: if (mouseX >= 0) zoomCursor = mouseX
        Behavior on zoomCursor {
            enabled: root.keyboardNavigating || root._zoomCursorGlide
            NumberAnimation {
                duration: Kirigami.Units.shortDuration
                easing.type: Easing.OutCubic
            }
        }

        // Global zoom amount (0 = rest, 1 = full zoom): the only animated zoom
        // quantity, for all zoom styles. It eases in when the pointer enters
        // and out when it leaves; per-icon scales/offsets and the background
        // growth track the layout directly, so moving the pointer along the
        // dock never lags. Under macOS magnification, pointer drags keep zoom
        // active as items part for the cursor.
        property real zoomAmount: mouseInside ? 1.0 : 0.0
        ZoomAnimationProfile { id: zoomProfile }
        // Direction comes from Behavior.targetValue (set before the animation
        // starts), so binding evaluation order does not matter. A 0 ms
        // direction snaps synchronously.
        Behavior on zoomAmount {
            id: zoomAmountBehavior
            enabled: zoomProfile.animated
            NumberAnimation {
                duration: zoomAmountBehavior.targetValue > 0.5
                    ? zoomProfile.effectiveZoomInDuration
                    : zoomProfile.effectiveZoomOutDuration
                easing.type: zoomAmountBehavior.targetValue > 0.5
                    ? zoomProfile.zoomInEasingType
                    : zoomProfile.zoomOutEasingType
            }
        }
        // A drag snaps icons back to rest at once (drop targeting and the drop
        // indicator use rest coordinates), whatever the animation is doing.
        readonly property real _layoutZoomAmount: zoomAmount * root._resizeZoomKeep

        // Scales/offsets/growth computed from REST geometry only (dockRow
        // position and settings), so zoom never feeds back into layout.
        // The output is a direct function of the cursor and zoomAmount.
        readonly property real _restStart: root.isVertical ? dockRow.y : dockRow.x
        // Surface bounds in this panel's primary-axis frame: the grown dock
        // background may not cross them.
        // A dock as long as the screen magnifies past its edges (macOS).
        readonly property real _minZoomEdge: root._iconsFitted ? -1e6 : (root.isVertical ? -y : -x)
        readonly property real _maxZoomEdge: root._iconsFitted ? 1e6 : (root.isVertical
            ? root.height - y
            : root.width - x)
        readonly property var zoomLayout: root.dockView.zoomLayoutWithGaps(
            dockRepeater.count, _restStart,
            root.dockIconSize, DockSettings.iconSpacing,
            root.zoneGaps,
            0, root.isVertical ? height : width,
            1.0 + (root.effectiveMaxZoom - 1.0) * _layoutZoomAmount,
            zoomStyle,
            _layoutZoomAmount > 0,
            root._resizing ? root._resizeZoomCursor() : zoomCursor, _minZoomEdge, _maxZoomEdge)
        // Icons keep changing under a still pointer while zoom is engaged
        // (zoom-in/out via zoomAmount; Parabolic also moves them and clamps
        // at the edges), so the icon under it can change without a mouse
        // move: re-run the hit test, coalesced to once per event-loop turn.
        // Only while engaged: a delegate's first scale/offset notification
        // (e.g. an icon appearing under a resting pointer) must not engage
        // zoom; that takes real pointer input, as for every other icon.
        property bool _hoverUpdateQueued: false
        function _runScheduledHoverUpdate() {
            _hoverUpdateQueued = false
            if (mouseInside && !root.keyboardNavigating)
                root.updateHoveredItem()
        }
        function scheduleHoverUpdate() {
            if (mouseInside && !root.keyboardNavigating && !root._inTrackPointer && !_hoverUpdateQueued) {
                _hoverUpdateQueued = true
                Qt.callLater(dockPanel._runScheduledHoverUpdate)
            }
        }

        // Report the visible background rect (surface frame) for input region + blur.
        // Deferred via Qt.callLater: multiple geometry signals fire per pointer
        // motion in push mode, and callLater coalesces them into a single call
        // per event-loop turn, avoiding Wayland input-region + KWin blur-region
        // rebuild churn.
        function reportPanelRect() {
            Qt.callLater(dockPanel._reportPanelRectNow)
        }
        function _reportPanelRectNow() {
            // Outward-round to integers: the C++ side truncates each component,
            // so floor/ceil avoids losing up to ~2px off the trailing edge.
            // Clamp the primary axis to the surface: the edge-clamped zoom layout can
            // overshoot by float error. The secondary axis is left alone because the
            // hide/show slide legitimately moves the panel past the surface edge.
            let left = Math.floor(x + dockBackground.x)
            let top = Math.floor(y + dockBackground.y)
            let right = Math.ceil(x + dockBackground.x + dockBackground.width)
            let bottom = Math.ceil(y + dockBackground.y + dockBackground.height)
            if (root.isVertical) {
                top = Math.max(0, top)
                bottom = Math.min(root.height, bottom)
            } else {
                left = Math.max(0, left)
                right = Math.min(root.width, right)
            }
            root.dockVisibility.setPanelRect(left, top, right - left, bottom - top)
            if (root.dockVisibility.setPanelRestRect) {
                root.dockVisibility.setPanelRestRect(Math.floor(dockPanel.restX), Math.floor(dockPanel.restY),
                                                     Math.ceil(dockPanel.width), Math.ceil(dockPanel.height))
            }
        }
        onXChanged: {
            reportPanelRect()
            root.scheduleDelegateGeometryRefresh()
        }
        onYChanged: {
            reportPanelRect()
            root.scheduleDelegateGeometryRefresh()
        }
        onWidthChanged: {
            reportPanelRect()
            root.scheduleDelegateGeometryRefresh()
        }
        onHeightChanged: {
            reportPanelRect()
            root.scheduleDelegateGeometryRefresh()
        }

        // Main icon layout (Flow switches between horizontal/vertical)
        Flow {
            id: dockRow
            flow: root.isVertical ? Flow.TopToBottom : Flow.LeftToRight
            spacing: DockSettings.iconSpacing

            onXChanged: root.scheduleDelegateGeometryRefresh()
            onYChanged: root.scheduleDelegateGeometryRefresh()
            onImplicitWidthChanged: root.scheduleDelegateGeometryRefresh()
            onImplicitHeightChanged: root.scheduleDelegateGeometryRefresh()
            onPositioningComplete: root.scheduleDelegateGeometryRefresh()

            // Animate content extent to sync centering with panel size animation.
            property real animatedContentWidth: implicitWidth + (root.isVertical ? 0 : root.totalZoneGap)
            property real animatedContentHeight: implicitHeight + (root.isVertical ? root.totalZoneGap : 0)
            Behavior on animatedContentWidth {
                enabled: dockPanel.animationsReady && !root.isVertical && !root._resizeAnimationHold && !root._dragCommitHold
                NumberAnimation {
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }
            Behavior on animatedContentHeight {
                enabled: dockPanel.animationsReady && root.isVertical && !root._resizeAnimationHold && !root._dragCommitHold
                NumberAnimation {
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }
            x: {
                if (!root.isVertical) {
                    return (parent.width - animatedContentWidth) / 2
                }
                let indicatorSpace = 4 + Kirigami.Units.smallSpacing
                return (root.dockEdge === 2)
                    ? Kirigami.Units.largeSpacing - indicatorSpace
                    : Kirigami.Units.largeSpacing
            }
            y: {
                if (root.isVertical) {
                    return (parent.height - animatedContentHeight) / 2
                }
                let indicatorSpace = 4 + Kirigami.Units.smallSpacing
                return (root.dockEdge === 0)
                    ? Kirigami.Units.largeSpacing - indicatorSpace
                    : Kirigami.Units.largeSpacing
            }

            // Animate existing items displaced by add/remove within the Flow.
            // Disabled during hover zoom (mouseInside) to avoid lagging sibling
            // repositioning — zoom needs immediate response.
            // Also disabled during a live resize: sizes change instantly, so
            // animated positions would let neighbours overlap.
            move: Transition {
                enabled: dockPanel.animationsReady && !dockPanel.mouseInside && !root._resizeAnimationHold && !root._dragCommitHold
                NumberAnimation {
                    properties: "x,y"
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }

            Repeater {
                id: dockRepeater
                model: DockItems
                property int layoutRevision: 0
                // Lookups by index (the separators' neighbours) re-run on each
                // revision; again once the change has settled, as items added
                // and removed together keep the count but shift the indices.
                function bumpLayoutRevision() { layoutRevision++ }
                onCountChanged: root.scheduleDelegateGeometryRefresh()
                onItemAdded: {
                    layoutRevision++
                    Qt.callLater(bumpLayoutRevision)
                    root.scheduleDelegateGeometryRefresh()
                }
                onItemRemoved: {
                    layoutRevision++
                    Qt.callLater(bumpLayoutRevision)
                    root.scheduleDelegateGeometryRefresh()
                }

                DockItem {
                    id: taskDelegate
                    // index and model are injected by Repeater into
                    // DockItem's own required properties

                    // This visual-parent-independent item is the geometry
                    // target sent to libtaskmanager. Its QObject ownership
                    // remains with this delegate's declarative object tree,
                    // while parentItem is the dock root so its coordinates
                    // are surface-local and unaffected by panel slide or
                    // DockItem hover transforms.
                    Item {
                        id: delegateGeometryProxy
                        parent: root
                        visible: false
                        x: dockPanel.restX + (root.isVertical
                            ? dockRow.x + taskDelegate.x
                            : root._primaryRestSlotStart(taskDelegate))
                        y: dockPanel.restY + (root.isVertical
                            ? root._primaryRestSlotStart(taskDelegate)
                            : dockRow.y + taskDelegate.y)
                        width: taskDelegate.width
                        height: taskDelegate.height
                    }

                    // With minimized windows shown as snapshots, an app's windows
                    // minimize into the slot their snapshot will take (macOS).
                    delegateGeometryTarget: DockSettings.showMinimizedWindows && !root.isSectionIndex(index)
                        ? minimizeTargetProxy : delegateGeometryProxy
                    z: (root.hoveredIndex === index) ? 1 : 0
                    isKeyboardFocused: root.keyboardNavigating && root.hoveredIndex === index
                    streamAllowed: (root.Window.window ? root.Window.window.visible : true)
                        && (root.dockVisibility.dockVisible || dockPanel.revealFraction > 0)
                        && !root._resizing
                    iconSize: root.dockIconSize
                    iconSourceSize: root.iconSourceSize
                    maxZoomFactor: root.effectiveMaxZoom
                    spacing: DockSettings.iconSpacing
                    restOffset: root.restGapBefore(index) + root._dragShift(index)
                    // Neighbours slide to open the gap even under the pointer.
                    restOffsetAnimationEnabled: dockPanel.animationsReady
                        && (!dockPanel.mouseInside || root._dragActive || root._dragLanding || root._externalDragActive)
                        && !root._resizeAnimationHold && !root._dragCommitHold
                    zoomScale: dockPanel.zoomLayout.scales?.[root._dragSlot(index)] ?? 1.0
                    zoomOffset: dockPanel.zoomLayout.offsets?.[root._dragSlot(index)] ?? 0.0
                    itemCenterX: root.isVertical
                        ? root._primaryRestSlotStart(taskDelegate) + height / 2
                        : root._primaryRestSlotStart(taskDelegate) + width / 2
                    onCurrentOffsetChanged: dockPanel.scheduleHoverUpdate()
                    onCurrentScaleChanged: dockPanel.scheduleHoverUpdate()
                    onDelegateGeometryChanged: root.scheduleDelegateGeometryRefresh()


                    // Drag and drop visual feedback
                    animateEntrance: dockPanel.animationsReady
                        && !root._dragActive && !root._dragCommitHold
                        && !root._resizing && !root._resizeAnimationHold
                        && !(DockItems.isTaskRow(index) && DockModel.isPinned(DockItems.taskRow(index)))
                        && !DockItems.isSectionRow(index)
                    suppressOpacityAnimation: root._dragActive || root._dragCommitHold
                    isDragSource: root._dragActive && root._dragSourceIndex === index
                    isExternalDropTarget: externalDropArea.containsDrag
                                          && externalDropArea.dropTargetIndex === index
                }
            }
        }
        // Clipping layer for Section 2 closed apps being pushed out when a new
        // app opens at >= maximum. Sits behind live dock items (z: -0.25) and
        // clips at the pinned/recent separator so pushed-out icons slide into
        // the separator wall without overlapping pinned apps.
        Item {
            id: pushOutLayer
            z: -0.25
            clip: true
            readonly property var _sep: zoneSeparators.itemAt(0)
            readonly property real _clipStart: (_sep && _sep.visible)
                ? (root.isVertical ? (_sep.y + _sep.height / 2) : (_sep.x + _sep.width / 2))
                : (root.isVertical ? dockRow.y : dockRow.x)
            x: root.isVertical ? 0 : _clipStart
            y: root.isVertical ? _clipStart : 0
            width: root.isVertical ? dockPanel.width : Math.max(0, dockPanel.width - _clipStart)
            height: root.isVertical ? Math.max(0, dockPanel.height - _clipStart) : dockPanel.height
            Accessible.ignored: true
        }
        Component {
            id: pushOutGhostComponent
            Image {
                id: ghost
                property real startX: 0
                property real startY: 0
                property real slideDistance: 0
                property real _slide: 0
                property bool vertical: false
                x: startX + (vertical ? 0 : _slide)
                y: startY + (vertical ? _slide : 0)
                smooth: true
                transformOrigin: Item.Center
                Accessible.ignored: true

                ParallelAnimation {
                    running: true
                    onFinished: ghost.destroy()
                    NumberAnimation {
                        target: ghost
                        property: "_slide"
                        from: 0
                        to: -ghost.slideDistance
                        duration: Kirigami.Units.longDuration
                        easing.type: Easing.InOutQuad
                    }
                    NumberAnimation {
                        target: ghost
                        property: "scale"
                        from: 1.0
                        to: 0.72
                        duration: Kirigami.Units.longDuration
                        easing.type: Easing.InOutQuad
                    }
                    NumberAnimation {
                        target: ghost
                        property: "opacity"
                        from: 1.0
                        to: 0.0
                        duration: Kirigami.Units.longDuration
                        easing.type: Easing.InOutQuad
                    }
                }
            }
        }
        Connections {
            target: DockItems
            function onItemPushedOut(row, iconName) {
                if (!dockPanel.animationsReady || root._dragActive || root._resizing)
                    return
                let item = dockRepeater.itemAt(row)
                if (!item || !item.iconVisual)
                    return
                let pos = item.iconVisual.mapToItem(pushOutLayer, 0, 0)
                let src = item.iconVisual.source
                if ((!src || src.toString().length === 0) && iconName && iconName.length > 0)
                    src = "image://icon/" + iconName + "?v=" + root.dockView.iconCacheVersion
                pushOutGhostComponent.createObject(pushOutLayer, {
                    startX: pos.x,
                    startY: pos.y,
                    width: item.iconVisual.width,
                    height: item.iconVisual.height,
                    source: src,
                    sourceSize: Qt.size(root.iconSourceSize, root.iconSourceSize),
                    vertical: root.isVertical,
                    slideDistance: root.dockIconSize + DockSettings.iconSpacing
                })
            }
        }
        // Allocate a dedicated separator slot outside the Flow. The native
        // separator is centered between transformed visual edges below, cannot
        // become a task or keyboard stop, and contributes its thickness to
        // root.taskZoneGap for normal spacing on both sides.
        // One separator per zone boundary: pinned | running apps, and the task
        // zones | the trailing section (folders, minimized windows, Trash).
        Repeater {
            id: zoneSeparators
            model: [
                { boundary: root.taskZoneBoundary, objectName: "taskZonesSeparator",
                  accessibleName: i18n("Pinned and running apps separator") },
                { boundary: root.sectionBoundary, objectName: "sectionSeparator",
                  accessibleName: i18n("Apps and folders separator") }
            ]
        Kirigami.Separator {
            required property var modelData
            objectName: modelData.objectName
            z: -0.5
            readonly property int boundary: modelData.boundary
            readonly property bool hasBoundary: boundary >= 0
            readonly property bool _dragging: root._dragActive || root._dragLanding
            readonly property bool _crossingToPinned: modelData.objectName === "taskZonesSeparator"
                && _dragging
                && root._dragSourceIndex >= boundary
                && root._dragTargetIndex >= 0
                && root._dragTargetIndex < boundary
            readonly property int _leftSlot: _dragging
                ? (_crossingToPinned ? boundary : boundary - 1)
                : boundary - 1
            readonly property int _rightSlot: _dragging
                ? (_crossingToPinned ? Math.min(boundary + 1, dockRepeater.count - 1) : boundary)
                : boundary
            readonly property var pinnedItem: {
                let revision = dockRepeater.layoutRevision
                let count = dockRepeater.count
                return hasBoundary ? dockRepeater.itemAt(boundary - 1) : null
            }
            readonly property var runningItem: {
                let revision = dockRepeater.layoutRevision
                let count = dockRepeater.count
                return hasBoundary ? dockRepeater.itemAt(boundary) : null
            }
            readonly property real primaryCenter: {
                if (!pinnedItem || !runningItem) return 0
                let pinnedExtent = root.isVertical ? pinnedItem.height : pinnedItem.width
                let runningExtent = root.isVertical ? runningItem.height : runningItem.width
                if (_dragging) {
                    let leftScale = dockPanel.zoomLayout.scales?.[_leftSlot] ?? 1
                    let leftOffset = dockPanel.zoomLayout.offsets?.[_leftSlot] ?? 0
                    let rightScale = dockPanel.zoomLayout.scales?.[_rightSlot] ?? 1
                    let rightOffset = dockPanel.zoomLayout.offsets?.[_rightSlot] ?? 0
                    let extraShift = _crossingToPinned ? root._dragPitch : 0
                    let leftCenter = root._restSlotStart(boundary - 1) + extraShift + pinnedExtent / 2 + leftOffset
                    let rightCenter = root._restSlotStart(boundary) + extraShift + runningExtent / 2 + rightOffset
                    let pinnedEdge = leftCenter + pinnedExtent * leftScale / 2
                    let runningEdge = rightCenter - runningExtent * rightScale / 2
                    return (pinnedEdge + runningEdge) / 2
                }
                let pinnedEdge = pinnedItem.itemCenterX + pinnedItem.currentOffset
                    + pinnedExtent * pinnedItem.currentScale / 2
                let runningEdge = runningItem.itemCenterX + runningItem.currentOffset
                    - runningExtent * runningItem.currentScale / 2
                return (pinnedEdge + runningEdge) / 2
            }
            // Secondary-axis zoom the line follows: its neighbours' icon centres
            // at their current zoom, or at rest when separators stay still (as in
            // the macOS Dock, where zoom only moves them along the dock).
            readonly property real pinnedSecondaryScale: DockSettings.stillSeparators || !pinnedItem
                ? 1
                : (_dragging ? (dockPanel.zoomLayout.scales?.[_leftSlot] ?? 1) : pinnedItem.currentScale)
            readonly property real runningSecondaryScale: DockSettings.stillSeparators || !runningItem
                ? 1
                : (_dragging ? (dockPanel.zoomLayout.scales?.[_rightSlot] ?? 1) : runningItem.currentScale)
            readonly property real secondaryCenter: {
                if (!pinnedItem || !runningItem) return 0
                let pinnedSpan = root._secondarySpan(pinnedItem, pinnedSecondaryScale)
                let runningSpan = root._secondarySpan(runningItem, runningSecondaryScale)
                let farPinned = root.dockEdge === 1 || root.dockEdge === 3
                let pinnedIconCenter = farPinned
                    ? (pinnedSpan.far - (pinnedItem._indicatorSpace + root.dockIconSize / 2) * pinnedSecondaryScale)
                    : (pinnedSpan.near + (pinnedItem._indicatorSpace + root.dockIconSize / 2) * pinnedSecondaryScale)
                let runningIconCenter = farPinned
                    ? (runningSpan.far - (runningItem._indicatorSpace + root.dockIconSize / 2) * runningSecondaryScale)
                    : (runningSpan.near + (runningItem._indicatorSpace + root.dockIconSize / 2) * runningSecondaryScale)
                return (pinnedIconCenter + runningIconCenter) / 2
            }
            readonly property real thickness: root.taskZoneSeparatorThickness
            // A percentage of the icon size (the macOS Dock uses about 104%).
            readonly property real length: Math.round(
                root.dockIconSize * DockSettings.separatorHeight / 100)
            visible: hasBoundary && pinnedItem !== null && runningItem !== null
            width: root.isVertical ? length : thickness
            height: root.isVertical ? thickness : length
            x: Math.round((root.isVertical ? secondaryCenter : primaryCenter) - width / 2)
            y: Math.round((root.isVertical ? primaryCenter : secondaryCenter) - height / 2)
            Accessible.role: Accessible.Separator
            Accessible.name: modelData.accessibleName
            Accessible.focusable: false
            Accessible.ignored: !visible

            Connections {
                target: DockItems
                function onLayoutChanged() { dockRepeater.layoutRevision++ }
                function onRowsMoved() { dockRepeater.layoutRevision++; Qt.callLater(dockRepeater.bumpLayoutRevision) }
                function onModelReset() { dockRepeater.layoutRevision++ }
                function onCountsChanged() { Qt.callLater(dockRepeater.bumpLayoutRevision) }
            }
        }
        }

        // External drag and drop (files, .desktop, URLs from other apps)
        DropArea {
            id: externalDropArea
            anchors.fill: parent
            // DropArea `keys` match Drag.keys of the source, not MIME formats,
            // so no filter is set here; MIME URI lists are handled in normalizedUrls().
            property int dropTargetIndex: -1
            // Whether the drag carries files that could be added to the dock.
            property bool carriesFiles: false

            function update(drag) {
                let at = root.externalDropAt(root.isVertical ? drag.y : drag.x, carriesFiles, dropTargetIndex)
                dropTargetIndex = at.target
                root._externalInsertPos = at.insert
            }
            function reset() {
                dropTargetIndex = -1
                carriesFiles = false
                root._externalInsertPos = -1
            }

            onEntered: function(drag) {
                drag.accepted = true
                carriesFiles = root.droppableFiles(ExternalDrop.normalizedUrls(drag)).length > 0
                update(drag)
            }

            onPositionChanged: function(drag) {
                update(drag)
            }

            onDropped: function(drop) {
                let urls = ExternalDrop.normalizedUrls(drop)
                let insertPos = root._externalInsertPos

                if (urls.length === 0) {
                    drop.accepted = false
                    reset()
                    return
                }

                // Check first URL to classify the drop
                let firstUrl = urls[0]
                let isLauncher = DockModel.isDesktopFile(firstUrl)

                if (dropTargetIndex >= 0 && DockItems.isSectionRow(dropTargetIndex)) {
                    // Files on the Trash → Trash; on a folder → moved into it
                    DockSections.dropUrls(DockItems.sectionRow(dropTargetIndex), urls)
                } else if (insertPos >= 0) {
                    // Folders/files beside the trailing section → kept in the dock
                    DockSections.insertUrls(insertPos, root.droppableFiles(urls))
                } else if (isLauncher) {
                    // .desktop file → add as pinned launcher
                    DockActions.addLauncher(firstUrl)
                } else if (DockItems.isTaskRow(dropTargetIndex)) {
                    // Regular file(s) on an app icon → open with that app
                    DockActions.openUrlsWithTask(DockItems.taskRow(dropTargetIndex), urls)
                }
                // else: regular file on dock background → no action

                drop.accepted = true
                reset()
            }

            onExited: reset()
        }
    }

    // Where the next minimized window's snapshot tile appears: the Trash's
    // slot (the tile is inserted before it), else just past the last item.
    // Published as the minimize target of every window (KWin effects).
    Item {
        id: minimizeTargetProxy
        visible: false
        readonly property int slotIndex: {
            let revision = dockRepeater.layoutRevision
            if (!DockSettings.showMinimizedWindows || dockRepeater.count === 0) return -1
            return DockSettings.showTrash && DockItems.sectionCount > 0 ? dockRepeater.count - 1 : dockRepeater.count
        }
        readonly property var slotItem: slotIndex >= 0 ? dockRepeater.itemAt(Math.min(slotIndex, dockRepeater.count - 1)) : null
        readonly property real pastEnd: slotIndex >= dockRepeater.count ? root._dragPitch : 0
        x: !slotItem ? 0 : dockPanel.restX + (root.isVertical
            ? dockRow.x + slotItem.x
            : root._primaryRestSlotStart(slotItem) + pastEnd)
        y: !slotItem ? 0 : dockPanel.restY + (root.isVertical
            ? root._primaryRestSlotStart(slotItem) + pastEnd
            : dockRow.y + slotItem.y)
        width: slotItem ? slotItem.width : 0
        height: slotItem ? slotItem.height : 0
        onXChanged: root.scheduleDelegateGeometryRefresh()
        onYChanged: root.scheduleDelegateGeometryRefresh()
    }

    // Floating drag ghost icon (follows cursor during internal reorder drag)
    Item {
        id: dragGhost
        Accessible.ignored: true
        visible: !root._overlayDrag && (root._dragActive || root._dragLanding) && root._dragSourceIndex >= 0
        readonly property bool sectionSource: visible && root.isSectionIndex(root._dragSourceIndex)
        readonly property var sectionItem: sectionSource ? dockRepeater.itemAt(root._dragSourceIndex) : null
        readonly property bool stackSource: sectionItem !== null && sectionItem.showsFolderStack
        width: root.dockIconSize
        height: root.dockIconSize
        x: root._dragIconX - width / 2
        y: root._dragIconY - height / 2
        z: 200
        Image {
            anchors.fill: parent
            visible: !dragGhost.stackSource
            source: {
                if (!dragGhost.visible) return ""
                let iconCacheVersion = root.dockView.iconCacheVersion
                let name = dragGhost.sectionItem ? (dragGhost.sectionItem.model.SectionIcon || "")
                                                 : DockModel.iconName(DockItems.taskRow(root._dragSourceIndex))
                return (name && name.length > 0) ? "image://icon/" + name + "?v=" + iconCacheVersion : ""
            }
            sourceSize: Qt.size(root.dockIconSize, root.dockIconSize)
        }
        FolderStackTile {
            anchors.fill: parent
            visible: dragGhost.stackSource
            icons: dragGhost.stackSource ? (dragGhost.sectionItem.model.SectionStackIcons || []) : []
        }
    }

    // macOS: "Remove" above the dragged icon while releasing would remove
    // it (kept inside the surface, over the icon if need be).
    Rectangle {
        Accessible.ignored: true
        visible: dragGhost.visible && root._dragRemoveArmed && root._dragRemovable
        z: 201
        x: dragGhost.x + (dragGhost.width - width) / 2
        y: Math.max(0, dragGhost.y - height - Kirigami.Units.smallSpacing)
        width: removeLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
        height: removeLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
        radius: height / 2
        color: root.dockView.backgroundColor
        QQC2.Label {
            id: removeLabel
            anchors.centerIn: parent
            text: i18nc("@info:tooltip dragging an item off the dock", "Remove")
        }
    }

    // macOS's puff of smoke where an item dragged off the dock vanished.
    Item {
        id: poof
        Accessible.ignored: true
        z: 210
        width: root.dockIconSize
        height: width
        visible: poofAnimation.running
        property real t: 0
        function play(px, py) {
            x = px - width / 2
            y = py - height / 2
            poofAnimation.restart()
        }
        NumberAnimation {
            id: poofAnimation
            target: poof
            property: "t"
            from: 0
            to: 1
            duration: 350
            easing.type: Easing.OutQuad
        }
        Repeater {
            model: 7
            delegate: Rectangle {
                required property int index
                readonly property real angle: index * 2 * Math.PI / 7 + 0.4
                readonly property real reach: poof.width * 0.45 * poof.t
                width: poof.width * (0.34 + 0.18 * (index % 3) / 2) * (0.6 + 0.6 * poof.t)
                height: width
                radius: width / 2
                x: poof.width / 2 + Math.cos(angle) * reach - width / 2
                y: poof.height / 2 + Math.sin(angle) * reach - height / 2
                color: Qt.rgba(1, 1, 1, 0.9)
                border.color: Qt.rgba(0, 0, 0, 0.15)
                opacity: 1 - poof.t
            }
        }
    }

    // Handle launch bounce trigger from C++ signal.
    // manualLaunching is set for every launch, launchers included: a task
    // manager without startup notifications (a plain KWin 6 session) never
    // reports an IsStartup task, so the click itself must start the feedback.
    // For a launcher, the delegate's feedback ends when the launcher row is
    // replaced (hideActivatedLaunchers) by the startup task, which carries
    // on via IsStartup, or by the app's window.
    Connections {
        target: DockActions
        function onTaskLaunching(index) {
            let item = dockRepeater.itemAt(DockItems.dockRowForTask(index))
            if (!item) return

            // Announce launch to screen reader (must call on root Item, not Connections)
            root.announceLaunch(item.displayName)

            item.manualLaunching = true
        }
    }

    // Auto-trigger preview when a hovered launcher becomes a window.
    // Polls only while the text tooltip is visible (launcher hover state).
    // When IsWindow becomes true → switches from text tooltip to preview popup.
    Timer {
        id: autoPreviewTimer
        interval: 200
        repeat: true
        running: tooltipItem.visible && !root.previewController.visible && !root._hoverHeld
        onTriggered: root._tryAutoPreview()
    }

    // Sync dock hover state when preview closes:
    // If preview was keeping dock hovered and mouse is no longer on dock,
    // release hover so dock can hide.
    Connections {
        target: PreviewController
        function onVisibleChanged() {
            let transferEnded = !root.previewController.visible && root._previewTransferActive
            if (!root.previewController.visible)
                root._previewTransferActive = false
            // The menu hold hides the preview; hover is reconciled on close.
            if (root._hoverHeld) return
            if (transferEnded && !root.keyboardNavigating) {
                dockPanel.mouseX = -1
                dockPanel.mouseY = -1
                root._zoomActive = false
            }
            if (!root.previewController.visible && !root._pointerOnDock) {
                // Preview closed and mouse not on dock → release zoom smoothly
                dockPanel.mouseX = -1
                dockPanel.mouseY = -1
                root._zoomActive = false
                root.dockVisibility.setHovered(false)
            } else if (!root.previewController.visible && root.hoveredIndex >= 0
                       && !root.keyboardNavigating && !root._dragActive) {
                // Resume a stopped tooltip without delaying a pending hover.
                tooltipTimer.start()
            }
        }
    }

    // Custom tooltip / preview trigger timer.
    // For window tasks: shows the preview popup (separate layer-shell surface).
    // For launcher-only tasks: shows the in-scene text tooltip.
    Timer {
        id: tooltipTimer
        interval: DockSettings.previewHoverDelay
        onTriggered: root._showHoverNow()
    }
    function _showHoverNow() {
        {
            if (root.hoveredIndex < 0 || root._hoverHeld || root._dragActive) return
            // Row removed under the hover before the re-hit-test ran.
            if (root.hoveredIndex >= dockRepeater.count
                    || !dockRepeater.itemAt(root.hoveredIndex)) return
            let tIdx = DockItems.taskRow(root.hoveredIndex)
            let idx = tIdx >= 0 ? DockModel.tasksModel.index(tIdx, 0) : null
            let isWindow = idx ? DockModel.tasksModel.data(
                idx, TaskManager.AbstractTasksModel.IsWindow) : false
            if (DockSettings.previewEnabled && isWindow) {
                // Window task → show preview popup
                let item = dockRepeater.itemAt(root.hoveredIndex)
                if (item) root.showPreviewForItem(tIdx, item)
            } else if (!root.previewController.visible) {
                // Hover previews disabled or launcher-only → show text tooltip
                tooltipItem.show = true
            }
        }
    }

    // Vertical docks open the tooltip beside the panel, inside a fixed surface
    // reserve. Publish that reserve (gap + max tooltip width) so DockView sizes
    // the surface to fit; the input region stays on the panel.
    Binding {
        target: DockView
        property: "sideTooltipReserve"
        value: Math.ceil(Kirigami.Units.largeSpacing + tooltipItem.maxSideWidth)
    }

    Rectangle {
        id: tooltipItem
        objectName: "dockTooltip"
        Accessible.ignored: true
        property bool show: false
        visible: show && root.hoveredName.length > 0

        // Reset when hover changes
        onVisibleChanged: if (!visible) show = false

        // Longer names elide on vertical docks instead of clipping at the surface edge
        readonly property real maxSideWidth: Kirigami.Units.gridUnit * 15

        // macOS: a pill whose arrow points at the hovered icon, its tip
        // about 11 pt beyond the (magnified) icon, on the side away from the
        // screen edge.
        readonly property real arrowDepth: 6
        // macOS: 12 pt above the magnified art, which sits inside about 10 pt
        // of the tile's own padding: about 2 pt above the icon's box.
        readonly property real arrowGap: 2
        readonly property var hoveredItem: root.hoveredIndex >= 0 && root.hoveredIndex < dockRepeater.count
            ? dockRepeater.itemAt(root.hoveredIndex) : null
        // The hovered icon's visual box in root coordinates (follows zoom).
        readonly property rect iconBox: {
            let item = hoveredItem
            if (!item) return Qt.rect(0, 0, 0, 0)
            let scale = item.currentScale
            let offset = item.currentOffset
            let size = root.dockIconSize * scale
            let centre = root._primaryRestSlotStart(item) + (root.isVertical ? item.height : item.width) / 2 + offset
            let icon = item.iconVisual
            // The icon grows away from the screen edge; its base (the side
            // at the edge) stays put.
            let near = icon.mapToItem(root, 0, 0)
            let far = icon.mapToItem(root, icon.width, icon.height)
            switch (root.dockEdge) {
            case 0: return Qt.rect(dockPanel.x + centre - size / 2, near.y, size, size)
            case 2: return Qt.rect(near.x, dockPanel.y + centre - size / 2, size, size)
            case 3: return Qt.rect(far.x - size, dockPanel.y + centre - size / 2, size, size)
            default: return Qt.rect(dockPanel.x + centre - size / 2, far.y - size, size, size)
            }
        }
        x: {
            if (!hoveredItem) return 0
            if (root.dockEdge === 2) return iconBox.x + iconBox.width + arrowGap + arrowDepth
            if (root.dockEdge === 3) return iconBox.x - width - arrowGap - arrowDepth
            return Math.max(0, Math.min(root.width - width, iconBox.x + iconBox.width / 2 - width / 2))
        }
        y: {
            if (!hoveredItem) return 0
            if (root.dockEdge === 0) return iconBox.y + iconBox.height + arrowGap + arrowDepth
            if (root.dockEdge === 1) return Math.max(0, iconBox.y - height - arrowGap - arrowDepth)
            return iconBox.y + iconBox.height / 2 - height / 2
        }
        // The arrow, pointing at the icon's centre.
        Rectangle {
            // A rotated square: about 20 wide and 6 deep beyond the pill.
            width: tooltipItem.arrowDepth * 2 * Math.SQRT1_2 * 1.4
            height: width
            rotation: 45
            color: tooltipItem.color
            z: -1
            x: root.isVertical
               ? (root.dockEdge === 2 ? -width / 2 : tooltipItem.width - width / 2)
               : Math.max(tooltipItem.radius, Math.min(tooltipItem.width - tooltipItem.radius - width,
                    tooltipItem.iconBox.x + tooltipItem.iconBox.width / 2 - tooltipItem.x - width / 2))
            y: root.isVertical
               ? tooltipItem.height / 2 - height / 2
               : (root.dockEdge === 0 ? -height / 2 : tooltipItem.height - height / 2)
        }

        Kirigami.Theme.colorSet: Kirigami.Theme.Tooltip
        Kirigami.Theme.inherit: false

        // macOS: a 26 pt capsule, about 14 pt of padding beside the name.
        width: tooltipLabel.width + 28
        height: Math.max(26, tooltipLabel.implicitHeight + 8)
        radius: height / 2
        color: Kirigami.Theme.backgroundColor
        z: 100

        QQC2.Label {
            id: tooltipLabel
            anchors.centerIn: parent
            width: root.isVertical
                ? Math.min(implicitWidth, tooltipItem.maxSideWidth - Kirigami.Units.largeSpacing * 2)
                : implicitWidth
            elide: Text.ElideRight
            text: root.hoveredName
            Accessible.ignored: true
        }

        // Hide tooltip and manage preview when hover changes
        Connections {
            target: root
            function onHoveredIndexChanged() {
                // Already showing: the next icon's name follows at once (macOS).
                let wasShown = tooltipItem.show
                tooltipItem.show = false
                tooltipTimer.stop()
                if (root.hoveredIndex >= 0 && !root.keyboardNavigating && !root._hoverHeld) {
                    // Names show at once (macOS); window previews keep their delay.
                    let tIdx = DockItems.taskRow(root.hoveredIndex)
                    let idx = tIdx >= 0 ? DockModel.tasksModel.index(tIdx, 0) : null
                    let previews = DockSettings.previewEnabled && idx && DockModel.tasksModel.data(
                        idx, TaskManager.AbstractTasksModel.IsWindow)
                    if ((wasShown || !previews) && !root.previewController.visible) {
                        root._showHoverNow()
                        return
                    }
                }
                if (root._hoverHeld) return
                if (root.hoveredIndex < 0) {
                    // Mouse left dock: start delayed preview hide
                    root.previewController.hidePreviewDelayed()
                } else if (!root.keyboardNavigating) {
                    // Moved to different icon (mouse): restart tooltip timer,
                    // hide preview with delay (allows moving to adjacent icon)
                    root.previewController.hidePreviewDelayed()
                    tooltipTimer.restart()
                }
                // In keyboard mode: don't auto-trigger tooltip/preview
            }
        }
    }

    // Auto-trigger preview when a hovered launcher's window appears.
    // Reacts to TasksModel row insertion — more responsive than polling.
    // _tryAutoPreview() honours the hover-preview setting.
    Connections {
        target: DockModel.tasksModel
        function onRowsInserted() {
            root._tryAutoPreview()
            root.scheduleDelegateGeometryRefresh()
        }
        function onRowsRemoved() {
            root.scheduleDelegateGeometryRefresh()
            root.scheduleHoverRehit()
        }
        function onRowsMoved() {
            root.scheduleDelegateGeometryRefresh()
            root.scheduleHoverRehit()
        }
        function onLayoutChanged() { root.scheduleDelegateGeometryRefresh() }
        function onModelReset() {
            root.scheduleDelegateGeometryRefresh()
            root.scheduleHoverRehit()
        }
    }

}
