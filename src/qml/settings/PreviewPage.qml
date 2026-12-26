// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

SettingsPage {
    id: page

    title: i18n("Window Previews")
    subtitle: i18n("Rest on an app to see its windows")
    settingKeys: ["PreviewEnabled", "PreviewThumbnailSize", "PreviewMediaControls", "AudioIndicator", "BackgroundPlayers", "PreviewHoverDelay", "PreviewHideDelay"]
    hint: popupInUse ? i18n("Drag the preview's corner to resize it") : i18n("Previews are off")

    mainSwitch: Component {
        QQC2.Switch {
            checked: DockSettings.previewEnabled
            onToggled: DockSettings.previewEnabled = checked

            Accessible.role: Accessible.CheckBox
            Accessible.name: i18n("Show window previews on hover")
            Accessible.description: i18n("Show window thumbnails when hovering dock items")
            Accessible.checkable: true
            Accessible.checked: checked
            Accessible.onPressAction: DockSettings.previewEnabled = !DockSettings.previewEnabled
            Accessible.onToggleAction: DockSettings.previewEnabled = !DockSettings.previewEnabled
        }
    }

    exactValues: [
        { key: "previewThumbnailSize", label: i18n("Thumbnail width"), from: 120, to: 320, step: 20, decimals: 0,
          scale: 1, suffix: i18n("px"), enabled: page.popupInUse,
          disabledReason: i18n("Turn on previews to edit") },
        { key: "previewHoverDelay", label: i18n("Hover delay"), from: 0, to: 2000, step: 50, decimals: 0,
          scale: 1, suffix: i18n("ms"), enabled: DockSettings.previewEnabled,
          disabledReason: i18n("Turn on previews to edit") },
        { key: "previewHideDelay", label: i18n("Hide delay"), from: 0, to: 1000, step: 50, decimals: 0,
          scale: 1, suffix: i18n("ms"), enabled: page.popupInUse,
          disabledReason: i18n("Turn on previews to edit") }
    ]

    // Clicking a grouped dock item can open the preview popup (GroupedWindowClickAction 1 =
    // "Show previews") even when hover previews are off, so the popup size and hide delay
    // stay meaningful in that case.
    readonly property bool groupedClickShowsPreviews: DockSettings.groupedWindowClickAction === 1
    readonly property bool popupInUse: DockSettings.previewEnabled || groupedClickShowsPreviews
    /// Time the ghost pointer takes to its place before a delay starts.
    readonly property int ghostTravel: windowActive && Kirigami.Units.longDuration > 0 ? 800 : 0

    readonly property var playingApp: {
        const stage = stageItem
        return stage?.apps[stage.restingApp] ?? {}
    }

    // The song in the pictures: a MediaSession (mediasession.h) at rest.
    readonly property QtObject sampleMedia: QtObject {
        readonly property bool hasPlayer: true
        readonly property bool hasAudio: true
        readonly property bool playing: true
        readonly property string title: i18nc("@label sample song in a picture of the media controls", "Song title")
        readonly property string artist: i18nc("@label sample artist in a picture of the media controls", "Artist")
        readonly property real player: 1
        readonly property real track: 1
        readonly property int playerCount: 1
        readonly property int playerIndex: 0
        readonly property real length: 214
        readonly property real position: 83
        readonly property bool positionKnown: true
        readonly property bool canSeek: true
        readonly property bool canPlayPause: true
        readonly property bool canGoPrevious: true
        readonly property bool canGoNext: true
        readonly property int volume: 70
        readonly property bool muted: false
        readonly property bool volumeWritable: true
    }

    // The preview popup drawn on the stage: a miniature of PreviewPopup.qml /
    // PreviewThumbnail.qml — a rounded popup in theme colors with a header
    // (app icon, window title, close button), a thumbnail showing a miniature
    // app window and the real media controls below it. Every length is `unit` preview pixels per real
    // pixel, so the thumbnail is as wide as the configured size at the stage's
    // scale.
    component MiniPreviewPopup: Item {
        id: popup

        /// Preview pixels per real pixel.
        property real unit: 0.1
        /// Looping transitions may run (pause while the window is hidden).
        property bool active: true
        /// 0 Top, 1 Bottom, 2 Left, 3 Right (DesktopStage.edge).
        property int edge: DockSettings.edge
        /// The dock item under the pointer, for anchoring on the icon center.
        property Item anchorIcon: null
        /// Shown while the popup can open; fades out otherwise.
        property bool shown: true
        property string appIcon: "org.kde.dolphin"
        property string appFallback: "system-file-manager"
        property string windowTitle
        /// Where the popup may be, in its parent's coordinates.
        property rect bounds: Qt.rect(0, 0, 0, 0)
        /// The app plays something, so the popup has media controls.
        property bool media: false
        /// How much of the media controls is there, 0..1.
        property real mediaShare: media ? 1 : 0
        Behavior on mediaShare {
            enabled: popup.active
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.InOutCubic }
        }
        // The controls keep a small preview this wide (PreviewPopup.qml).
        readonly property real mediaWidthReal: Kirigami.Units.gridUnit * 15
        /// Height the media controls add to the popup, in real pixels.
        readonly property real mediaHeightReal: controls.implicitHeight + 1 + 2 * Kirigami.Units.smallSpacing
        /// Bounds of the thumbnail in the popup.
        readonly property alias thumbnail: thumbnailWindow

        /// Configured thumbnail width, eased between the setting's steps.
        property real thumbnailSize: DockSettings.previewThumbnailSize
        Behavior on thumbnailSize {
            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }

        readonly property bool verticalEdge: edge === 2 || edge === 3
        readonly property real pad: Kirigami.Units.largeSpacing * unit
        readonly property real spacing: Kirigami.Units.smallSpacing * unit
        // Same aspect as the real thumbnail (PreviewThumbnail.qml).
        readonly property real thumbWidth: thumbnailSize * unit
        readonly property real thumbHeight: thumbWidth * 0.7
        // Gap between the popup and the zoomed icon.
        readonly property real edgeGap: Kirigami.Units.smallSpacing * unit

        readonly property bool _iconOk: anchorIcon !== null
        // `anchorIcon` center in this item's parent (the miniature screen).
        // Summing positions keeps the binding live while the icon zooms.
        readonly property real _iconCX: {
            let x = 0
            for (let it = popup._iconOk ? popup.anchorIcon : null; it && it !== popup.parent; it = it.parent) {
                x += it.x
            }
            return popup._iconOk ? x + popup.anchorIcon.width / 2 : (popup.parent ? popup.parent.width / 2 : 0)
        }
        readonly property real _iconCY: {
            let y = 0
            for (let it = popup._iconOk ? popup.anchorIcon : null; it && it !== popup.parent; it = it.parent) {
                y += it.y
            }
            return popup._iconOk ? y + popup.anchorIcon.height / 2 : (popup.parent ? popup.parent.height / 2 : 0)
        }

        opacity: shown ? 1 : 0
        visible: opacity > 0
        Behavior on opacity {
            enabled: popup.active
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.InOutQuad }
        }

        implicitWidth: box.width
        implicitHeight: box.height

        // The popup hovers over the hovered icon, clear of its zoomed bounds
        // with a small gap — like PreviewPopup.qml — and centered on it along
        // the edge as far as `bounds` allow.
        readonly property real _iconHalf: popup._iconOk
            ? (verticalEdge ? popup.anchorIcon.height : popup.anchorIcon.width) / 2 : 0
        readonly property real _firstAlong: verticalEdge ? bounds.y : bounds.x
        readonly property real _boundsEnd: verticalEdge ? bounds.y + bounds.height : bounds.x + bounds.width
        /// Where a popup of this length along the edge starts.
        function alongFor(length) {
            return Math.max(_firstAlong, Math.min(_boundsEnd - length, (verticalEdge ? _iconCY : _iconCX) - length / 2))
        }
        readonly property real _lastAlong: _boundsEnd - (verticalEdge ? height : width)
        readonly property real _wantedAlong: verticalEdge ? _iconCY - height / 2 : _iconCX - width / 2
        readonly property real _along: alongFor(verticalEdge ? height : width)
        /// Share of a growth along the edge that goes to the far end (right,
        /// bottom): half, unless the popup rests against one end of `bounds`.
        readonly property real farShare: _wantedAlong >= _lastAlong ? 0 : _wantedAlong <= _firstAlong ? 1 : 0.5

        x: !verticalEdge ? _along
            : edge === 2 ? _iconCX + _iconHalf + edgeGap : _iconCX - _iconHalf - edgeGap - width
        y: verticalEdge ? _along
            : edge === 0 ? _iconCY + _iconHalf + edgeGap : _iconCY - _iconHalf - edgeGap - height

        Kirigami.ShadowedRectangle {
            id: box
            width: popupLayout.implicitWidth + popup.pad * 2
            height: popupLayout.implicitHeight + popup.pad * 2
            radius: Kirigami.Units.cornerRadius
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
            shadow.size: Kirigami.Units.gridUnit * 0.4
            shadow.yOffset: 1
            shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4.0), 0.35)

            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false

            ColumnLayout {
                id: popupLayout
                anchors.fill: parent
                anchors.margins: popup.pad
                spacing: popup.spacing

                // Header: app icon + window title + close button.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: popup.spacing

                    Kirigami.Icon {
                        source: popup.appIcon
                        fallback: popup.appFallback
                        implicitWidth: Math.max(4, Kirigami.Units.iconSizes.small * popup.unit)
                        implicitHeight: implicitWidth
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        // The thumbnail alone sets the popup's width.
                        Layout.preferredWidth: 0
                        text: popup.windowTitle
                        textFormat: Text.PlainText
                        font.pixelSize: Math.max(4, Kirigami.Theme.defaultFont.pixelSize * popup.unit)
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                        Accessible.ignored: true
                    }
                    // Close button: circle with the real window-close icon.
                    Rectangle {
                        readonly property real d: Math.max(4, Kirigami.Units.iconSizes.small * popup.unit)
                        implicitWidth: d
                        implicitHeight: d
                        radius: d / 2
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.12)

                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: parent.width * 0.7
                            height: width
                            source: "window-close"
                        }
                    }
                }

                Kirigami.Separator {
                    Layout.fillWidth: true
                }

                BehaviorPage.SceneWindow {
                    id: thumbnailWindow
                    Layout.preferredWidth: popup.thumbWidth
                    Layout.preferredHeight: popup.thumbHeight
                    Layout.alignment: Qt.AlignHCenter
                    unit: popup.unit
                    // Fills the thumbnail: no frame or shadow of its own.
                    maximized: true
                    appIcon: popup.appIcon
                    // No title: the popup's header has it.
                    appFallback: popup.appFallback
                }

                Item {
                    Layout.preferredWidth: popup.thumbWidth
                        + Math.max(0, popup.mediaWidthReal * popup.unit - popup.thumbWidth) * popup.mediaShare
                    Layout.preferredHeight: (popup.mediaHeightReal - Kirigami.Units.smallSpacing) * popup.unit * popup.mediaShare
                    // The layout's spacing comes and goes with the controls.
                    Layout.topMargin: -popup.spacing * (1 - popup.mediaShare)
                    clip: popup.mediaShare < 1
                    opacity: popup.mediaShare
                    visible: popup.mediaShare > 0

                    Kirigami.Separator {
                        width: parent.width
                    }
                    MediaControls {
                        id: controls
                        y: 1 + popup.spacing
                        width: parent.width / popup.unit
                        height: implicitHeight
                        scale: popup.unit
                        transformOrigin: Item.TopLeft
                        media: page.sampleMedia
                        picture: true
                        active: false
                    }
                }
            }
        }
    }

    // --- Stage: the desktop with the dock and a live preview popup ---

    // Resting, the popup stays open so its corner can be taken. Resting the
    // pointer on an app hands it over to the real delays: it opens, and closes
    // once the pointer left. Some time later, or when the pointer comes to
    // where its corner was, it is back.
    stage: Component {
        DesktopStage {
            id: stage

            readonly property bool sideways: edge === 2 || edge === 3
            readonly property var apps: stageDock.apps

            // The scale fits the largest popup, so nothing refits while the
            // popup is resized and its corner stays under the pointer.
            readonly property real _largestWidthReal: 320 + 2 * Kirigami.Units.largeSpacing
            readonly property real _largestHeightReal: 320 * 0.7 + 2 * Kirigami.Units.largeSpacing
                + Kirigami.Units.iconSizes.small + 2 * Kirigami.Units.smallSpacing + 1
                + popup.mediaHeightReal * _mediaRoom
            // Room for the media controls, whether or not the app shown plays.
            readonly property bool mediaOn: DockSettings.previewMediaControls
            property real _mediaRoom: mediaOn && page.popupInUse ? 1 : 0
            Behavior on _mediaRoom {
                enabled: stage.active
                NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.InOutCubic }
            }
            // The controls came or went: show them on the app that plays.
            onMediaOnChanged: {
                if (acting.length === 0 && !engaged) {
                    currentApp = restingApp
                }
            }
            // From the screen edge to the popup: margin, padding, zoomed icon, gap.
            readonly property real _iconSpanReal: (stageDock.floating ? stageDock.floatingMargin : 0) + Kirigami.Units.largeSpacing
                + stageDock.iconSize * Math.max(1, stageDock.maxZoomFactor) + Kirigami.Units.smallSpacing
            // Keeps the popup's corner handle whole.
            readonly property real _margin: Kirigami.Units.gridUnit * 1.25
            // The popup and a dock at the bottom stand clear of the hint.
            readonly property real _bottomMargin: Math.max(_margin, page.hintInset)
            readonly property real _lift: edge === 1 ? page.hintInset : 0
            // Scale of the dock and the popup. The wallpaper follows it only
            // as far as it still covers the stage.
            readonly property real dockUnit: {
                const along = sideways ? height : width
                const dockFit = (along - 2 * Kirigami.Units.gridUnit) / Math.max(1, stageDock.grownLengthReal)
                const popupFit = sideways
                    ? Math.min((width - _margin) / (_iconSpanReal + _largestWidthReal),
                               (height - 2 * _bottomMargin) / _largestHeightReal)
                    : Math.min((height - (edge === 1 ? _lift + _margin : _bottomMargin)) / (_iconSpanReal + _largestHeightReal),
                               (width - 2 * _margin) / _largestWidthReal,
                               width / framedLength)
                return Math.max(0.01, Math.min(dockFit, popupFit))
            }
            // A long dock gets small; the popup stays readable next to it as
            // far as there is room.
            readonly property real popupUnit: {
                const icons = _iconSpanReal * dockUnit
                const gap = Kirigami.Units.smallSpacing
                const room = sideways
                    ? Math.min((width - _margin - icons) / (_largestWidthReal + gap),
                               (height - 2 * _bottomMargin) / _largestHeightReal)
                    : Math.min((height - (edge === 1 ? _lift + _margin : _bottomMargin) - icons) / (_largestHeightReal + gap),
                               (width - 2 * _margin) / _largestWidthReal)
                return Math.max(dockUnit, Math.min(0.9, room))
            }

            /// "open" or "close" while the play button of that delay acts it
            /// out; the popup does not follow the pointer meanwhile.
            property string acting: ""
            property bool ghostOnIcon: false
            property real ghostX: 0
            property real ghostY: 0
            property point _ghostDrop: Qt.point(0, 0)

            /// Sets the opposite state and sends the ghost pointer; the popup
            /// follows in delayReached().
            function actOut(scene) {
                epilogue.stop()
                acting = scene
                for (const timer of [hoverTimer, hideTimer, takeOverTimer, returnTimer]) {
                    timer.stop()
                }
                engaged = false
                currentApp = restingApp
                open = scene === "close"
                const icon = stageDock.iconItemAt(restingApp)
                const onIcon = icon ? icon.mapToItem(desktop, icon.width / 2, icon.height / 2) : Qt.point(0, 0)
                const inset = Kirigami.Units.gridUnit * 3
                const off = Qt.point((edge === 3 ? inset : width - inset) - desktop.x, height / 2 - desktop.y)
                const start = open ? onIcon : off
                ghostOnIcon = false
                ghostX = start.x
                ghostY = start.y
                _ghostDrop = open ? off : onIcon
                approach.restart()
            }
            function delayReached(scene) {
                if (acting === scene) {
                    open = scene === "open"
                    epilogue.restart()
                }
            }
            function delayStopped(scene) {
                if (acting === scene) {
                    endScene()
                }
            }
            function endScene() {
                approach.stop()
                epilogue.stop()
                ghostOnIcon = false
                acting = ""
                engaged = false
                open = true
            }

            BehaviorPage.GhostMove {
                id: approach
                ghost: stage
                destination: stage._ghostDrop
                time: page.ghostTravel
                onFinished: stage.ghostOnIcon = stage.acting === "open"
            }
            Timer {
                id: epilogue
                interval: 1400
                onTriggered: stage.endScene()
            }

            // The running app closest to the middle of the dock. It is the one
            // that plays: speaker badge and media controls are on it.
            readonly property int restingApp: {
                const apps = stageDock.apps
                const middle = (apps.length - 1) / 2
                let best = -1
                for (let i = 0; i < apps.length; ++i) {
                    if (apps[i].state !== "launcher" && (best < 0 || Math.abs(i - middle) < Math.abs(best - middle))) {
                        best = i
                    }
                }
                if (best >= 0) {
                    return best
                }
                const center = Math.floor(apps.length / 2)
                return apps[center]?.isTrash ? center - 1 : center
            }
            property int currentApp: restingApp
            readonly property var currentEntry: stageDock.apps[currentApp] ?? {}
            property bool open: true
            /// The popup was opened by the pointer, so leaving closes it.
            property bool engaged: false

            /// App under the pointer, -1 for none.
            readonly property int hoveredApp: {
                if (!DockSettings.previewEnabled || acting.length > 0 || !tracker.hovered || sizeHandle.pressed
                        || !stageDock.hovered) {
                    return -1
                }
                const p = tracker.point.position
                let best = -1
                let bestDistance = Infinity
                for (let i = 0; i < stageDock.count; ++i) {
                    const icon = stageDock.iconItemAt(i)
                    if (!icon) {
                        continue
                    }
                    const center = icon.mapToItem(stage.desktop, icon.width / 2, icon.height / 2)
                    const distance = Math.abs(sideways ? center.y - p.y : center.x - p.x)
                    if (distance < bestDistance) {
                        best = i
                        bestDistance = distance
                    }
                }
                // The Trash has no windows to preview.
                return stageDock.apps[best]?.isTrash ? -1 : best
            }
            readonly property bool overPopup: {
                if (sizeHandle.pressed || sizeHandle.hovered) {
                    return true
                }
                const p = tracker.point.position
                const reach = popup.edgeGap
                return tracker.hovered
                    && p.x >= popup.x - reach && p.x <= popup.x + popup.width + reach
                    && p.y >= popup.y - reach && p.y <= popup.y + popup.height + reach
            }

            // The handle keeps the focus of an earlier drag; only focus moved
            // by the keyboard asks to see it.
            readonly property bool handleFocused: sizeHandle.activeFocus && (Window.activeFocusItem?.visualFocus ?? false)
            readonly property bool nearCorner: tracker.hovered
                && Math.hypot(tracker.point.position.x + desktop.x - sizeHandle.centerX,
                              tracker.point.position.y + desktop.y - sizeHandle.centerY) < Kirigami.Units.gridUnit * 2.5
            // Only coming near: a popup closing next to the pointer stays closed.
            onNearCornerChanged: {
                if (nearCorner && !open && hoveredApp < 0 && acting.length === 0) {
                    returnTimer.stop()
                    open = true
                }
            }

            function startHiding() {
                hideTimer.restart()
                hideDelayTimeline.follow()
            }

            onHoveredAppChanged: {
                if (acting.length > 0) {
                    return
                }
                if (hoveredApp >= 0) {
                    returnTimer.stop()
                    if (open && engaged) {
                        hideTimer.restart()
                    } else if (open) {
                        takeOverTimer.restart()
                    }
                    hoverTimer.restart()
                    hoverDelayTimeline.follow()
                    return
                }
                takeOverTimer.stop()
                if (hoverTimer.running) {
                    hoverTimer.stop()
                    hoverDelayTimeline.stop()
                }
                if (!open) {
                    returnTimer.restart()
                } else if (engaged && !overPopup) {
                    startHiding()
                }
            }
            onOverPopupChanged: {
                if (acting.length > 0) {
                    return
                }
                if (overPopup) {
                    hideTimer.stop()
                    hideDelayTimeline.stop()
                } else if (open && engaged && hoveredApp < 0) {
                    startHiding()
                }
            }

            active: page.windowActive
            unit: Math.max(width / screenSize.width, height / screenSize.height, dockUnit)

            Accessible.role: Accessible.Graphic
            Accessible.name: i18n("Dock with a window preview")
            Accessible.description: i18n("Sample desktop showing the preview popup above a hovered dock icon")

            Timer {
                id: hoverTimer
                interval: DockSettings.previewHoverDelay
                onTriggered: {
                    takeOverTimer.stop()
                    hideTimer.stop()
                    stage.currentApp = stage.hoveredApp
                    stage.open = true
                    stage.engaged = true
                }
            }
            Timer {
                id: hideTimer
                interval: DockSettings.previewHideDelay
                onTriggered: {
                    stage.open = false
                    stage.engaged = false
                    if (stage.hoveredApp < 0) {
                        returnTimer.restart()
                    }
                }
            }
            // The resting popup only gives way to a pointer that stays on the
            // dock, not to one that crosses it on the way to the corner.
            Timer {
                id: takeOverTimer
                interval: 150
                onTriggered: stage.open = false
            }
            Timer {
                id: returnTimer
                interval: 1500
                onTriggered: stage.open = true
            }

            BehaviorPage.SlidingDock {
                id: stageDock
                unit: stage.dockUnit
                edge: stage.edge
                backdrop: stage.backdrop
                active: stage.active
                hoveredIndex: popup.shown || stage.ghostOnIcon ? stage.currentApp : -1
                // Pinning an app or moving the Trash shifts the indexes.
                onAppsChanged: stage.currentApp = Qt.binding(() => stage.restingApp)
                playingIndex: stage.restingApp
                posesZoomed: page.popupInUse
                inset: Math.max(0, stage._lift - floatPx)
            }

            MiniPreviewPopup {
                id: popup
                unit: stage.popupUnit
                bounds: Qt.rect(stage._margin - stage.desktop.x, stage._margin - stage.desktop.y,
                                stage.width - 2 * stage._margin, stage.height - stage._margin - stage._bottomMargin)
                active: stage.active
                edge: stage.edge
                // Stays on its icon while fading out (focusIcon falls back to
                // the middle icon once nothing is hovered).
                Binding on anchorIcon {
                    when: popup.shown
                    value: stageDock.focusIcon
                    restoreMode: Binding.RestoreNone
                }
                shown: page.popupInUse && (stage.open || sizeHandle.pressed || stage.handleFocused)
                appIcon: stage.currentEntry.icon ?? "org.kde.dolphin"
                appFallback: stage.currentEntry.fallback ?? "system-file-manager"
                windowTitle: stage.currentEntry.name ?? ""
                media: stage.mediaOn && stage.currentApp === stage.restingApp
            }

            // The visible part of the screen. A handle keeps its bubble inside
            // its parent, which must not be the larger, cropped screen.
            Item {
                x: -stage.desktop.x
                y: -stage.desktop.y
                width: stage.width
                height: stage.height

                StageHandle {
                    id: sizeHandle

                    // The media controls make a small preview's popup wider
                    // than its thumbnail: the handle then takes the corner of
                    // the thumbnail, which moves with every step.
                    readonly property real reach: popup.mediaWidthReal * popup.mediaShare
                    readonly property bool narrow: popup.thumbnailSize < reach
                    // How far the corner travels per thumbnail pixel.
                    readonly property real travelX: narrow ? (stage.edge === 3 ? -0.5 : 0.5)
                        : stage.sideways ? (stage.edge === 2 ? 1 : -1) : popup.farShare
                    readonly property real travelY: stage.sideways ? -0.7 * (1 - popup.farShare) : (stage.edge === 0 ? 0.7 : -0.7)
                    readonly property real travel: Math.hypot(travelX, travelY)

                    readonly property real cornerX: travelX >= 0 ? popup.width : 0
                    readonly property real cornerY: travelY > 0 ? popup.height : 0
                    readonly property real thumbnailX: popup.pad + popup.thumbnail.x + (travelX >= 0 ? popup.thumbnail.width : 0)
                    readonly property real thumbnailY: popup.pad + popup.thumbnail.y + (travelY > 0 ? popup.thumbnail.height : 0)

                    centerX: popup.x + stage.desktop.x + cornerX + (thumbnailX - cornerX) * popup.mediaShare
                    centerY: popup.y + stage.desktop.y + cornerY + (thumbnailY - cornerY) * popup.mediaShare
                    // The popup may come to rest against the stage's margin on
                    // the way, so its place is worked out for each value.
                    path: value => {
                        const unit = stage.popupUnit
                        const inner = Math.max(value, reach)
                        const outwards = stage.edge === 3 ? -1 : 1
                        // From the popup's near side to the thumbnail's far one.
                        const side = outwards * (inner + value) / 2 * unit
                        const growth = 0.7 * (value - popup.thumbnailSize) * unit
                        return stage.sideways
                            ? Qt.point(side, popup.alongFor(popup.height + growth))
                            : Qt.point(popup.alongFor(inner * unit + 2 * popup.pad) + side, stage.edge === 0 ? growth : -growth)
                    }
                    axis: Qt.vector2d(travelX / travel, travelY / travel)
                    pixelsPerUnit: stage.popupUnit * travel
                    kind: StageHandle.Corner
                    settingName: i18n("Thumbnail width")
                    exactKey: "previewThumbnailSize"
                    suffix: i18n("px")
                    value: DockSettings.previewThumbnailSize
                    minimumValue: 120
                    maximumValue: 320
                    stepSize: 20
                    valueText: value < 160 ? i18n("Small") : value < 240 ? i18n("Medium") : value < 300 ? i18n("Large") : i18n("Extra large")
                    enabled: page.popupInUse
                    opacity: popup.opacity
                    onMoved: (value) => DockSettings.previewThumbnailSize = value
                    // A popup taken by its corner is the resting one.
                    onPressedChanged: {
                        if (pressed) {
                            stage.open = true
                            stage.engaged = false
                        }
                    }
                }
            }

            // Swells around the pointer's tip while the delay runs.
            Rectangle {
                id: waitGlow

                property real pulse: 0

                x: stage.ghostX - width / 2
                y: stage.ghostY - height / 2
                width: Kirigami.Units.gridUnit * (1 + pulse)
                height: width
                radius: width / 2
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
                border.width: 2
                border.color: Kirigami.Theme.highlightColor
                opacity: 0.8 * pulse
                visible: pulse > 0

                SequentialAnimation {
                    running: stage.acting.length > 0 && !approach.running && !epilogue.running && page.ghostTravel > 0
                    loops: Animation.Infinite
                    onStopped: waitGlow.pulse = 0
                    NumberAnimation { target: waitGlow; property: "pulse"; from: 0; to: 1; duration: 350; easing.type: Easing.InOutSine }
                    NumberAnimation { target: waitGlow; property: "pulse"; to: 0; duration: 350; easing.type: Easing.InOutSine }
                }
            }

            BehaviorPage.PointerGlyph {
                x: stage.ghostX
                y: stage.ghostY
                area: Qt.rect(-stage.desktop.x, -stage.desktop.y, stage.width, stage.height)
                size: Kirigami.Units.gridUnit * 1.4
                opacity: stage.acting.length > 0 ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration }
                }
            }

            // Belongs to stage.desktop, the parent of dock, popup and handle.
            // On an item above them it would keep the hover from the dock.
            HoverHandler {
                id: tracker
            }
        }
    }

    SettingsGroup {
        visible: !DockSettings.previewEnabled && page.groupedClickShowsPreviews

        SettingRow {
            text: i18n("Previews still open on click")
            description: i18n("Clicking an app with several windows shows its previews")
        }
    }

    SettingsGroup {
        title: i18n("Sound and media")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Sound and media")

            ChoiceCard {
                id: mediaCard
                toggle: true
                text: i18n("Media controls")
                description: i18n("Play, skip and set the volume below the preview")
                previewHeight: Kirigami.Units.gridUnit * 6
                onChosen: DockSettings.previewMediaControls = checked

                Binding {
                    target: mediaCard
                    property: "checked"
                    value: DockSettings.previewMediaControls
                }

                // The lower end of the popup.
                Item {
                    id: mediaPicture
                    anchors.fill: parent

                    MiniPreviewPopup {
                        readonly property real margin: Kirigami.Units.largeSpacing

                        x: Math.round((mediaPicture.width - width) / 2)
                        y: mediaPicture.height - margin - height
                        unit: (mediaPicture.height - 2 * margin) / (mediaHeightReal + Kirigami.Units.largeSpacing)
                        active: page.windowActive
                        thumbnailSize: mediaWidthReal
                        media: DockSettings.previewMediaControls
                        appIcon: page.playingApp.icon ?? "org.kde.dolphin"
                        appFallback: page.playingApp.fallback ?? "system-file-manager"
                    }
                }
            }

            ChoiceCard {
                id: speakerCard
                toggle: true
                text: i18n("Speaker badge")
                description: i18n("Marks apps that play sound; click to mute")
                previewHeight: mediaCard.previewHeight
                onChosen: DockSettings.audioIndicator = checked

                Binding {
                    target: speakerCard
                    property: "checked"
                    value: DockSettings.audioIndicator
                }

                Item {
                    anchors.fill: parent

                    DockIconSample {
                        id: closeUp
                        anchors.centerIn: parent
                        width: Math.round(parent.height * 0.72)
                        height: width
                        roundToIconSize: false
                        source: page.playingApp.icon ?? "org.kde.dolphin"
                        fallback: page.playingApp.fallback ?? "system-file-manager"
                    }
                    MiniDock.FadingBadge {
                        // The corner the notification badge leaves free.
                        readonly property bool onRight: DockSettings.badgePosition === 1
                            || (DockSettings.badgePosition === 2 && DockSettings.edge === 2)

                        shown: DockSettings.audioIndicator
                        iconWidth: closeUp.width
                        x: onRight ? closeUp.x + closeUp.width - width : closeUp.x
                        y: closeUp.y
                    }
                }
            }

            ChoiceCard {
                id: backgroundCard
                toggle: true
                text: i18n("Background players")
                description: i18n("Shows apps that play without a window")
                previewHeight: mediaCard.previewHeight
                onChosen: DockSettings.backgroundPlayers = checked

                Binding {
                    target: backgroundCard
                    property: "checked"
                    value: DockSettings.backgroundPlayers
                }

                // The end of the dock: a pinned app, and the player behind it.
                Item {
                    id: backgroundPicture
                    readonly property var player: ({
                        icon: "applications-multimedia", fallback: "multimedia-player",
                        state: "launcher", badge: 0, padding: 1.0
                    })
                    readonly property var pinned: (page.stageItem?.apps ?? []).slice(0, 2)
                        .map(app => Object.assign({}, app, { state: "launcher", badge: 0 }))
                    anchors.fill: parent

                    MiniDock {
                        edge: 1
                        floating: true
                        floatingMargin: (backgroundPicture.height / unit - iconSize - 2 * Kirigami.Units.largeSpacing) / 2
                        unit: Math.min(backgroundPicture.height * 0.5 / iconSize,
                            0.85 * backgroundPicture.width / (3 * iconSize + 2 * iconSpacing + 2 * Kirigami.Units.largeSpacing))
                        maxZoomFactor: 1
                        active: page.windowActive
                        apps: DockSettings.backgroundPlayers ? backgroundPicture.pinned.concat([backgroundPicture.player]) : backgroundPicture.pinned
                        playingIndex: 2
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("Timing")

        Timeline {
            id: hoverDelayTimeline
            enabled: DockSettings.previewEnabled
            startLabel: i18n("Pointer rests on an app")
            startIcon: "input-mouse"
            endLabel: i18n("Preview opens")
            settingName: i18n("Hover delay")
            exactKey: "previewHoverDelay"
            from: 0
            to: 2000
            stepSize: 50
            value: DockSettings.previewHoverDelay
            leadIn: page.ghostTravel
            onMoved: (value) => DockSettings.previewHoverDelay = value
            onPlayStarted: {
                hideDelayTimeline.stop()
                page.stageItem?.actOut("open")
            }
            onReached: page.stageItem?.delayReached("open")
            onPlayStopped: page.stageItem?.delayStopped("open")
        }

        Timeline {
            id: hideDelayTimeline
            enabled: page.popupInUse
            startLabel: i18n("Pointer leaves")
            startIcon: "input-mouse"
            endLabel: i18n("Preview closes")
            settingName: i18n("Hide delay")
            exactKey: "previewHideDelay"
            from: 0
            to: 1000
            stepSize: 50
            value: DockSettings.previewHideDelay
            leadIn: page.ghostTravel
            onMoved: (value) => DockSettings.previewHideDelay = value
            onPlayStarted: {
                hoverDelayTimeline.stop()
                page.stageItem?.actOut("close")
            }
            onReached: page.stageItem?.delayReached("close")
            onPlayStopped: page.stageItem?.delayStopped("close")
        }
    }
}
