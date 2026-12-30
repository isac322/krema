// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0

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

    readonly property bool hasWindowContent: childWindowModel.count > 0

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
        if (!isWindowOrGroup && !root.hasWindowContent && !mediaLoader.wanted) {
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
        if (!PreviewController.visible) {
            // Nothing is captured or kept for a closed popup.
            for (let i = 0; i < thumbnailRepeater.count; ++i)
                thumbnailRepeater.itemAt(i)?.release()
            return
        }
        const shown = []
        for (let i = 0; i < thumbnailRepeater.count; ++i) {
            const item = thumbnailRepeater.itemAt(i)
            if (!item) continue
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

    // Child window model for grouped preview.
    // Uses ListModel instead of JS array so Repeater preserves delegates
    // on incremental updates — critical for keeping PipeWire streams alive.
    ListModel {
        id: childWindowModel
    }

    function rebuildChildModel() {
        let parentIdx = PreviewController.parentIndex
        if (parentIdx < 0) {
            // Keep delegates alive so PipeWire streams pause/resume naturally
            // via visibility cascade. Destroying delegates triggers
            // ScreencastingRequest race conditions on reopen.
            parentWinIds = []
            return
        }

        // Get ALL window IDs from the parent task (like Plasma does).
        let parentModelIdx = DockModel.taskModelIndex(parentIdx)
        // Not tasksModel.data(): for an item without a task it answers with
        // some other window.
        let allWinIds = DockModel.windowIds(parentIdx)
        parentWinIds = allWinIds

        let childCount = DockModel.childCount(parentIdx)

        // === Single window (not grouped): parent row IS the window ===
        // KDE TasksModel tree: single window → rowCount(idx) = 0 (no children)
        // Group (2+ windows) → rowCount(idx) = N (N children)
        if (childCount === 0) {
            if (allWinIds.length > 0) {
                let entry = {
                    title: DockModel.tasksModel.data(
                        parentModelIdx, Qt.DisplayRole) || "",
                    isMinimized: DockModel.tasksModel.data(
                        parentModelIdx,
                        TaskManager.AbstractTasksModel.IsMinimized) || false,
                    isActive: DockModel.tasksModel.data(
                        parentModelIdx,
                        TaskManager.AbstractTasksModel.IsActive) || false,
                    childIndex: -1  // sentinel: use parent row directly
                }
                if (childWindowModel.count > 0) {
                    childWindowModel.set(0, entry)
                } else {
                    childWindowModel.append(entry)
                }
                while (childWindowModel.count > 1) {
                    childWindowModel.remove(childWindowModel.count - 1)
                }
            } else {
                // Launcher only (no windows) — clear model
                while (childWindowModel.count > 0) {
                    childWindowModel.remove(childWindowModel.count - 1)
                }
            }
        } else {
            // === Grouped (2+ windows): use child rows ===
            // Use the lesser of childCount and winId count to avoid undefined winIds
            // when WinIdList hasn't been updated yet (async mismatch).
            // dataChanged signal will fire when WinIdList updates, triggering another rebuild.
            let maxCount = Math.min(childCount, allWinIds.length)

            // Incremental update: set() preserves existing delegates (and their
            // PipeWire streams), append() adds new ones, remove() trims excess.
            for (let i = 0; i < maxCount; i++) {
                let childModelIndex = DockModel.tasksModel.makeModelIndex(DockModel.taskRow(parentIdx), i)
                let entry = {
                    title: DockModel.tasksModel.data(childModelIndex, Qt.DisplayRole) || "",
                    isMinimized: DockModel.tasksModel.data(
                        childModelIndex, TaskManager.AbstractTasksModel.IsMinimized) || false,
                    isActive: DockModel.tasksModel.data(
                        childModelIndex, TaskManager.AbstractTasksModel.IsActive) || false,
                    childIndex: i
                }

                if (i < childWindowModel.count) {
                    childWindowModel.set(i, entry)
                } else {
                    childWindowModel.append(entry)
                }
            }

            // Remove excess items from the end
            while (childWindowModel.count > maxCount) {
                childWindowModel.remove(childWindowModel.count - 1)
            }
        }

        // Retry screencast for delegates where KWin hadn't registered the window yet.
        // Called on each KDE model event (dataChanged, rowsInserted, etc.),
        // so new windows get multiple retry chances without timers.
        for (let i = 0; i < thumbnailRepeater.count; i++) {
            let item = thumbnailRepeater.itemAt(i)
            if (item) item.retryScreencast()
        }
    }

    Connections {
        target: PreviewController
        function onParentIndexChanged() {
            if (PreviewController.parentIndex >= 0) {
                // Different app = different PipeWire streams, must recreate delegates.
                // The same app at another row keeps them.
                const known = root.parentWinIds
                const ids = DockModel.windowIds(PreviewController.parentIndex)
                if (!ids.some(id => known.some(other => String(other) === String(id))))
                    childWindowModel.clear()
            }
            root.rebuildChildModel()
        }
        function onVisibleChanged() {
            root.scheduleStreams()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                let count = childWindowModel.count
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
                root.rebuildChildModel()
                root.checkPopupStillHasContent()
            }
        }
        function onRowsInserted() {
            PreviewController.followItem()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.rebuildChildModel()
            }
        }
        function onRowsRemoved() {
            PreviewController.followItem()
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.rebuildChildModel()
                root.checkPopupStillHasContent()
            }
        }
    }

    // Columns and thumbnail width with which the windows fit the space beside
    // the dock: one row at the size from the settings where there is room, else
    // the arrangement with the largest thumbnails.
    readonly property var thumbnailLayout: {
        const small = Kirigami.Units.smallSpacing
        const frame = 2 * Kirigami.Units.largeSpacing
        const width = (DockView.isVertical ? PreviewController.maxContentDepth : PreviewController.maxContentLength) - frame
        // Below the app name and the separator, above the media controls. Where
        // those would leave no room for windows, the popup grows over the icon.
        const available = DockView.isVertical ? PreviewController.maxContentLength : PreviewController.maxContentDepth
        const media = mediaLoader.wanted ? mediaLoader.implicitHeight + 1 + 2 * small : 0
        const height = Math.max(available - media, Math.min(available, 160))
            - frame - Math.ceil(titleMetrics.height) - 1 - 2 * small
        const count = Math.max(1, childWindowModel.count)
        let best = { columns: count, thumbnailWidth: 0 }
        for (let columns = count; columns > 0; --columns) {
            const rows = Math.ceil(count / columns)
            const cellWidth = (width - (columns - 1) * small) / columns
            const cellHeight = (height - (rows - 1) * small) / rows
            // A thumbnail's margins and the title below it.
            const size = Math.floor(Math.min(DockSettings.previewThumbnailSize, cellWidth - 2 * small,
                (cellHeight - Math.ceil(smallMetrics.height) - 3 * small) / 0.7))
            if (size > best.thumbnailWidth) {
                best = { columns: columns, thumbnailWidth: size }
            }
        }
        return best
    }
    FontMetrics { id: titleMetrics; font.family: Kirigami.Theme.defaultFont.family; font.pointSize: Kirigami.Theme.defaultFont.pointSize; font.weight: Font.Bold }
    FontMetrics { id: smallMetrics; font: Kirigami.Theme.smallFont }

    // The visible popup container
    Rectangle {
        id: popup
        visible: PreviewController.visible
            && PreviewController.parentIndex >= 0
            && (root.hasWindowContent || mediaLoader.wanted)

        Accessible.role: Accessible.PopupMenu
        Accessible.name: PreviewController.appName
            ? i18n("Preview for %1", PreviewController.appName)
            : ""
        x: {
            if (DockView.edge === 2) return 0                            // Left → left edge
            if (DockView.edge === 3) return parent.width - width         // Right → right edge
            return PreviewController.contentX                            // Top/Bottom → centered
        }
        width: popupContent.implicitWidth + 2 * Kirigami.Units.largeSpacing
        height: popupContent.implicitHeight + 2 * Kirigami.Units.largeSpacing
        y: {
            if (DockView.edge === 0) return 0                            // Top → top edge
            if (DockView.edge === 1) return parent.height - height       // Bottom → bottom edge
            return PreviewController.contentY                            // Left/Right → centered
        }
        radius: Kirigami.Units.cornerRadius
        color: PreviewController.frosted ? "transparent" : Kirigami.Theme.backgroundColor
        onRadiusChanged: PreviewController.setCornerRadius(radius)
        Component.onCompleted: PreviewController.setCornerRadius(radius)

        Kirigami.Theme.colorSet: Kirigami.Theme.Window
        Kirigami.Theme.inherit: false

        border.color: Kirigami.ColorUtils.linearInterpolation(
            Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
        border.width: 1

        // The dock's own Acrylic tint and grain over KWin's blur. Text needs
        // more backing than icons do, hence the floor under the dock's opacity.
        PanelBackground {
            anchors { fill: parent; margins: popup.border.width }
            visible: PreviewController.frosted
            acrylic: true
            borderEnabled: false
            fillColor: Qt.alpha(DockView.backgroundColor, Math.max(0.8, DockView.backgroundColor.a))
            cornerRadius: popup.radius - popup.border.width
        }

        // Report size to controller for input region + positioning
        onWidthChanged: PreviewController.setContentSize(width, height)
        onXChanged: root.scheduleStreams()
        onHeightChanged: PreviewController.setContentSize(width, height)

        ColumnLayout {
            id: popupContent
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

            // App name header (width capped to thumbnail row)
            QQC2.Label {
                Layout.fillWidth: true
                Layout.maximumWidth: mediaArea.visible ? Math.max(groupedRow.implicitWidth, mediaArea.Layout.preferredWidth) : groupedRow.implicitWidth
                textFormat: Text.PlainText
                text: PreviewController.appName
                maximumLineCount: 1
                font.weight: Font.Bold
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }

            // Separator
            Kirigami.Separator {
                Layout.fillWidth: true
            }

            // Grouped windows: a row of thumbnails, or several where it is
            // too long
            Grid {
                id: groupedRow
                Layout.alignment: Qt.AlignHCenter
                columns: root.thumbnailLayout.columns
                spacing: Kirigami.Units.smallSpacing
                // Not tied to the popup's visibility: collapsed while hidden, it
                // would shrink and grow back whenever it moves on to another
                // app, and KWin leaves a surface that asks for that quickly at
                // the small size.
                visible: root.hasWindowContent

                Repeater {
                    id: thumbnailRepeater
                    model: childWindowModel
                    onItemAdded: root.scheduleStreams()
                    onItemRemoved: (index, item) => {
                        item.release()
                        root.scheduleStreams()
                    }

                    PreviewThumbnail {
                        thumbnailWidth: root.thumbnailLayout.thumbnailWidth
                        // Get winId from QVariantList to preserve QVariant type
                        winId: (index >= 0 && index < root.parentWinIds.length)
                            ? root.parentWinIds[index] : undefined
                        title: model.title
                        isMinimized: model.isMinimized
                        isActive: model.isActive
                        parentIndex: PreviewController.parentIndex
                        childIndex: model.childIndex
                        // Focus ring driven by C++ PreviewController state
                        isKeyboardFocused: PreviewController.previewKeyboardActive
                            && PreviewController.focusedThumbnailIndex === index
                        onWantedChanged: root.scheduleStreams()
                        onVisitedChanged: root.scheduleStreams()
                        onCapturingChanged: root.scheduleStreams()
                        onXChanged: root.scheduleStreams()
                    }
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
                visible: mediaArea.visible && root.hasWindowContent
            }

            // The row of thumbnails can be longer than the screen; the
            // controls stay in the part of the popup that is on it.
            Item {
                id: mediaArea

                readonly property real visibleStart: Math.max(0, -popup.x)
                readonly property real visibleEnd: Math.min(width, root.width - popup.x - 2 * popupContent.anchors.margins)

                Layout.fillWidth: true
                Layout.preferredWidth: Kirigami.Units.gridUnit * 15
                Layout.preferredHeight: mediaLoader.implicitHeight
                visible: mediaLoader.wanted

                // Created with the first media to control, then kept.
                Loader {
                    id: mediaLoader
                    readonly property bool wanted: DockSettings.previewMediaControls
                        && PreviewController.media.hasMedia
                    readonly property bool dragging: item?.dragging ?? false

                    x: mediaArea.visibleStart
                    width: Math.max(0, mediaArea.visibleEnd - mediaArea.visibleStart)
                    active: false
                    onWantedChanged: {
                        if (wanted)
                            active = true
                        else // the last thing a popup without windows showed
                            Qt.callLater(root.checkPopupStillHasContent)
                    }
                    Component.onCompleted: if (wanted) active = true
                    onDraggingChanged: root.updateHovered()

                    sourceComponent: MediaControls {
                        media: PreviewController.media
                        active: PreviewController.visible
                        keyboard: PreviewController.previewKeyboardActive
                        popoverParent: popup
                        popoverOrigin: Qt.point(popupContent.x + mediaArea.x + mediaLoader.x, popupContent.y + mediaArea.y)
                        pointer: surfaceHover
                    }
                }
            }
        }
    }
}
