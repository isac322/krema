// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.pipewire as PipeWire
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0

/**
 * A single window thumbnail in the preview popup.
 *
 * Uses PipeWire + ScreencastingRequest for GPU-accelerated live thumbnails.
 * Shows close button on hover, click to activate window.
 */
Item {
    id: root

    property var winId
    property string title: ""
    property bool isMinimized: false
    property bool isActive: false
    property int parentIndex: -1
    property int childIndex: 0
    property bool isKeyboardFocused: false

    /// Capture this window. PreviewPopup hands out a limited number of streams.
    property bool live: false
    /// The user looks at this window.
    readonly property bool wanted: isKeyboardFocused || thumbnailHover.hovered
    /// Was captured once, or gave no frame in time.
    property bool visited: false
    /// Window being captured, "" if none. Outlasts `live` until the last frame is kept.
    readonly property string capturedId: capturing && winId ? String(winId) : ""
    property bool capturing: false
    /// The software renderer cannot copy the last frame.
    property bool keepsFrame: GraphicsInfo.api !== GraphicsInfo.Software
    /// Stop capturing at once and forget the window's image.
    function release() {
        live = false
        capturing = false
        visited = false
        still.drop()
    }

    onLiveChanged: {
        if (live)
            capturing = true
        else if (pipeWireItem.ready && keepsFrame)
            still.keep()
        else
            capturing = false
    }
    onWinIdChanged: {
        still.drop()
        visited = false
    }

    // A window that cannot be captured must not hold the visiting stream.
    Timer {
        interval: 1000
        running: root.live && !root.visited
        onTriggered: root.visited = true
    }

    Accessible.role: Accessible.Button
    Accessible.name: {
        let parts = [title]
        if (isActive) parts.push(i18nc("@info state of an app in the dock", "Active"))
        if (isMinimized) parts.push(i18nc("@info state of an app in the dock", "Minimized"))
        return parts.join(", ")
    }
    Accessible.focusable: true
    Accessible.focused: isKeyboardFocused
    Accessible.onPressAction: thumbnailMouseArea.clicked(null)

    property real thumbnailWidth: DockSettings.previewThumbnailSize
    readonly property real thumbnailHeight: thumbnailWidth * 0.7

    implicitWidth: thumbnailWidth + 2 * Kirigami.Units.smallSpacing
    implicitHeight: thumbnailHeight + titleLabel.height + Kirigami.Units.smallSpacing * 3

    // PipeWire screencasting: uuid → nodeId
    // Match Plasma's pattern: pass winId directly, let QML engine handle QVariant→QString
    TaskManager.ScreencastingRequest {
        id: screencastRequest
        uuid: root.capturedId
        onNodeIdChanged: function() {
            console.log("[krema.preview] nodeId:", screencastRequest.nodeId,
                "for uuid:", screencastRequest.uuid)
        }
    }

    // Retry screencast when nodeId is 0 (KWin hadn't registered the window yet).
    // Called from PreviewPopup.rebuildChildModel() on each KDE model event.
    function retryScreencast() {
        if (screencastRequest.nodeId === 0 && root.capturedId) {
            screencastRequest.uuid = ""
            screencastRequest.uuid = Qt.binding(() => root.capturedId)
        }
    }

    // Keyboard focus ring for preview thumbnail
    Rectangle {
        id: previewFocusRing
        anchors.fill: thumbnailContainer
        anchors.margins: -2
        radius: thumbnailContainer.radius + 2
        color: "transparent"
        border.color: Kirigami.Theme.focusColor
        border.width: 2
        visible: root.isKeyboardFocused
        Accessible.ignored: true
    }

    // Thumbnail container
    Rectangle {
        id: thumbnailContainer
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        width: root.thumbnailWidth
        height: root.thumbnailHeight
        radius: Kirigami.Units.smallSpacing
        color: Kirigami.Theme.alternateBackgroundColor
        clip: true

        // Passive hover detection — not affected by ToolButton z-order.
        // MouseArea.containsMouse goes false when ToolButton appears on top,
        // but HoverHandler stays hovered because it uses passive grab.
        HoverHandler {
            id: thumbnailHover
        }

        border.color: root.isActive ? Kirigami.Theme.highlightColor : "transparent"
        border.width: root.isActive ? 2 : 0

        // GPU-accelerated PipeWire thumbnail
        PipeWire.PipeWireSourceItem {
            id: pipeWireItem
            anchors.fill: parent
            anchors.margins: parent.border.width > 0 ? 2 : 0
            nodeId: screencastRequest.nodeId
            allowDmaBuf: true
            // KWin keeps rendering a minimized window while it is captured.
            Accessible.ignored: true

            onReadyChanged: if (ready) root.visited = true
            onStateChanged: function() {
                console.log("[krema.preview] PipeWire state:", pipeWireItem.state,
                    "ready:", pipeWireItem.ready, "nodeId:", pipeWireItem.nodeId)
            }
        }

        // Last frame of a window that is not captured any more. Created on
        // demand: most previews have few windows and never need it.
        Loader {
            id: still
            property bool kept: false
            property bool pending: false
            function keep() {
                active = true
                pending = true
                item.scheduleUpdate()
            }
            /// Frees the image.
            function drop() {
                active = false
                pending = false
                kept = false
            }
            anchors.fill: pipeWireItem
            active: false
            visible: pending || (kept && !pipeWireItem.ready)
            sourceComponent: ShaderEffectSource {
                sourceItem: pipeWireItem
                live: false
                onScheduledUpdateCompleted: {
                    still.pending = false
                    still.kept = true
                    if (!root.live) root.capturing = false
                }
            }
        }

        // Fallback: icon until the first frame, or if the window cannot be captured
        Item {
            id: fallbackIcon
            anchors.centerIn: parent
            width: Math.min(Kirigami.Units.iconSizes.large, parent.height * 0.8)
            height: width
            readonly property string iconName: {
                // iconName() is invokable, so track the model's artwork revision.
                let iconCacheVersion = DockView.iconCacheVersion
                return DockModel.iconName(root.parentIndex) || "application-x-executable"
            }
            readonly property bool isRawIcon: iconName.startsWith("raw:")
            visible: !pipeWireItem.ready && !still.visible

            Kirigami.Icon {
                anchors.fill: parent
                source: fallbackIcon.isRawIcon ? "" : fallbackIcon.iconName
                visible: !fallbackIcon.isRawIcon
            }

            Image {
                anchors.fill: parent
                source: fallbackIcon.isRawIcon
                    ? "image://icon/" + fallbackIcon.iconName + "?v=" + DockView.iconCacheVersion
                    : ""
                sourceSize: Qt.size(width, height)
                smooth: true
                visible: fallbackIcon.isRawIcon
            }
        }

        // Minimized overlay
        Rectangle {
            anchors.fill: parent
            color: Kirigami.Theme.backgroundColor
            opacity: 0.5
            visible: root.isMinimized && fallbackIcon.visible
        }

        // Hover highlight
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Kirigami.Theme.highlightColor
            opacity: thumbnailHover.hovered ? 0.1 : 0
            visible: opacity > 0

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
        }

        // Close button (top-right corner, always visible)
        QQC2.ToolButton {
            id: closeButton
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: Kirigami.Units.smallSpacing
            width: Kirigami.Units.iconSizes.smallMedium
            height: Kirigami.Units.iconSizes.smallMedium
            icon.name: "window-close"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            z: 10
            padding: (width - icon.width) / 2

            // The desktop style paints a tool button's icon as part of the
            // background, which is replaced below.
            contentItem: Kirigami.Icon {
                source: closeButton.icon.name
                isMask: true
                color: closeButton.hovered ? Kirigami.Theme.backgroundColor : Kirigami.Theme.textColor
            }

            Accessible.name: i18nc("@action:button window", "Close %1", root.title)

            onClicked: {
                // childIndex < 0 = single window (parent row IS the window)
                let modelIndex = (root.childIndex < 0)
                    ? DockModel.taskModelIndex(root.parentIndex)
                    : DockModel.tasksModel.makeModelIndex(DockModel.taskRow(root.parentIndex), root.childIndex)
                DockModel.tasksModel.requestClose(modelIndex)
            }

            background: Rectangle {
                radius: width / 2
                color: closeButton.hovered
                    ? Kirigami.Theme.negativeTextColor
                    : Kirigami.Theme.backgroundColor
                opacity: closeButton.hovered ? 0.9 : 0.7

                Behavior on color {
                    ColorAnimation { duration: Kirigami.Units.shortDuration }
                }
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration }
                }
            }
        }

        // Click to activate window
        MouseArea {
            id: thumbnailMouseArea
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            Accessible.ignored: true

            onClicked: {
                // childIndex < 0 = single window (parent row IS the window)
                let modelIndex = (root.childIndex < 0)
                    ? DockModel.taskModelIndex(root.parentIndex)
                    : DockModel.tasksModel.makeModelIndex(DockModel.taskRow(root.parentIndex), root.childIndex)
                DockModel.tasksModel.requestActivate(modelIndex)
                PreviewController.hidePreview()
            }
        }
    }

    // Window title
    QQC2.Label {
        id: titleLabel
        // From the font alone: titles may use taller fallback fonts, or be empty.
        height: Math.ceil(titleMetrics.height)
        verticalAlignment: Text.AlignVCenter
        FontMetrics {
            id: titleMetrics
            font: titleLabel.font
        }
        anchors.top: thumbnailContainer.bottom
        anchors.topMargin: Kirigami.Units.smallSpacing
        anchors.horizontalCenter: parent.horizontalCenter
        width: root.thumbnailWidth
        // Window titles are chosen by the apps, and by web pages.
        textFormat: Text.PlainText
        text: root.title
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        maximumLineCount: 1
        font: Kirigami.Theme.smallFont
    }
}
