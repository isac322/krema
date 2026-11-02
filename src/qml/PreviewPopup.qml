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

    function announcePreviewOpen(appName, count) {
        Accessible.announce(
            i18n("Preview for %1, %2 windows", appName, count),
            Accessible.Polite)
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
            PreviewController.setPreviewHovered(hovered)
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

    // Keep a small number of last-seen thumbnail frames so a minimized window
    // can still show its content after its PipeWire stream stops. ItemGrabResult
    // objects are retained because their URLs remain valid while the result lives.
    property var thumbnailFrames: ({})
    property var thumbnailFrameKeys: []
    readonly property int maxThumbnailFrames: 8
    readonly property int maxConcurrentPipeWireStreams: 4

    // MPRIS state is associated with the application represented by this
    // preview. The service follows its own play/pause and track changes.
    readonly property var _mediaPlayer: {
        let _rev = MediaController.revision
        if (!PreviewController.visible || PreviewController.parentIndex < 0)
            return ({})
        const taskIndex = DockModel.tasksModel.index(PreviewController.parentIndex, 0)
        const appPid = DockModel.tasksModel.data(taskIndex, TaskManager.AbstractTasksModel.AppPid) || 0
        return MediaController.playerForApp(
            DockModel.appId(PreviewController.parentIndex), Number(appPid))
    }

    readonly property var _audioState: {
        let _rev = MediaController.revision
        if (!PreviewController.visible || PreviewController.parentIndex < 0)
            return ({})
        const taskIndex = DockModel.tasksModel.index(PreviewController.parentIndex, 0)
        const appPid = DockModel.tasksModel.data(taskIndex, TaskManager.AbstractTasksModel.AppPid) || 0
        return MediaController.audioState(
            DockModel.appId(PreviewController.parentIndex), Number(appPid))
    }

    property real _mediaSeekPosition: 0

    function formatDuration(totalSeconds) {
        if (!totalSeconds || isNaN(totalSeconds) || totalSeconds < 0) return "0:00"
        const m = Math.floor(totalSeconds / 60)
        const s = Math.floor(totalSeconds % 60)
        return m + ":" + (s < 10 ? "0" : "") + s
    }

    on_MediaPlayerChanged: {
        if (!previewSeekbar.pressed && root._mediaPlayer.position !== undefined) {
            root._mediaSeekPosition = Math.floor(root._mediaPlayer.position / 1000000)
        }
    }

    Timer {
        id: positionSyncTimer
        interval: 1000
        repeat: true
        running: PreviewController.visible && root._mediaPlayer.available === true && root._mediaPlayer.playbackStatus === "Playing"
        onTriggered: {
            if (root._mediaPlayer.service && !previewSeekbar.pressed) {
                const micro = MediaController.position(root._mediaPlayer.service)
                root._mediaSeekPosition = Math.floor(micro / 1000000)
            }
        }
    }

    function rememberThumbnailFrame(winId, result) {
        if (winId === undefined || winId === null || !result || !result.url
                || result.url.toString() === "") {
            return
        }

        let key = String(winId)
        let frames = Object.assign({}, thumbnailFrames)
        let keys = thumbnailFrameKeys.filter(function(existingKey) {
            return existingKey !== key
        })
        frames[key] = result
        keys.push(key)

        while (keys.length > maxThumbnailFrames) {
            delete frames[keys.shift()]
        }

        thumbnailFrames = frames
        thumbnailFrameKeys = keys
    }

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
        let parentModelIdx = DockModel.tasksModel.index(parentIdx, 0)
        let allWinIds = DockModel.tasksModel.data(
            parentModelIdx, TaskManager.AbstractTasksModel.WinIdList) || []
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
                let childModelIndex = DockModel.tasksModel.makeModelIndex(parentIdx, i)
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
                // Different app = different PipeWire streams, must recreate delegates
                childWindowModel.clear()
            }
            root.rebuildChildModel()
        }
        function onVisibleChanged() {
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                let count = childWindowModel.count
                root.announcePreviewOpen(PreviewController.appName, count)
            }
        }
    }

    // Also rebuild when the underlying model data changes (window close, title change)
    Connections {
        target: DockModel.tasksModel
        function onDataChanged() {
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.rebuildChildModel()
            }
        }
        function onRowsInserted() {
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                root.rebuildChildModel()
            }
        }
        function onRowsRemoved() {
            if (PreviewController.visible && PreviewController.parentIndex >= 0) {
                // Child removed: check if parent still valid
                let parentIdx = PreviewController.parentIndex
                let parentModelIdx = DockModel.tasksModel.index(parentIdx, 0)
                if (!parentModelIdx.valid) {
                    PreviewController.hidePreview()
                } else {
                    root.rebuildChildModel()
                }
            }
        }
    }

    // The visible popup container
    Rectangle {
        id: popup
        visible: PreviewController.visible && PreviewController.parentIndex >= 0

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
        readonly property bool acrylicBackground: DockView.backgroundStyleType === 3
        radius: acrylicBackground ? DockSettings.cornerRadius : Kirigami.Units.cornerRadius
        color: acrylicBackground ? "transparent" : Kirigami.Theme.backgroundColor

        Kirigami.Theme.colorSet: Kirigami.Theme.Window
        Kirigami.Theme.inherit: false

        // Shadow-like border (derived from Kirigami Theme)
        readonly property color outlineColor: Kirigami.Theme.separatorColor ?? Qt.alpha(Kirigami.Theme.textColor, 0.25)
        border.color: popup.outlineColor
        border.width: acrylicBackground ? 0 : 2

        // Match the dock's Acrylic treatment: when KWin blur-behind is
        // available, it blurs this popup region; the shared shader adds tint
        // and grain either way.
        ShaderEffect {
            anchors.fill: parent
            z: 0
            visible: popup.acrylicBackground
            property real tintR: DockView.backgroundColor.r
            property real tintG: DockView.backgroundColor.g
            property real tintB: DockView.backgroundColor.b
            property real tintOpacity: DockView.backgroundColor.a
            property real noiseStrength: 0.02
            property real resX: width
            property real resY: height
            property real cornerRadius: popup.radius
            fragmentShader: "qrc:/qml/shaders/acrylic_overlay.frag.qsb"
        }

        Rectangle {
            anchors.fill: parent
            z: 2
            visible: popup.acrylicBackground
            radius: popup.radius
            color: "transparent"
            border.color: popup.outlineColor
            border.width: 2
            Accessible.ignored: true
        }

        // Report size to controller for input region + positioning
        onWidthChanged: PreviewController.setContentSize(width, height)
        onHeightChanged: PreviewController.setContentSize(width, height)

        ColumnLayout {
            id: popupContent
            z: 1
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

            // App name header (width capped to thumbnail row)
            QQC2.Label {
                Layout.fillWidth: true
                Layout.maximumWidth: groupedRow.implicitWidth
                text: PreviewController.appName
                font.weight: Font.Bold
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
            }

            // Separator
            Kirigami.Separator {
                Layout.fillWidth: true
            }

            // Grouped windows: horizontal row of thumbnails
            Row {
                id: groupedRow
                Layout.alignment: Qt.AlignHCenter
                spacing: Kirigami.Units.smallSpacing
                visible: PreviewController.visible && PreviewController.parentIndex >= 0

                Repeater {
                    id: thumbnailRepeater
                    model: childWindowModel

                    PreviewThumbnail {
                        // Get winId from QVariantList to preserve QVariant type
                        winId: (index >= 0 && index < root.parentWinIds.length)
                            ? root.parentWinIds[index] : undefined
                        title: model.title
                        isMinimized: model.isMinimized
                        isActive: model.isActive
                        liveCaptureEnabled: index < root.maxConcurrentPipeWireStreams
                        parentIndex: PreviewController.parentIndex
                        childIndex: model.childIndex
                        frameCacheOwner: root
                        // Focus ring driven by C++ PreviewController state
                        isKeyboardFocused: PreviewController.previewKeyboardActive
                            && PreviewController.focusedThumbnailIndex === index
                    }
                }
            }

            Kirigami.Separator {
                Layout.fillWidth: true
                visible: mediaControls.visible
            }

            ColumnLayout {
                id: mediaControls
                Layout.fillWidth: true
                Layout.maximumWidth: Math.max(groupedRow.implicitWidth, 240)
                spacing: Kirigami.Units.smallSpacing
                visible: root._mediaPlayer.available === true || root._audioState.hasAudio === true

                QQC2.Label {
                    Layout.fillWidth: true
                    text: root._mediaPlayer.title || root._mediaPlayer.identity || (root._audioState.hasAudio ? i18n("Audio playing") : "")
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    visible: (root._mediaPlayer.artist || "").length > 0
                    text: root._mediaPlayer.artist || ""
                    opacity: 0.75
                    elide: Text.ElideRight
                    horizontalAlignment: Text.AlignHCenter
                }

                RowLayout {
                    id: seekbarRow
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.max(groupedRow.implicitWidth, 240)
                    Layout.alignment: Qt.AlignHCenter
                    spacing: Kirigami.Units.smallSpacing
                    visible: root._mediaPlayer.available === true && (root._mediaPlayer.length > 0 || root._mediaPlayer.canSeek === true)

                    QQC2.Label {
                        text: root.formatDuration(Math.floor(previewSeekbar.value))
                        font.pixelSize: Kirigami.Theme.smallFont.pixelSize
                        font.features: ({ "tnum": 1 })
                        opacity: 0.75
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2
                        horizontalAlignment: Text.AlignRight
                    }

                    QQC2.Slider {
                        id: previewSeekbar
                        Layout.fillWidth: true
                        implicitHeight: 28
                        from: 0
                        to: root._mediaPlayer.length > 0 ? Math.floor(root._mediaPlayer.length / 1000000) : 100
                        stepSize: 1
                        value: root._mediaSeekPosition
                        enabled: root._mediaPlayer.canSeek === true
                        Accessible.name: i18n("Playback position")
                        QQC2.ToolTip.visible: hovered || pressed
                        QQC2.ToolTip.text: root.formatDuration(Math.floor(value))

                        background: Rectangle {
                            x: previewSeekbar.leftPadding
                            y: previewSeekbar.topPadding + previewSeekbar.availableHeight / 2 - height / 2
                            implicitWidth: 160
                            implicitHeight: 8
                            width: previewSeekbar.availableWidth
                            height: (previewSeekbar.hovered || previewSeekbar.pressed) ? 12 : 8
                            radius: height / 2
                            color: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.22)

                            Behavior on height {
                                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                            }

                            Rectangle {
                                x: previewSeekbar.mirrored ? parent.width - width : 0
                                width: previewSeekbar.visualPosition * parent.width
                                height: parent.height
                                radius: height / 2
                                color: previewSeekbar.enabled ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor

                                Behavior on color {
                                    ColorAnimation { duration: 120 }
                                }
                            }
                        }

                        handle: Rectangle {
                            x: previewSeekbar.leftPadding + previewSeekbar.visualPosition * (previewSeekbar.availableWidth - width)
                            y: previewSeekbar.topPadding + previewSeekbar.availableHeight / 2 - height / 2
                            implicitWidth: 16
                            implicitHeight: 16
                            radius: width / 2
                            color: !previewSeekbar.enabled ? Kirigami.Theme.disabledTextColor
                                : (previewSeekbar.pressed ? Qt.lighter(Kirigami.Theme.highlightColor, 1.25) : Kirigami.Theme.highlightColor)
                            border.color: Qt.rgba(1, 1, 1, 0.9)
                            border.width: 1.5

                            readonly property bool isHovered: previewSeekbar.hovered || previewSeekbar.pressed
                            scale: isHovered ? 1.35 : 0.95

                            Behavior on scale {
                                NumberAnimation { duration: 160; easing.type: Easing.OutBack }
                            }
                            Behavior on color {
                                ColorAnimation { duration: 120 }
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: parent.width + 10
                                height: parent.height + 10
                                radius: width / 2
                                color: Kirigami.Theme.highlightColor
                                opacity: (previewSeekbar.hovered || previewSeekbar.pressed) ? 0.25 : 0.0
                                z: -1

                                Behavior on opacity {
                                    NumberAnimation { duration: 150 }
                                }
                            }
                        }

                        onMoved: {
                            if (root._mediaPlayer.service) {
                                MediaController.setPosition(root._mediaPlayer.service, Math.round(value * 1000000))
                                root._mediaSeekPosition = value
                            }
                        }
                    }

                    QQC2.Label {
                        text: root.formatDuration(Math.floor((root._mediaPlayer.length || 0) / 1000000))
                        font.pixelSize: Kirigami.Theme.smallFont.pixelSize
                        font.features: ({ "tnum": 1 })
                        opacity: 0.75
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2
                        horizontalAlignment: Text.AlignLeft
                    }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 2
                    visible: root._mediaPlayer.available === true

                    QQC2.ToolButton {
                        visible: root._mediaPlayer.canSeek === true
                        width: 28
                        height: 28
                        padding: 1
                        contentItem: Item {
                            Kirigami.Icon {
                                anchors.centerIn: parent
                                width: 18
                                height: 18
                                source: "media-seek-backward"
                            }
                            QQC2.Label {
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                text: "10"
                                font.pixelSize: 8
                                font.bold: true
                                color: Kirigami.Theme.textColor
                            }
                        }
                        Accessible.name: i18n("Rewind 10 seconds")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: i18n("Rewind 10 seconds")
                        onClicked: MediaController.seekBackward(root._mediaPlayer.service)
                    }

                    QQC2.ToolButton {
                        visible: root._mediaPlayer.canGoPrevious === true
                        width: 28
                        height: 28
                        padding: 1
                        icon.name: "media-skip-backward"
                        icon.width: 16
                        icon.height: 16
                        Accessible.name: i18n("Previous track")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: i18n("Previous track")
                        onClicked: MediaController.previous(root._mediaPlayer.service)
                    }

                    QQC2.ToolButton {
                        visible: root._mediaPlayer.canPlay === true || root._mediaPlayer.canPause === true
                        width: 32
                        height: 32
                        padding: 1
                        icon.name: root._mediaPlayer.playbackStatus === "Playing"
                            ? "media-playback-pause" : "media-playback-start"
                        icon.width: 18
                        icon.height: 18
                        Accessible.name: root._mediaPlayer.playbackStatus === "Playing"
                            ? i18n("Pause") : i18n("Play")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: Accessible.name
                        onClicked: MediaController.playPause(root._mediaPlayer.service)
                    }

                    QQC2.ToolButton {
                        visible: root._mediaPlayer.canGoNext === true
                        width: 28
                        height: 28
                        padding: 1
                        icon.name: "media-skip-forward"
                        icon.width: 16
                        icon.height: 16
                        Accessible.name: i18n("Next track")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: i18n("Next track")
                        onClicked: MediaController.next(root._mediaPlayer.service)
                    }

                    QQC2.ToolButton {
                        visible: root._mediaPlayer.canSeek === true
                        width: 28
                        height: 28
                        padding: 1
                        contentItem: Item {
                            Kirigami.Icon {
                                anchors.centerIn: parent
                                width: 18
                                height: 18
                                source: "media-seek-forward"
                            }
                            QQC2.Label {
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                text: "10"
                                font.pixelSize: 8
                                font.bold: true
                                color: Kirigami.Theme.textColor
                            }
                        }
                        Accessible.name: i18n("Forward 10 seconds")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: i18n("Forward 10 seconds")
                        onClicked: MediaController.seekForward(root._mediaPlayer.service)
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.maximumWidth: Math.max(groupedRow.implicitWidth, 240)
                    Layout.alignment: Qt.AlignHCenter
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.ToolButton {
                        id: previewMuteBtn
                        width: 28
                        height: 28
                        padding: 1
                        icon.name: root._audioState.muted ? "audio-volume-muted" : "audio-volume-high"
                        icon.width: 16
                        icon.height: 16
                        Accessible.name: root._audioState.muted ? i18n("Unmute application") : i18n("Mute application")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: Accessible.name
                        onClicked: {
                            const taskIndex = DockModel.tasksModel.index(PreviewController.parentIndex, 0)
                            const appPid = DockModel.tasksModel.data(taskIndex, TaskManager.AbstractTasksModel.AppPid) || 0
                            MediaController.toggleAudioMute(DockModel.appId(PreviewController.parentIndex), Number(appPid))
                        }
                    }

                    QQC2.Slider {
                        id: previewVolumeSlider
                        Layout.fillWidth: true
                        implicitHeight: 28
                        from: 0
                        to: 100
                        stepSize: 1
                        value: root._audioState.volume !== undefined ? root._audioState.volume : 100
                        Accessible.name: i18n("Application volume")
                        QQC2.ToolTip.visible: hovered || pressed
                        QQC2.ToolTip.text: i18n("%1%", Math.round(value))

                        background: Rectangle {
                            x: previewVolumeSlider.leftPadding
                            y: previewVolumeSlider.topPadding + previewVolumeSlider.availableHeight / 2 - height / 2
                            implicitWidth: 160
                            implicitHeight: 8
                            width: previewVolumeSlider.availableWidth
                            height: (previewVolumeSlider.hovered || previewVolumeSlider.pressed) ? 12 : 8
                            radius: height / 2
                            color: Qt.rgba(Kirigami.Theme.textColor.r, Kirigami.Theme.textColor.g, Kirigami.Theme.textColor.b, 0.22)

                            Behavior on height {
                                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                            }

                            Rectangle {
                                x: previewVolumeSlider.mirrored ? parent.width - width : 0
                                width: previewVolumeSlider.visualPosition * parent.width
                                height: parent.height
                                radius: height / 2
                                color: Kirigami.Theme.highlightColor

                                Behavior on color {
                                    ColorAnimation { duration: 120 }
                                }
                            }
                        }

                        handle: Rectangle {
                            x: previewVolumeSlider.leftPadding + previewVolumeSlider.visualPosition * (previewVolumeSlider.availableWidth - width)
                            y: previewVolumeSlider.topPadding + previewVolumeSlider.availableHeight / 2 - height / 2
                            implicitWidth: 16
                            implicitHeight: 16
                            radius: width / 2
                            color: previewVolumeSlider.pressed ? Qt.lighter(Kirigami.Theme.highlightColor, 1.25) : Kirigami.Theme.highlightColor
                            border.color: Qt.rgba(1, 1, 1, 0.9)
                            border.width: 1.5

                            readonly property bool isHovered: previewVolumeSlider.hovered || previewVolumeSlider.pressed
                            scale: isHovered ? 1.35 : 0.95

                            Behavior on scale {
                                NumberAnimation { duration: 160; easing.type: Easing.OutBack }
                            }
                            Behavior on color {
                                ColorAnimation { duration: 120 }
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: parent.width + 10
                                height: parent.height + 10
                                radius: width / 2
                                color: Kirigami.Theme.highlightColor
                                opacity: (previewVolumeSlider.hovered || previewVolumeSlider.pressed) ? 0.25 : 0.0
                                z: -1

                                Behavior on opacity {
                                    NumberAnimation { duration: 150 }
                                }
                            }
                        }

                        onMoved: {
                            const taskIndex = DockModel.tasksModel.index(PreviewController.parentIndex, 0)
                            const appPid = DockModel.tasksModel.data(taskIndex, TaskManager.AbstractTasksModel.AppPid) || 0
                            MediaController.setAppVolume(DockModel.appId(PreviewController.parentIndex), Number(appPid), Math.round(value))
                        }
                    }

                    QQC2.Label {
                        text: i18n("%1%", Math.round(previewVolumeSlider.value))
                        font.pixelSize: Kirigami.Theme.smallFont.pixelSize
                        opacity: 0.75
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 2
                        horizontalAlignment: Text.AlignRight
                    }
                }
            }

        }
    }
}
