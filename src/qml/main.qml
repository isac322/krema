// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0
import "shadowgeometry.js" as ShadowGeometry
import "externaldrop.js" as ExternalDrop
import "panelshape.js" as PanelShape
import "dividers.js" as Dividers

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

    // C++ singletons: DockView, DockModel, DockActions, DockContextMenu, DockVisibility, DockSettings, PreviewController

    // The native surface keeps an allocation envelope while this displayed
    // distance moves. This keeps the old and new bar extents drawable on all
    // edges; setPanelRect/input handling remains immediate in the surface frame.
    property real targetEdgeDistance: DockView.floatingPadding
    property real displayedEdgeDistance: targetEdgeDistance
    onTargetEdgeDistanceChanged: {
        DockView.beginFloatingPaddingTransition()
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
    // A divider is a real primary-axis slot, not an overlay in the normal
    // inter-icon gap. The boundary remains a model-free index so task and
    // keyboard indices are unchanged.
    // Trash among the apps is no task: it joins the zone it sits in or next to.
    // Background players join the running apps.
    readonly property int taskZoneBoundary: {
        const pinned = DockModel.pinnedTaskCount
        const appsEnd = dockRepeater.count - _restCount
        const trash = DockModel.trashIndex < appsEnd ? DockModel.trashIndex : -1
        const tasks = appsEnd - (trash >= 0 ? 1 : 0)
        if (!DockSettings.separateLaunchers || pinned <= 0 || pinned >= tasks)
            return -1
        return trash >= 0 && trash <= pinned ? pinned + 1 : pinned
    }
    // The entry that starts what is at the end: Trash, unless it is among the
    // apps, or the app menu button.
    readonly property int restBoundary: DockSettings.separateRest && dockRepeater.count > _restCount
        && (_restCount > 0 || (appMenuButton && !_appMenuLeads)) ? dockRepeater.count - _restCount : -1
    // While Trash is dragged, the divider shows where it would be dropped; it
    // opens after the drop. -1: nothing is held.
    readonly property int _restCount: _heldRestCount >= 0 ? _heldRestCount : DockModel.restCount
    property int _heldRestCount: -1
    // What the dividers add to the row: each takes the place of a spacing.
    readonly property int _launchersMargin: Dividers.launchersMargin(DockSettings)
    readonly property int _restMargin: Dividers.restMargin(DockSettings)
    readonly property real taskZoneGap: taskZoneBoundary < 0 ? 0
        : Dividers.space(_iconSize, _launchersMargin) - DockSettings.iconSpacing
    readonly property real restGap: restBoundary < 0 ? 0
        : Dividers.space(_iconSize, _restMargin) - DockSettings.iconSpacing
    readonly property real _zoneGaps: taskZoneGap + restGap
    // Added in front of the entry at @p index.
    function _zoneGapsBefore(index) {
        return (taskZoneBoundary >= 0 && index >= taskZoneBoundary ? taskZoneGap : 0)
            + (restBoundary >= 0 && index >= restBoundary ? restGap : 0)
    }
    // Space between an icon and the divider in front of the entry at @p index;
    // -1 without one.
    function _dividerMarginBefore(index) {
        const percent = index === taskZoneBoundary ? _launchersMargin : index === restBoundary ? _restMargin : -1
        return index < 0 || percent < 0 ? -1 : (Dividers.space(_iconSize, percent) - 1) / 2
    }
    property string hoveredName: ""

    // The row for DockView to fit the icon size to.
    readonly property int _slotCount: dockRepeater.count + (appMenuButton ? 1 : 0)
    on_SlotCountChanged: _reportRow()
    readonly property var _rowMargins: (taskZoneBoundary < 0 ? [] : [_launchersMargin])
        .concat(restBoundary < 0 ? [] : [_restMargin])
    on_RowMarginsChanged: _reportRow()
    readonly property int _iconSpacing: DockSettings.iconSpacing
    on_IconSpacingChanged: _reportRow()
    // At the size the icons would like to have, or the size would depend on itself.
    readonly property int _endPadding: PanelShape.endPadding(
        PanelShape.panelRadius(DockSettings, DockView.backgroundStyleType, DockView.wantedIconSize + 2 * Kirigami.Units.largeSpacing),
        Kirigami.Units.largeSpacing)
    on_EndPaddingChanged: _reportRow()
    function _reportRow() {
        DockView.setRow(_slotCount, _iconSpacing, _rowMargins, _endPadding)
    }

    // --- App menu button ---
    // Not a task: it lives beside the task repeater, never in the task index
    // space (hoveredIndex stays -1 on it), and only takes a zoom slot.
    property Item appMenuButton: null
    readonly property bool _appMenuLeads: DockSettings.appMenuPosition === 0
    readonly property int _leadingSlots: appMenuButton && _appMenuLeads ? 1 : 0
    // The pointer or the keyboard selection is on the button.
    property bool appMenuHovered: false
    onAppMenuButtonChanged: if (!appMenuButton) appMenuHovered = false
    onAppMenuHoveredChanged: {
        tooltipTimer.stop()
        tooltipItem.show = false
    }

    // The hovered dock entry, task or app menu button.
    readonly property Item hoveredItem: {
        let revision = dockRepeater.layoutRevision // itemAt() is not observable
        if (appMenuHovered) return appMenuButton
        return hoveredIndex >= 0 && hoveredIndex < dockRepeater.count ? dockRepeater.itemAt(hoveredIndex) : null
    }

    // Hover and focus handling address the button as the entry next to the
    // task at its end of the dock: -1, or the task count.
    readonly property int _appMenuEntry: _appMenuLeads ? -1 : dockRepeater.count
    readonly property int _firstEntry: appMenuButton && _appMenuLeads ? -1 : 0
    readonly property int _lastEntry: appMenuButton && !_appMenuLeads ? dockRepeater.count : dockRepeater.count - 1
    function _entryItem(entry) {
        return appMenuButton && entry === _appMenuEntry ? appMenuButton : dockRepeater.itemAt(entry)
    }
    // As above, for the pointer. While the button fades in, the task sliding
    // out of its slot is what the user sees there.
    function _hitEntryItem(entry) {
        const item = _entryItem(entry)
        return !item || item.leaving || (item === appMenuButton && item.appearing) ? null : item
    }
    function _setHoveredEntry(entry) {
        _selectionLost = false
        let onButton = appMenuButton !== null && entry === _appMenuEntry
        hoveredIndex = onButton ? -1 : entry
        appMenuHovered = onButton
        hoveredName = _entryItem(entry)?.displayName ?? ""
    }
    function _clearHoveredEntry() {
        hoveredIndex = -1
        appMenuHovered = false
        hoveredName = ""
    }

    // A popup of this dock has the keyboard.
    readonly property bool _popupOpen: AppMenu.open || DockStack.open
    // Show the folder at @p index next to its icon.
    function _openStack(index) {
        const item = dockRepeater.itemAt(index)
        if (!item) return
        const id = DockModel.itemId(index)
        // The popup takes the keyboard over from the dock.
        if (keyboardNavigating) endKeyboardNavigation(false)
        tooltipTimer.stop()
        tooltipItem.show = false
        DockStack.show(id, _restCentre(item))
    }

    // Also called by DockShell for the global shortcut.
    function toggleAppMenu() {
        if (!appMenuButton) return
        // The menu takes the keyboard over from the dock
        if (keyboardNavigating)
            endKeyboardNavigation(false)
        tooltipTimer.stop()
        tooltipItem.show = false
        AppMenu.toggle((DockView.isVertical ? dockPanel.restY : dockPanel.restX)
                       + appMenuButton.itemCenterX)
    }

    // Keyboard navigation state
    property bool keyboardNavigating: false

    // The item the left button went down on: { windows, launcher, badge, x, y,
    // id, extra }. Rows can shift, or show another item, before the release.
    property var _pressed: null

    // Identity of the task at hoveredIndex. Rows shift while the keyboard
    // selection rests; the selection stays with its task.
    property var _selectedWindows: []
    property url _selectedLauncher: ""
    property string _selectedId: "" // of an item that is no task
    // The selected task is gone. Its identity is kept: when the last window of
    // a pinned application closes, its launcher appears only afterwards.
    property bool _selectionLost: false
    onHoveredIndexChanged: {
        if (hoveredIndex >= 0) _selectionLost = false
        if (!_selectionLost) _rememberSelection()
    }
    function _rememberSelection() {
        _selectedWindows = hoveredIndex >= 0 ? DockModel.windowIds(hoveredIndex) : []
        _selectedLauncher = hoveredIndex >= 0 ? DockModel.launcherUrl(hoveredIndex) : ""
        _selectedId = hoveredIndex >= 0 ? DockModel.itemId(hoveredIndex) : ""
    }
    function _followSelection() {
        if (!keyboardNavigating || (hoveredIndex < 0 && !_selectionLost)) return
        // -1 when the task is gone: keys must not reach its neighbour.
        const row = DockModel.findItem(_selectedWindows, _selectedLauncher, _selectedId)
        _selectionLost = row < 0
        if (row !== hoveredIndex)
            hoveredIndex = row
        else if (row >= 0)
            _rememberSelection() // windows of a group come and go
        Qt.callLater(_anchorSelection)
    }
    // Zoom around the selected item, once delegates and layout are current.
    function _anchorSelection() {
        if (!keyboardNavigating) return
        const item = hoveredItem
        hoveredName = item?.displayName ?? ""
        _zoomActive = item !== null
        dockPanel.mouseX = item ? item.itemCenterX : -1
        dockPanel.mouseY = item ? dockRow.y + item.height / 2 : -1
    }

    focus: true
    Keys.enabled: DockView.shown

    // Dock movement and model relayout can emit several geometry changes.
    // Debounce them until the stable slots settle; hover zoom transforms do
    // not participate in this refresh.
    function scheduleDelegateGeometryRefresh() {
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
        if (hoveredIndex < 0 && !appMenuHovered) return
        _hoverRehitPending = true
        scheduleDelegateGeometryRefresh()
    }
    function _runHoverRehit() {
        if (!_hoverRehitPending || _menuHeld) return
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
        _rememberSelection()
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
            root._anchorSelection()
            root._runHoverRehit()
            root._followPreviewedItem()
            externalDropArea.recheck()
        }
    }

    Connections {
        target: DockVisibility
        function onDockVisibleChanged() {
            root.scheduleDelegateGeometryRefresh()
        }
    }

    // --- Minimized windows with an item of their own ---
    // The item appears when its window is minimized, but the compositor's
    // animation starts at once. So every open window has the place its item
    // will get as its target beforehand, wherever the dock is now: both this
    // and the items' own places are where the layout comes to rest.
    readonly property rect _nextTileSlot: DockModel.nextTileIndex < 0 ? Qt.rect(0, 0, 0, 0)
        : _iconSlot(DockModel.nextTileIndex, dockRepeater.count + 1, _shiftFor(dockRepeater.count + 1))
    on_NextTileSlotChanged: tileTargetTimer.restart()

    // Rows and places stay put under the pointer, and under dragged files, for
    // which the compositor reports no pointer.
    readonly property bool _itemsHeld: ((_pointerOnDock || _menuHeld) && !keyboardNavigating) || externalDropArea.containsDrag
    on_ItemsHeldChanged: if (!_itemsHeld) _heldShift = 0
    /// How far the held dock is off centre, once it has come to rest.
    property real _heldShift: 0
    // The dividers once a minimized window has an item, which is at the end.
    readonly property var _tileMargins: (taskZoneBoundary < 0 ? [] : [_launchersMargin])
        .concat(DockSettings.separateRest && dockRepeater.count > _restCount ? [_restMargin] : [])
    /// Icon size in a dock of @p count items, minimized windows among them.
    function _sizeFor(count) {
        // The answer depends on these as well.
        const inputs = [DockView.fitLength, DockSettings.shrinkToFit, DockView.wantedIconSize, _iconSize]
        return DockView.iconSizeFor(count + (appMenuButton ? 1 : 0), DockSettings.iconSpacing, _tileMargins, _endPadding)
    }
    function _dividerGap(size, margin) {
        return Dividers.space(size, margin) - DockSettings.iconSpacing
    }
    /// What the last of @p count items, a minimized window, adds to the length
    /// of the row: as the first item at the end it brings the divider.
    function _growthFor(count, size) {
        const othersAtEnd = _restCount + count - dockRepeater.count - 1 + (appMenuButton && !_appMenuLeads ? 1 : 0)
        const divides = DockSettings.separateRest && dockRepeater.count > _restCount && othersAtEnd <= 0
        return size + DockSettings.iconSpacing + (divides ? _dividerGap(size, _restMargin) : 0)
    }
    /// How far off centre a held dock of @p count items is, the last of them new.
    function _shiftFor(count) {
        const size = _sizeFor(count)
        // A dock that shrinks to fit moves its items anyway.
        if (!_itemsHeld || size < _sizeFor(1)) return 0
        const pitch = size + DockSettings.iconSpacing
        const extent = DockView.isVertical ? root.height : root.width
        const length = (count + (appMenuButton ? 1 : 0)) * pitch + _endPadding * 2
            + _tileMargins.reduce((sum, margin) => sum + _dividerGap(size, margin), 0)
        return Math.max(0, Math.min(_heldShift + _growthFor(count, size) / 2, (extent - length) / 2))
    }
    function _makeRoomFor(index) {
        _heldShift = _shiftFor(dockRepeater.count)
        // The Flow would only grow with the next frame, and the panel then
        // follow a frame behind the shift that keeps the items in place.
        dockRow.forceLayout()
        // The Flow does not animate while the dock is zoomed.
        if (!dockPanel.mouseInside) return
        arrivalAnimation.from = _growthFor(dockRepeater.count, _iconSize)
        arrivalAnimation.restart()
        for (let i = index + 1; i < dockRepeater.count; ++i)
            dockRepeater.itemAt(i)?.settleFrom(-_slotPitch)
    }

    /// Icon square of item @p index in a dock of @p count items that is
    /// @p shift off centre, at rest, in root coordinates.
    function _iconSlot(index, count, shift) {
        const size = _sizeFor(count)
        const pitch = size + DockSettings.iconSpacing
        // The items at the end begin at the same place without the next one.
        const restStart = DockSettings.separateRest && dockRepeater.count > _restCount ? dockRepeater.count - _restCount : -1
        const launchersGap = taskZoneBoundary < 0 ? 0 : _dividerGap(size, _launchersMargin)
        const restGap = restStart < 0 ? 0 : _dividerGap(size, _restMargin)
        const extent = DockView.isVertical ? root.height : root.width
        const content = (count + (appMenuButton ? 1 : 0)) * pitch - DockSettings.iconSpacing + launchersGap + restGap
        const along = (extent - content) / 2 + shift + (index + _leadingSlots) * pitch
            + (index >= taskZoneBoundary ? launchersGap : 0) + (index >= restStart ? restGap : 0)
        // Indicators stand at the screen edge, and smaller icons beside them.
        const indicators = 4 + Kirigami.Units.smallSpacing
        const smaller = _iconSize - size
        return DockView.isVertical
            ? Qt.rect(dockPanel.restX + dockRow.x + (DockView.edge === 2 ? indicators : smaller), along, size, size)
            : Qt.rect(along, dockPanel.restY + dockRow.y + (DockView.edge === 0 ? indicators : smaller), size, size)
    }

    Item {
        id: tileTargetItem
        visible: false
    }

    // After the row change that moved the place is through.
    Timer {
        id: tileTargetTimer
        interval: 0
        onTriggered: {
            for (let i = 0; i < dockRepeater.count; ++i)
                dockRepeater.itemAt(i)?.publishDelegateGeometry()
        }
    }

    Connections {
        target: DockModel.minimizedWindows
        function onTargetsOutdated() {
            root.scheduleDelegateGeometryRefresh()
        }
        function onEnabledChanged() {
            root.scheduleDelegateGeometryRefresh()
        }
    }

    Loader {
        active: DockModel.minimizedWindows.enabled
        sourceComponent: WindowTiles {
            // Counted with the smallest icons if the dock may shrink.
            capacity: {
                const inputs = [DockView.fitLength, DockSettings.shrinkToFit, root._iconSize]
                return DockView.rowCapacity(DockSettings.iconSpacing, root._tileMargins, root._endPadding) - (root.appMenuButton ? 1 : 0)
            }
            iconSize: root._iconSize * root._maxZoomFactor
            held: root._itemsHeld
        }
    }

    onXChanged: scheduleDelegateGeometryRefresh()
    onYChanged: scheduleDelegateGeometryRefresh()
    onWidthChanged: scheduleDelegateGeometryRefresh()
    onHeightChanged: scheduleDelegateGeometryRefresh()
    Component.onCompleted: scheduleDelegateGeometryRefresh()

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
        if (dockRepeater.count > 0 || appMenuButton) {
            _followSelection() // the pointer's row can have shifted
            if (!hoveredItem)
                _setHoveredEntry(dockRepeater.count > 0 ? 0 : _appMenuEntry)
            // Set zoom position to the focused item's center
            let item = hoveredItem
            if (item) {
                dockPanel.mouseX = item.itemCenterX
                dockPanel.mouseY = dockRow.y + item.height / 2
                dockPanel.pointerInZone = true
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

    // The task of a closed app that starts comes in at the end of the dock.
    // Give it the place of that app before any frame shows it there.
    property bool _settleBeforeFrame: false
    Connections {
        target: root.Window.window
        enabled: root._settleBeforeFrame
        function onAfterAnimating() {
            root._settleBeforeFrame = false
            DockModel.settleRows()
            dockRow.forceLayout()
        }
    }

    // restoreFocus=false when a task was just activated: that activation
    // already moves focus, returning it would override the user's choice.
    function endKeyboardNavigation(restoreFocus = true) {
        keyboardNavigating = false
        _selectionLost = false
        _clearHoveredEntry()
        _zoomActive = false
        dockPanel.pointerInZone = false
        DockVisibility.setKeyboardActive(false, restoreFocus)
    }

    // Pointer motion anywhere on screen ends keyboard navigation. Motion over
    // the dock is also seen by dockMouseArea.onPositionChanged; motion over
    // other windows reaches the dock only through KWin.
    Connections {
        target: DockVisibility
        function onPointerMovedDuringKeyboardNavigation() {
            if (!root.keyboardNavigating)
                return
            PreviewController.endPreviewKeyboardNav()
            root.endKeyboardNavigation()
        }
    }

    function navigateItem(delta) {
        keyboardNavigating = true
        _hoverReconciling = false
        let count = dockRepeater.count
        if (count === 0 && !appMenuButton) return

        let entry
        if (!hoveredItem)
            entry = count === 0 ? _appMenuEntry : delta > 0 ? 0 : count - 1
        else
            entry = (appMenuHovered ? _appMenuEntry : hoveredIndex) + delta
        _setHoveredEntry(Math.max(_firstEntry, Math.min(_lastEntry, entry)))

        // Reuse zoom logic: move the zoom cursor to the focused item's rest center
        let item = hoveredItem
        if (item) {
            dockPanel.mouseX = item.itemCenterX
            dockPanel.mouseY = dockRow.y + item.height / 2
            dockPanel.pointerInZone = true
            _zoomActive = true

            // Announce to screen reader
            let msg = item.displayName
            if (item.accessibleDescription)
                msg += ", " + item.accessibleDescription
            if (!appMenuHovered)
                msg += ", " + i18nc("@info:whatsthis item in a list: position and count", "%1 of %2", hoveredIndex + 1, count)
            Accessible.announce(msg, Accessible.Polite)
        }
    }

    // Announce preview thumbnail navigation (called after C++ state changes)
    function announcePreviewThumbnail() {
        let title = PreviewController.focusedThumbnailTitle()
        if (!title) return
        let msg = title
        if (PreviewController.focusedThumbnailIsActive())
            msg += ", " + i18nc("@info state of an app in the dock", "Active")
        if (PreviewController.focusedThumbnailIsMinimized())
            msg += ", " + i18nc("@info state of an app in the dock", "Minimized")
        msg += ", " + i18nc("@info:whatsthis item in a list: position and count", "%1 of %2",
            PreviewController.focusedThumbnailIndex + 1,
            PreviewController.previewThumbnailCount())
        Accessible.announce(msg, Accessible.Polite)
    }

    // What a key does to the media of the open preview popup, or null:
    // { possible, run, message }. The message tells the state after the key.
    function _mediaCommand(key) {
        const media = PreviewController.media
        const playback = (run, plays) => ({
            possible: media.canPlayPause, run: run,
            message: plays ? i18nc("@info media state", "Playing") : i18nc("@info media state", "Paused")
        })
        const skip = seconds => ({ possible: media.canSeek, run: () => media.seekBy(seconds) })
        const louder = percent => ({
            possible: media.volumeWritable, run: () => media.adjustVolume(percent),
            message: () => i18nc("@info:status volume in percent", "Volume %1%", media.volume)
        })
        const commands = [
            [[Qt.Key_Space, Qt.Key_MediaTogglePlayPause], () => playback(() => media.playPause(), !media.playing)],
            [[Qt.Key_MediaPlay], () => media.playing ? { possible: true } : playback(() => media.play(), true)],
            [[Qt.Key_MediaPause], () => media.playing ? playback(() => media.pause(), false) : { possible: media.hasPlayer }],
            [[Qt.Key_J], () => skip(-10)],
            [[Qt.Key_L], () => skip(10)],
            [[Qt.Key_MediaPrevious], () => ({ possible: media.canGoPrevious, run: () => media.previous() })],
            [[Qt.Key_MediaNext], () => ({ possible: media.canGoNext, run: () => media.next() })],
            [[Qt.Key_Minus, Qt.Key_VolumeDown], () => louder(-5)],
            [[Qt.Key_Plus, Qt.Key_Equal, Qt.Key_VolumeUp], () => louder(5)],
            [[Qt.Key_M, Qt.Key_VolumeMute], () => ({
                possible: media.hasAudio, run: () => media.toggleMute(),
                message: media.muted ? i18n("Audio unmuted") : i18nc("@info state of an app in the dock", "Audio muted")
            })],
        ]
        const found = commands.find(([keys]) => keys.includes(key))
        return found ? found[1]() : null
    }

    // Returns whether the key was one for the media that the application supports.
    function _runMediaKey(key) {
        const command = DockSettings.previewMediaControls ? _mediaCommand(key) : null
        if (!command?.possible) return false
        command.run?.()
        const message = typeof command.message === "function" ? command.message() : command.message
        if (message) Accessible.announce(message, Accessible.Polite)
        return true
    }

    // Whether the item has something to show in the popup: windows, or media
    // of an application without one.
    function _canPreview(index) {
        if (DockModel.windowIds(index).length > 0)
            return true
        return DockSettings.previewMediaControls
            && DockModel.media.hasMedia(DockModel.windowIds(index), DockModel.launcherUrl(index))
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
        if (PreviewController.previewKeyboardActive) {
            // Thumbnail navigation follows dock axis (Left/Right for horizontal, Up/Down for vertical)
            let thumbPrev = DockView.isVertical ? Qt.Key_Up : Qt.Key_Left
            let thumbNext = DockView.isVertical ? Qt.Key_Down : Qt.Key_Right
            if (_runMediaKey(event.key)) {
                event.accepted = true
                return
            }

            // Return to dock: key toward the dock edge
            let backKey = DockView.isVertical
                ? (DockView.edge === 2 ? Qt.Key_Left : Qt.Key_Right)
                : (DockView.edge === 0 ? Qt.Key_Up : Qt.Key_Down)

            // A list goes up and down. Past its end the key does what it does for
            // pictures: toward the dock it leads back there.
            if (PreviewController.listed && (event.key === Qt.Key_Up || event.key === Qt.Key_Down)) {
                const step = event.key === Qt.Key_Up ? -1 : 1
                const next = PreviewController.focusedThumbnailIndex + step
                if (next >= 0 && next < PreviewController.previewThumbnailCount()) {
                    PreviewController.navigatePreviewThumbnail(step)
                    announcePreviewThumbnail()
                    event.accepted = true
                    return
                }
            }

            switch (event.key) {
            case thumbPrev:
                PreviewController.navigatePreviewThumbnail(-1)
                announcePreviewThumbnail()
                event.accepted = true
                break
            case thumbNext:
                PreviewController.navigatePreviewThumbnail(1)
                announcePreviewThumbnail()
                event.accepted = true
                break
            case Qt.Key_Return:
            case Qt.Key_Enter:
                if (PreviewController.previewThumbnailCount() > 0)
                    PreviewController.activatePreviewThumbnail()
                else // only media controls
                    DockActions.activate(PreviewController.parentIndex)
                endKeyboardNavigation(false)
                event.accepted = true
                break
            case Qt.Key_Delete:
                PreviewController.closePreviewThumbnail()
                announcePreviewThumbnail()
                event.accepted = true
                break
            case Qt.Key_Escape:
            case backKey:
                // Return to dock navigation (keep preview visible)
                PreviewController.endPreviewKeyboardNav()
                event.accepted = true
                break
            }
            return
        }

        // Normal dock navigation — keys depend on orientation
        let navPrev = DockView.isVertical ? Qt.Key_Up : Qt.Key_Left
        let navNext = DockView.isVertical ? Qt.Key_Down : Qt.Key_Right
        // Preview open key: perpendicular to dock axis, away from edge
        let previewKey = DockView.isVertical
            ? (DockView.edge === 2 ? Qt.Key_Right : Qt.Key_Left)   // Left→Right, Right→Left
            : (DockView.edge === 0 ? Qt.Key_Down : Qt.Key_Up)      // Top→Down, Bottom→Up (was Key_Down for bottom)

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
            if (appMenuHovered) {
                toggleAppMenu()
            } else if (hoveredIndex >= 0) {
                DockActions.activate(hoveredIndex)
                endKeyboardNavigation(false)
            }
            event.accepted = true
            break
        case Qt.Key_Escape:
            // If preview is visible, hide it first
            if (PreviewController.visible) {
                PreviewController.hidePreview()
            }
            endKeyboardNavigation()
            event.accepted = true
            break
        case previewKey:
            // Open preview for the focused item (if it has windows or media);
            // not for a held hover that still awaits its post-menu reconcile.
            if (hoveredIndex >= 0 && !_hoverHeld && _canPreview(hoveredIndex)) {
                let item = dockRepeater.itemAt(hoveredIndex)
                if (item) {
                    showPreviewForItem(hoveredIndex, item)
                    PreviewController.startPreviewKeyboardNav()
                    announcePreviewThumbnail()
                }
            }
            event.accepted = true
            break
        case Qt.Key_VolumeMute:
        case Qt.Key_M:
            if (dockRepeater.itemAt(hoveredIndex)?.toggleMute())
                event.accepted = true
            break
        case Qt.Key_Menu:
            if (hoveredIndex >= 0 && !(event.modifiers & Qt.ShiftModifier)) {
                DockContextMenu.showForTask(hoveredIndex)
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
    // As in the macOS Dock: moving a pressed icon picks it up at once, its slot
    // becomes a gap that follows it while the other icons slide aside, and it
    // flies into the gap when let go. Off the dock the gap closes; an app stays
    // in the dock unless the icon was held there until "Remove" showed.
    property Item _pressedItem: null  // held down, not picked up yet
    property point _pressPoint: Qt.point(0, 0)
    property point _pressGrab: Qt.point(0, 0)  // _pressPoint from the icon's centre, at rest size
    property Item _dragItem: null  // picked up; null as soon as its app goes away
    readonly property bool _dragActive: _dragItem !== null
    readonly property int _dragSourceIndex: _dragItem ? _dragItem.index : -1
    property int _dragTargetIndex: -1  // slot the gap is at
    property bool _dragOutside: false
    property bool _pressConsumed: false  // the press was a drag, the menu's or the app menu button's: not a click
    // The item is gone, and what slides into its place was not meant.
    Connections {
        target: root._pressedItem ?? root._dragItem
        function onIndexChanged() {
            if (target.index >= 0) return
            root._pressConsumed = true
            root._releasePress()
            root._dragItem = null
        }
    }
    // Nothing may move by itself under a dragged icon or file.
    readonly property bool _holdsRows: (_dragActive && !_dropping) || externalDropArea.containsDrag
    on_HoldsRowsChanged: DockModel.holdRows(_holdsRows)
    Component.onDestruction: if (_holdsRows) DockModel.holdRows(false)
    // A drop moves icons to new slots under the shifts that already show them
    // there: nothing may animate while the two are swapped.
    property bool _dropping: false
    readonly property real _slotPitch: root._iconSize + DockSettings.iconSpacing

    // Holds the dock open and grabs the keyboard for Escape.
    on_DragActiveChanged: {
        DockVisibility.setDragActive(_dragActive)
        if (_dragActive) return
        if (!_dropping) _heldRestCount = -1
        _dragOutside = false
        _dragTargetIndex = -1
        // The app went away while its icon was held.
        if (dragGhost.shown && !dragGhost.hiddenItem && !_dropping) dragGhost.vanish()
    }
    on_DragOutsideChanged: if (!_dragOutside) dragGhost.removing = false

    Timer {
        id: holdMenuTimer
        // In steps: after a stall only one is due, and the motion that queued
        // up meanwhile starts the drag before the next.
        property int stepsLeft: 0
        interval: Application.styleHints.mousePressAndHoldInterval / 4
        repeat: true
        onTriggered: {
            if (--stepsLeft > 0) return
            stop()
            if (!root._pressedItem) return
            let index = root._pressedItem.index
            root._pressedItem = null
            root._pressConsumed = true
            DockContextMenu.showForTask(index)
            // The menu gets the button's release. Without one the area would
            // miss the next press, so make it give up this one: hiding it ends
            // the grab (its own `enabled` does not).
            dockMouseArea.givingUpPress = true
            dockMouseArea.givingUpPress = false
        }
    }

    // Letting go too early puts the icon back instead of removing it.
    Timer {
        id: removeTimer
        interval: 400
        running: root._dragOutside && DockModel.isRemovable(root._dragSourceIndex)
        onTriggered: dragGhost.removing = true
    }

    function _pressItem(target, x, y) {
        const item = target.item
        _pressedItem = item
        _pressPoint = Qt.point(x, y)
        const point = _pointOn(target, x, y)
        _pressGrab = Qt.point(point.x - item.iconCentre.x, point.y - item.iconCentre.y)
        holdMenuTimer.stepsLeft = 4
        holdMenuTimer.restart()
    }

    function _releasePress() {
        holdMenuTimer.stop()
        _pressedItem = null
    }

    function _startDrag(x, y) {
        let item = _pressedItem
        _releasePress()
        _pressConsumed = true
        dragGhost.pointer = Qt.point(x, y)
        dragGhost.lift(item, _pressGrab)
        _dragTargetIndex = item.index
        _dragItem = item
        tooltipItem.show = false
        tooltipTimer.stop()
        PreviewController.hidePreview()
        DockView.showDragLayer()
    }

    function _moveDrag(x, y) {
        dragGhost.pointer = Qt.point(x, y)
        let centre = dragGhost.restCentre
        let vertical = DockView.isVertical
        let primary = vertical ? centre.y : centre.x

        // How far the icon's centre is off the panel, to the sides or away
        // from the screen edge. Coming back takes less, so that it cannot flicker.
        let start = vertical ? dockPanel.y : dockPanel.x
        let extent = vertical ? dockPanel.height : dockPanel.width
        let distance = Math.max(start - primary, primary - (start + extent))
        switch (DockView.edge) {
        case 0: distance = Math.max(distance, centre.y - (dockPanel.y + dockPanel.height)); break
        case 1: distance = Math.max(distance, dockPanel.y - centre.y); break
        case 2: distance = Math.max(distance, centre.x - (dockPanel.x + dockPanel.width)); break
        case 3: distance = Math.max(distance, dockPanel.x - centre.x); break
        }
        _dragOutside = distance > root._iconSize * (_dragOutside ? 0.7 : 1.0)
        _dragTargetIndex = computeDropIndex(primary)
        if (_dragItem?.isTrash) {
            const appsEnd = dockRepeater.count - DockModel.restCount
            const leaves = !_dragOutside && _dragItem.index >= appsEnd && _dragTargetIndex < appsEnd
            _heldRestCount = DockModel.restCount - (leaves ? 1 : 0)
        }
    }

    // The button was let go.
    function _endDrag() {
        let item = _dragItem
        let target = dockRepeater.itemAt(_dragTargetIndex)
        if (_dragOutside && dragGhost.removing) {
            let launcher = DockModel.launcherUrl(item.index)
            if (item.model.IsWindow || item.model.IsStartup) {
                // A running app stays, unpinned (see onLanded).
                dragGhost.land(item)
                _unpinUrl = launcher
                _dragItem = null
            } else {
                let count = dockRepeater.count
                let source = -1
                _rearrange(function() {
                    source = item.index
                    if (item.extraKind) DockActions.removeItem(source)
                    else DockActions.removeLauncher(launcher)
                    return dockRepeater.count < count
                }, order => order.splice(source, 1))
                let kept = dockRepeater.count === count ? dockRepeater.itemAt(source) : null
                if (kept) dragGhost.land(kept)
                else dragGhost.vanish()
            }
        } else if (_dragOutside || !target || target === item) {
            cancelDrag()
        } else {
            let name = item.displayName
            let behind = target.index > item.index
            let from = -1
            let to = -1
            let slot = _rearrange(function() {
                from = item.index
                to = target.index
                if (dockRepeater.itemAt(from) !== item || dockRepeater.itemAt(to) !== target) return false
                if (behind && from > to) ++to
                else if (!behind && from < to) --to
                return from !== to && DockActions.moveTask(from, to)
            }, order => order.splice(to, 0, order.splice(from, 1)[0]))
            if (slot >= 0) {
                Accessible.announce(i18n("Moved %1 to position %2", name, slot + 1), Accessible.Polite)
            }
            let landing = dockRepeater.itemAt(slot >= 0 ? slot : from)
            if (landing) dragGhost.land(landing)
            else dragGhost.vanish()
        }
    }

    // Change the model rows with @p change and end the drag, without a visible
    // step: every icon starts from where it was drawn. @p reorder applies the
    // same change to the list of those places. Returns the new row of the
    // dragged icon, or -1 when no row changed or the icon is gone.
    function _rearrange(change, reorder) {
        let items = []
        let drawn = []
        for (let i = 0; i < dockRepeater.count; i++) {
            let item = dockRepeater.itemAt(i)
            // The dragged icon is not in its slot; the ghost brings it there.
            items.push(item)
            drawn.push(item && item !== _dragItem ? _drawnSlotStart(item) : null)
        }
        _dropping = true
        // Rows that waited for the end of the drag move first.
        DockModel.settleRows()
        const kind = item => item?.isTrash ? 2 : item?.extraKind ? 1 : 0
        let places = []
        for (let i = 0; i < dockRepeater.count; i++) {
            const item = dockRepeater.itemAt(i)
            places.push({ start: drawn[items.indexOf(item)] ?? null, kind: kind(item), dragged: item === _dragItem })
        }
        let slot = -1
        if (change()) {
            reorder(places)
            // A closed app dropped among the pinned ones is a task now.
            const dragged = places.findIndex(place => place.dragged)
            if (places[dragged]?.kind === 1) places[dragged].kind = kind(dockRepeater.itemAt(dragged))
            // The other items are in front of Trash while it is last, else
            // behind it: a drop can make the two change places.
            const ofKind = [0, 1, 2].map(k => places.filter(place => place.kind === k))
            places = []
            for (let i = 0; i < dockRepeater.count; i++)
                places.push(ofKind[kind(dockRepeater.itemAt(i))].shift())
            slot = places.findIndex(place => place?.dragged)
        }
        _dragItem = null
        dockRow.forceLayout()
        for (let i = 0; i < dockRepeater.count; i++) {
            let item = dockRepeater.itemAt(i)
            const start = places[i]?.start ?? null
            if (item && start !== null)
                item.settleFrom(start - (_drawnSlotStart(item) - item.settleShift))
        }
        _dropping = false
        _heldRestCount = -1
        return slot
    }

    // Slot start of an item as shown during a drag, in root coordinates.
    function _drawnSlotStart(item) {
        return (DockView.isVertical ? dockPanel.y : dockPanel.x)
            + _primaryRestSlotStart(item) + item.dragShift + item.settleShift
    }

    // How far slot @p index gives way to the gap of the dragged icon.
    function _gapShift(index) {
        let source = _dragSourceIndex
        if (source < 0 || index === source) return 0
        // Closed gap: the shorter row stays centered.
        if (_dragOutside) return index < source ? _slotPitch / 2 : -_slotPitch / 2
        if (index > source && index <= _dragTargetIndex) return -_slotPitch
        if (index < source && index >= _dragTargetIndex) return _slotPitch
        return 0
    }

    // Launcher of a running app, to remove once its icon is back in the dock.
    // Not the item: the app may quit meanwhile.
    property url _unpinUrl

    // Cancel an active internal drag without reordering (Escape). The button is
    // still held: _pressConsumed stays set so the eventual release is not a click.
    function cancelDrag() {
        _releasePress()
        if (!_dragActive) return
        dragGhost.land(_dragItem)
        _dragItem = null
        // Hover did not follow the drag; zoom where the pointer is now.
        if (_pointerOnDock) {
            trackPointer(_pointerRootX, _pointerRootY)
            dockPanel.placeZoom(dockPanel.mouseX)
        }
    }

    // Return an item's unscaled rest-slot start in dockPanel coordinates.
    // The primary axis includes the allocated separator slot; the secondary
    // axis intentionally remains the Flow coordinate.
    function _primaryRestSlotStart(item) {
        return DockView.isVertical
            ? dockRow.y + item.y + item.restOffset
            : dockRow.x + item.x + item.restOffset
    }


    // Whether the drag source may be dropped on item @p i. With separate zones
    // a task stays among its own kind; Trash can go anywhere.
    function _acceptsReorder(i) {
        const source = root._dragSourceIndex
        const appsEnd = dockRepeater.count - DockModel.restCount
        if (DockSettings.separateRest && source < appsEnd && i >= appsEnd && source !== DockModel.trashIndex)
            return false
        if (!DockSettings.separateLaunchers || source === DockModel.trashIndex)
            return true
        const sourcePinned = DockModel.isPinned(source)
        if (i === DockModel.trashIndex)
            return taskZoneBoundary < 0 || (i < taskZoneBoundary) === sourcePinned
        return DockModel.isPinned(i) === sourcePinned
    }

    // Compute the target index where the dragged item would be inserted.
    // Compares the pointer with each icon's rest centre (including the source so
    // that dropping near the original position keeps the item in place).
    // Closed apps stand among the tasks and can go to any of them. Other items
    // that are no tasks stay behind them: a task over them goes behind the last
    // task, and Trash behind the items. They are ordered among their own.
    function computeDropIndex(globalMousePos) {
        const vertical = DockView.isVertical
        const panelPos = globalMousePos - (vertical ? dockPanel.y : dockPanel.x)
        let best = -1
        let bestDist = Infinity
        let lastTask = -1 // that accepts the dragged item
        for (let i = 0; i < dockRepeater.count; i++) {
            let item = dockRepeater.itemAt(i)
            if (!item) continue
            if (_dragItem?.isRecent) {
                if (item.isTrash || (item.extraKind && !item.isRecent)) continue
            } else if (_dragItem?.extraKind) {
                if (item.extraKind !== _dragItem.extraKind) continue
            } else if (!item.extraKind || item.isRecent) {
                if (!_acceptsReorder(i)) continue
                if (!item.isTrash && !(item.isRecent && _dragItem?.isTrash)) lastTask = i
            }
            let d = Math.abs(panelPos - _primaryRestSlotStart(item) - (vertical ? item.height : item.width) / 2)
            if (d < bestDist) { bestDist = d; best = i }
        }
        if (_dragItem?.isTrash)
            return best > lastTask || (best === lastTask && _dragSourceIndex < best) ? dockRepeater.count - 1 : best
        const over = dockRepeater.itemAt(best)
        return !_dragItem?.extraKind && over?.extraKind && !over.isRecent ? lastTask : best
    }

    // Icon under an external drag at @p pos on the primary axis, in dockPanel
    // coordinates (unscaled hit test).
    function computeExternalDropIndex(pos) {
        for (let i = 0; i < dockRepeater.count; i++) {
            let item = dockRepeater.itemAt(i)
            // Of the items that are no tasks, only folders take files.
            if (!item || (item.extraKind && !item.isFolder)) continue
            let start = _primaryRestSlotStart(item)
            if (pos >= start && pos <= start + (DockView.isVertical ? item.height : item.width)) return i
        }
        return -1
    }

    // Between which items a new folder or file can go: the places in front of
    // and behind each of those there are, else the one behind the running apps.
    // On the primary axis, in dockPanel coordinates.
    function _stackEdges() {
        const vertical = DockView.isVertical
        const half = DockSettings.iconSpacing / 2
        const end = item => _primaryRestSlotStart(item) + (vertical ? item.height : item.width) + half
        const edges = []
        let last = null
        for (let i = 0; i < dockRepeater.count; i++) {
            const item = dockRepeater.itemAt(i)
            if (item?.extraKind !== "stack") continue
            edges.push(_primaryRestSlotStart(item) - half)
            last = item
        }
        if (last) return edges.concat([end(last)])
        const appsEnd = dockRepeater.count - DockModel.restCount
        const next = dockRepeater.itemAt(appsEnd) // minimized windows or Trash
        if (next) return [_primaryRestSlotStart(next) - half]
        last = dockRepeater.itemAt(appsEnd - 1)
        return [last ? end(last) : (vertical ? dockPanel.height : dockPanel.width) / 2]
    }

    // Which of these places files dragged over @p pos are for, or -1 when they
    // are for the item there. The places themselves are only as wide as the
    // spacing, so they take a quarter of the folders beside them, and of the
    // last app once the files were @p held there: a drop opens them with it.
    function stackPlaceAt(pos, held) {
        const edges = _stackEdges()
        let nearest = 0
        for (let i = 1; i < edges.length; i++) {
            if (Math.abs(edges[i] - pos) < Math.abs(edges[nearest] - pos)) nearest = i
        }
        // A divider in front of the end does not take the last app's part away.
        const gap = nearest === 0 && pos < edges[0] && DockModel.restCount > 0 ? restGap : 0
        const near = Math.abs(edges[nearest] - pos) - gap <= (_iconSize + DockSettings.iconSpacing * 2) / 4
        const item = dockRepeater.itemAt(computeExternalDropIndex(pos))
        return !item || (near && (item.isFolder || (held && !item.isTrash))) ? nearest : -1
    }

    function isDesktopFileUrl(url) {
        let str = url.toString()
        return str.endsWith(".desktop") || str.startsWith("applications:")
    }

    function _tryAutoPreview() {
        if (_hoverHeld || keyboardNavigating) return
        if (!DockSettings.previewEnabled) return
        if (hoveredIndex < 0 || PreviewController.visible) return
        if (_canPreview(hoveredIndex)) {
            tooltipItem.show = false
            tooltipTimer.stop()
            let item = dockRepeater.itemAt(hoveredIndex)
            if (item) showPreviewForItem(hoveredIndex, item)
        }
    }

    // Show the preview popup centred on the item's VISUAL (zoomed, pushed)
    // centre. The extent passed is the base icon extent so the popup anchors
    // symmetrically around the icon.
    function showPreviewForItem(index, item) {
        const ext = DockView.isVertical ? item.height : item.width
        PreviewController.showPreview(index, _settledCentre(item) - ext / 2, ext)
        _previewRestCentre = _restCentre(item)
    }

    // Where the previewed item rested when its popup was placed. Only a new
    // layout moves the popup, never the zoom.
    property real _previewRestCentre: 0
    function _restCentre(item) {
        return (DockView.isVertical ? dockPanel.restY : dockPanel.restX) + item.itemCenterX
    }
    // Global visual centre of the item once the zoom has eased in and has
    // caught up with the pointer or the keyboard. The popup stays where it is
    // put, so it must not go by where a running animation shows the icon.
    function _settledCentre(item) {
        const cursor = keyboardNavigating ? item.itemCenterX : dockPanel.mouseX
        const layout = dockPanel.zoomLayoutAt(cursor, dockPanel.mouseInside ? 1 : 0)
        const centre = _restCentre(item) + (layout.offsets?.[item.index + _leadingSlots] ?? 0)
        return DockView.isVertical ? root.mapToGlobal(0, centre).y : root.mapToGlobal(centre, 0).x
    }
    function _followPreviewedItem() {
        const item = PreviewController.visible ? dockRepeater.itemAt(PreviewController.parentIndex) : null
        if (!item || Math.abs(_restCentre(item) - _previewRestCentre) < 0.5) return
        const ext = DockView.isVertical ? item.height : item.width
        if (PreviewController.movePreview(_settledCentre(item) - ext / 2, ext))
            _previewRestCentre = _restCentre(item)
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
        if (DockView.isVertical) {
            restNear = dockRow.x + item.x
            extent = item.width
        } else {
            restNear = dockRow.y + item.y
            extent = item.height
        }
        // Edge 1 = Bottom, 3 = Right: far side pinned to the screen edge.
        let farPinned = DockView.edge === 1 || DockView.edge === 3
        if (farPinned) {
            let far = restNear + extent
            return { near: far - item.secondaryExtent(scale), far: far }
        }
        return { near: restNear, far: restNear + item.secondaryExtent(scale) }
    }

    // Span on the secondary axis that keeps the hover of an item: from its
    // resting place to where a running animation has lifted it.
    function _keptSpan(item, scale = item.currentScale) {
        const span = _secondarySpan(item, scale)
        const reach = item.drawnReach * scale
        if (DockView.edge === 1 || DockView.edge === 3)
            span.near -= reach
        else
            span.far += reach
        return span
    }

    // The part of it that shows the icon right now. An icon at rest includes
    // the strip of its indicator dots; a lifted one leaves that behind.
    function _drawnSpan(item, scale = item.currentScale) {
        const span = _keptSpan(item, scale)
        const lift = item.drawnReach - 2 * item.drawnSwell
        if (lift <= 0) return span
        const behind = lift * scale + item.secondaryExtent(scale) - root._iconSize * scale
        if (DockView.edge === 1 || DockView.edge === 3)
            span.far -= behind
        else
            span.near += behind
        return span
    }

    // The longest reach of the running icon animations at rest scale. Kept
    // here, so that pointer motion does not ask every icon.
    property real _animationReach: 0
    function _updateAnimationReach() {
        let reach = 0
        for (let i = 0; i < dockRepeater.count; ++i)
            reach = Math.max(reach, dockRepeater.itemAt(i)?.animationReach ?? 0)
        _animationReach = reach
    }

    property bool _previewTransferActive: false

    // The way from the item of an open preview to its popup, as rects in root
    // coordinates: every straight line from the item into the popup, in steps
    // of 8 px. It keeps the pointer's focus and the preview, and nothing else;
    // blank space must never activate a task.
    readonly property var _previewCorridor: {
        if (!PreviewController.visible || keyboardNavigating || _pressedItem || _dragActive
                || dockRepeater.layoutRevision < 0)
            return []
        const owner = dockRepeater.itemAt(PreviewController.parentIndex)
        if (!owner) return []
        const vertical = DockView.isVertical
        const farPinned = DockView.edge === 1 || DockView.edge === 3
        const surfaceDepth = vertical ? width : height
        const geometry = _geometryOf(owner)
        const centre = (vertical ? dockPanel.y : dockPanel.x) + owner.itemCenterX + geometry.offset
        const half = (root._iconSize * geometry.scale + DockSettings.iconSpacing) / 2
        const popupStart = vertical ? PreviewController.contentY : PreviewController.contentX
        const popupEnd = popupStart + (vertical ? PreviewController.contentHeight : PreviewController.contentWidth)
        // Distances from the screen edge: the resting item's end, the popup.
        const span = _secondarySpan(owner, 1)
        const panel = vertical ? dockPanel.x : dockPanel.y
        const from = farPinned ? surfaceDepth - panel - span.near : panel + span.far
        const to = Math.min(surfaceDepth, PreviewController.popupDistance)
        const rects = []
        for (let near = from; near < to; near += 8) {
            const far = Math.min(to, near + 8)
            const share = (far - from) / (to - from)
            const start = centre - half + Math.min(0, popupStart - centre + half) * share
            const end = centre + half + Math.max(0, popupEnd - centre - half) * share
            const across = farPinned ? surfaceDepth - far : near
            rects.push(vertical ? Qt.rect(across, start, far - near, end - start)
                                : Qt.rect(start, across, end - start, far - near))
        }
        return rects
    }
    on_PreviewCorridorChanged: dockPanel.reportPanelRect()

    function _inPreviewTransfer(x, y) {
        return _previewCorridor.some(r => x >= r.x && x <= r.x + r.width && y >= r.y && y <= r.y + r.height)
    }

    // The magnified icons that reach past the panel, as drawn, and narrow gaps
    // between them, in root coordinates. The rest of the zoom's reserve stays
    // click-through. In a dock at rest even a bouncing icon hardly leaves the
    // panel, so its animation does not touch the region.
    function _magnifiedRects() {
        if (dockPanel.zoomAmount <= 0) return []
        const vertical = DockView.isVertical
        const along = vertical ? dockPanel.y : dockPanel.x
        const across = vertical ? dockPanel.x : dockPanel.y
        const panelScale = 1 + Kirigami.Units.largeSpacing / (root._iconSize + 4 + Kirigami.Units.smallSpacing)
        const rects = []
        const add = (start, end, span) => rects.push(vertical
            ? Qt.rect(across + span.near, along + start, span.far - span.near, end - start)
            : Qt.rect(along + start, across + span.near, end - start, span.far - span.near))
        let previousEnd = NaN
        let previousSpan = null
        for (let i = _firstEntry; i <= _lastEntry; ++i) {
            const item = _entryItem(i)
            if (!item) continue
            const scale = item.currentScale
            if (item.leaving || (scale <= panelScale && item.drawnReach <= 0)) {
                previousSpan = null
                continue
            }
            const half = (root._iconSize / 2 + item.drawnSwell) * scale
            const centre = item.itemCenterX + item.currentOffset
            const span = _drawnSpan(item)
            add(centre - half, centre + half, span)
            // The pointer keeps the zoom while it crosses from icon to icon.
            const gap = previousSpan ? centre - half - previousEnd : 0
            if (gap > 0 && gap <= 8)
                add(previousEnd, centre - half, previousSpan.far - previousSpan.near < span.far - span.near ? previousSpan : span)
            previousEnd = centre + half
            previousSpan = span
        }
        return rects
    }

    // Read for every icon at every step of the zoom; DockView looks them up in
    // the configuration of the screen each time.
    readonly property int _iconSize: DockView.iconSize
    readonly property real _maxZoomFactor: DockView.maxZoomFactor

    // Past double size neighbours overlap widely: the larger one is in front.
    function _stackingOrder(item, foremost) {
        return foremost ? 100 : _maxZoomFactor > 2 ? item.currentScale : 0
    }

    // How far a fully magnified item reaches past its rest cell (icon and
    // indicator space, see DockItem.secondaryExtent()), away from the screen
    // edge.
    readonly property real _zoomExtension: root._iconSize * (root._maxZoomFactor - 1.0)
        + (4 + Kirigami.Units.smallSpacing) * (Math.min(root._maxZoomFactor, 2) - 1.0)

    // Map root coordinates onto primary (along dock) and secondary (depth)
    // coordinates for the shared hover/zoom hit test.
    function trackPointer(x, y) {
        // The context menu holds the zoom anchor (see _hoverHeld).
        if (_hoverHeld) return
        let anchorX = dockPanel.mouseX
        let anchorY = dockPanel.mouseY
        let anchorInZone = dockPanel.pointerInZone
        let zoomActive = _zoomActive
        let wasTransfer = _previewTransferActive
        _previewTransferActive = false
        let zoomExtension = _zoomExtension + _animationReach * root._maxZoomFactor

        if (DockView.isVertical) {
            // Vertical: primary = Y screen axis, secondary = X screen axis
            let panelNear = dockPanel.x
            let panelFar = dockPanel.x + dockPanel.width
            let inZone = (DockView.edge === 2)
                ? (x >= panelNear && x <= panelFar + zoomExtension)    // Left
                : (x >= panelNear - zoomExtension && x <= panelFar)    // Right
            if (inZone) {
                dockPanel.mouseX = y - dockPanel.y   // primary = Y
                dockPanel.pointerInZone = true
                dockPanel.mouseY = x - dockPanel.x   // secondary = X
            } else {
                dockPanel.pointerInZone = false
            }
        } else {
            // Horizontal: primary = X screen axis, secondary = Y screen axis
            let panelTop = dockPanel.y
            let panelBottom = dockPanel.y + dockPanel.height
            let inZone = (DockView.edge === 0)
                ? (y >= panelTop && y <= panelBottom + zoomExtension)   // Top
                : (y >= panelTop - zoomExtension && y <= panelBottom)   // Bottom
            if (inZone) {
                dockPanel.mouseX = x - dockPanel.x
                dockPanel.pointerInZone = true
                dockPanel.mouseY = y - dockPanel.y
            } else {
                dockPanel.pointerInZone = false
            }
        }
        updateHoveredItem()
        if (!hoveredItem && _inPreviewTransfer(x, y)) {
            _previewTransferActive = true
            dockPanel.mouseX = anchorX
            dockPanel.mouseY = anchorY
            dockPanel.pointerInZone = anchorInZone
            _zoomActive = zoomActive
            PreviewController.cancelHide()
            return
        }
        if (wasTransfer)
            PreviewController.hidePreviewDelayed()
        if (PreviewController.visible && hoveredIndex === PreviewController.parentIndex)
            PreviewController.cancelHide()
    }

    function updateHoveredItem() {
        // Geometry/scale callbacks must not move the held hover.
        if (_hoverHeld || _previewTransferActive) return
        if (!dockPanel.pointerInZone) {
            _clearHoveredEntry()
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
        let maxExt = _zoomExtension + _animationReach * root._maxZoomFactor
        let rowNear, rowFar
        if (DockView.isVertical) {
            rowNear = dockRow.x
            rowFar = dockRow.x + dockRow.width
        } else {
            rowNear = dockRow.y
            rowFar = dockRow.y + dockRow.height
        }
        // Edge 1 = Bottom, 3 = Right: far side pinned; icons grow toward "near".
        // Edge 0 = Top, 2 = Left: near side pinned; icons grow toward "far".
        if (DockView.edge === 0 || DockView.edge === 2) {
            rowFar += maxExt
        } else {
            rowNear -= maxExt
        }
        if (dockPanel.mouseY < rowNear || dockPanel.mouseY > rowFar) {
            _clearHoveredEntry()
            _zoomActive = false
            return
        }

        const target = _targetAt(false)
        if (target) {
            _hoverTarget = target // kept for the way from the icon to its preview
            _zoomActive = true  // Activate zoom; stays until mouse leaves panel
            if (hoveredItem !== target.item) {
                _setHoveredEntry(target.entry)
                tooltipTimer.restart()
            }
        } else {
            _clearHoveredEntry()
            // _zoomActive intentionally NOT reset here for primary-axis gap hysteresis.
            // When mouse crosses tiny gaps between icons, zoom stays active to prevent
            // flickering. Zoom deactivates only when mouse leaves the depth zone
            // (rough check above) or the panel zone entirely (pointerInZone).
        }
    }

    // --- What the pointer is on ---
    // A target is an entry together with the geometry it was chosen by:
    // { entry, item, scale, offset, drawn }. Whatever asks where the pointer is
    // on the icon must use this geometry. `drawn` tells that it is the one on
    // screen, not the one of a glide that is about to end.

    // The last target the pointer hovered.
    property var _hoverTarget: null

    // The geometry the pointer meets an item in. A glide that is about to end
    // counts as over: people press where they expect the icon, and before it
    // has arrived there. Until then, it is what is on screen; so it is for an
    // icon that was hovered because it is still drawn there. Read from the
    // layout every time: the zoom moves on under a resting pointer.
    function _geometryOf(item) {
        const drawn = _hoverTarget?.item === item && _hoverTarget.drawn
        return _geometryIn(drawn ? null : dockPanel.settledLayout, item)
    }

    // The geometry of an item in a zoom layout, or without one on screen.
    function _geometryIn(layout, item) {
        if (!layout) return { scale: item.currentScale, offset: item.currentOffset }
        const slot = item === appMenuButton ? item.zoomSlot : item.index + _leadingSlots
        return { scale: layout.scales[slot] ?? 1, offset: layout.offsets[slot] ?? 0 }
    }

    // The target under the pointer, or null. Beside the icons that come to rest
    // there, what is on screen counts.
    function _targetAt(acting) {
        return (dockPanel.settledLayout ? _targetIn(dockPanel.settledLayout, acting) : null)
            ?? _targetIn(null, acting)
    }

    // Point (x, y) of root in the target's item at rest size.
    function _pointOn(target, x, y) {
        return target.item.pointAt(root, x, y, target.scale, target.offset - target.item.currentOffset)
    }

    // The icon under the pointer in a zoom layout, or without one as it is on
    // screen, also while the zoom eases in or out. Icons may overlap: the one
    // closest at rest wins and comes to the front (z). It is the most magnified
    // one, and computeDockZoom() keeps it under the pointer.
    // The space around an icon belongs to it only where no icon is drawn:
    // half the spacing on each side, or in place, where nothing moves, a
    // margin around the hovered icon that keeps small movements towards a
    // neighbour from switching the selection (Schmitt trigger; Grossman &
    // Balakrishnan, CHI 2005, Bubble Cursor).
    // @p acting: what a press or the wheel acts on, not what stays hovered. A
    // lifted icon then leaves its place to a neighbour drawn there, and keeps
    // it only on the panel, where people click an icon at rest.
    function _targetIn(layout, acting) {
        const inPlace = dockPanel.zoomStyle === 1
        const current = hoveredItem
        const cursor = dockPanel.mouseX
        const depth = dockPanel.mouseY
        const onPanel = depth >= 0 && depth <= (DockView.isVertical ? dockPanel.width : dockPanel.height)
        const halfIcon = _iconSize / 2
        const halfSpacing = DockSettings.iconSpacing / 2
        const hysteresis = 0.25 // 0.15 (light) – 0.35 (strong)
        let best = null
        let bestDist = Infinity
        let bestRank = -1 // 2: on the icon, 1: on its place on the panel, 0: beside it
        for (let i = _firstEntry; i <= _lastEntry; i++) {
            const item = _hitEntryItem(i)
            if (!item) continue
            const centre = item.itemCenterX
            const { scale, offset } = _geometryIn(layout, item)
            const drawnDist = Math.abs(cursor - centre - offset)
            const isBehind = cursor > centre + offset
            const half = (halfIcon + item.drawnSwell) * scale
            const sticky = inPlace && item === current
            let reach = !inPlace ? half + halfSpacing : sticky ? half * (1 + hysteresis) : half
            // The line of a divider belongs to no icon: its pixel starts where
            // the margin of the icon in front of it ends.
            const margin = _dividerMarginBefore(isBehind ? i + 1 : i)
            if (margin >= 0) reach = Math.min(reach, half + margin)
            const reaches = distance => margin >= 0 && isBehind ? drawnDist < distance : drawnDist <= distance
            let rank = reaches(half) ? 2 : 0
            if (rank < bestRank || (rank === 0 && !reaches(reach)))
                continue
            let dist = Math.abs(cursor - centre)
            if (inPlace)
                dist = dist / half * (sticky ? 1 - hysteresis : 1)
            if (rank === bestRank && dist >= bestDist) continue
            const within = span => depth >= span.near && depth <= span.far
            if (!within(acting ? _drawnSpan(item, scale) : _keptSpan(item, scale))) {
                if (!acting || rank === 0 || !onPanel || !within(_keptSpan(item, scale))) continue
                rank = 1
                if (rank < bestRank || (rank === bestRank && dist >= bestDist)) continue
            }
            best = { entry: i, item: item, scale: scale, offset: offset, drawn: layout === null }
            bestDist = dist
            bestRank = rank
        }
        return best
    }

    // What a press or the wheel acts on: the hovered item, unless an animation
    // has lifted that away from the pointer.
    function _pointerTarget() {
        if (_animationReach > 0 && !keyboardNavigating && !_hoverHeld) return _targetAt(true)
        if (!hoveredItem) return null
        return _hoverTarget?.item === hoveredItem ? _hoverTarget
            : Object.assign({ item: hoveredItem }, _geometryIn(null, hoveredItem))
    }
    // { item, lifted } when a press fixed what the click acts on: it went to
    // another item than the hovered one (lifted), or the zoom was still
    // following the pointer and may bring a neighbor there before the release.
    property var _aimed: null

    // The hovered icon is lifted, and the pointer above the panel is where it
    // rests. That space belongs to the window below, so the pointer has left
    // the dock; the zoom waits for the icon to come back down.
    property bool _awaitingIcon: false
    function _belowLiftedIcon() {
        const item = hoveredItem
        if (!item || item === appMenuButton || item.drawnReach <= 0) return false
        const depth = dockPanel.mouseY
        if (depth >= 0 && depth <= (DockView.isVertical ? dockPanel.width : dockPanel.height)) return false
        const { scale, offset } = _geometryOf(item)
        if (Math.abs(dockPanel.mouseX - item.itemCenterX - offset) > _iconSize / 2 * scale)
            return false
        const kept = _keptSpan(item, scale)
        const drawn = _drawnSpan(item, scale)
        return depth >= kept.near && depth <= kept.far && (depth < drawn.near || depth > drawn.far)
    }
    // Once the icon is back, a pointer that still moves there gets an enter
    // event: KWin looks again at motion, clicks and the wheel, not when a region
    // changes. Nothing tells that the pointer has moved on instead. Counted from
    // the first return: a fast bounce passes the place again and again.
    readonly property bool _iconAway: _awaitingIcon && _belowLiftedIcon()
    on_IconAwayChanged: if (_awaitingIcon && !_iconAway) iconReturnTimer.start()
    on_AwaitingIconChanged: if (!_awaitingIcon) iconReturnTimer.stop()
    Timer {
        id: iconReturnTimer
        interval: 100
        onTriggered: root._pointerLeft()
    }
    function _pointerExited() {
        if (_belowLiftedIcon())
            _awaitingIcon = true
        else
            _pointerLeft()
    }

    // Pointer left the dock: release zoom and hover unless the preview keeps
    // them (dock→preview transition). A drag goes on: the held button keeps
    // the pointer on the dock surface wherever it is.
    function _pointerLeft() {
        _awaitingIcon = false
        _previewTransferActive = false
        _pointerOnDock = false
        _hoverReconciling = false
        // The leave can arrive after the shortcut that started keyboard
        // navigation, whose selection and zoom are not the pointer's.
        if (!keyboardNavigating) {
            // Keep zoom state when preview is visible (dock→preview mouse transition)
            if (!PreviewController.visible) {
                dockPanel.pointerInZone = false
                _zoomActive = false
            }
            _clearHoveredEntry()
        }
        // Hide preview with delay (allows mouse to move to preview surface)
        PreviewController.hidePreviewDelayed()
        // preview visible이면 dock hover 상태 유지 (입력 영역 축소 방지)
        if (!PreviewController.visible) {
            DockVisibility.setHovered(false)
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
                if (!DockView.pointerInside)
                    root._pointerLeft()
                return
            }
            if (DockView.pointerInside) {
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
            if (!DockView.pointerInside && !root._menuHeld && root._pointerOnDock
                    && !dockMouseArea.containsMouse)
                root._pointerExited()
        }
    }

    MouseArea {
        id: dockMouseArea
        property bool givingUpPress: false
        // Hiding it also ends a press or drag, unlike `enabled`.
        visible: DockView.shown && !givingUpPress
        Accessible.ignored: true
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton

        // Track hover state for visibility controller. Ignored while the
        // context menu holds hover; real input ends a pending reconcile.
        onEntered: {
            root._awaitingIcon = false
            if (root._menuHeld) return
            root._pointerOnDock = true
            DockVisibility.setHovered(true)
            if (root._hoverReconciling)
                root._reconcileAt(mouseX, mouseY)
        }
        onExited: {
            if (root._menuHeld) return
            root._pointerExited()
        }

        // Left-button press: the start of a click, a drag, or a hold for the menu.
        // The item under a resting pointer can change without any motion
        // event (an item appears, the centred dock re-lays out), leaving
        // hoveredIndex stale: resolve it from the press position first so the
        // press, drag and click target the item actually under the pointer.
        // Keyboard navigation keeps its focused item as the target.
        onPressed: function(mouse) {
            // Preserve click suppression while any other button remains held.
            if (mouse.buttons === mouse.button)
                root._pressConsumed = false
            // Another button leaves a drag alone, but ends a pending press.
            if (root._dragActive) return
            root._releasePress()
            // MouseArea fills root: mouse.x/y are root coordinates.
            if (!root._menuHeld) {
                root._pointerRootX = mouse.x
                root._pointerRootY = mouse.y
            }
            if (root._hoverReconciling && !root._menuHeld)
                root._reconcileAt(mouse.x, mouse.y)
            else if (!root.keyboardNavigating || mouse.button === Qt.RightButton)
                root.trackPointer(mouse.x, mouse.y)
            const target = root._pointerTarget()
            const lifted = (target?.item ?? null) !== root.hoveredItem
            root._aimed = lifted || dockPanel.zoomCursor !== dockPanel.mouseX
                ? { item: target?.item ?? null, lifted: lifted } : null
            // Like any menu button, this one acts on the press.
            // Sliding onto a task before the release does not click that task.
            if (target && target.item === root.appMenuButton && mouse.button === Qt.LeftButton) {
                root._pressConsumed = true
                root.toggleAppMenu()
                return
            }
            const openStack = DockStack.itemId
            AppMenu.closeAny() // no dock takes the focus from a popup
            if (mouse.button === Qt.LeftButton) {
                // The pressed item, not the one under the pointer once it has
                // moved: on a busy machine that is a neighbor.
                const item = target?.item ?? null
                root._pressed = item ? {
                    target: target,
                    windows: DockModel.windowIds(item.index),
                    launcher: DockModel.launcherUrl(item.index),
                    badge: item.badgeAt(root._pointOn(target, mouse.x, mouse.y)),
                    x: mouse.x,
                    y: mouse.y,
                    id: DockModel.itemId(item.index),
                    extra: item.extraKind !== "",
                    // The press closed its popup, so the click must not open it.
                    closed: openStack !== "" && openStack === DockModel.itemId(item.index)
                } : null
                // A press on a speaker badge mutes; it never drags the icon.
                if (item && !root._pressed.badge) root._pressItem(target, mouse.x, mouse.y)
            }
        }

        onReleased: function(mouse) {
            if (mouse.button !== Qt.LeftButton) return
            root._releasePress()
            if (!root._dragActive) return
            root._moveDrag(mouse.x, mouse.y)  // rows may have gone since the last motion
            root._endDrag()
            // Zoom resumes under the pointer, but the drop opens no preview.
            if (containsMouse) {
                root._pointerOnDock = true
                root.trackPointer(mouse.x, mouse.y)
                dockPanel.placeZoom(dockPanel.mouseX) // not from where the drag began
                tooltipTimer.stop()
            }
        }
        // The compositor or a popup took the pointer away.
        onCanceled: root.cancelDrag()

        // Click handling: uses hoveredIndex from scaled hit testing
        // so clicks work correctly on zoomed icons
        onClicked: function(mouse) {
            // Suppress clicks for the entire held-button cycle after a drag, a
            // held menu or a press of the app menu button.
            if (root._pressConsumed) return
            // The place a lifted icon left empty belongs to the window below.
            if (root._aimed?.lifted && !root._aimed.item) return
            const index = root._aimed ? root._aimed.item?.index ?? -1 : root.hoveredIndex
            if (mouse.button === Qt.RightButton) {
                if (index >= 0)
                    DockContextMenu.showForTask(index)
                else
                    DockContextMenu.showForDock()
                return
            }
            if (mouse.button === Qt.LeftButton) {
                const pressed = root._pressed
                const item = dockRepeater.itemAt(index)
                // The pressed icon as it was pressed: the zoom and a bounce may
                // have moved its badge since, also under a resting pointer.
                const samePlace = item && mouse.x === pressed?.x && mouse.y === pressed.y
                const target = !item ? null : pressed?.target.item === item ? pressed.target
                    : Object.assign({ item: item }, root._geometryOf(item))
                const onBadge = samePlace ? pressed.badge
                    : target !== null && item.badgeAt(root._pointOn(target, mouse.x, mouse.y))
                root._pressed = null
                // On a badge or an item that comes and goes, a click counts
                // only when pressed and released on the same one.
                if (onBadge || pressed?.badge || item?.extraKind || pressed?.extra) {
                    if (!pressed || pressed.badge !== onBadge
                            || DockModel.findItem(pressed.windows, pressed.launcher, pressed.id) !== index) return
                    if (onBadge) {
                        item.toggleMute()
                        return
                    }
                    if (pressed.closed) return
                }
            }
            if (index < 0) return
            if (mouse.button === Qt.LeftButton) {
                let idx = DockModel.taskModelIndex(index)
                // A background player has no task; data() would answer for another one.
                let isWindow = idx.valid && DockModel.tasksModel.data(
                    idx, TaskManager.AbstractTasksModel.IsWindow)
                let isGroup = idx.valid && DockModel.tasksModel.data(
                    idx, TaskManager.AbstractTasksModel.IsGroupParent)
                if (isWindow && isGroup && DockSettings.groupedWindowClickAction === 1) {
                    tooltipItem.show = false
                    tooltipTimer.stop()
                    let item = dockRepeater.itemAt(index)
                    if (item) root.showPreviewForItem(index, item)
                } else if (isWindow && (isGroup
                           ? DockSettings.groupedWindowClickAction === 2
                           : DockSettings.singleWindowClickAction === 1)) {
                    DockActions.activateOrMinimize(index)
                } else {
                    DockActions.activate(index)
                }
            } else if (mouse.button === Qt.MiddleButton) {
                DockActions.newInstance(index)
            }
        }

        // Mouse wheel: cycle through child windows of the hovered app
        onWheel: function(wheel) {
            if (root._hoverHeld) return
            const index = root._pointerTarget()?.item.index ?? -1
            if (index < 0) return
            if (wheel.angleDelta.y > 0) {
                DockActions.cycleWindows(index, false)
            } else if (wheel.angleDelta.y < 0) {
                DockActions.cycleWindows(index, true)
            }
        }

        // Track mouse position for parabolic zoom + drag handling
        onPositionChanged: function(mouse) {
            if (root._menuHeld) return
            root._pointerRootX = mouse.x
            root._pointerRootY = mouse.y

            if (root._pressedItem
                    && Math.hypot(mouse.x - root._pressPoint.x, mouse.y - root._pressPoint.y)
                        >= Application.styleHints.startDragDistance) {
                // Such as a background player: it has no place of its own to keep.
                if (!root._pressedItem.movable) root._releasePress()
                else root._startDrag(mouse.x, mouse.y)
            }
            if (root._dragActive) {
                root._moveDrag(mouse.x, mouse.y)
                return // No hover or zoom during a drag
            }
            root._pointerOnDock = true

            // Mouse movement cancels keyboard navigation mode
            if (root.keyboardNavigating) {
                root.keyboardNavigating = false
                DockVisibility.setKeyboardActive(false)
            }

            if (root._hoverReconciling)
                root._reconcileAt(mouse.x, mouse.y)
            else
                root.trackPointer(mouse.x, mouse.y)
        }
    }

    // Projective SDF drop shadow via ShaderEffect.
    // Each pixel projects a ray from the light source through the ground plane
    // to determine shadow intensity — no blur/offset needed.
    // The surface reserves enough interior space for the projected shadow.
    ShaderEffect {
        id: dockShadow
        visible: DockSettings.shadowEnabled && elevation > 0
        z: dockPanel.z - 1
        Accessible.ignored: true

        // Shader uniforms (names must match outer_shadow.frag UBO fields)
        property real panelWidth: dockBackground.width
        property real panelHeight: dockBackground.height
        property real cornerRadius: dockBackground.radius
        property real smoothCorners: dockBackground.smoothCorners ? 1 : 0
        // Transparent has no panel to cast a shadow (DockView::panelElevation()).
        property real elevation: DockView.backgroundStyleType === 1 ? 0 : DockSettings.shadowElevation
        property real lightX: DockSettings.shadowLightX
        property real lightY: DockSettings.shadowLightY
        property real lightZ: DockSettings.shadowLightZ
        property real lightRadius: DockSettings.shadowLightRadius
        property color _shadowColor: DockSettings.shadowColor
        property real shadowR: _shadowColor.r
        property real shadowG: _shadowColor.g
        property real shadowB: _shadowColor.b
        property real shadowA: DockSettings.shadowIntensity
        property real margin: _margin
        property real panelAlpha: dockBackground.edgeOpacity

        // Compute shadow margin: how far the shadow can extend beyond the panel
        // The panel dimensions are part of the projective overhang, so this
        // must grow when a low light height magnifies a wide dock.
        property real _margin: ShadowGeometry.projectedMargin(
            panelWidth, panelHeight, elevation, lightX, lightY, lightZ, lightRadius)

        // Centered on the visible background, expanded by margin on each side
        x: dockPanel.x + dockBackground.x - _margin
        y: dockPanel.y + dockBackground.y - _margin
        width: dockBackground.width + _margin * 2
        height: dockBackground.height + _margin * 2

        fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
    }

    // The dock panel: rest-size container (positioned per edge, fits content).
    // The visible background is dockBackground, which also covers zoom growth.
    Rectangle {
        id: dockPanel

        // Panel size: primary axis stretches to content, secondary axis = icon + padding
        // Without the animations of width and height and the zoom growth.
        readonly property real restLength: Math.max((DockView.isVertical ? dockRow.implicitHeight : dockRow.implicitWidth)
            + root._zoneGaps + 2 * PanelShape.endPadding(dockBackground.cornerRadius, Kirigami.Units.largeSpacing), Kirigami.Units.gridUnit * 6)
        readonly property real restThickness: root._iconSize + Kirigami.Units.largeSpacing * 2
        width: DockView.isVertical ? restThickness : restLength
        height: DockView.isVertical ? restLength : restThickness
        color: "transparent"

        // Rest slot coordinates stay at the visible panel position even
        // while the actual panel is slid off-screen for AutoHide/Dodge.
        readonly property real restEdgePos: {
            // The visible gap is independent of shadow containment. Keep the
            // panel at the requested floating margin; the surface still
            // includes shadow overflow for containment.
            let fp = root.displayedEdgeDistance
            switch (DockView.edge) {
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
        readonly property real restX: DockView.isVertical ? restEdgePos : (parent.width - width) / 2 + heldShift
        readonly property real restY: DockView.isVertical ? (parent.height - height) / 2 + heldShift : restEdgePos

        // Position: center on the non-edge axis, slide on the edge axis
        x: DockView.isVertical ? _panelEdgePos : restX
        y: DockView.isVertical ? restY : _panelEdgePos

        property real revealFraction: DockVisibility.dockVisible ? 1.0 : 0.0

        readonly property real _panelEdgePos: {
            let sp = Kirigami.Units.largeSpacing
            let hiddenEdgePos
            switch (DockView.edge) {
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
        PanelBackground {
            id: dockBackground
            objectName: "dockBackground" // DockView looks it up
            z: -1
            readonly property bool glass: DockView.backgroundStyleType === 4
            readonly property bool acrylicBelow: DockView.backgroundStyleType === 3 && DockView.materialBelow
            readonly property real leadingGrowth: (dockPanel.zoomLayout.leadingGrowth ?? 0)
                - dockPanel.closedGap / 2
            readonly property real trailingGrowth: (dockPanel.zoomLayout.trailingGrowth ?? 0)
                - dockPanel.closedGap / 2 - dockPanel.arrivalGap

            // Device pixels per logical pixel on each axis. The buffer has a
            // whole number of pixels and the scene is stretched over it, so on
            // a 1067 px wide surface at 150% this is 1601 / 1067, not 1.5.
            readonly property real _scaleX: _bufferScale(root.width)
            readonly property real _scaleY: _bufferScale(root.height)

            // Panel edges in the surface frame. With a border they sit on whole
            // device pixels: a thin line between two pixels would be blurred.
            readonly property real _left: _aligned(dockPanel.x - (DockView.isVertical ? 0 : leadingGrowth), _scaleX)
            readonly property real _top: _aligned(dockPanel.y - (DockView.isVertical ? leadingGrowth : 0), _scaleY)
            readonly property real _right: _aligned(dockPanel.x + dockPanel.width + (DockView.isVertical ? 0 : trailingGrowth), _scaleX)
            readonly property real _bottom: _aligned(dockPanel.y + dockPanel.height + (DockView.isVertical ? trailingGrowth : 0), _scaleY)

            function _bufferScale(extent: real): real {
                return extent > 0 ? Math.round(extent * DockView.displayScale) / extent : DockView.displayScale
            }

            function _aligned(position: real, scale: real): real {
                return borderEnabled ? Math.round(position * scale) / scale : position
            }

            x: _left - dockPanel.x
            y: _top - dockPanel.y
            width: _right - _left
            height: _bottom - _top
            cornerRadius: PanelShape.panelRadius(DockSettings, DockView.backgroundStyleType, dockPanel.restThickness)
            smoothCorners: PanelShape.smoothCorners(DockSettings, DockView.backgroundStyleType)
            fillColor: acrylicBelow ? "transparent" : DockView.backgroundColor
            acrylic: DockView.backgroundStyleType === 3 && !acrylicBelow
            materialColor: acrylicBelow ? DockView.backgroundColor : "transparent"
            glassMode: !glass ? PanelBackground.NoGlass
                : DockView.materialBelow ? PanelBackground.Below : PanelBackground.Overlay
            glassLight: DockView.glassLight
            borderEnabled: DockSettings.borderEnabled && !glass
            borderColor: DockView.borderColor
            // At least one device pixel, never a fraction of one.
            borderWidth: Math.max(1, Math.round(DockSettings.borderWidth * DockView.displayScale)) / DockView.displayScale

            onXChanged: dockPanel.reportPanelRect()
            onYChanged: dockPanel.reportPanelRect()
            onWidthChanged: dockPanel.reportPanelRect()
            onHeightChanged: dockPanel.reportPanelRect()
            onRadiusChanged: dockPanel.reportPanelRect()
            onBorderWidthChanged: dockPanel.reportPanelRect()
            onBorderEnabledChanged: dockPanel.reportPanelRect()
        }

        // Delay enabling animations until after initial layout to avoid startup flicker
        property bool animationsReady: false
        Component.onCompleted: {
            // Guaranteed initial panel-rect report; coalesces with any already-queued call.
            reportPanelRect()
            _reportRestExtentNow()
            Qt.callLater(function() { animationsReady = true })
        }

        // Only the length glides. The icons take their size at once, and the
        // thickness with them, or they would leave their edge for a moment.
        Behavior on width {
            enabled: dockPanel.animationsReady && !root._dropping && !DockView.isVertical
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }

        Behavior on height {
            enabled: dockPanel.animationsReady && !root._dropping && DockView.isVertical
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }


        // Fade animation. Acrylic and glass only slide: half faded they would
        // show what is behind them twice, sharp and blurred. The shadow reaches
        // farther than the slide, so the panel still disappears at its end.
        readonly property bool _fades: DockView.backgroundStyleType < 3
        opacity: (_fades ? DockVisibility.dockVisible : revealFraction > 0) ? 1.0 : 0.0

        Behavior on opacity {
            enabled: dockPanel._fades
            NumberAnimation { duration: Kirigami.Units.longDuration }
        }

        // Last pointer position over the dock's depth, relative to the panel.
        // Negative on what a magnified first icon or the grown background
        // reaches before the panel's start.
        property real mouseX: 0
        property real mouseY: 0
        // The pointer (or the keyboard focus) is within the dock's depth.
        property bool pointerInZone: false
        // Zoom activates when mouse hits an icon (_zoomActive=true) and stays
        // active until mouse leaves the panel zone (pointerInZone). This hysteresis
        // prevents zoom flickering when crossing tiny gaps between icons.
        // Zoom eases out during a drag: the gap and its neighbours are rest-sized.
        property bool mouseInside: pointerInZone && root._zoomActive && !root._dragActive
            && !root._popupOpen

        // --- Hover zoom ---
        // ZoomStyle (krema.kcfg): 0 = Parabolic (Gaussian magnification;
        // neighbours move aside and the background grows), 1 = InPlace (icons
        // scale over their neighbours, nothing moves).
        readonly property int zoomStyle: DockSettings.zoomStyle

        // Where on the primary axis the zoom is drawn. With a follow delay it
        // glides after a pointer that stays on the dock; one that enters, also
        // while an earlier zoom still collapses, finds it at its own position.
        // Kept when the pointer leaves, so the zoom collapses around the point
        // the cursor left from.
        readonly property real zoomCursor: glide.position
        PointerGlide {
            id: glide
            delay: zoomProfile.effectiveGlideDuration
        }
        function placeZoom(position) {
            keyboardMove.stop()
            glide.position = position
        }
        onMouseXChanged: {
            if (_translating) return
            if (root.keyboardNavigating) {
                placeZoom(zoomCursor)
                keyboardMove.to = mouseX
                keyboardMove.start()
            } else if (root._maxZoomFactor > 1 && mouseInside && zoomAmount > 0) {
                keyboardMove.stop()
                glide.moveTo(mouseX)
            } else {
                placeZoom(mouseX)
            }
        }
        // The items are held where they are while the panel grows to one side.
        // So is the zoom, which is measured from the panel's start.
        readonly property real _primaryPos: DockView.isVertical ? restY : restX
        property real _lastPrimaryPos: 0
        on_PrimaryPosChanged: {
            const moved = _primaryPos - _lastPrimaryPos
            _lastPrimaryPos = _primaryPos
            if (root._heldShift === 0 || !pointerInZone) return
            _translating = true
            glide.translate(-moved)
            mouseX -= moved
            _translating = false
        }
        property bool _translating: false
        onMouseInsideChanged: if (mouseInside && !root.keyboardNavigating) placeZoom(mouseX)
        // Nothing is left to see: do not glide on.
        onZoomAmountChanged: if (zoomAmount <= 0 && !root.keyboardNavigating) placeZoom(mouseX)
        // Where the icons come to rest, once the glide is about to end. The
        // short glide of Natural is about to end all the time.
        readonly property var settledLayout: glide.arriving && mouseInside ? zoomLayoutAt(mouseX, zoomAmount) : null
        onSettledLayoutChanged: scheduleHoverUpdate()
        NumberAnimation {
            id: keyboardMove
            target: glide
            property: "position"
            duration: Kirigami.Units.shortDuration
            easing.type: Easing.OutCubic
        }

        // Global zoom amount (0 = rest, 1 = full zoom), for both zoom styles.
        // It eases in when the pointer enters and out when it leaves. It and
        // zoomCursor are the only animated zoom quantities: per-icon
        // scales/offsets and the background growth track the layout directly.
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
        // What the panel has yet to grow for a minimized window that came
        // while the dock is zoomed: the zoom layout has room for it at once.
        property real arrivalGap: 0
        NumberAnimation {
            id: arrivalAnimation
            target: dockPanel
            property: "arrivalGap"
            to: 0
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
        onArrivalGapChanged: reportPanelRect()
        // The other half of it: the dock is off centre until the pointer has
        // left, so that the items stay where they are.
        property real heldShift: root._heldShift
        // Together with the panel's size.
        Behavior on heldShift {
            enabled: dockPanel.animationsReady && !root._dropping
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }

        // How much shorter the panel is while the dragged icon is off the dock.
        readonly property real _extent: DockView.isVertical ? height : width
        property real closedGap: root._dragOutside
            ? _extent - Math.max(_extent - root._slotPitch, Kirigami.Units.gridUnit * 6) : 0
        Behavior on closedGap {
            enabled: dockPanel.animationsReady && !root._dropping
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
        }

        // Scales/offsets/growth computed from REST geometry only (dockRow
        // position and settings), so zoom never feeds back into layout.
        // The output is a direct function of the cursor and zoomAmount.
        readonly property real _restStart: DockView.isVertical ? dockRow.y : dockRow.x
        // Surface bounds in this panel's primary-axis frame: the grown dock
        // background may not cross them.
        readonly property real _minZoomEdge: DockView.isVertical ? -y : -x
        readonly property real _maxZoomEdge: DockView.isVertical
            ? root.height - y
            : root.width - x
        readonly property var zoomLayout: zoomLayoutAt(zoomCursor, zoomAmount)
        function zoomLayoutAt(cursor, amount) {
            return DockView.zoomLayout(
                root._slotCount, _restStart,
                root._iconSize, DockSettings.iconSpacing,
                root.taskZoneBoundary < 0 ? -1 : root.taskZoneBoundary + root._leadingSlots, root.taskZoneGap,
                0, DockView.isVertical ? height : width,
                1.0 + (root._maxZoomFactor - 1.0) * amount,
                zoomStyle, DockSettings.zoomSpreadFactor, DockSettings.zoomShape, DockSettings.zoomCurve,
                amount > 0,
                cursor, _minZoomEdge, _maxZoomEdge,
                root.restBoundary < 0 ? -1 : root.restBoundary + root._leadingSlots, root.restGap)
        }
        // Neighbours make room for all of an icon's growth, which is below
        // 1 + spread * sqrt(pi) icons at full zoom (see computeDockZoom). Tells
        // from rest geometry alone that indicators need not follow the zoom.
        readonly property bool _zoomMakesRoom: zoomStyle === 0
            && root._maxZoomFactor <= 2 && DockSettings.zoomSpreadFactor === 1.2 && DockSettings.zoomShape === 0
            && (DockView.isVertical ? root.height - height : root.width - width)
                >= 3.2 * root._iconSize * (root._maxZoomFactor - 1.0)
        /// DockItem.indicatorPitch of a zoom slot: the distance to the closest
        /// neighbour, shared by the scales both indicators are drawn at.
        function indicatorPitch(slot) {
            const pitch = root._iconSize + DockSettings.iconSpacing
            if (_zoomMakesRoom || zoomAmount <= 0) return pitch - 1
            const { scales, offsets } = zoomLayout
            const gapBefore = at => root._zoneGapsBefore(at - root._leadingSlots) - root._zoneGapsBefore(at - 1 - root._leadingSlots)
            const drawn = at => Math.min(scales[at] ?? 1, 2) // DockCell.maxIndicatorScale
            let room = Infinity
            for (let second = Math.max(1, slot); second <= slot + 1 && second < scales.length; ++second) {
                const distance = pitch + gapBefore(second) + offsets[second] - offsets[second - 1]
                room = Math.min(room, 2 * distance / (drawn(second) + drawn(second - 1)))
            }
            return Math.max(1, room - 1)
        }
        // Icons keep changing under a still pointer while zoom is engaged
        // (zoom-in/out via zoomAmount; Parabolic also moves them and clamps
        // at the edges), so the icon under it can change without a mouse
        // move: re-run the hit test, coalesced to once per event-loop turn.
        // Only while engaged: a delegate's first scale/offset notification
        // (e.g. an icon appearing under a resting pointer) must not engage
        // zoom; that takes real pointer input, as for every other icon.
        function scheduleHoverUpdate() {
            if (mouseInside && !root.keyboardNavigating)
                Qt.callLater(root.updateHoveredItem)
        }

        // Report the visible background rect (surface frame) for input region + blur,
        // and what takes input besides it: the magnified icons, which follow every
        // step of the zoom, and the way to an open preview.
        // Deferred via Qt.callLater: multiple geometry signals fire per pointer
        // motion in push mode, and callLater coalesces them into a single call
        // per event-loop turn, avoiding Wayland input-region + KWin blur-region
        // rebuild churn.
        function reportPanelRect() {
            Qt.callLater(dockPanel._reportPanelRectNow)
        }
        onZoomLayoutChanged: reportPanelRect()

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
            if (DockView.isVertical) {
                top = Math.max(0, top)
                bottom = Math.min(root.height, bottom)
            } else {
                left = Math.max(0, left)
                right = Math.min(root.width, right)
            }
            let stroke = dockBackground.borderEnabled ? dockBackground.borderWidth : 0
            DockView.setFillRect(Qt.rect(x + dockBackground.x + stroke, y + dockBackground.y + stroke,
                                         dockBackground.width - 2 * stroke, dockBackground.height - 2 * stroke),
                                 Math.max(0, dockBackground.radius - stroke))
            DockVisibility.setPanelRect(left, top, right - left, bottom - top,
                    root._magnifiedRects().concat(root._previewCorridor))
        }
        // Where Dodge looks for overlapping windows: the shown and settled
        // background as painted, in whole pixels. Never from the animated
        // coordinates: rounded outwards they grow by a pixel during the slide,
        // and a window that only touches the dock would hide it again.
        // The controller adds the distance from the screen edge.
        readonly property var _restExtent: {
            const vertical = DockView.isVertical
            const along = vertical ? root.height : root.width
            const across = vertical ? root.width : root.height
            const alongScale = vertical ? dockBackground._scaleY : dockBackground._scaleX
            const acrossScale = vertical ? dockBackground._scaleX : dockBackground._scaleY
            const start = Math.max(0, Math.floor(dockBackground._aligned((along - restLength) / 2, alongScale)))
            const end = Math.min(along, Math.ceil(dockBackground._aligned((along + restLength) / 2, alongScale)))
            // The side away from the screen edge.
            const inner = DockView.floatingPadding + restThickness
            const thickness = (DockView.edge === 0 || DockView.edge === 2
                ? Math.ceil(dockBackground._aligned(inner, acrossScale))
                : across - Math.floor(dockBackground._aligned(across - inner, acrossScale))) - DockView.floatingPadding
            return { start: start, length: end - start, thickness: thickness }
        }
        on_RestExtentChanged: Qt.callLater(dockPanel._reportRestExtentNow)
        function _reportRestExtentNow() {
            DockVisibility.setRestExtent(_restExtent.start, _restExtent.length, _restExtent.thickness)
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

        // Shadows of the icons: over the background, under everything else.
        Loader {
            id: iconShadows
            active: DockSettings.shadowEnabled && DockSettings.shadowIconElevation > 0 && DockSettings.shadowIntensity > 0
            z: -0.75
            x: dockRow.x
            y: dockRow.y
            sourceComponent: IconShadowLayer {
                panel: Qt.rect(dockBackground.x - dockRow.x, dockBackground.y - dockRow.y,
                               dockBackground.width, dockBackground.height)
                cornerRadius: dockBackground.smoothCorners ? PanelShape.circleRadius(dockBackground.radius) : dockBackground.radius
                panelCatches: dockBackground.glass || dockBackground.acrylicBelow || dockBackground.fillColor.a > 0
                lightX: DockSettings.shadowLightX
                lightY: DockSettings.shadowLightY
                lightZ: DockSettings.shadowLightZ
                lightRadius: DockSettings.shadowLightRadius
                shadowColor: DockSettings.shadowColor
                intensity: DockSettings.shadowIntensity
                panelElevation: dockShadow.elevation
                iconElevation: DockSettings.shadowIconElevation
            }
        }

        // Main icon layout (Flow switches between horizontal/vertical)
        Flow {
            id: dockRow
            flow: DockView.isVertical ? Flow.TopToBottom : Flow.LeftToRight
            spacing: DockSettings.iconSpacing

            onXChanged: root.scheduleDelegateGeometryRefresh()
            onYChanged: root.scheduleDelegateGeometryRefresh()
            onImplicitWidthChanged: root.scheduleDelegateGeometryRefresh()
            onImplicitHeightChanged: root.scheduleDelegateGeometryRefresh()
            onPositioningComplete: root.scheduleDelegateGeometryRefresh()

            // Animate content extent to sync centering with panel size animation.
            property real animatedContentWidth: implicitWidth + (DockView.isVertical ? 0 : root._zoneGaps)
            property real animatedContentHeight: implicitHeight + (DockView.isVertical ? root._zoneGaps : 0)
            Behavior on animatedContentWidth {
                enabled: dockPanel.animationsReady && !root._dropping && !DockView.isVertical
                NumberAnimation {
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }
            Behavior on animatedContentHeight {
                enabled: dockPanel.animationsReady && !root._dropping && DockView.isVertical
                NumberAnimation {
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }
            x: {
                if (!DockView.isVertical) {
                    return (parent.width - animatedContentWidth) / 2
                }
                let indicatorSpace = 4 + Kirigami.Units.smallSpacing
                return (DockView.edge === 2)
                    ? Kirigami.Units.largeSpacing - indicatorSpace
                    : Kirigami.Units.largeSpacing
            }
            y: {
                if (DockView.isVertical) {
                    return (parent.height - animatedContentHeight) / 2
                }
                let indicatorSpace = 4 + Kirigami.Units.smallSpacing
                return (DockView.edge === 0)
                    ? Kirigami.Units.largeSpacing - indicatorSpace
                    : Kirigami.Units.largeSpacing
            }

            // Animate existing items displaced by add/remove within the Flow.
            // Disabled during hover zoom (mouseInside) to avoid lagging sibling
            // repositioning — zoom needs immediate response.
            move: Transition {
                enabled: dockPanel.animationsReady && !root._dropping && !dockPanel.mouseInside
                NumberAnimation {
                    properties: "x,y"
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }

            Repeater {
                model: DockSettings.appMenuEnabled && root._appMenuLeads ? 1 : 0
                delegate: appMenuButtonDelegate
            }

            Repeater {
                id: dockRepeater
                model: DockModel.items
                property int layoutRevision: 0
                function relaidOut() { layoutRevision++ }
                onCountChanged: root.scheduleDelegateGeometryRefresh()
                onItemAdded: (index, item) => {
                    layoutRevision++
                    // The Flow does not animate while the dock is zoomed.
                    if (item.extraKind === "window") root._makeRoomFor(index)
                    Qt.callLater(root._updateAnimationReach)
                    root.scheduleDelegateGeometryRefresh()
                }
                onItemRemoved: {
                    layoutRevision++
                    Qt.callLater(root._updateAnimationReach)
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
                        x: dockPanel.restX + (DockView.isVertical
                            ? dockRow.x + taskDelegate.x
                            : root._primaryRestSlotStart(taskDelegate))
                        y: dockPanel.restY + (DockView.isVertical
                            ? root._primaryRestSlotStart(taskDelegate)
                            : dockRow.y + taskDelegate.y)
                        width: taskDelegate.width
                        height: taskDelegate.height
                    }

                    delegateGeometryTarget: delegateGeometryProxy
                    tileTarget: tileTargetItem
                    tileSlot: extraKind === "window" ? root._iconSlot(index, dockRepeater.count, root._heldShift) : root._nextTileSlot
                    // An empty place has no name.
                    onDisplayNameChanged: {
                        if (extraKind !== "window" || root.hoveredIndex !== index) return
                        if (displayName.length === 0) tooltipItem.show = false
                        root.hoveredName = displayName
                    }
                    z: root._stackingOrder(taskDelegate, root.hoveredIndex === index || dropScale > 1)
                    isKeyboardFocused: root.keyboardNavigating && root.hoveredIndex === index
                    iconSize: root._iconSize
                    shadowLayer: iconShadows.item
                    maxZoomFactor: root._maxZoomFactor
                    spacing: DockSettings.iconSpacing
                    restOffset: root._zoneGapsBefore(index)
                    restOffsetAnimationEnabled: dockPanel.animationsReady
                        && !dockPanel.mouseInside && !root._dropping
                    zoomScale: dockPanel.zoomLayout.scales?.[index + root._leadingSlots] ?? 1.0
                    zoomOffset: dockPanel.zoomLayout.offsets?.[index + root._leadingSlots] ?? 0.0
                    indicatorPitch: _windowCount > 0 ? dockPanel.indicatorPitch(index + root._leadingSlots) : 0
                    itemCenterX: DockView.isVertical
                        ? root._primaryRestSlotStart(taskDelegate) + height / 2
                        : root._primaryRestSlotStart(taskDelegate) + width / 2
                    // An empty place takes no input, also under a resting pointer.
                    onLeavingChanged: {
                        dockPanel.reportPanelRect()
                        dockPanel.scheduleHoverUpdate()
                    }
                    onCurrentOffsetChanged: dockPanel.scheduleHoverUpdate()
                    onCurrentScaleChanged: dockPanel.scheduleHoverUpdate()
                    onAnimationReachChanged: Qt.callLater(root._updateAnimationReach)
                    onDrawnReachChanged: {
                        if (dockPanel.zoomAmount > 0) {
                            dockPanel.reportPanelRect()
                            dockPanel.scheduleHoverUpdate()
                        }
                    }
                    // The Repeater can move its items after the model has told of it.
                    onIndexChanged: Qt.callLater(dockRepeater.relaidOut)
                    onDelegateGeometryChanged: root.scheduleDelegateGeometryRefresh()


                    // Drag and drop visual feedback
                    isPressed: root._pressedItem === taskDelegate
                    isDragSource: root._dragItem === taskDelegate
                                  || dragGhost.hiddenItem === taskDelegate
                    dragShift: root._gapShift(index)
                    dragShiftAnimationEnabled: !root._dropping
                    isExternalDropTarget: externalDropArea.highlights(taskDelegate)
                }
            }

            Repeater {
                model: DockSettings.appMenuEnabled && !root._appMenuLeads ? 1 : 0
                delegate: appMenuButtonDelegate
            }
        }

        Component {
            id: appMenuButtonDelegate
            AppMenuButton {
                id: menuButton
                readonly property int zoomSlot: root._appMenuLeads ? 0 : dockRepeater.count
                readonly property alias appearing: appear.running
                Component.onCompleted: {
                    root.appMenuButton = menuButton
                    if (dockPanel.animationsReady) appear.start()
                }
                Component.onDestruction: if (root.appMenuButton === menuButton) root.appMenuButton = null
                z: root._stackingOrder(menuButton, root.appMenuHovered)
                isKeyboardFocused: root.keyboardNavigating && root.appMenuHovered
                iconSize: root._iconSize
                shadowLayer: iconShadows.item
                maxZoomFactor: root._maxZoomFactor
                restOffset: root._appMenuLeads ? 0 : root._zoneGaps
                currentScale: dockPanel.zoomLayout.scales?.[zoomSlot] ?? 1.0
                // Follows the panel's end while an icon is off the dock.
                currentOffset: (dockPanel.zoomLayout.offsets?.[zoomSlot] ?? 0.0)
                    + (root._appMenuLeads ? 1 : -1) * dockPanel.closedGap / 2
                itemCenterX: root._primaryRestSlotStart(menuButton) + root._iconSize / 2
                onCurrentOffsetChanged: dockPanel.scheduleHoverUpdate()
                onCurrentScaleChanged: dockPanel.scheduleHoverUpdate()
                onActivated: root.toggleAppMenu()

                // Turned on or moved: shows as the tasks slide out of its slot.
                NumberAnimation {
                    id: appear
                    target: menuButton
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InCubic
                    onStopped: dockPanel.scheduleHoverUpdate()
                }
            }
        }
        DockDivider {
            id: launchersDivider
            objectName: "taskZonesSeparator"
            dock: root
            items: dockRepeater
            boundary: root.taskZoneBoundary
            origin: Qt.point(dockPanel.x, dockPanel.y)
            pixels: Qt.size(dockBackground._scaleX, dockBackground._scaleY)
            Accessible.name: i18n("Pinned and running apps separator")
        }
        DockDivider {
            id: restDivider
            objectName: "restSeparator"
            dock: root
            items: dockRepeater
            boundary: root.restBoundary
            atEnd: true
            origin: Qt.point(dockPanel.x, dockPanel.y)
            pixels: Qt.size(dockBackground._scaleX, dockBackground._scaleY)
            Accessible.name: i18n("Apps and other items separator")
        }
        Connections {
            target: DockModel.items
            function onLayoutChanged() { dockRepeater.layoutRevision++ }
            function onRowsMoved() { dockRepeater.layoutRevision++ }
            function onModelReset() { dockRepeater.layoutRevision++ }
        }
    }

    // External drag and drop (files, .desktop, URLs from other apps)
    DropArea {
        id: externalDropArea
        objectName: "externalDropArea"
        enabled: DockView.shown
        // With Trash or a folder, which act on files, the whole surface: a
        // hidden dock only has its reveal strip under the pointer.
        readonly property bool takesFiles: DockModel.trashIndex >= 0 || DockModel.stacks.count > 0
        parent: takesFiles ? root : dockPanel
        anchors.fill: parent
        // DropArea `keys` match Drag.keys of the source, not MIME formats,
        // so no filter is set here; MIME URI lists are handled in normalizedUrls().

        // The highlighted item itself, not its index, because rows
        // can shift during a drag. Becomes null when the item goes away.
        property DockItem dropTarget: null
        // Where the dragged files would go into the dock, see stackPlaceAt().
        property int place: -1
        // What a drop does, where that is not plain to see.
        readonly property string hint: {
            if (!containsDrag) return ""
            if (place >= 0) return i18nc("@info:tooltip while dragging files", "Keep in Dock")
            if (dropTarget?.isTrash) return i18nc("@info:tooltip while dragging files", "Move to Trash")
            if (!dropTarget?.isFolder) return ""
            return DockModel.trash.heldModifiers & Qt.ControlModifier
                ? i18nc("@info:tooltip while dragging files, %1 is a folder", "Copy to “%1”", dropTarget.displayName)
                : i18nc("@info:tooltip while dragging files, %1 is a folder", "Put into “%1”", dropTarget.displayName)
        }
        // What the drag offers, without its data: reading that asks the source
        // application, and a file transfer can often be read only once.
        property var _offer: null
        // The dragged files (krema::DragFiles), read past Qt: for a dragged link
        // Qt names the file behind it, and without the portal it names none.
        property var _files: null
        // The files if they come from a popup of this Krema, which it knows
        // without asking itself.
        property var _own: []
        property bool _revealing: false
        // The answer to the last event. A resting pointer sends no other, so a
        // drag refused then stays refused.
        property bool _accepted: false
        // The item under the pointer at that event or once the dock was shown.
        property DockItem _aimed: null

        function highlights(item) {
            return containsDrag && dropTarget === item
        }
        function _itemAt(x, y) {
            return dockRepeater.itemAt(root.computeExternalDropIndex(
                DockView.isVertical ? y - dockPanel.restY : x - dockPanel.restX))
        }
        function _dockAt(x, y, isRelease) {
            const onPanel = x >= dockPanel.restX && x <= dockPanel.restX + dockPanel.width
                && y >= dockPanel.restY && y <= dockPanel.restY + dockPanel.height
            const place = onPanel ? _placeAt(DockView.isVertical ? y - dockPanel.restY : x - dockPanel.restX) : -1
            const item = onPanel && place < 0 ? _itemAt(x, y) : null
            return {
                item: item,
                place: place,
                settled: DockVisibility.dockVisible && dockPanel.revealFraction === 1,
                target: !onPanel ? "" : !item ? "panel" : item.isTrash ? "trash" : item.isFolder ? "folder" : "app",
                highlighted: !isRelease || (item === dropTarget && place === externalDropArea.place),
            }
        }
        function _isLauncher() {
            const known = _own.length > 0 ? _own : (_files?.urls ?? [])
            return known.length > 0 && DockModel.isDesktopFile(known[0])
        }
        // An application is pinned instead, once its .desktop file is known.
        function _placeAt(pos) {
            const files = _own.length > 0 || _files !== null
            return files && !_isLauncher() && DockModel.stacks.available ? root.stackPlaceAt(pos, _held) : -1
        }
        // Along the dock, from the start of the panel.
        function _along(x, y) {
            const pos = DockView.isVertical ? y : x
            return takesFiles ? pos - (DockView.isVertical ? dockPanel.restY : dockPanel.restX) : pos
        }

        // On the edge of the last app a drop opens the files with it, as on the
        // rest of its icon. Held there for a moment, they stay in the dock.
        property bool _held: false
        property DockItem _heldOver: null // the app
        function _watchHold(x, y) {
            const pos = _along(x, y)
            if (root.stackPlaceAt(pos, true) < 0 || root.stackPlaceAt(pos, false) >= 0) {
                _held = false
                holdTimer.stop()
            } else if (!_held) {
                holdTimer.start()
            }
        }
        // Changes only from the app to that place: whatever else is under the
        // pointer by now, the user did not aim at it.
        function _hold(x, y) {
            if (dropTarget === null)
                return
            _held = true
            const dock = _dockAt(x, y, false)
            const at = takesFiles ? dock.place : _placeAt(_along(x, y))
            if (at < 0 || !(takesFiles ? _accepted && ExternalDrop.decide(_offerNow({ urls: 1, launcher: false }), dock) === "keep" : _keeps())) {
                _held = false
                return
            }
            _aimed = null
            _heldOver = dropTarget
            dropTarget = null
            place = at
        }
        Timer {
            id: holdTimer
            interval: 500
            onTriggered: externalDropArea._hold(externalDropArea.drag.x, externalDropArea.drag.y)
        }
        function _offerNow(data) {
            return Object.assign({ modifiers: DockModel.trash.heldModifiers }, _offer, data)
        }
        // Returns whether a drop here could do something.
        function _aim(x, y) {
            _watchHold(x, y)
            const dock = _dockAt(x, y, false)
            const offer = _offerNow({ urls: 1, launcher: true })
            const possible = ExternalDrop.decide(offer, dock) !== "reject"
            _aimed = dock.settled ? dock.item : null
            dropTarget = possible ? dock.item : null
            place = possible ? dock.place : -1
            // A resting pointer sends no event once the dock has slid in.
            return possible || (!dock.settled && ExternalDrop.hearsCopy(offer))
        }
        // The same for a dock that only opens files with its applications.
        function _aimAtApp(x, y) {
            _watchHold(x, y)
            const pos = _along(x, y)
            const at = _placeAt(pos)
            dropTarget = at < 0 ? dockRepeater.itemAt(root.computeExternalDropIndex(pos)) : null
            place = _keeps() ? at : -1
        }
        // Whether such a dock may keep the files: not with Shift, as elsewhere.
        function _keeps() {
            return _offer !== null && ExternalDrop.hearsCopy(_offerNow({}))
        }
        // Now it is known what is dragged, but the pointer did not move: go on
        // to pinning an application, never to what has slid under the pointer.
        function _urlsKnown(x, y) {
            if (place < 0 || !_isLauncher())
                return
            if (!takesFiles) {
                _aimAtApp(x, y)
                return
            }
            const target = _dockAt(x, y, false).target
            if (target === "app" || target === "panel") {
                _aim(x, y)
            } else {
                _aimed = null
                dropTarget = null
                place = -1
            }
        }
        // For such a dock: without the place, for one with Shift, the files are
        // for the app again that they were held over.
        function _recheckPlace(x, y) {
            const pos = _along(x, y)
            if (place < 0 || (place === _placeAt(pos) && _keeps()))
                return
            place = -1
            _held = false
            const item = dockRepeater.itemAt(root.computeExternalDropIndex(pos))
            dropTarget = item === _heldOver ? item : null
        }
        // Items can move away from a resting pointer, or a key be pressed or
        // released, and no event follows: update the highlight, without which
        // nothing happens. Never move it to another item, which the user did
        // not aim at.
        function recheck() {
            if (!containsDrag || !_offer)
                return
            if (!takesFiles) {
                _recheckPlace(drag.x, drag.y)
                return
            }
            const dock = _dockAt(drag.x, drag.y, false)
            const possible = _accepted && dock.item === _aimed && dock.place === place
                && ExternalDrop.decide(_offerNow({ urls: 1, launcher: true }), dock) !== "reject"
            dropTarget = possible ? dock.item : null
            if (!possible) place = -1
        }
        function _finish() {
            holdTimer.stop()
            _held = false
            _heldOver = null
            DockModel.setFilesDragged(false)
            dropTarget = null
            place = -1
            _own = []
            _aimed = null
            _accepted = false
            _offer = null
            if (_files)
                _files.discard()
            _files = null
            if (_revealing) {
                _revealing = false
                if (!root._pointerOnDock)
                    DockVisibility.setHovered(false)
            }
        }
        function _awaitListed() {
            return _own.length > 0 ? _own : _files ? _files.awaitUrls() : []
        }
        // Which files these are is known only after a check that takes a moment.
        // It names all of them or none, for @p act. Start it before the drop
        // handler returns: then the source ends the file transfer.
        function _release(act) {
            if (_own.length > 0) {
                DockStack.releaseDragged(act)
                return true
            }
            const files = _files
            _files = null
            files.released.connect(urls => {
                if (urls.length > 0)
                    act(urls)
            })
            return files.release()
        }
        // Put the files into the dock, by the names they were dragged with: Qt
        // names the file behind a link.
        function _keep(urls, place) {
            const listed = _awaitListed()
            const files = listed.length > 0 ? listed : urls
            if (files.length > 0)
                DockModel.stacks.add(files, place)
            return files.length > 0
        }
        // Returns whether the drop did something.
        function _dropFiles(drop) {
            const dock = _dockAt(drop.x, drop.y, true)
            const first = ExternalDrop.decide(_offerNow({ urls: 1, launcher: true }), dock)
            switch (first) {
            case "reject":
                return false
            case "trash":
                return _release(urls => DockModel.trash.trashUrls(urls))
            case "move":
            case "copy": {
                // The folder that was aimed at, wherever it is by then.
                const folder = DockModel.itemId(dock.item.index).slice("stack:".length)
                return _release(urls => DockModel.stacks.drop(folder, urls, first === "copy"))
            }
            }
            const urls = ExternalDrop.normalizedUrls(drop, _awaitListed)
            const offer = _offerNow({ urls: urls.length, launcher: urls.length > 0 && DockModel.isDesktopFile(urls[0]) })
            switch (ExternalDrop.decide(offer, dock)) {
            case "pin":
                return DockActions.addLauncher(urls[0])
            case "open":
                DockActions.openUrlsWithTask(dock.item.index, urls)
                return true
            case "keep":
                return _keep(urls, dock.place)
            }
            return false
        }

        Connections {
            target: externalDropArea._files
            function onUrlsChanged() { externalDropArea._urlsKnown(externalDropArea.drag.x, externalDropArea.drag.y) }
        }
        Connections {
            target: DockModel.trash
            function onHeldModifiersChanged() { externalDropArea.recheck() }
        }
        Connections {
            target: dockPanel
            function onRevealFractionChanged() {
                if (externalDropArea.takesFiles && externalDropArea.containsDrag && dockPanel.revealFraction === 1)
                    externalDropArea._aim(externalDropArea.drag.x, externalDropArea.drag.y)
            }
        }

        onEntered: function(drag) {
            // Text and other data are not for the dock. An editor may delete the
            // text when it hears "moved", so do not even take the drag.
            if (takesFiles && !drag.hasUrls) {
                drag.accepted = false
                return
            }
            drag.accepted = true
            // Browsers offer links and images as URLs too, next to HTML.
            const files = drag.hasUrls && !drag.formats.some(format => format === "text/html" || format === "text/x-moz-url")
            _own = Array.from(DockStack.draggedUrls())
            if (files && _own.length === 0)
                _files = DockView.readDrag()
            _offer = {
                copy: !!(drag.supportedActions & Qt.CopyAction),
                move: !!(drag.supportedActions & Qt.MoveAction),
                files: files,
            }
            DockModel.setFilesDragged(files)
            if (takesFiles) {
                _accepted = true
                // The compositor sends no pointer events during a drag, so this
                // is the only sign that a hidden dock has to come up.
                _revealing = true
                DockVisibility.setHovered(true)
            }
        }

        onPositionChanged: function(drag) {
            if (!takesFiles)
                _aimAtApp(drag.x, drag.y)
            else if ((_accepted = _aim(drag.x, drag.y)))
                drag.accept(Qt.CopyAction)
            else
                drag.accepted = false
        }

        onDropped: function(drop) {
            if (!DockView.shown) { // the drag was here before
                drop.accepted = false
                _finish()
                return
            }
            if (takesFiles) {
                if (_offer && _dropFiles(drop))
                    drop.accept(Qt.CopyAction)
                else
                    drop.accepted = false
                _finish()
                return
            }
            if (place >= 0) {
                drop.accepted = _keeps() && _keep([], place)
                _finish()
                return
            }
            let urls = ExternalDrop.normalizedUrls(drop, _awaitListed)

            if (urls.length === 0) {
                drop.accepted = false
                _finish()
                return
            }

            // Check first URL to classify the drop
            let firstUrl = urls[0]
            let isLauncher = DockModel.isDesktopFile(firstUrl)

            if (isLauncher) {
                // .desktop file -> add as pinned launcher
                DockActions.addLauncher(firstUrl)
            } else if (dropTarget) {
                // Regular file(s) on an app icon -> open with that app
                DockActions.openUrlsWithTask(dropTarget.index, urls)
            } else {
                // nothing to do with a file there
                drop.accepted = false
                _finish()
                return
            }

            drop.accepted = true
            _finish()
        }

        onExited: _finish()
    }

    // Where dragged files would go into the dock.
    Rectangle {
        id: placeMark
        objectName: "dockPlaceMark"
        parent: dockPanel
        // Keeps its place while it fades out.
        property real centre: 0
        readonly property int place: externalDropArea.place
        onPlaceChanged: {
            const edge = place >= 0 ? root._stackEdges()[place] : undefined
            if (edge !== undefined) centre = edge
        }
        readonly property real across: dockPanel.restThickness - Kirigami.Units.largeSpacing * 2
        z: 50
        width: DockView.isVertical ? across : 3
        height: DockView.isVertical ? 3 : across
        x: DockView.isVertical ? (parent.width - width) / 2 : Math.round(centre - 1.5)
        y: DockView.isVertical ? Math.round(centre - 1.5) : (parent.height - height) / 2
        radius: 1.5
        color: Kirigami.Theme.focusColor
        opacity: place >= 0 ? 1 : 0
        visible: opacity > 0
        Accessible.ignored: true
        Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
    }

    // The dragged icon
    DragGhost {
        id: dragGhost
        z: 200
        iconSize: root._iconSize
        shadowLayer: iconShadows.item
        shadowOrigin: Qt.point(dockPanel.x + dockRow.x, dockPanel.y + dockRow.y)
        overlay: DockView.dragLayer
        // The layer shares the dock's screen edge, not its origin.
        overlayOffset: overlay
            ? Qt.point(DockView.edge === 3 ? overlay.width - root.width : 0,
                       DockView.edge === 1 ? overlay.height - root.height : 0)
            : Qt.point(0, 0)
        onOverlayChanged: {
            overlayShown = false
            overlayPainted = false
        }
        onShownChanged: if (!shown) DockView.hideDragLayer()
        onLanded: {
            let launcher = root._unpinUrl
            if (launcher.toString() === "") return
            root._unpinUrl = ""
            DockActions.removeLauncher(launcher)
        }
    }

    // KWin fades the layer in (150 ms); hand over once it is opaque. A layer
    // that does not line up with the dock (another panel took space from only
    // one of them) stays unused.
    Timer {
        id: dragLayerFadeTimer
        interval: Kirigami.Units.shortDuration * 2
        onTriggered: {
            let layer = DockView.dragLayer
            dragGhost.overlayShown = layer !== null
                && (DockView.isVertical ? layer.height === root.height : layer.width === root.width)
        }
    }
    Connections {
        target: DockView
        function onDragLayerPainted() {
            if (dragGhost.overlayShown) dragGhost.overlayPainted = true
            else if (!dragLayerFadeTimer.running) dragLayerFadeTimer.start()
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
        function onPopupRequested(index) { root._openStack(index) }
        function onTaskLaunching(index) {
            let item = dockRepeater.itemAt(index)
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
        running: tooltipItem.visible && root.hoveredIndex >= 0 && !PreviewController.visible && !root._hoverHeld
        onTriggered: root._tryAutoPreview()
    }

    // Sync dock hover state when preview closes:
    // If preview was keeping dock hovered and mouse is no longer on dock,
    // release hover so dock can hide.
    Connections {
        target: PreviewController
        function onVisibleChanged() {
            let transferEnded = !PreviewController.visible && root._previewTransferActive
            if (!PreviewController.visible)
                root._previewTransferActive = false
            // The menu hold hides the preview; hover is reconciled on close.
            if (root._hoverHeld) return
            if (transferEnded && !root.keyboardNavigating) {
                dockPanel.pointerInZone = false
                root._zoomActive = false
            }
            if (!PreviewController.visible && !root._pointerOnDock) {
                // Preview closed and mouse not on dock → release zoom smoothly
                if (!root.keyboardNavigating) {
                    dockPanel.pointerInZone = false
                    root._zoomActive = false
                }
                DockVisibility.setHovered(false)
            } else if (!PreviewController.visible && root.hoveredIndex >= 0
                       && !root.keyboardNavigating && !root._dragActive) {
                // Resume a stopped tooltip without delaying a pending hover.
                tooltipTimer.start()
            }
        }
    }

    // Custom tooltip / preview trigger timer.
    // For items with windows or media: shows the preview popup (separate
    // layer-shell surface). For the others: shows the in-scene text tooltip.
    Timer {
        id: tooltipTimer
        interval: DockSettings.previewHoverDelay
        onTriggered: {
            if (root._hoverHeld || root._popupOpen) return
            if (root.appMenuHovered) {
                tooltipItem.show = !PreviewController.visible
                return
            }
            if (root.hoveredIndex < 0) return
            // Row removed under the hover before the re-hit-test ran.
            if (root.hoveredIndex >= dockRepeater.count
                    || !dockRepeater.itemAt(root.hoveredIndex)) return
            if (DockSettings.previewEnabled && root._canPreview(root.hoveredIndex)) {
                // Windows or media to show → preview popup
                let item = dockRepeater.itemAt(root.hoveredIndex)
                if (item) root.showPreviewForItem(root.hoveredIndex, item)
            } else if (!PreviewController.visible) {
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
        // Files dragged onto Trash, a folder or between items name what the
        // drop will do.
        readonly property bool dropHint: externalDropArea.hint !== ""
        readonly property bool placeHint: externalDropArea.place >= 0
        readonly property Item anchorItem: placeHint ? placeMark : dropHint ? dropAnchor : root.hoveredItem
        // Visual centre in dockPanel: rest centre plus the animated zoom offset
        // (Scale keeps the centre).
        readonly property real anchorCentre: placeHint ? placeMark.centre
            : !anchorItem ? 0
            : root._primaryRestSlotStart(anchorItem) + (DockView.isVertical ? anchorItem.height : anchorItem.width) / 2
                + root._geometryOf(anchorItem).offset
        readonly property Item dropAnchor: externalDropArea.dropTarget
        // Rows can go away before the hover is re-tested; there is no item to
        // point at then.
        visible: anchorItem !== null && (dropHint || (show && root.hoveredName.length > 0))

        // Reset when hover changes
        onVisibleChanged: if (!visible) show = false

        // Longer names elide on vertical docks instead of clipping at the surface edge
        readonly property real maxSideWidth: Kirigami.Units.gridUnit * 15

        // Distance from the panel. Up to double size the label lies over the
        // end of the magnified icon; past that it would cover its middle, so
        // it stands clear of the icon (krema::tooltipClearance() reserves it).
        // While files are dragged the icons rest, and Trash rises below it.
        readonly property real gap: Kirigami.Units.largeSpacing
            + (dropHint ? root._iconSize * ((dropAnchor?.dropScale ?? 1) - 1)
               : root._maxZoomFactor > 2 ? Math.max(0, root._zoomExtension - Kirigami.Units.largeSpacing) : 0)

        // Position on the opposite side of the dock edge
        x: {
            if (!anchorItem) return 0
            if (DockView.edge === 2) return dockPanel.x + dockPanel.width + gap  // Left → right
            if (DockView.edge === 3) return dockPanel.x - width - gap            // Right → left
            let centred = dockPanel.x + anchorCentre - width / 2
            // Long names at the end of a crowded row stay on screen
            return Math.max(0, Math.min(centred, root.width - width))
        }
        y: {
            if (!anchorItem) return 0
            if (DockView.edge === 0) return dockPanel.y + dockPanel.height + gap  // Top → below
            if (DockView.edge === 1) return dockPanel.y - height - gap            // Bottom → above
            return dockPanel.y + anchorCentre - height / 2
        }

        Kirigami.Theme.colorSet: Kirigami.Theme.Tooltip
        Kirigami.Theme.inherit: false

        width: tooltipLabel.width + Kirigami.Units.largeSpacing * 2
        height: tooltipLabel.implicitHeight + Kirigami.Units.largeSpacing
        radius: Kirigami.Units.smallSpacing
        color: Kirigami.Theme.backgroundColor
        z: 100

        // Not a Label: that has a HoverHandler, which takes the hover from the
        // dock where the tooltip lies over a zoomed icon.
        Text {
            id: tooltipLabel
            color: Kirigami.Theme.textColor
            font: Kirigami.Theme.defaultFont
            anchors.centerIn: parent
            width: DockView.isVertical
                ? Math.min(implicitWidth, tooltipItem.maxSideWidth - Kirigami.Units.largeSpacing * 2)
                : Math.min(implicitWidth, root.width - Kirigami.Units.largeSpacing * 2)
            elide: Text.ElideRight
            // Window titles are chosen by the apps.
            textFormat: Text.PlainText
            text: tooltipItem.dropHint ? externalDropArea.hint : root.hoveredName
            maximumLineCount: 1
            Accessible.ignored: true
        }

        // Hide tooltip and manage preview when hover changes
        Connections {
            target: root
            function onHoveredIndexChanged() {
                tooltipItem.show = false
                tooltipTimer.stop()
                if (root._hoverHeld) return
                if (root.hoveredIndex < 0) {
                    // Mouse left dock: start delayed preview hide
                    PreviewController.hidePreviewDelayed()
                } else if (!root.keyboardNavigating) {
                    // Moved to different icon (mouse): restart tooltip timer,
                    // hide preview with delay (allows moving to adjacent icon)
                    PreviewController.hidePreviewDelayed()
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
        target: DockModel.items
        function onDataChanged() { root._followSelection() }
        function onRowsInserted(parent, first) {
            root._settleBeforeFrame = DockSettings.showRecentApps
            root._followSelection()
            root.scheduleDelegateGeometryRefresh()
            // Background players and Trash push items away under the pointer.
            if (DockModel.taskRow(first) >= 0) root._tryAutoPreview()
            else root.scheduleHoverRehit()
        }
        function onRowsRemoved() {
            root._followSelection()
            root.scheduleDelegateGeometryRefresh()
            root.scheduleHoverRehit()
        }
        function onRowsMoved() {
            root._followSelection()
            root.scheduleDelegateGeometryRefresh()
            root.scheduleHoverRehit()
        }
        function onLayoutChanged() {
            root._followSelection()
            root.scheduleDelegateGeometryRefresh()
        }
        function onModelReset() {
            root._followSelection()
            root.scheduleDelegateGeometryRefresh()
            root.scheduleHoverRehit()
        }
    }
}
