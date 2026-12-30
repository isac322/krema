// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

/**
 * Player and volume controls of the previewed application.
 *
 * Shows only what the application supports: transport buttons need an MPRIS
 * player, the volume an audio stream. The volume has no row of its own while
 * there are transport buttons: its slider opens above the speaker button, over
 * whatever is there, so nothing moves.
 */
ColumnLayout {
    id: root

    /// MediaSession (PreviewController.media).
    required property var media
    /// Whether the controls are on screen; stops the position clock otherwise.
    property bool active: true
    /// Driven from the keyboard: volume changes then show the slider for a moment.
    property bool keyboard: false
    /// Holds the volume slider, which opens above the controls. It has to lie
    /// inside its parent: Qt 6.11 and later can skip the children of an item
    /// for a pointer outside that item.
    property Item popoverParent: null
    /// Where the controls start in `popoverParent`.
    property point popoverOrigin: Qt.point(0, 0)
    /// Follows the pointer over the whole popup. A handler on the volume
    /// slider itself can lose the pointer when a drag ends under it.
    property HoverHandler pointer: null
    /// Only a picture of the controls (settings): nothing for assistive
    /// technology, and the pointer reaches what lies below.
    property bool picture: false
    readonly property QtObject _inputMask: QtObject {
        function contains(point: point): bool { return false }
    }
    /// A slider is held: the popup must not close under it.
    readonly property bool dragging: seekSlider.pressed || volumeSlider.pressed || rowSlider.pressed

    spacing: Kirigami.Units.smallSpacing
    Accessible.ignored: picture
    Accessible.role: Accessible.Grouping
    Accessible.name: i18n("Media controls")

    function formatTime(seconds) {
        const total = Math.max(0, Math.floor(seconds))
        const pad = n => n < 10 ? "0" + n : String(n)
        const h = Math.floor(total / 3600)
        const m = Math.floor(total / 60) % 60
        return h > 0 ? h + ":" + pad(m) + ":" + pad(total % 60) : m + ":" + pad(total % 60)
    }

    component MediaButton: QQC2.ToolButton {
        display: QQC2.AbstractButton.IconOnly
        icon.width: Kirigami.Units.iconSizes.smallMedium
        icon.height: Kirigami.Units.iconSizes.smallMedium
        // Keyboard control goes through the dock surface.
        focusPolicy: Qt.NoFocus
        containmentMask: root.picture ? root._inputMask : null
        Accessible.ignored: root.picture
        Accessible.name: text
    }

    // A command for the player shown at the press. Another one may have taken
    // its place by the release.
    component PlayerButton: MediaButton {
        signal activated()
        property real _pressedPlayer: 0
        onPressed: _pressedPlayer = root.media.player
        onCanceled: _pressedPlayer = 0
        onClicked: {
            const same = _pressedPlayer === 0 || _pressedPlayer === root.media.player
            _pressedPlayer = 0
            if (same) activated()
        }
    }

    // Icon and bar tell mute state and level at a glance.
    component SpeakerButton: MediaButton {
        id: speaker
        enabled: root.media.hasAudio
        icon.name: root.media.muted ? "audio-volume-muted-symbolic"
            : root.media.volume < 34 ? "audio-volume-low-symbolic"
            : root.media.volume < 67 ? "audio-volume-medium-symbolic" : "audio-volume-high-symbolic"
        text: root.media.muted ? i18nc("@action:button sound of an app", "Unmute application") : i18nc("@action:button sound of an app", "Mute application")
        Accessible.description: i18nc("@info:status volume in percent", "Volume %1%", root.media.volume)
        onClicked: root.media.toggleMute()

        Rectangle {
            objectName: "volumeLevel"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 2
            width: Kirigami.Units.iconSizes.smallMedium
            height: 2
            radius: 1
            color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            opacity: speaker.enabled ? 1 : 0.5
            Rectangle {
                width: parent.width * Math.min(100, root.media.volume) / 100
                height: parent.height
                radius: parent.radius
                color: root.media.muted ? Kirigami.Theme.disabledTextColor : Kirigami.Theme.focusColor
            }
        }

        VolumeWheel {}
    }

    component VolumeWheel: WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        enabled: root.media.volumeWritable && !root.picture
        onWheel: event => root.media.adjustVolume(5 * event.angleDelta.y / 120)
    }

    // Breeze's slider in the colors of a focused window: the popup never has
    // focus, and the desktop style would draw it grayed out.
    component MediaSlider: QQC2.Slider {
        id: slider
        readonly property real _groove: Math.round(Kirigami.Units.smallSpacing * 1.5)
        readonly property real _filled: horizontal ? handle.x + handle.width / 2 : height - handle.y - handle.height / 2
        focusPolicy: Qt.NoFocus
        containmentMask: root.picture ? root._inputMask : null
        Accessible.ignored: root.picture
        padding: 0
        implicitWidth: Kirigami.Units.iconSizes.smallMedium
        implicitHeight: Kirigami.Units.iconSizes.smallMedium
        background: Rectangle {
            x: slider.horizontal ? 0 : Math.round((slider.width - width) / 2)
            y: slider.horizontal ? Math.round((slider.height - height) / 2) : 0
            width: slider.horizontal ? slider.width : slider._groove
            height: slider.horizontal ? slider._groove : slider.height
            radius: slider._groove / 2
            color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            Rectangle {
                visible: slider.position > 0
                x: slider.horizontal && slider.mirrored ? parent.width - width : 0
                y: slider.horizontal ? 0 : parent.height - height
                width: !slider.horizontal ? parent.width : slider.mirrored ? parent.width - slider._filled : slider._filled
                height: slider.horizontal ? parent.height : slider._filled
                radius: parent.radius
                color: Kirigami.Theme.focusColor
            }
        }
        handle: Rectangle {
            visible: slider.enabled // otherwise a plain progress bar
            x: slider.horizontal ? slider.visualPosition * (slider.width - width) : Math.round((slider.width - width) / 2)
            y: slider.horizontal ? Math.round((slider.height - height) / 2) : slider.visualPosition * (slider.height - height)
            width: Kirigami.Units.iconSizes.small
            height: width
            radius: width / 2
            color: Kirigami.Theme.backgroundColor
            border.width: slider.pressed ? 2 : 1
            border.color: slider.hovered || slider.pressed ? Kirigami.Theme.focusColor
                : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.5)
        }
    }

    component VolumeSlider: MediaSlider {
        id: volume
        enabled: root.media.volumeWritable
        opacity: root.media.muted || !enabled ? 0.5 : 1
        to: 100
        Accessible.name: i18n("Volume of the application")
        onMoved: root.media.setVolume(Math.round(value))
        Binding on value {
            when: !volume.pressed
            value: root.media.volume
            restoreMode: Binding.RestoreNone
        }
    }

    component MediaLabel: QQC2.Label {
        // Players choose these texts.
        textFormat: Text.PlainText
        Accessible.ignored: root.picture
        // A picture is scaled, which native text does not survive.
        Binding on renderType {
            when: root.picture
            value: Text.QtRendering
        }
    }

    // Its height follows from the font alone: neither an empty text nor letters
    // from a taller fallback font may resize the popup.
    component TrackLabel: MediaLabel {
        id: trackLabel
        readonly property FontMetrics metrics: FontMetrics { font: trackLabel.font }
        Layout.preferredHeight: Math.ceil(metrics.height)
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        maximumLineCount: 1
        horizontalAlignment: playerSwitcher.visible ? Text.AlignLeft : Text.AlignHCenter
    }

    component VolumeLabel: MediaLabel {
        text: i18nc("@label volume in percent", "%1%", root.media.volume)
        font: Kirigami.Theme.smallFont
        opacity: enabled ? 0.8 : 0.5
        Accessible.ignored: true
    }

    component TimeLabel: MediaLabel {
        font: Kirigami.Theme.smallFont
        opacity: 0.8
        Layout.preferredWidth: timeMetrics.advanceWidth
        Accessible.ignored: true
    }

    // Both time labels are as wide as the longest time shown, so the slider keeps its size.
    TextMetrics {
        id: timeMetrics
        font: Kirigami.Theme.smallFont
        text: root.formatTime(root.media.length).replace(/[0-9]/g, "0")
    }

    // Track, with a switcher when the application runs several players
    RowLayout {
        Layout.fillWidth: true
        visible: root.media.hasPlayer
        spacing: 0

        ColumnLayout {
            id: trackTexts
            Layout.fillWidth: true
            spacing: 0

            TrackLabel {
                objectName: "mediaTitle"
                Layout.fillWidth: true
                text: root.media.title
            }
            TrackLabel {
                objectName: "mediaArtist"
                Layout.fillWidth: true
                text: root.media.artist
                font: Kirigami.Theme.smallFont
                opacity: 0.8
            }
        }

        RowLayout {
            id: playerSwitcher
            objectName: "playerSwitcher"
            // A second player must not resize the popup.
            Layout.preferredHeight: trackTexts.implicitHeight
            visible: root.media.playerCount > 1
            spacing: 0

            MediaButton {
                icon.name: "go-previous-symbolic"
                Layout.fillHeight: true
                icon.width: Kirigami.Units.iconSizes.small
                icon.height: Kirigami.Units.iconSizes.small
                text: i18nc("@action:button media player", "Previous player")
                onClicked: root.media.cyclePlayer(-1)
            }
            MediaLabel {
                text: i18nc("@label shown player / number of players", "%1/%2",
                    root.media.playerIndex + 1, root.media.playerCount)
                font: Kirigami.Theme.smallFont
            }
            MediaButton {
                objectName: "nextPlayerButton"
                icon.name: "go-next-symbolic"
                Layout.fillHeight: true
                icon.width: Kirigami.Units.iconSizes.small
                icon.height: Kirigami.Units.iconSizes.small
                text: i18nc("@action:button media player", "Next player")
                onClicked: root.media.cyclePlayer(1)
            }
        }
    }

    // Position. Always there for a player, or the popup would grow when the first
    // length arrives. Without one (a live stream) it is an empty, inactive bar.
    RowLayout {
        id: positionRow
        Layout.fillWidth: true
        readonly property bool known: root.media.hasPlayer && root.media.length > 0 && root.media.positionKnown
        visible: root.media.hasPlayer
        enabled: known
        // Without the times the bar is wider, but the row as high.
        Layout.preferredHeight: Math.max(seekSlider.implicitHeight, Math.ceil(timeMetrics.height))

        spacing: Kirigami.Units.smallSpacing

        // MPRIS does not signal playback progress. This only redraws the
        // extrapolated position; the player is not asked.
        Timer {
            interval: 500
            repeat: true
            running: root.active && positionRow.known && root.media.playing
            onTriggered: root.media.refreshPosition()
        }

        TimeLabel {
            visible: positionRow.known
            text: root.formatTime(seekSlider.value)
            horizontalAlignment: Text.AlignRight
        }
        MediaSlider {
            id: seekSlider
            objectName: "seekSlider"
            property real target: -1
            property real track: 0
            Layout.fillWidth: true
            enabled: root.media.canSeek
            to: Math.max(1, root.media.length)
            Accessible.name: i18n("Position in the track")
            onMoved: target = value
            // Seek once, on release: seeking along the way would make the player stutter.
            onPressedChanged: {
                if (pressed) {
                    track = root.media.track
                } else if (target >= 0) {
                    // For the track that was grabbed; another one may play by now.
                    root.media.seekTo(target, track)
                    target = -1
                }
            }
            Binding on value {
                when: !seekSlider.pressed
                value: positionRow.known ? root.media.position : 0
                restoreMode: Binding.RestoreNone
            }
        }
        TimeLabel {
            visible: positionRow.known
            text: root.formatTime(root.media.length)
        }
    }

    // Transport buttons in the middle, speaker button at the end
    Item {
        id: transport
        readonly property real speakerSpace: speakerButton.width + Kirigami.Units.smallSpacing
        Layout.fillWidth: true
        implicitWidth: transportButtons.implicitWidth + speakerSpace
        implicitHeight: transportButtons.implicitHeight
        visible: root.media.hasPlayer

        RowLayout {
            id: transportButtons
            // In the middle of the popup unless a narrow one needs the room.
            x: Math.round(Math.max(0, Math.min((transport.width - width) / 2, transport.width - transport.speakerSpace - width)))
            spacing: 0

            PlayerButton {
                objectName: "previousButton"
                visible: root.media.canGoPrevious || root.media.canGoNext
                enabled: root.media.canGoPrevious
                icon.name: "media-skip-backward-symbolic"
                text: i18nc("@action:button media player", "Previous track")
                onActivated: root.media.previous()
            }
            PlayerButton {
                objectName: "seekBackwardButton"
                visible: root.media.canSeek
                icon.name: "media-seek-backward-symbolic"
                text: i18n("Back 10 seconds")
                onActivated: root.media.seekBy(-10)
            }
            PlayerButton {
                objectName: "playPauseButton"
                enabled: root.media.canPlayPause
                icon.name: root.media.playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic"
                icon.width: Kirigami.Units.iconSizes.medium
                icon.height: Kirigami.Units.iconSizes.medium
                text: root.media.playing ? i18nc("@action:button media player", "Pause") : i18nc("@action:button media player", "Play")
                onActivated: root.media.playPause()
            }
            PlayerButton {
                objectName: "seekForwardButton"
                visible: root.media.canSeek
                icon.name: "media-seek-forward-symbolic"
                text: i18n("Forward 10 seconds")
                onActivated: root.media.seekBy(10)
            }
            PlayerButton {
                objectName: "nextButton"
                visible: root.media.canGoPrevious || root.media.canGoNext
                enabled: root.media.canGoNext
                icon.name: "media-skip-forward-symbolic"
                text: i18nc("@action:button media player", "Next track")
                onActivated: root.media.next()
            }
        }

        // Stays, disabled, for a player without a stream: many close it on
        // pause, and the buttons must not move.
        SpeakerButton {
            id: speakerButton
            objectName: "muteButton"
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
        }

        Rectangle {
            id: volumePopover
            objectName: "volumePopover"
            parent: root.popoverParent ?? transport
            readonly property bool hovered: {
                if (!root.pointer?.hovered)
                    return false
                const point = mapFromItem(null, root.pointer.point.scenePosition)
                const over = item => item.contains(mapToItem(item, point))
                return over(speakerButton) || (open && over(volumePopover))
            }
            readonly property bool wanted: !root.picture && root.media.hasAudio && root.media.volumeWritable
                && (hovered || volumeSlider.pressed || keyboardFlash.running)
            property bool open: false
            onWantedChanged: {
                if (wanted) {
                    closeDelay.stop()
                    open = true
                } else {
                    closeDelay.restart()
                }
            }

            x: root.popoverOrigin.x + transport.x + speakerButton.x
            // Touches the button, so the pointer crosses no gap.
            readonly property real bottomEdge: root.popoverOrigin.y + transport.y + speakerButton.y
            y: bottomEdge - height
            width: speakerButton.width
            height: Math.min(Kirigami.Units.gridUnit * 6, bottomEdge - Kirigami.Units.smallSpacing)
            radius: Kirigami.Units.cornerRadius
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor,
                Kirigami.Theme.textColor, Kirigami.Theme.frameContrast)
            // Only transparent when closed: assistive technology can always set the volume.
            visible: transport.visible && !root.picture
            opacity: open ? 1 : 0
            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }

            // The way from the button to the slider may leave both for a moment.
            Timer {
                id: closeDelay
                interval: 300
                onTriggered: volumePopover.open = false
            }
            Timer {
                id: keyboardFlash
                readonly property int volume: root.media.volume
                interval: 1200
                onVolumeChanged: if (root.keyboard) restart()
            }
            // What lies below must not get the press.
            MouseArea {
                anchors.fill: parent
                enabled: volumePopover.open
            }
            VolumeWheel {
                enabled: volumePopover.open && root.media.volumeWritable
            }

            VolumeLabel {
                id: volumeLabel
                anchors.horizontalCenter: parent.horizontalCenter
                y: Kirigami.Units.smallSpacing
            }
            VolumeSlider {
                id: volumeSlider
                objectName: "volumeSlider"
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: volumeLabel.bottom
                anchors.topMargin: Kirigami.Units.smallSpacing
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Kirigami.Units.smallSpacing
                orientation: Qt.Vertical
                containmentMask: volumePopover.open ? null : root._inputMask
            }
        }
    }

    // An application that only plays sound has no transport buttons: the row
    // is free for the slider.
    RowLayout {
        objectName: "volumeRow"
        Layout.fillWidth: true
        visible: !root.media.hasPlayer && root.media.hasAudio
        spacing: Kirigami.Units.smallSpacing

        SpeakerButton {
            objectName: "rowMuteButton"
        }
        VolumeSlider {
            id: rowSlider
            objectName: "rowVolumeSlider"
            Layout.fillWidth: true
            VolumeWheel {}
        }
        VolumeLabel {
            Layout.preferredWidth: volumeMetrics.advanceWidth
            horizontalAlignment: Text.AlignRight
            TextMetrics {
                id: volumeMetrics
                font: Kirigami.Theme.smallFont
                text: i18nc("@label volume in percent", "%1%", 100)
            }
        }
    }
}
