// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Effects
import org.kde.kirigami as Kirigami

// A real app icon playing one attention animation with the same timing
// and look as DockItem.qml. Set `x`/`y`/`width` (height follows width) to
// the resting bounds of the icon it stands in for. `dotBlinkOpacity` is
// the animated state of the "Dot color" type for the owner's indicator.
Item {
    id: sample

    property int animationType: 0
    property bool playing: false
    // 0 Top, 1 Bottom, 2 Left, 3 Right (DockSettings.edge order).
    property int edge: 1
    property real baseOpacity: 1.0
    // Glow strength while not playing.
    property real restGlow: 0
    property string iconSource
    property string iconFallback
    property alias roundToIconSize: iconImage.roundToIconSize
    property real blinkOpacity: 1.0
    property real dotBlinkOpacity: 1.0

    // DockItem bounces a 48 px icon by 14 px.
    readonly property real bounceDistance: width * 14 / 48
    readonly property bool verticalBounce: edge <= 1
    /// The icon, without the glow.
    readonly property alias icon: iconImage
    /// Where the bounce has taken the icon.
    readonly property real bounceX: bounceT.x
    readonly property real bounceY: bounceT.y

    height: width
    Accessible.ignored: true

    function reset() {
        bounceT.x = 0
        bounceT.y = 0
        rotation = 0
        scale = 1.0
        blinkOpacity = 1.0
        dotBlinkOpacity = 1.0
    }
    onPlayingChanged: if (!playing) reset()
    onAnimationTypeChanged: reset()

    transform: Translate { id: bounceT }

    Kirigami.Icon {
        id: iconImage
        anchors.fill: parent
        source: sample.iconSource
        fallback: sample.iconFallback
        opacity: sample.baseOpacity * sample.blinkOpacity
    }

    // Type 4: Glow
    MultiEffect {
        id: glow

        property real pulse: 0.15

        source: iconImage
        anchors.fill: iconImage
        paddingRect: Qt.rect(16, 16, 16, 16)
        visible: sample.animationType === 4 && (sample.playing || sample.restGlow > 0)
        shadowEnabled: true
        shadowColor: Kirigami.Theme.highlightColor
        shadowBlur: 0.7
        shadowScale: 1.12
        shadowHorizontalOffset: 0
        shadowVerticalOffset: 0
        shadowOpacity: sample.playing ? pulse : sample.restGlow

        SequentialAnimation on pulse {
            running: sample.playing && sample.animationType === 4
            loops: Animation.Infinite
            NumberAnimation { to: 0.85; duration: 800; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0.15; duration: 800; easing.type: Easing.InOutSine }
        }
    }

    // Type 1: Bounce, away from the screen edge
    SequentialAnimation {
        running: sample.playing && sample.animationType === 1 && sample.verticalBounce
        loops: Animation.Infinite
        onStopped: bounceT.y = 0
        NumberAnimation { target: bounceT; property: "y"; to: (sample.edge === 0 ? 1 : -1) * sample.bounceDistance; duration: 300; easing.type: Easing.OutQuad }
        NumberAnimation { target: bounceT; property: "y"; to: 0; duration: 300; easing.type: Easing.InBounce }
        PauseAnimation { duration: 800 }
    }
    SequentialAnimation {
        running: sample.playing && sample.animationType === 1 && !sample.verticalBounce
        loops: Animation.Infinite
        onStopped: bounceT.x = 0
        NumberAnimation { target: bounceT; property: "x"; to: (sample.edge === 2 ? 1 : -1) * sample.bounceDistance; duration: 300; easing.type: Easing.OutQuad }
        NumberAnimation { target: bounceT; property: "x"; to: 0; duration: 300; easing.type: Easing.InBounce }
        PauseAnimation { duration: 800 }
    }

    // Type 2: Wiggle
    SequentialAnimation {
        running: sample.playing && sample.animationType === 2
        loops: Animation.Infinite
        onStopped: sample.rotation = 0
        NumberAnimation { target: sample; property: "rotation"; to: 5; duration: 80; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "rotation"; to: -5; duration: 160; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "rotation"; to: 3; duration: 120; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "rotation"; to: -3; duration: 120; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "rotation"; to: 1; duration: 100; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "rotation"; to: -1; duration: 100; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "rotation"; to: 0; duration: 80; easing.type: Easing.InOutSine }
        PauseAnimation { duration: 2000 }
    }

    // Type 3: Pulse
    SequentialAnimation {
        running: sample.playing && sample.animationType === 3
        loops: Animation.Infinite
        onStopped: sample.scale = 1.0
        NumberAnimation { target: sample; property: "scale"; to: 1.15; duration: 600; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "scale"; to: 1.0; duration: 600; easing.type: Easing.InOutSine }
        PauseAnimation { duration: 400 }
    }

    // Type 5: Dot color
    SequentialAnimation {
        running: sample.playing && sample.animationType === 5
        loops: Animation.Infinite
        onStopped: sample.dotBlinkOpacity = 1.0
        NumberAnimation { target: sample; property: "dotBlinkOpacity"; to: 0.3; duration: 500; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "dotBlinkOpacity"; to: 1.0; duration: 500; easing.type: Easing.InOutSine }
    }

    // Type 6: Blink
    SequentialAnimation {
        running: sample.playing && sample.animationType === 6
        loops: Animation.Infinite
        onStopped: sample.blinkOpacity = 1.0
        NumberAnimation { target: sample; property: "blinkOpacity"; to: 0.2; duration: 400; easing.type: Easing.InOutSine }
        NumberAnimation { target: sample; property: "blinkOpacity"; to: 1.0; duration: 400; easing.type: Easing.InOutSine }
    }
}
