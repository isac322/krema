// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import org.kde.pipewire as PipeWire
import org.kde.taskmanager as TaskManager
import com.bhyoo.krema 1.0

/**
 * One window in the preview popup: a card with a live picture, the picture on
 * its own, or a line of a list. The popup places it and gives it its size.
 *
 * Uses PipeWire + ScreencastingRequest for GPU-accelerated live pictures.
 * Click to activate the window; the close button shows under the pointer.
 */
Item {
    id: root

    enum Look {
        Card, // icon and title above the picture, on the popup's panel
        Floating, // the picture alone; the title shows under the pointer
        Line // icon and title
    }
    property int look: PreviewThumbnail.Card

    property var winId
    property string title: ""
    property bool isMinimized: false
    property bool isActive: false
    property int parentIndex: -1
    property int childIndex: 0
    property bool isKeyboardFocused: false
    /// Its window was closed: only the picture is left, for a moment.
    property bool leaving: false
    enabled: !leaving

    /// The user chose this window; the popup is about to close.
    signal chosen()
    /// The close button was clicked.
    signal closing()
    /// Whether a click at (x, y) does not choose the window.
    property var ignoresClick: (x, y) => false

    /// Icon of the app: a name, or "raw:" and a key of the icon provider.
    property string iconName: "application-x-executable"

    /// Size of the window's picture.
    property real thumbnailWidth: DockSettings.previewThumbnailSize
    property real thumbnailHeight: thumbnailWidth * 0.625
    /// Between the edge of a card and what is on it.
    property real padding: 0
    /// Height of the line with the title on a card.
    property real headerHeight: 0
    property real cornerRadius: 0
    property bool smoothCorners: false

    /// Capture this window. PreviewPopup hands out a limited number of streams.
    property bool live: false
    /// The user looks at this window.
    readonly property bool wanted: !leaving && (isKeyboardFocused || hover.hovered)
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

    function _modelIndex() {
        // childIndex < 0 = single window (parent row IS the window)
        return childIndex < 0 ? DockModel.taskModelIndex(parentIndex)
            : DockModel.tasksModel.makeModelIndex(DockModel.taskRow(parentIndex), childIndex)
    }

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

    /// Middle of the close button.
    function closeSpot() {
        return closeButton.mapToItem(root, closeButton.width / 2, closeButton.height / 2)
    }

    // Retry screencast when nodeId is 0 (KWin hadn't registered the window yet).
    // Called from PreviewPopup.rebuildChildModel() on each KDE model event.
    function retryScreencast() {
        if (screencastRequest.nodeId === 0 && root.capturedId) {
            screencastRequest.uuid = ""
            screencastRequest.uuid = Qt.binding(() => root.capturedId)
        }
    }

    component AppIcon: Item {
        readonly property bool isRawIcon: root.iconName.startsWith("raw:")

        Kirigami.Icon {
            anchors.fill: parent
            source: parent.isRawIcon ? "" : root.iconName
            visible: !parent.isRawIcon
        }
        Image {
            anchors.fill: parent
            source: parent.isRawIcon ? "image://icon/" + root.iconName + "?v=" + DockView.iconCacheVersion : ""
            sourceSize: Qt.size(width, height)
            smooth: true
            visible: parent.isRawIcon
        }
    }

    // Passive hover detection: stays hovered over the close button.
    HoverHandler {
        id: hover
    }

    // Click to activate window
    MouseArea {
        id: thumbnailMouseArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        Accessible.ignored: true

        onClicked: mouse => {
            // Without a mouse it is a screen reader.
            if (mouse && root.ignoresClick(mouse.x, mouse.y)) return
            DockModel.tasksModel.requestActivate(root._modelIndex())
            root.chosen()
            PreviewController.hidePreview()
        }
    }

    // The card lights up under the pointer.
    Rectangle {
        anchors.fill: parent
        radius: root.cornerRadius
        color: Kirigami.Theme.textColor
        opacity: root.look !== PreviewThumbnail.Floating && root.wanted ? 0.1 : 0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }
    }

    PreviewShadow {
        anchors.fill: picture
        visible: root.look === PreviewThumbnail.Floating
        cornerRadius: root.cornerRadius
        smoothCorners: root.smoothCorners
    }

    Item {
        id: picture

        readonly property bool rounded: GraphicsInfo.api !== GraphicsInfo.Software
        /// Pictures shrink to a fraction of the window. Drawn larger first and
        /// then averaged, small text stays legible instead of flickering.
        readonly property size textureSize: {
            const scale = Screen.devicePixelRatio
            const finer = Math.max(1, Math.min(4, Math.ceil(pipeWireItem.streamSize.width / (2 * width * scale))))
            return Qt.size(Math.ceil(width * scale * finer), Math.ceil(height * scale * finer))
        }

        visible: root.look !== PreviewThumbnail.Line
        x: Math.round((root.width - width) / 2)
        y: root.look === PreviewThumbnail.Floating ? Math.round((root.height - height) / 2)
            : root.padding + root.headerHeight + Math.round((root.height - 2 * root.padding - root.headerHeight - height) / 2)
        width: root.thumbnailWidth
        height: root.thumbnailHeight
        clip: !rounded

        layer.enabled: rounded && visible
        layer.mipmap: true
        layer.smooth: true
        layer.textureSize: textureSize
        layer.effect: ShaderEffect {
            property variant source
            property real pictureWidth: picture.width
            property real pictureHeight: picture.height
            property real cornerRadius: root.look === PreviewThumbnail.Floating ? root.cornerRadius
                : Math.max(3, root.cornerRadius - root.padding)
            property real smoothCorners: root.smoothCorners ? 1 : 0
            property real lineWidth: 1
            property color lineColor: Qt.alpha(Kirigami.Theme.textColor, 0.15)
            fragmentShader: "qrc:/qml/shaders/rounded_picture.frag.qsb"
        }

        Rectangle {
            anchors.fill: parent
            color: Kirigami.Theme.alternateBackgroundColor
        }

        // GPU-accelerated PipeWire picture
        PipeWire.PipeWireSourceItem {
            id: pipeWireItem

            // Covers the picture: rounded sizes would leave a line of
            // background at one side. A window of quite another shape, which
            // is being resized, is shown whole.
            readonly property real _shape: streamSize.width > 0 && streamSize.height > 0
                ? streamSize.width / streamSize.height * picture.height / picture.width : 1
            readonly property bool _covers: _shape > 0.96 && _shape < 1.04

            anchors.centerIn: parent
            width: picture.width * (_covers ? Math.max(1, _shape) : 1)
            height: picture.height * (_covers ? Math.max(1, 1 / _shape) : 1)
            nodeId: screencastRequest.nodeId
            allowDmaBuf: DockView.importsDmaBufs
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
                textureSize: picture.textureSize
                onScheduledUpdateCompleted: {
                    still.pending = false
                    still.kept = true
                    if (!root.live) root.capturing = false
                }
            }
        }

        // The icon until the first frame, or if the window cannot be captured.
        // It gives way softly: windows open and change under the pointer.
        Rectangle {
            readonly property bool wanted: !pipeWireItem.ready && !still.visible
            anchors.fill: parent
            color: Kirigami.Theme.alternateBackgroundColor
            opacity: wanted ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                enabled: root.keepsFrame
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }

            AppIcon {
                anchors.centerIn: parent
                width: Math.min(Kirigami.Units.iconSizes.large, parent.height * 0.6)
                height: width
                opacity: root.isMinimized ? 0.5 : 1
            }
        }
    }

    // Keyboard focus, and the picture under the pointer
    Rectangle {
        readonly property Item target: root.look === PreviewThumbnail.Floating ? picture : root
        readonly property real gap: root.look === PreviewThumbnail.Floating ? 2 : 0
        x: (target === picture ? picture.x : 0) - gap
        y: (target === picture ? picture.y : 0) - gap
        width: target.width + 2 * gap
        height: target.height + 2 * gap
        radius: root.cornerRadius + gap
        color: "transparent"
        border.color: Kirigami.Theme.focusColor
        border.width: 2
        visible: root.isKeyboardFocused || (root.look === PreviewThumbnail.Floating && hover.hovered)
        Accessible.ignored: true
    }

    // Icon, title and close button: a line on the card or in the list, a chip
    // on a floating picture.
    Item {
        id: header

        readonly property bool chip: root.look === PreviewThumbnail.Floating
        readonly property real inset: chip ? Kirigami.Units.smallSpacing + 2 : root.look === PreviewThumbnail.Line ? Kirigami.Units.largeSpacing : root.padding

        x: chip ? picture.x + inset : inset
        y: chip ? picture.y + inset : root.look === PreviewThumbnail.Line ? 0 : root.padding
        width: (chip ? picture.width : root.width) - 2 * inset
        height: root.look === PreviewThumbnail.Card ? closeButton.height
            : chip ? Kirigami.Units.iconSizes.smallMedium + 2 : root.height
        opacity: !chip || root.wanted ? 1 : 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }

        Rectangle {
            visible: header.chip
            width: titleLabel.x + Math.min(titleLabel.implicitWidth, titleLabel.width) + Kirigami.Units.largeSpacing
            height: parent.height
            radius: height / 2
            color: Kirigami.Theme.backgroundColor
            opacity: 0.92
        }

        AppIcon {
            id: headerIcon
            x: header.chip ? Kirigami.Units.smallSpacing + 2 : 0
            anchors.verticalCenter: parent.verticalCenter
            width: root.look === PreviewThumbnail.Line ? Kirigami.Units.iconSizes.smallMedium : Kirigami.Units.iconSizes.small
            height: width
        }

        QQC2.Label {
            id: titleLabel
            anchors.verticalCenter: parent.verticalCenter
            x: headerIcon.x + headerIcon.width + Kirigami.Units.smallSpacing + 2
            width: Math.max(0, parent.width - x - (header.chip ? Kirigami.Units.largeSpacing : 0)
                - (closeButton.opacity > 0 ? closeButton.width + Kirigami.Units.smallSpacing : 0))
            // Window titles are chosen by the apps, and by web pages.
            textFormat: Text.PlainText
            text: root.title
            elide: Text.ElideRight
            maximumLineCount: 1
            font.weight: root.isActive ? Font.DemiBold : Font.Normal
            opacity: root.look === PreviewThumbnail.Line && root.isMinimized ? 0.6 : 1
        }

        QQC2.ToolButton {
            id: closeButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: Kirigami.Units.iconSizes.smallMedium
            height: width
            icon.name: "window-close"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            padding: (width - icon.width) / 2
            opacity: root.wanted ? 1 : 0
            // A tap where it would be chooses the window.
            enabled: root.wanted
            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }

            // The desktop style paints a tool button's icon as part of the
            // background, which is replaced below.
            contentItem: Kirigami.Icon {
                source: closeButton.icon.name
                isMask: true
                color: closeButton.hovered ? Kirigami.Theme.backgroundColor : Kirigami.Theme.textColor
            }

            Accessible.name: i18nc("@action:button window", "Close %1", root.title)

            onClicked: {
                root.closing()
                DockModel.tasksModel.requestClose(root._modelIndex())
            }

            background: Rectangle {
                radius: width / 2
                color: closeButton.hovered ? Kirigami.Theme.negativeTextColor
                    : header.chip ? Qt.alpha(Kirigami.Theme.backgroundColor, 0.92) : Qt.alpha(Kirigami.Theme.textColor, 0.08)
                Behavior on color {
                    ColorAnimation { duration: Kirigami.Units.shortDuration }
                }
            }
        }
    }
}
