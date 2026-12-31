// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0
import "panelshape.js" as PanelShape
import "previewmotion.js" as Motion

/**
 * Preview popup root component.
 *
 * Loaded into a full-width layer-shell overlay surface.
 * Only the popup rectangle receives input (via input region in C++).
 *
 * Keyboard navigation is driven entirely from the dock surface via
 * PreviewController C++ properties (previewKeyboardActive, focusedThumbnailIndex).
 * This avoids unreliable focus transfer between layer-shell surfaces.
 */
Item {
    id: root
    anchors.fill: parent

    // C++ singletons: PreviewController, DockModel

    readonly property bool hasWindowContent: windowShapes.length > 0

    function checkPopupStillHasContent() {
        if (!PreviewController.visible || PreviewController.parentIndex < 0)
            return
        let parentIdx = PreviewController.parentIndex
        let parentModelIdx = DockModel.taskModelIndex(parentIdx)
        let isWindowOrGroup = parentModelIdx.valid && (
            Boolean(DockModel.tasksModel.data(
                parentModelIdx, TaskManager.AbstractTasksModel.IsWindow))
            || DockModel.childCount(parentIdx) > 0
        )
        if (!isWindowOrGroup && !root.hasWindowContent && !root.mediaWanted) {
            if (PreviewController.previewKeyboardActive)
                PreviewController.endPreviewKeyboardNav()
            PreviewController.hidePreview()
        }
    }

    function announcePreviewOpen(appName, count) {
        Accessible.announce(
            count > 0 ? i18np("Preview for %2, %1 window", "Preview for %2, %1 windows", count, appName) : i18n("Media controls for %1", appName),
            Accessible.Polite)
    }


    // A held slider keeps the popup open while the pointer strays off it.
    function updateHovered() {
        PreviewController.setPreviewHovered(surfaceHover.hovered || mediaLoader.dragging)
    }

    // At most four windows are captured at a time, and only windows whose
    // thumbnail is on the screen. With more, the first three stay live and the
    // fourth stream visits the others once, which keep that frame. After that
    // it stays with the window under the pointer or the keyboard focus.
    readonly property int maxStreams: 4
    property int _visiting: -1

    function scheduleStreams() { Qt.callLater(_assignStreams) }

    function _assignStreams() {
        if (!root.onScreen || root.arrangement.list) {
            // Nothing is captured or kept for a closed popup or a list.
            for (let i = 0; i < thumbnailRepeater.count; ++i)
                thumbnailRepeater.itemAt(i)?.release()
            return
        }
        const shown = []
        for (let i = 0; i < thumbnailRepeater.count; ++i) {
            const item = thumbnailRepeater.itemAt(i)
            if (!item || item.leaving) continue
            const x = item.mapToItem(root, 0, 0).x
            if (x < root.width && x + item.width > 0) shown.push(i)
        }
        let live = shown
        if (shown.length > maxStreams) {
            const others = shown.slice(maxStreams - 1)
            _visiting = others.find(i => thumbnailRepeater.itemAt(i).wanted)
                ?? others.find(i => !thumbnailRepeater.itemAt(i).visited)
                ?? (others.includes(_visiting) ? _visiting : others[0])
            live = shown.slice(0, maxStreams - 1).concat(_visiting)
        }
        // A window giving up its stream holds it until its last frame is kept,
        // and calls back here then: only free streams are handed on.
        let used = 0
        for (let i = 0; i < thumbnailRepeater.count; ++i) {
            const item = thumbnailRepeater.itemAt(i)
            if (!item) continue
            if (!live.includes(i)) item.live = false
            if (item.capturing) ++used
        }
        for (const i of live) {
            const item = thumbnailRepeater.itemAt(i)
            if (!item.capturing) {
                if (used >= maxStreams) continue
                ++used
            }
            item.live = true
        }
    }

    // Surface-level hover detection: keep preview visible when mouse is anywhere
    // on this surface. The C++ input region (updateInputRegion) already constrains
    // which events reach this surface to the visible popup rectangle, so detecting
    // hover at the surface root is equivalent to detecting hover on the popup.
    // This is more reliable than a popup-child MouseArea because it doesn't depend
    // on popup geometry, which can shift during layout.
    HoverHandler {
        id: surfaceHover
        // Hover also ends for a moment when the item under the pointer goes.
        onPointChanged: if (hovered && root.closing && !root.atClosing(point.position)) root.closing = null
        onHoveredChanged: {
            root.updateHovered()
            // Mouse movement cancels keyboard navigation in preview
            if (hovered && PreviewController.previewKeyboardActive) {
                PreviewController.endPreviewKeyboardNav()
            }
        }
    }

    // Parent's window IDs — used by both grouped and single preview.
    // On Wayland these are UUID strings matching Plasma's WinIdList format.
    // Kept as a direct QVariantList from the model (like Plasma's approach).
    property var parentWinIds: []
    /// The popup moved on with the same windows, only their row changed.
    property bool sameApp: false

    // Child window model for grouped preview.
    // Uses ListModel instead of JS array so Repeater preserves delegates
    // on incremental updates — critical for keeping PipeWire streams alive.
    ListModel {
        id: childWindowModel
    }

    function rebuildChildModel() {
        let parentIdx = PreviewController.parentIndex
        // A closed popup keeps its windows until it has faded, and its
        // delegates for the next time.
        if (parentIdx < 0) return

        // Get ALL window IDs from the parent task (like Plasma does).
        let parentModelIdx = DockModel.taskModelIndex(parentIdx)
        // Not tasksModel.data(): for an item without a task it answers with
        // some other window.
        let allWinIds = DockModel.windowIds(parentIdx)
        parentWinIds = allWinIds

        const entries = []
        const shapes = []
        const add = (index, winId, childIndex) => {
            if (!winId) return // KWin has not told it yet
            const data = role => DockModel.tasksModel.data(index, role)
            entries.push({
                winId: String(winId),
                title: data(Qt.DisplayRole) || "",
                isMinimized: data(TaskManager.AbstractTasksModel.IsMinimized) || false,
                isActive: data(TaskManager.AbstractTasksModel.IsActive) || false,
                childIndex: childIndex,
                place: entries.length,
                leaving: false
            })
            const geometry = data(TaskManager.AbstractTasksModel.Geometry)
            shapes.push(geometry && geometry.width > 0 && geometry.height > 0 ? geometry.width / geometry.height : 0)
        }
        // A window on its own is the parent row itself (childIndex -1); two or
        // more are its children. Each child knows its window: the parent's list
        // follows a closed window only later.
        const childCount = DockModel.childCount(parentIdx)
        // A group on its way to a single window names the closed one, too, and
        // maybe first. It changes once more at once.
        if (childCount === 0 && allWinIds.length > 1) return
        if (childCount === 0)
            add(parentModelIdx, allWinIds[0], -1)
        for (let i = 0; i < childCount; i++) {
            const child = DockModel.tasksModel.makeModelIndex(DockModel.taskRow(parentIdx), i)
            add(child, DockModel.tasksModel.data(child, TaskManager.AbstractTasksModel.WinIdList)?.[0], i)
        }

        // A window that is gone leaves, and stands behind the others meanwhile.
        // The window under the pointer stays there. If it was closed, the next
        // one comes with its close button to where that of the closed one was.
        let held = popup.windowUnderPointer()
        let spot = held < 0 ? null : popup.closeSpot(held)
        if (surfaceHover.hovered && atClosing(surfaceHover.point.position) && !entries.some(entry => entry.winId === closing.winId)) {
            for (let i = 0; i < popup.arrangement.cells.length; ++i) {
                if (childWindowModel.get(i)?.winId !== closing.winId) continue
                held = i
                spot = popup.atRest(closing.at)
            }
        }
        const heldId = childWindowModel.get(held)?.winId
        _rebuilding = true

        const animated = gliding && windowMotion !== Motion.NONE && pace > 0 && childWindowModel.count > 0
        for (let i = childWindowModel.count - 1; i >= 0; --i) {
            const window = childWindowModel.get(i)
            if (window.leaving || entries.some(entry => entry.winId === window.winId)) continue
            if (animated) {
                thumbnailRepeater.itemAt(i).hold()
                childWindowModel.setProperty(i, "leaving", true)
            } else {
                childWindowModel.remove(i)
            }
        }
        // The others keep their delegates, and with them their PipeWire streams.
        _arriving = animated
        entries.forEach((entry, i) => {
            let from = i
            while (from < childWindowModel.count && childWindowModel.get(from).winId !== entry.winId) ++from
            if (from === childWindowModel.count) {
                childWindowModel.insert(i, entry)
            } else {
                if (from !== i) childWindowModel.move(from, i, 1)
                childWindowModel.set(i, entry)
            }
        })
        _arriving = false

        if (shapes.length !== windowShapes.length || shapes.some((shape, i) => shape !== windowShapes[i]))
            windowShapes = shapes

        _rebuilding = false
        const same = entries.findIndex(entry => entry.winId === heldId)
        popup.reportSize(spot, same < 0 ? Math.min(held, entries.length - 1) : same)
        popup.showFocused()

        // Retry screencast for delegates where KWin hadn't registered the window yet.
        // Called on each KDE model event (dataChanged, rowsInserted, etc.),
        // so new windows get multiple retry chances without timers.
        for (let i = 0; i < thumbnailRepeater.count; i++) {
            let item = thumbnailRepeater.itemAt(i)
            if (item) item.retryScreencast()
        }
    }

    /// Removes the windows that have left.
    function sweep() {
        for (let i = childWindowModel.count - 1; i >= 0; --i) {
            if (childWindowModel.get(i).leaving && thumbnailRepeater.itemAt(i)?.share === 0) childWindowModel.remove(i)
        }
    }

    /// Row in the model of the window at \a place, not counting those that leave.
    function rowOf(place) {
        for (let i = 0; i < childWindowModel.count; ++i) {
            const window = childWindowModel.get(i)
            if (!window.leaving && window.place === place) return i
        }
        return -1
    }

    Connections {
        target: PreviewController
        function onThumbnailChosen(thumbnail) { root.chosen = childWindowModel.get(root.rowOf(thumbnail))?.winId ?? "" }
        function onParentIndexChanged() {
            if (PreviewController.parentIndex >= 0) {
                root.chosen = ""
                // Different app = different PipeWire streams, must recreate delegates.
                // The same app at another row keeps them.
                const known = root.parentWinIds
                const ids = DockModel.windowIds(PreviewController.parentIndex)
                root.sameApp = ids.some(id => known.some(other => String(other) === String(id)))
                root.switching = !root.sameApp
                if (!root.sameApp)
                    childWindowModel.clear()
            }
            root.rebuildChildModel()
        }
        function onVisibleChanged() {
            root.scheduleStreams()
            root._updateMedia()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                let count = root.windowShapes.length
                root.announcePreviewOpen(PreviewController.appName, count)
            }
        }
    }


    // Also rebuild when the underlying model data changes (window close, title change)
    Connections {
        target: DockModel.tasksModel
        // QML handlers run before C++ slots, so parentIndex can still be the row
        // from before the change: let the controller find its item first.
        function onDataChanged() {
            PreviewController.followItem()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.switching = false
                root.rebuildChildModel()
                root.checkPopupStillHasContent()
            }
        }
        function onRowsInserted() {
            PreviewController.followItem()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.switching = false
                root.rebuildChildModel()
            }
        }
        function onRowsRemoved() {
            PreviewController.followItem()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.switching = false
                root.rebuildChildModel()
                root.checkPopupStillHasContent()
            }
        }
    }

    // --- What is shown ---
    // The controller forgets its item at once when the popup closes. The popup
    // keeps what it shows until it has faded.

    readonly property int look: DockSettings.previewStyle
    readonly property bool mediaWanted: DockSettings.previewMediaControls && PreviewController.media.hasMedia
    property bool mediaShown: false
    property string shownIcon: "application-x-executable"
    readonly property bool wanted: PreviewController.visible && PreviewController.parentIndex >= 0
        && (hasWindowContent || mediaWanted)
    /// 0 closed .. 1 open
    property real presence: wanted ? 1 : 0
    readonly property bool onScreen: wanted || presence > 0
    /// An open popup glides to the next app and to its new size.
    readonly property bool gliding: wanted && presence > 0
    Behavior on presence {
        enabled: root.chosen ? root.pickMotion !== Motion.NONE : root.openMotion !== Motion.AT_ONCE
        NumberAnimation {
            duration: root.pace * (root.chosen ? Motion.pickTime : root.wanted ? Motion.openTime : Motion.closeTime)
            easing.type: root.chosen ? Easing.OutQuad : Easing.OutCubic
        }
    }

    // --- Motion (previewmotion.js) ---

    readonly property int openMotion: DockSettings.previewOpenMotion
    readonly property int switchMotion: DockSettings.previewSwitchMotion
    readonly property int windowMotion: DockSettings.previewWindowMotion
    readonly property int pickMotion: DockSettings.previewPickMotion
    /// Length of the animations: Plasma's speed, 0 for none, and the user's.
    readonly property real pace: Kirigami.Units.shortDuration / Math.max(1, DockSettings.previewMotionSpeed)
    /// The popup is on its way to another app, not to a new size.
    property bool switching: false
    readonly property bool glides: gliding && (switching ? switchMotion : windowMotion) === Motion.MOVE
    /// The window that was chosen, until the popup is gone.
    property string chosen: ""
    property bool _arriving: false
    property bool _rebuilding: false

    /// The window whose close button was clicked, and where. As long as the
    /// pointer rests there, a further click is meant for the next close button.
    /// Where that cannot come to the pointer, the click must not choose a window.
    property var closing: null
    function atClosing(point) {
        return closing !== null && Math.abs(point.x - closing.at.x) <= Kirigami.Units.smallSpacing
            && Math.abs(point.y - closing.at.y) <= Kirigami.Units.smallSpacing
    }
    onWantedChanged: closing = null

    onOnScreenChanged: {
        if (!onScreen) {
            chosen = ""
            parentWinIds = []
            _updateMedia()
        }
        scheduleStreams()
    }
    onMediaWantedChanged: {
        _updateMedia()
        if (!mediaWanted) // the last thing a popup without windows showed
            Qt.callLater(checkPopupStillHasContent)
    }
    Component.onCompleted: _updateMedia()
    function _updateMedia() {
        if (mediaWanted || PreviewController.visible || !onScreen)
            mediaShown = mediaWanted
    }

    readonly property string _currentIcon: {
        // iconName() is invokable, so track the model's artwork revision.
        const revision = DockView.iconCacheVersion
        return PreviewController.parentIndex >= 0
            ? DockModel.iconName(PreviewController.parentIndex) || "application-x-executable" : ""
    }
    on_CurrentIconChanged: if (_currentIcon) shownIcon = _currentIcon

    // --- Arrangement ---

    /// More windows than this are a list of titles.
    readonly property int maxPictures: 6
    readonly property int maxPerRow: 4
    readonly property real cornerRadius: Math.min(16, PanelShape.panelRadius(DockSettings, DockView.backgroundStyleType, DockView.iconSize))
    readonly property bool smoothCorners: PanelShape.smoothCorners(DockSettings, DockView.backgroundStyleType)
    readonly property real cardPadding: Kirigami.Units.smallSpacing + 2
    readonly property real headerHeight: Math.max(Kirigami.Units.iconSizes.smallMedium, Math.ceil(titleMetrics.height)) + cardPadding
    readonly property real lineHeight: Math.max(Kirigami.Units.iconSizes.medium, Math.ceil(titleMetrics.height) + 2 * Kirigami.Units.smallSpacing) + Kirigami.Units.smallSpacing
    FontMetrics { id: titleMetrics; font: Kirigami.Theme.defaultFont }

    /// Width / height of each window. Set once the model is complete, so that the
    /// popup goes from one size straight to the next.
    property var windowShapes: []

    readonly property var arrangement: {
        const vertical = DockView.isVertical
        const floating = root.look === 1
        const shapes = root.windowShapes
        const count = shapes.length
        const mediaHeight = root.mediaShown ? mediaLoader.implicitHeight + 2 * Kirigami.Units.largeSpacing : 0
        const depth = PreviewController.maxContentDepth
        const length = PreviewController.maxContentLength
        // Where media controls would leave no room for windows, the popup grows
        // over the icon.
        const tallest = vertical ? length : depth
        const room = {
            width: vertical ? depth : length,
            height: Math.max(tallest - mediaHeight, Math.min(tallest, 160))
        }
        const pictures = count <= root.maxPictures ? root._arrangePictures(count, shapes, room, floating) : null
        // Pictures too small to tell apart are no better than their titles.
        if (pictures && (count === 1 || pictures.scale * DockSettings.previewThumbnailSize >= 110))
            return pictures
        return root._arrangeList(count, room)
    }

    function _arrangePictures(count, shapes, room, floating) {
        const pad = floating ? 0 : cardPadding
        const gap = floating ? Kirigami.Units.largeSpacing + 2 : 2
        const inner = floating ? 0 : 2 * cardPadding
        const header = floating ? 0 : headerHeight
        const width = DockSettings.previewThumbnailSize
        const height = width * 0.625
        // All windows are equally high, and as wide as their shape asks for.
        // A narrow one keeps a card with room for its title.
        const sizes = []
        for (let i = 0; i < count; ++i) {
            const shape = shapes[i] > 0 ? shapes[i] : 1.6
            const picture = Math.min(width * 1.2, height * shape)
            sizes.push({ picture: picture, height: picture / shape, cell: Math.max(picture, width * 0.6) })
        }
        let best = null
        for (let rows = Math.max(1, Math.ceil(count / maxPerRow)); rows <= Math.max(1, count); ++rows) {
            const perRow = Math.ceil(count / rows)
            let scale = Math.min(1, (room.height - 2 * pad - (rows - 1) * gap - rows * (inner + header)) / (rows * height))
            for (let first = 0; first < count; first += perRow) {
                const row = sizes.slice(first, first + perRow)
                const cells = row.reduce((sum, size) => sum + size.cell, 0)
                scale = Math.min(scale, (room.width - 2 * pad - (row.length - 1) * gap - row.length * inner) / cells)
            }
            if (!best || scale > best.scale)
                best = { rows: rows, perRow: perRow, scale: scale }
            if (scale >= 1) break
        }
        const scale = Math.max(0.05, best.scale)
        const cells = []
        let total = 0
        const rowWidths = []
        for (let i = 0; i < count; ++i) {
            const row = Math.floor(i / best.perRow)
            const cellWidth = Math.floor(sizes[i].cell * scale) + inner
            const x = rowWidths[row] === undefined ? 0 : rowWidths[row] + gap
            rowWidths[row] = x + cellWidth
            total = Math.max(total, rowWidths[row])
            cells.push({ x: x, y: row * (Math.floor(height * scale) + inner + header + gap), row: row,
                width: cellWidth, height: Math.floor(height * scale) + inner + header,
                pictureWidth: Math.floor(sizes[i].picture * scale), pictureHeight: Math.floor(sizes[i].height * scale) })
        }
        for (const cell of cells)
            cell.x += Math.floor((total - rowWidths[cell.row]) / 2)
        const last = cells[cells.length - 1]
        return { list: false, panel: !floating, pad: pad, scale: scale, cells: cells, width: total,
            height: last ? last.y + last.height : 0, fullHeight: last ? last.y + last.height : 0 }
    }

    function _arrangeList(count, room) {
        const pad = cardPadding
        const width = Math.min(room.width - 2 * pad, Kirigami.Units.gridUnit * 18)
        const fullHeight = count * lineHeight
        const height = Math.min(fullHeight, Math.max(lineHeight, room.height - 2 * pad))
        // The attached scroll bar takes pointer events over the rows.
        const gutter = fullHeight > height ? scrollBar.width : 0
        const left = scrollBar.mirrored ? gutter : 0
        const cells = []
        for (let i = 0; i < count; ++i)
            cells.push({ x: left, y: i * lineHeight, width: Math.max(0, width - gutter), height: lineHeight, pictureWidth: 0, pictureHeight: 0 })
        return { list: true, panel: true, pad: pad, scale: 1, cells: cells, width: width, fullHeight: fullHeight, height: height }
    }

    Binding {
        target: PreviewController
        property: "listed"
        value: root.arrangement.list
    }

    // The visible popup: a panel with the windows on it, or just the windows.
    Item {
        id: popup

        readonly property var arrangement: root.arrangement
        readonly property real pad: arrangement.pad
        readonly property bool hasWindows: root.hasWindowContent
        // The media controls stand on the panel, or on one of their own.
        readonly property real mediaPad: Kirigami.Units.largeSpacing
        readonly property real mediaGap: !hasWindows ? 0 : arrangement.panel ? 0 : Kirigami.Units.largeSpacing + 2
        readonly property real mediaWidth: root.mediaShown
            ? Math.min(Math.max(arrangement.width + 2 * pad, Kirigami.Units.gridUnit * 15 + 2 * mediaPad),
                DockView.isVertical ? PreviewController.maxContentDepth : PreviewController.maxContentLength) : 0
        readonly property real targetWidth: Math.max(hasWindows ? arrangement.width + 2 * pad : 0, mediaWidth)
        readonly property real targetHeight: (hasWindows ? arrangement.height + 2 * pad : 0)
            + (root.mediaShown ? mediaGap + mediaLoader.implicitHeight + (arrangement.panel && hasWindows ? 1 : 2) * mediaPad : 0)

        // Report size to controller for input region + positioning
        onTargetWidthChanged: reportSize(null, -1)
        onTargetHeightChanged: reportSize(null, -1)
        /// With a \a spot, the popup goes to where the close button of the
        /// window at \a row is there.
        function reportSize(spot, row) {
            if (root._rebuilding) return
            let along = DockView.isVertical ? PreviewController.contentY : PreviewController.contentX
            let lift = PreviewController.lift
            if (spot && row >= 0) {
                const now = closeSpot(row)
                const x = spot.x - now.x
                const y = spot.y - now.y
                along += DockView.isVertical ? y : x
                lift += DockView.edge === 0 ? y : DockView.edge === 2 ? x
                    : DockView.edge === 1 ? PreviewController.contentHeight - targetHeight - y
                    : PreviewController.contentWidth - targetWidth - x
            }
            PreviewController.setContentSize(targetWidth, targetHeight, along, lift)
        }

        // Both in the popup at rest, not where it glides at the moment.
        readonly property real rowX: pad + Math.round((targetWidth - 2 * pad - arrangement.width) / 2)
        function closeSpot(row) {
            const thumbnail = thumbnailRepeater.itemAt(row)
            const spot = thumbnail.closeSpot()
            return Qt.point(rowX + thumbnail.cell.x + spot.x, pad + thumbnail.cell.y - windowArea.contentY + spot.y)
        }
        /// \a point of the surface in the popup.
        function atRest(point) {
            const inset = room + PreviewController.lift
            return Qt.point(point.x - (DockView.edge === 2 ? inset
                    : DockView.edge === 3 ? root.width - inset - PreviewController.contentWidth : PreviewController.contentX),
                point.y - (DockView.edge === 0 ? inset
                    : DockView.edge === 1 ? root.height - inset - PreviewController.contentHeight : PreviewController.contentY))
        }
        function windowUnderPointer() {
            if (!surfaceHover.hovered) return -1
            const pointer = atRest(surfaceHover.point.position)
            return arrangement.cells.findIndex((cell, row) => {
                const left = pointer.x - rowX - cell.x
                const top = pointer.y - pad + windowArea.contentY - cell.y
                return left >= 0 && left < cell.width && top >= 0 && top < cell.height && row < childWindowModel.count
            })
        }

        /// Scrolls the list to the window with the keyboard focus.
        function showFocused() {
            const cell = arrangement.cells[root.rowOf(PreviewController.focusedThumbnailIndex)]
            if (cell && windowArea.interactive)
                windowArea.contentY = Math.max(cell.y + cell.height - windowArea.height, Math.min(cell.y, windowArea.contentY))
        }

        /// Between the surface's edge at the dock and the popup.
        readonly property real room: PreviewController.shadowRoom
        property real lift: PreviewController.lift
        property real along: DockView.isVertical ? PreviewController.contentY : PreviewController.contentX
        property real radius: root.cornerRadius
        /// Out of the dock when it opens.
        readonly property int poseMotion: root.chosen ? Motion.FADE : root.openMotion
        readonly property real slide: Motion.way(poseMotion, root.presence) * Kirigami.Units.largeSpacing * 1.5
        readonly property real slideX: DockView.edge === 2 ? -slide : DockView.edge === 3 ? slide : 0
        readonly property real slideY: DockView.edge === 0 ? -slide : DockView.edge === 1 ? slide : 0

        // Attached to the dock's side whatever its size is at the moment.
        x: DockView.edge === 2 ? room + lift : DockView.edge === 3 ? root.width - room - lift - width : along
        y: DockView.edge === 0 ? room + lift : DockView.edge === 1 ? root.height - room - lift - height : along
        width: targetWidth
        height: targetHeight
        visible: root.presence > 0
        opacity: root.chosen ? 1 : root.presence * arrival
        /// Of everything but the chosen window.
        readonly property real rest: root.chosen ? Motion.restShare(root.pickMotion, root.presence) : 1
        // Grows from the side at the dock, where the icon is.
        readonly property real zoom: Motion.size(poseMotion, root.presence)
        readonly property real originX: DockView.edge === 2 ? 0 : DockView.edge === 3 ? width
            : Math.max(0, Math.min(width, PreviewController.itemCenter - along))
        readonly property real originY: DockView.edge === 0 ? 0 : DockView.edge === 1 ? height
            : Math.max(0, Math.min(height, PreviewController.itemCenter - along))
        transform: [
            Scale { origin.x: popup.originX; origin.y: popup.originY; xScale: popup.zoom; yScale: popup.zoom },
            Translate { x: popup.slideX; y: popup.slideY }
        ]
        /// Fades in at the next app.
        property real arrival: 1
        NumberAnimation {
            id: arrive
            target: popup
            property: "arrival"
            from: 0
            to: 1
            duration: root.pace * Motion.switchTime
            easing.type: Easing.OutCubic
        }

        component Glide: NumberAnimation {
            duration: root.pace * Motion.switchTime
            easing.type: Easing.OutCubic
        }
        Behavior on along { enabled: root.glides; Glide {} }
        Behavior on lift { enabled: root.glides; Glide {} }
        Behavior on width { enabled: root.glides; Glide {} }
        Behavior on height { enabled: root.glides; Glide {} }

        onXChanged: root.scheduleStreams()

        Accessible.role: Accessible.PopupMenu
        Accessible.name: PreviewController.appName
            ? i18n("Preview for %1", PreviewController.appName)
            : ""

        Kirigami.Theme.colorSet: Kirigami.Theme.Window
        Kirigami.Theme.inherit: false

        // Kept while it fades.
        property bool frosted: false
        Binding on frosted {
            when: PreviewController.visible
            value: PreviewController.frosted
            restoreMode: Binding.RestoreNone
        }

        // KWin blurs behind this rect. Blur cannot be faded, so it waits until
        // the panel is there to cover it.
        readonly property rect panelRect: arrangement.panel && opacity * rest > 0.3
            ? Qt.rect(x + slideX + originX * (1 - zoom), y + slideY + originY * (1 - zoom), width * zoom, height * zoom)
            : Qt.rect(0, 0, 0, 0)
        onPanelRectChanged: PreviewController.setPanelRect(panelRect)
        readonly property real blurRadius: root.smoothCorners ? PanelShape.circleRadius(radius) : radius
        onBlurRadiusChanged: PreviewController.setCornerRadius(blurRadius)
        Component.onCompleted: PreviewController.setCornerRadius(blurRadius)

        component Panel: Item {
            id: panel
            property bool frosted: false
            PreviewShadow {
                anchors.fill: parent
                cornerRadius: popup.radius
                smoothCorners: root.smoothCorners
                coverAlpha: panelFill.fillColor.a
            }
            // The dock's own Acrylic tint and grain over KWin's blur. Text
            // needs more backing than icons do, hence the floor under the
            // dock's opacity.
            PanelBackground {
                id: panelFill
                readonly property color tint: DockView.backgroundStyleType === 3 ? DockView.backgroundColor : Kirigami.Theme.backgroundColor
                anchors.fill: parent
                acrylic: panel.frosted
                fillColor: panel.frosted ? Qt.alpha(tint, Math.max(0.8, DockView.backgroundStyleType === 3 ? tint.a : 0)) : Kirigami.Theme.backgroundColor
                cornerRadius: popup.radius
                smoothCorners: root.smoothCorners
                borderEnabled: true
                borderWidth: 1
                borderColor: Qt.alpha(Kirigami.Theme.textColor, 0.15)
            }
        }

        Panel {
            anchors.fill: parent
            visible: popup.arrangement.panel
            opacity: popup.rest
            frosted: popup.frosted
        }

        // Windows appear and leave in the gliding popup, which hides what does
        // not fit into it.
        Flickable {
            id: windowArea

            property real freshness: 1

            x: popup.pad
            y: popup.pad
            width: popup.width - 2 * popup.pad
            height: popup.arrangement.height
            contentWidth: width
            contentHeight: popup.arrangement.fullHeight
            interactive: popup.arrangement.list && contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            clip: interactive || (popup.arrangement.panel && Math.abs(popup.width - popup.targetWidth) > 0.5)
            opacity: freshness
            // Not tied to the popup's visibility: collapsed while hidden, it
            // would shrink and grow back whenever it moves on to another app.
            visible: popup.hasWindows

            QQC2.ScrollBar.vertical: QQC2.ScrollBar {
                id: scrollBar
                visible: windowArea.interactive
            }

            NumberAnimation {
                id: refresh
                target: windowArea
                property: "freshness"
                from: 0
                to: 1
                duration: root.pace * Motion.switchTime
                easing.type: Easing.OutCubic
            }
            Connections {
                target: PreviewController
                function onParentIndexChanged() {
                    if (PreviewController.parentIndex < 0) return
                    if (root.sameApp && root.presence > 0) return
                    windowArea.contentY = 0
                    if (root.presence === 0) return
                    if (root.switchMotion === Motion.MOVE)
                        refresh.restart()
                    else if (root.switchMotion === Motion.DISSOLVE)
                        arrive.restart()
                }
                function onFocusedThumbnailIndexChanged() { popup.showFocused() }
            }

            Item {
                id: windowRow
                width: popup.arrangement.width
                height: popup.arrangement.fullHeight
                x: Math.round((windowArea.width - width) / 2)

                Repeater {
                    id: thumbnailRepeater
                    model: childWindowModel
                    onItemAdded: root.scheduleStreams()
                    onItemRemoved: (index, item) => {
                        item.release()
                        root.scheduleStreams()
                    }

                    PreviewThumbnail {
                        id: thumbnail

                        readonly property var cell: leaving ? lastCell
                            : popup.arrangement.cells[index] ?? { x: 0, y: 0, width: 0, height: 0, pictureWidth: 0, pictureHeight: 0 }
                        /// Moves only from a place it already had.
                        property bool placed: false

                        /// The window is gone. Its card stays where it was on the
                        /// screen until it has left.
                        leaving: model.leaving
                        property var lastCell: null
                        property point lastPlace
                        function hold() {
                            lastCell = cell
                            lastPlace = Qt.point(popup.x + windowArea.x + windowRow.x + x, popup.y + windowArea.y + y - windowArea.contentY)
                        }
                        /// How much of the window is there.
                        property real share: 1
                        NumberAnimation on share {
                            id: change
                            running: false
                            duration: root.pace * Motion.windowTime
                            easing.type: Easing.OutCubic
                            onFinished: if (thumbnail.leaving) Qt.callLater(root.sweep)
                        }
                        onLeavingChanged: {
                            change.stop()
                            change.to = leaving ? 0 : 1
                            change.start()
                        }
                        Component.onCompleted: {
                            Qt.callLater(() => { placed = true })
                            if (root._arriving) {
                                share = 0
                                change.to = 1
                                change.start()
                            }
                        }

                        x: leaving ? lastPlace.x - popup.x - windowArea.x - windowRow.x : cell.x
                        y: leaving ? lastPlace.y - popup.y - windowArea.y + windowArea.contentY : cell.y
                        // One that fades uncovers the window that has its place now.
                        z: leaving ? (root.windowMotion === Motion.DISSOLVE ? 1 : -1) : root.chosen === winId ? 1 : 0
                        width: cell.width
                        height: cell.height
                        opacity: share * (root.chosen === winId ? Motion.chosenShare(root.pickMotion, root.presence) : popup.rest)
                        scale: Motion.windowSize(root.windowMotion, share)
                            * (root.chosen === winId ? Motion.chosenSize(root.pickMotion, root.presence) : 1)
                        Behavior on x { enabled: thumbnail.placed && !thumbnail.leaving && root.glides; Glide {} }
                        Behavior on y { enabled: thumbnail.placed && !thumbnail.leaving && root.glides; Glide {} }
                        onChosen: root.chosen = winId
                        onClosing: root.closing = surfaceHover.hovered ? { winId: winId, at: surfaceHover.point.position } : null
                        ignoresClick: (x, y) => root.atClosing(thumbnail.mapToItem(root, x, y))

                        look: popup.arrangement.list ? PreviewThumbnail.Line
                            : popup.arrangement.panel ? PreviewThumbnail.Card : PreviewThumbnail.Floating
                        thumbnailWidth: cell.pictureWidth
                        thumbnailHeight: cell.pictureHeight
                        padding: popup.arrangement.panel ? root.cardPadding : 0
                        headerHeight: popup.arrangement.panel ? root.headerHeight : 0
                        cornerRadius: popup.arrangement.panel ? Math.max(0, root.cornerRadius - popup.pad) : Math.min(root.cornerRadius, 12)
                        smoothCorners: root.smoothCorners
                        iconName: root.shownIcon

                        winId: model.winId
                        title: model.title
                        isMinimized: model.isMinimized
                        isActive: model.isActive
                        parentIndex: PreviewController.parentIndex
                        childIndex: model.childIndex
                        // Focus ring driven by C++ PreviewController state
                        isKeyboardFocused: PreviewController.previewKeyboardActive
                            && !leaving && PreviewController.focusedThumbnailIndex === model.place
                        onWantedChanged: root.scheduleStreams()
                        onVisitedChanged: root.scheduleStreams()
                        onCapturingChanged: root.scheduleStreams()
                        onLookChanged: root.scheduleStreams()
                        onXChanged: root.scheduleStreams()
                    }
                }
            }
        }

        // The row of windows can be longer than the screen; the controls stay
        // in the part of the popup that is on it.
        Item {
            id: mediaArea

            readonly property real visibleStart: Math.max(0, -popup.x - x)
            readonly property real visibleEnd: Math.min(width, root.width - popup.x - x)

            x: popup.mediaPad
            width: popup.width - 2 * popup.mediaPad
            y: popup.height - popup.mediaPad - height
            height: mediaLoader.implicitHeight
            visible: root.mediaShown
            opacity: popup.rest

            Panel {
                anchors { fill: parent; margins: -popup.mediaPad }
                visible: !popup.arrangement.panel
            }

            // Created with the first media to control, then kept.
            Loader {
                id: mediaLoader
                readonly property bool dragging: item?.dragging ?? false

                x: mediaArea.visibleStart
                width: Math.max(0, mediaArea.visibleEnd - mediaArea.visibleStart)
                active: false
                Binding on active {
                    when: root.mediaShown
                    value: true
                    restoreMode: Binding.RestoreNone
                }
                onDraggingChanged: root.updateHovered()

                sourceComponent: MediaControls {
                    media: PreviewController.media
                    active: PreviewController.visible
                    keyboard: PreviewController.previewKeyboardActive
                    popoverParent: popup
                    popoverOrigin: Qt.point(mediaArea.x + mediaLoader.x, mediaArea.y)
                    pointer: surfaceHover
                }
            }
        }
    }
}
