// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQml
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

SettingsPage {
    id: page

    title: i18n("Attention & Badges")
    subtitle: i18n("How an app calls for you")
    settingKeys: ["AttentionAnimation", "AttentionAnimationDuration", "BadgeDisplayMode",
                  "BadgePosition", "BadgeUseAccentColor", "BadgeCustomColor"]
    hint: badgesShown ? i18n("Drag the badge to a corner, or to Auto") : ""
    exactValues: [
        {
            key: "attentionAnimationDuration",
            label: i18n("Attention duration"),
            description: i18n("0 = until seen"),
            from: 0, to: 60, step: 1, decimals: 0, scale: 1,
            suffix: i18nc("@label unit, seconds", "s"),
            enabled: DockSettings.attentionAnimation > 0,
            disabledReason: i18n("Choose an animation to edit")
        }
    ]

    readonly property bool badgesShown: DockSettings.badgeDisplayMode !== 2
    // Animations may run: the window is shown and motion is not reduced.
    readonly property bool motion: windowActive && Kirigami.Units.longDuration > 0

    // The app is calling right now: the stage and the "Attention duration"
    // timeline play as one.
    readonly property bool calling: durationTimeline.playing
    readonly property int attentionType: DockSettings.attentionAnimation

    function call() {
        // play() during a play would stop it.
        durationTimeline.stop()
        if (attentionType > 0 && Kirigami.Units.longDuration > 0) {
            durationTimeline.play()
        }
    }

    onAttentionTypeChanged: call()
    onMotionChanged: if (!motion) durationTimeline.stop()
    Component.onCompleted: call()

    // The calling app is the user's most colourful one, so that its faint
    // ghosts read on light and dark tiles. Index into previewApps.
    property int exampleIndex: 0
    readonly property Instantiator iconColors: Instantiator {
        model: SettingsWindow.previewApps
        onObjectAdded: Qt.callLater(page.pickExample)

        delegate: Kirigami.ImageColors {
            required property var modelData
            readonly property real colorfulness: {
                let sum = 0
                for (let i = 0; i < palette.length; ++i) {
                    const c = palette[i].color
                    sum += palette[i].ratio * (Math.max(c.r, c.g, c.b) - Math.min(c.r, c.g, c.b))
                }
                return sum
            }

            source: modelData.icon
            onColorfulnessChanged: Qt.callLater(page.pickExample)
        }
    }

    function pickExample() {
        const apps = SettingsWindow.previewApps
        let best = 0
        let bestScore = -2
        for (let i = 0; i < apps.length; ++i) {
            // A terminal's icon is a dark square: only if there is nothing else.
            const score = /konsole|terminal/i.test(apps[i].icon) ? -1 : (iconColors.objectAt(i)?.colorfulness ?? 0)
            if (score > bestScore) {
                best = i
                bestScore = score
            }
        }
        exampleIndex = best
    }

    // An odd number of the user's apps, so the calling one is centred; fewer
    // on a vertical dock, whose length is the stage's short side.
    readonly property var sampleApps: {
        const source = SettingsWindow.previewApps
        if (source.length === 0) {
            return []
        }
        const available = Math.min(DockSettings.edge >= 2 ? 3 : 5, source.length)
        const count = available - (available % 2 === 0 ? 1 : 0)
        const middle = (count - 1) / 2
        const example = Math.min(exampleIndex, source.length - 1)
        const shown = source.filter((app, index) => index !== example).slice(0, count - 1)
        shown.splice(middle, 0, source[example])
        return shown.map((app, index) => ({
            icon: app.icon,
            fallback: app.fallback,
            name: app.name,
            padding: app.padding,
            badge: 0,
            // MiniDock gives launchers no running dot: the stage draws the
            // calling app's, which "Dot color" recolors.
            state: index === middle ? "launcher" : app.state
        }))
    }
    readonly property var sampleApp: sampleApps[Math.floor(sampleApps.length / 2)]
    readonly property string sampleIcon: sampleApp?.icon ?? "internet-mail"
    readonly property string sampleIconFallback: sampleApp?.fallback ?? "applications-internet"

    readonly property color customBadgeColor: {
        const str = DockSettings.badgeCustomColor ? DockSettings.badgeCustomColor.trim() : ""
        return /^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/.test(str) ? Qt.color(str) : Kirigami.Theme.highlightColor
    }
    readonly property color sampleBadgeColor: DockSettings.badgeUseAccentColor
        ? Kirigami.Theme.highlightColor : customBadgeColor
    readonly property color sampleBadgeTextColor: {
        if (DockSettings.badgeUseAccentColor) {
            return Kirigami.Theme.highlightedTextColor
        }
        return Kirigami.ColorUtils.brightnessForColor(sampleBadgeColor) === Kirigami.ColorUtils.Light
            ? "#000000" : "#ffffff"
    }

    // A real app icon playing one attention animation with the same timing
    // and look as DockItem.qml. Set `x`/`y`/`width` (height follows width) to
    // the resting bounds of the icon it stands in for. `dotBlinkOpacity` is
    // the animated state of the "Dot color" type for the owner's indicator.
    component AttentionIconSample: Item {
        id: sample

        property int animationType: 0
        property bool playing: false
        // 0 Top, 1 Bottom, 2 Left, 3 Right (DockSettings.edge order).
        property int edge: 1
        property real baseOpacity: 1.0
        // Glow strength while not playing.
        property real restGlow: 0
        property string iconSource: page.sampleIcon
        property string iconFallback: page.sampleIconFallback
        property alias roundToIconSize: iconImage.roundToIconSize
        property real blinkOpacity: 1.0
        property real dotBlinkOpacity: 1.0

        // DockItem bounces a 48 px icon by 14 px.
        readonly property real bounceDistance: width * 14 / 48
        readonly property bool verticalBounce: edge <= 1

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

    // DockItem's badge on an icon of `iconWidth`: 38% count pill or 18% dot.
    component SampleBadge: Rectangle {
        id: sampleBadge

        property real iconWidth: 0
        property bool dot: false

        width: Math.round(iconWidth * (dot ? 0.18 : 0.38))
        height: width
        radius: width / 2
        color: page.sampleBadgeColor
        Accessible.ignored: true

        layer.enabled: !dot
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Qt.alpha("black", 0.4)
            shadowBlur: 0.3
            shadowVerticalOffset: 1
        }

        QQC2.Label {
            visible: !sampleBadge.dot
            anchors.centerIn: parent
            text: i18nc("@label sample badge count", "8")
            color: page.sampleBadgeTextColor
            font.pixelSize: Math.max(1, sampleBadge.height * 0.55)
            font.bold: true
            Accessible.ignored: true
        }
    }

    // One attention animation. Still, it draws the trace of its motion; it
    // plays only while hovered or focused.
    component AttentionCard: ChoiceCard {
        id: attentionCard

        property int animationType: 0
        readonly property bool playing: page.motion && (hovered || visualFocus)

        previewHeight: Kirigami.Units.gridUnit * 4.5
        onChosen: DockSettings.attentionAnimation = animationType

        Binding {
            target: attentionCard
            property: "checked"
            value: DockSettings.attentionAnimation === attentionCard.animationType
        }

        Item {
            id: art

            readonly property real iconSize: Math.round(Math.min(width, height) * 0.5)
            readonly property bool still: !attentionCard.playing

            anchors.fill: parent

            // Bounce: where the icon has been on its way up.
            Repeater {
                model: attentionCard.animationType === 1 && art.still ? 2 : 0

                Kirigami.Icon {
                    required property int index

                    x: tileSample.x
                    y: tileSample.y - tileSample.bounceDistance * (index + 1) / 2
                    width: art.iconSize
                    height: width
                    roundToIconSize: false
                    source: page.sampleIcon
                    fallback: page.sampleIconFallback
                    opacity: index === 0 ? 0.35 : 0.18
                }
            }

            // Wiggle: both ends of the swing, fanned out from the foot of the
            // icon because a round icon turned about its centre looks still.
            Repeater {
                model: attentionCard.animationType === 2 && art.still ? 2 : 0

                Kirigami.Icon {
                    required property int index

                    x: tileSample.x
                    y: tileSample.y
                    width: art.iconSize
                    height: width
                    roundToIconSize: false
                    transformOrigin: Item.Bottom
                    rotation: index === 0 ? -26 : 26
                    source: page.sampleIcon
                    fallback: page.sampleIconFallback
                    opacity: 0.4
                }
            }

            // Pulse: the icon itself, growing.
            Repeater {
                model: attentionCard.animationType === 3 && art.still ? 2 : 0

                Kirigami.Icon {
                    required property int index

                    anchors.centerIn: tileSample
                    width: Math.round(art.iconSize * (index === 0 ? 1.45 : 1.22))
                    height: width
                    roundToIconSize: false
                    source: page.sampleIcon
                    fallback: page.sampleIconFallback
                    opacity: index === 0 ? 0.22 : 0.35
                }
            }

            AttentionIconSample {
                id: tileSample
                x: Math.round((art.width - width) / 2)
                y: Math.round((art.height - height) / 2)
                width: art.iconSize
                roundToIconSize: false
                animationType: attentionCard.animationType
                playing: attentionCard.playing
                restGlow: 0.7
                baseOpacity: animationType === 6 && art.still ? 0.25 : 1.0
            }

            // Blink: half there, half gone.
            Item {
                visible: attentionCard.animationType === 6 && art.still
                x: tileSample.x
                y: tileSample.y
                width: art.iconSize / 2
                height: art.iconSize
                clip: true

                Kirigami.Icon {
                    width: art.iconSize
                    height: width
                    roundToIconSize: false
                    source: page.sampleIcon
                    fallback: page.sampleIconFallback
                }
            }

            // Running indicator; "Dot color" recolors and blinks it.
            Rectangle {
                id: tileDot

                readonly property bool calls: attentionCard.animationType === 5

                anchors.horizontalCenter: tileSample.horizontalCenter
                y: Math.round(tileSample.y + tileSample.height + (art.height - tileSample.y - tileSample.height - height) / 2)
                width: Math.max(4, Math.round(art.iconSize / 8))
                height: width
                radius: width / 2
                color: calls ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
                opacity: calls ? tileSample.dotBlinkOpacity : 0.4

                Rectangle {
                    visible: tileDot.calls
                    anchors.centerIn: parent
                    width: parent.width * 2.2
                    height: width
                    radius: width / 2
                    color: Qt.alpha(Kirigami.Theme.negativeTextColor, 0.25)
                }
            }
        }
    }

    // One badge display mode on a large icon.
    component BadgeCard: ChoiceCard {
        id: badgeCard

        property int mode: 0

        previewHeight: Kirigami.Units.gridUnit * 6
        onChosen: DockSettings.badgeDisplayMode = mode

        Binding {
            target: badgeCard
            property: "checked"
            value: DockSettings.badgeDisplayMode === badgeCard.mode
        }

        Item {
            anchors.fill: parent

            Kirigami.Icon {
                id: closeUp
                anchors.centerIn: parent
                // Balances the badge rising above the icon.
                anchors.verticalCenterOffset: Math.round(height * 0.03)
                width: Math.round(Math.min(parent.width, parent.height) * 0.72)
                height: width
                roundToIconSize: false
                source: page.sampleIcon
                fallback: page.sampleIconFallback
            }

            SampleBadge {
                readonly property bool onLeft: DockSettings.badgePosition === 1
                    || (DockSettings.badgePosition === 2 && DockSettings.edge === 2)

                visible: badgeCard.mode !== 2
                iconWidth: closeUp.width
                dot: badgeCard.mode === 1
                x: onLeft ? closeUp.x - width * 0.2 : closeUp.x + closeUp.width - width * 0.8
                y: closeUp.y - height * 0.2
            }
        }
    }

    // A place the badge can go: click it, or drop the badge on it.
    // Instances draw the ghost, centred on `centerX`/`centerY`.
    component BadgeTarget: QQC2.AbstractButton {
        id: badgeTarget

        property int position: 0
        property real centerX: 0
        property real centerY: 0
        property string explanation: text
        // The dragged badge would land here.
        property bool targeted: false
        // Hidden, it stays focusable but lets the pointer through. The owner
        // fades the content: an item of opacity 0 is hidden from AT-SPI too.
        property bool shown: true
        // Focused, but not just by a click.
        readonly property bool keyboardFocus: activeFocus && focusReason !== Qt.MouseFocusReason
        readonly property bool current: DockSettings.badgePosition === position

        x: centerX - width / 2
        y: centerY - height / 2
        padding: 0
        background: null
        // The button reports this one to AT-SPI, over Accessible.checked.
        checked: current
        hoverEnabled: shown
        containmentMask: shown ? null : passThrough
        focusPolicy: Qt.StrongFocus
        activeFocusOnTab: true

        // Empty, so it contains no point.
        Item { id: passThrough }

        Accessible.role: Accessible.RadioButton
        Accessible.name: text
        Accessible.description: explanation !== text ? explanation : ""
        Accessible.checkable: true
        Accessible.checked: current
        Accessible.onPressAction: badgeTarget.clicked()
        Accessible.onToggleAction: badgeTarget.clicked()

        QQC2.ToolTip.text: explanation
        QQC2.ToolTip.visible: hovered || visualFocus
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

        onClicked: DockSettings.badgePosition = position
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
    }

    // A corner of the icon, drawn as a ghost of the badge.
    component CornerTarget: BadgeTarget {
        id: cornerTarget

        property real ghostSize: 0
        // The badge rests here and covers the ghost.
        property bool occupied: false

        width: Math.max(32, ghostSize)
        height: width

        contentItem: Item {
            opacity: cornerTarget.shown ? 1 : 0

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }

            Rectangle {
                anchors.centerIn: parent
                width: cornerTarget.ghostSize + 2
                height: width
                radius: width / 2
                opacity: cornerTarget.occupied ? 0 : 1
                scale: cornerTarget.targeted || cornerTarget.hovered ? 1.15 : 1.0
                color: Qt.alpha(page.sampleBadgeColor, cornerTarget.targeted || cornerTarget.hovered ? 0.6 : 0.25)
                // Dark outside, light inside: readable on any wallpaper.
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.5)

                Behavior on scale {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: width / 2
                    color: "transparent"
                    border.width: 1.5
                    border.color: Qt.rgba(1, 1, 1, 0.9)
                }
            }

            Rectangle {
                visible: cornerTarget.visualFocus
                anchors.centerIn: parent
                width: cornerTarget.ghostSize + 10
                height: width
                radius: width / 2
                color: "transparent"
                border.width: 2
                border.color: Kirigami.Theme.focusColor
            }
        }
    }

    stage: Component {
        Item {
            id: scene

            DesktopStage {
                id: desktopStage

                anchors.fill: parent
                radius: 0
                elevated: false
                active: page.windowActive
                magnification: dock.vertical ? 2.4 : 1.5

                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Attention and badges preview")

                // Shares the screen's origin, as MiniDock's backdrop requires;
                // keeps a bottom dock clear of the hint.
                Item {
                    id: ground
                    width: parent.width
                    height: parent.height - (dock.edge === 1 ? page.hintInset : 0)

                    MiniDock {
                        id: dock

                        // The whole dock fits along its edge with a margin.
                        // Across, it leaves room for a bounce and "Auto".
                        readonly property real lengthRoom: Math.max(0, (vertical ? scene.height : scene.width)
                            - 2 * Kirigami.Units.gridUnit)
                        readonly property real depthRoom: Math.max(0, vertical ? scene.width : scene.height - page.hintInset)
                        readonly property real depthReal: iconSize + 2 * Kirigami.Units.largeSpacing
                            + (floating ? floatingMargin : 0)

                        unit: Math.min(lengthRoom / restLengthReal, depthRoom * 0.58 / depthReal)
                        maxZoomFactor: 1.0
                        backdrop: desktopStage.backdrop
                        active: desktopStage.active
                        apps: page.sampleApps
                        // Drawn by `attentionIcon`, so a bounce or blink
                        // leaves nothing behind.
                        hiddenIconIndex: dock.focusIndex
                    }
                }

                // Position of `item` on the miniature screen. Sums the parent
                // chain, since mapToItem() is not observable in bindings.
                function screenPos(item) {
                    let px = 0
                    let py = 0
                    let node = item
                    while (node && node !== desktopStage.desktop) {
                        px += node.x
                        py += node.y
                        node = node.parent
                    }
                    return Qt.point(px, py)
                }

                AttentionIconSample {
                    id: attentionIcon

                    readonly property Item box: dock.focusIcon
                    readonly property point boxPos: box ? desktopStage.screenPos(box) : Qt.point(0, 0)
                    readonly property real boxSize: box ? box.width : 0

                    // MiniDock draws the icon smaller than its box: icon scale
                    // and, without normalization, the icon's own padding.
                    width: boxSize * dock.iconScale
                        * (dock.iconNormalization ? 1.0 : (page.sampleApp?.padding ?? 1.0))
                    x: boxPos.x + (boxSize - width) / 2
                    y: boxPos.y + (boxSize - width) / 2
                    visible: width > 0
                    edge: dock.edge
                    animationType: page.attentionType
                    playing: page.motion && page.calling && !badge.dragging
                }

                // The calling app's running indicator. "Dot color" turns it
                // red and swells it at the peak of each blink.
                Rectangle {
                    id: callDot

                    readonly property bool calls: page.attentionType === 5 && page.calling
                    // 0..1 over the blink's opacity range of 0.3..1.
                    readonly property real peak: calls ? (attentionIcon.dotBlinkOpacity - 0.3) / 0.7 : 0
                    readonly property Item slot: dock.focusIcon ? dock.focusIcon.parent : null
                    readonly property point slotPos: slot ? desktopStage.screenPos(slot) : Qt.point(0, 0)
                    readonly property real slotWidth: slot ? slot.width : 0
                    readonly property real slotHeight: slot ? slot.height : 0
                    readonly property real gap: (dock.padPx - width) / 2
                    readonly property real lift: dock.indicatorLift(width)

                    visible: slot !== null
                    width: Math.max(2, Math.round(3 * dock.unit))
                    height: width
                    radius: width / 2
                    x: slotPos.x + (dock.vertical ? (dock.edge === 2 ? -dock.padPx + gap + lift : slotWidth + gap - lift)
                                                  : (slotWidth - width) / 2)
                    y: slotPos.y + (dock.vertical ? (slotHeight - height) / 2
                                                  : (dock.edge === 0 ? -dock.padPx + gap + lift : slotHeight + gap - lift))
                    scale: 1 + 0.8 * peak
                    color: calls ? Kirigami.Theme.negativeTextColor : dock._dotColor
                    // Keeps the bright red distinct from the panel.
                    border.width: calls ? 1 : 0
                    border.color: dock._readableOnPanel(Kirigami.Theme.negativeTextColor)
                    opacity: attentionIcon.dotBlinkOpacity

                    // The tile's halo while calling, else MiniDock's outline
                    // for dots on a mostly clear panel or over the icon.
                    Rectangle {
                        anchors.centerIn: parent
                        z: -1
                        visible: callDot.calls || callDot.lift > 0 || dock.backgroundStyle === 1 || dock.backgroundOpacity < 0.5
                        width: callDot.calls ? parent.width * 1.45 : parent.width + 2 * (callDot.lift > 0 ? Math.max(1, dock.unit) : 1)
                        height: width
                        radius: width / 2
                        color: callDot.calls ? Qt.alpha(Kirigami.Theme.negativeTextColor, 0.35)
                            : callDot.lift > 0 ? dock._solidPanelColor
                            : dock._luminance(callDot.color) > 0.179 ? "#80000000" : "#80ffffff"
                    }
                }

                // --- Badge corners ---

                Item {
                    id: corners

                    readonly property real badgeSize: badge.width
                    readonly property real leftX: attentionIcon.boxPos.x + badgeSize * 0.3
                    readonly property real rightX: attentionIcon.boxPos.x + attentionIcon.boxSize - badgeSize * 0.3
                    readonly property real cornerY: attentionIcon.boxPos.y + badgeSize * 0.3
                    readonly property bool onLeft: DockSettings.badgePosition === 1
                        || (DockSettings.badgePosition === 2 && dock.edge === 2)

                    anchors.fill: parent
                    visible: page.badgesShown && attentionIcon.boxSize > 0

                    Accessible.role: Accessible.Grouping
                    Accessible.name: i18n("Badge position")

                    // The targets show while the badge is hovered, focused or
                    // dragged, and stay while the pointer goes over to one.
                    property bool revealed: false
                    readonly property bool wanted: badge.dragging || badgeArea.containsMouse || hoverZone.containsMouse
                        || rightTarget.hovered || leftTarget.hovered || autoTarget.hovered
                        || rightTarget.keyboardFocus || leftTarget.keyboardFocus || autoTarget.keyboardFocus

                    onWantedChanged: {
                        if (wanted) {
                            hideDelay.stop()
                            revealed = true
                        } else {
                            hideDelay.restart()
                        }
                    }

                    Timer {
                        id: hideDelay
                        interval: 300
                        onTriggered: corners.revealed = false
                    }

                    // The way between the targets; it reveals nothing itself.
                    MouseArea {
                        id: hoverZone

                        readonly property real farX: Math.max(rightTarget.x + rightTarget.width, autoTarget.x + autoTarget.width)
                        readonly property real farY: Math.max(rightTarget.y + rightTarget.height, autoTarget.y + autoTarget.height)

                        x: Math.min(leftTarget.x, autoTarget.x)
                        y: Math.min(leftTarget.y, autoTarget.y)
                        width: farX - x
                        height: farY - y
                        enabled: corners.revealed
                        hoverEnabled: true
                        acceptedButtons: Qt.NoButton
                    }

                    CornerTarget {
                        id: rightTarget
                        position: 0
                        text: i18n("Top-Right")
                        centerX: corners.rightX
                        centerY: corners.cornerY
                        ghostSize: corners.badgeSize
                        occupied: !corners.onLeft && !badge.dragging
                        targeted: badge.candidate === position
                        shown: corners.revealed
                        KeyNavigation.left: autoTarget
                    }

                    CornerTarget {
                        id: leftTarget
                        position: 1
                        text: i18n("Top-Left")
                        centerX: corners.leftX
                        centerY: corners.cornerY
                        ghostSize: corners.badgeSize
                        occupied: corners.onLeft && !badge.dragging
                        targeted: badge.candidate === position
                        shown: corners.revealed
                        KeyNavigation.right: autoTarget
                    }

                    BadgeTarget {
                        id: autoTarget

                        readonly property bool strong: current || targeted
                        readonly property color ink: strong ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        readonly property real faceHeight: Math.max(30, Math.min(40, corners.badgeSize))
                        // Distance from the icon to this target, clear of the
                        // panel and of a bouncing icon.
                        readonly property real gap: Math.max(dock.padPx, attentionIcon.bounceDistance)
                            + Kirigami.Units.smallSpacing

                        position: 2
                        text: i18n("Auto (edge-aware)")
                        explanation: i18n("Auto: the corner that suits the dock's screen edge")
                        targeted: badge.candidate === position
                        shown: corners.revealed
                        KeyNavigation.left: leftTarget
                        KeyNavigation.right: rightTarget

                        width: autoFace.implicitWidth + faceHeight * 0.7
                        height: Math.max(32, faceHeight)
                        // Beside the icon, on the side away from the screen edge.
                        centerX: {
                            const box = attentionIcon.boxPos.x
                            switch (dock.edge) {
                            case 2: return box + attentionIcon.boxSize + gap + width / 2
                            case 3: return box - gap - width / 2
                            default: return box + attentionIcon.boxSize / 2
                            }
                        }
                        centerY: {
                            const box = attentionIcon.boxPos.y
                            switch (dock.edge) {
                            case 0: return box + attentionIcon.boxSize + gap + height / 2
                            case 1: return box - gap - height / 2
                            default: return box + attentionIcon.boxSize / 2
                            }
                        }

                        contentItem: Item {
                            opacity: autoTarget.shown ? 1 : 0

                            Behavior on opacity {
                                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                            }

                            Rectangle {
                                anchors.centerIn: parent
                                width: parent.width
                                height: autoTarget.faceHeight
                                radius: height / 2
                                scale: autoTarget.targeted || autoTarget.hovered ? 1.1 : 1.0
                                color: autoTarget.strong ? Kirigami.Theme.highlightColor
                                                         : Qt.alpha(Kirigami.Theme.backgroundColor, 0.88)
                                // The corner ghosts' dual-tone outline.
                                border.width: 1
                                border.color: Qt.rgba(0, 0, 0, 0.5)

                                Behavior on scale {
                                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: 1
                                    radius: height / 2
                                    color: "transparent"
                                    border.width: 1.5
                                    border.color: Qt.rgba(1, 1, 1, 0.9)
                                }

                                Row {
                                    id: autoFace
                                    anchors.centerIn: parent
                                    spacing: Kirigami.Units.smallSpacing * 1.5

                                    // An icon with both corners; the one Auto
                                    // picks on this edge is filled.
                                    Item {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 22
                                        height: 18

                                        Rectangle {
                                            x: 4
                                            y: 4
                                            width: 14
                                            height: 14
                                            radius: 4
                                            color: Qt.alpha(autoTarget.ink, 0.25)
                                        }
                                        Repeater {
                                            model: 2

                                            Rectangle {
                                                required property int index

                                                x: index === 0 ? 0 : 14
                                                width: 8
                                                height: 8
                                                radius: 4
                                                color: (index === 0) === (dock.edge === 2)
                                                    ? autoTarget.ink : Qt.alpha(autoTarget.ink, 0)
                                                border.width: 1
                                                border.color: autoTarget.ink
                                            }
                                        }
                                    }

                                    QQC2.Label {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: i18nc("@label badge corner chosen automatically", "Auto")
                                        color: autoTarget.ink
                                        Accessible.ignored: true
                                    }

                                    Kirigami.Icon {
                                        anchors.verticalCenter: parent.verticalCenter
                                        visible: autoTarget.current
                                        width: Kirigami.Units.iconSizes.small
                                        height: width
                                        source: "checkmark-symbolic"
                                        fallback: "dialog-ok-apply-symbolic"
                                        color: autoTarget.ink
                                    }
                                }
                            }

                            Rectangle {
                                visible: autoTarget.visualFocus
                                anchors.centerIn: parent
                                width: parent.width + 8
                                height: autoTarget.faceHeight + 8
                                radius: height / 2
                                color: "transparent"
                                border.width: 2
                                border.color: Kirigami.Theme.focusColor
                            }
                        }
                    }

                    SampleBadge {
                        id: badge

                        property bool dragging: false
                        // Centre while dragged.
                        property point dragPos: Qt.point(0, 0)
                        // Distance from home left over from a drop; springs to 0.
                        property real offsetX: 0
                        property real offsetY: 0
                        // 0 left corner, 1 right corner.
                        property real side: corners.onLeft ? 0 : 1
                        readonly property real homeX: corners.leftX + (corners.rightX - corners.leftX) * side
                        readonly property real centerX: dragging ? dragPos.x : homeX + offsetX
                        readonly property real centerY: dragging ? dragPos.y : corners.cornerY + offsetY

                        // Position the badge would take if dropped now; -1 is
                        // too far away and returns it.
                        readonly property int candidate: {
                            if (!dragging) {
                                return -1
                            }
                            let best = -1
                            let bestDistance = dock.iconPx
                            for (const target of [rightTarget, leftTarget, autoTarget]) {
                                // "Auto" is wider than high: measure to its middle line.
                                const reach = Math.max(0, target.width - target.height) / 2
                                const distance = Math.hypot(
                                    Math.max(0, Math.abs(dragPos.x - target.centerX) - reach),
                                    dragPos.y - target.centerY)
                                if (distance < bestDistance) {
                                    best = target.position
                                    bestDistance = distance
                                }
                            }
                            return best
                        }

                        function drop(position) {
                            offsetX = dragPos.x - homeX
                            offsetY = dragPos.y - corners.cornerY
                            dragging = false
                            if (position >= 0) {
                                DockSettings.badgePosition = position
                            }
                            if (page.motion) {
                                settle.restart()
                            } else {
                                offsetX = 0
                                offsetY = 0
                            }
                        }

                        iconWidth: attentionIcon.boxSize
                        dot: DockSettings.badgeDisplayMode === 1
                        x: centerX - width / 2
                        y: centerY - height / 2
                        z: 1
                        scale: dragging ? 1.2 : badgeArea.containsMouse ? 1.08 : 1.0

                        Behavior on scale {
                            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                        }
                        Behavior on side {
                            enabled: page.motion
                            SpringAnimation { spring: 5; damping: 0.4; epsilon: 0.005 }
                        }

                        ParallelAnimation {
                            id: settle
                            SpringAnimation { target: badge; property: "offsetX"; to: 0; spring: 5; damping: 0.4; epsilon: 0.25 }
                            SpringAnimation { target: badge; property: "offsetY"; to: 0; spring: 5; damping: 0.4; epsilon: 0.25 }
                        }

                        // Claims Escape before the window closes on it.
                        Keys.onShortcutOverride: event => {
                            event.accepted = badge.dragging && event.key === Qt.Key_Escape
                        }
                        Keys.onEscapePressed: event => {
                            event.accepted = badge.dragging
                            if (badge.dragging) {
                                badgeArea.armed = false
                                badge.drop(-1)
                            }
                        }

                        MouseArea {
                            id: badgeArea

                            // The press may still become or continue a drag.
                            property bool armed: false
                            property point pressPos: Qt.point(0, 0)
                            property point grabOffset: Qt.point(0, 0)

                            anchors.centerIn: parent
                            width: Math.max(36, badge.width)
                            height: width
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: badge.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                            QQC2.ToolTip.text: i18n("Badge position")
                            QQC2.ToolTip.visible: containsMouse && !pressed
                            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                            onPressed: mouse => {
                                badge.forceActiveFocus(Qt.MouseFocusReason)
                                pressPos = mapToItem(corners, mouse.x, mouse.y)
                                grabOffset = Qt.point(pressPos.x - badge.centerX, pressPos.y - badge.centerY)
                                armed = true
                            }
                            onPositionChanged: mouse => {
                                if (!armed) {
                                    return
                                }
                                const pos = mapToItem(corners, mouse.x, mouse.y)
                                if (!badge.dragging && Math.hypot(pos.x - pressPos.x, pos.y - pressPos.y)
                                        < Application.styleHints.startDragDistance) {
                                    return
                                }
                                settle.stop()
                                badge.dragPos = Qt.point(pos.x - grabOffset.x, pos.y - grabOffset.y)
                                badge.dragging = true
                            }
                            onReleased: {
                                if (badge.dragging) {
                                    badge.drop(badge.candidate)
                                } else if (armed) {
                                    // The badge covers its corner's target.
                                    DockSettings.badgePosition = corners.onLeft ? 1 : 0
                                }
                                armed = false
                            }
                            onCanceled: {
                                armed = false
                                if (badge.dragging) {
                                    badge.drop(-1)
                                }
                            }
                        }
                    }
                }
            }

            // Plays the call for as long as the dock would.
            QQC2.AbstractButton {
                id: playButton

                // In a corner the dock does not touch.
                x: dock.edge === 3 ? Kirigami.Units.largeSpacing : scene.width - width - Kirigami.Units.largeSpacing
                y: dock.edge === 0 ? scene.height - height - Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing
                visible: page.attentionType > 0 && Kirigami.Units.longDuration > 0
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                activeFocusOnTab: true
                horizontalPadding: Kirigami.Units.largeSpacing
                verticalPadding: Kirigami.Units.smallSpacing
                text: page.calling ? i18nc("@action:button stop the attention preview", "Stop")
                                    : i18nc("@action:button play the attention preview", "Play")
                Accessible.name: text
                onClicked: page.calling ? durationTimeline.stop() : page.call()
                Keys.onReturnPressed: clicked()
                Keys.onEnterPressed: clicked()

                background: Rectangle {
                    radius: height / 2
                    color: Qt.alpha(Kirigami.Theme.backgroundColor, playButton.hovered || playButton.down ? 0.95 : 0.75)
                    border.width: playButton.visualFocus ? 2 : 1
                    border.color: playButton.visualFocus ? Kirigami.Theme.focusColor : Qt.alpha(Kirigami.Theme.textColor, 0.15)
                }
                contentItem: RowLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Icon {
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                        source: page.calling ? "media-playback-stop-symbolic" : "media-playback-start-symbolic"
                        color: Kirigami.Theme.textColor
                    }
                    QQC2.Label {
                        text: playButton.text
                        color: Kirigami.Theme.textColor
                        Accessible.ignored: true
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("Attention")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Attention animation")
            // All seven fit on one line of the default window.
            minimumCardWidth: Kirigami.Units.gridUnit * 5

            // animationType follows the AttentionAnimation kcfg enum (0..6).
            AttentionCard { animationType: 0; text: i18n("None") }
            AttentionCard { animationType: 1; text: i18n("Bounce") }
            AttentionCard { animationType: 2; text: i18n("Wiggle") }
            AttentionCard { animationType: 3; text: i18n("Pulse") }
            AttentionCard { animationType: 4; text: i18n("Glow") }
            AttentionCard { animationType: 5; text: i18n("Dot color") }
            AttentionCard { animationType: 6; text: i18n("Blink") }
        }

        Timeline {
            id: durationTimeline
            Layout.fillWidth: true
            playable: Kirigami.Units.longDuration > 0
            visible: DockSettings.attentionAnimation > 0
            settingName: i18n("Attention duration")
            exactKey: "attentionAnimationDuration"
            startLabel: i18n("App calls")
            startIcon: "notifications-symbolic"
            endLabel: i18n("Dock calms down")
            value: DockSettings.attentionAnimationDuration
            from: 0
            to: 60
            stepSize: 1
            infiniteAtZero: true
            millisecondsPerUnit: 1000
            suffix: i18nc("@label unit, seconds", "s")
            words: value => {
                if (value === 0) {
                    return i18n("Until I look")
                }
                if (value <= 5) {
                    return i18n("A moment")
                }
                return value <= 25 ? i18n("A while") : i18n("A long while")
            }
            onMoved: value => DockSettings.attentionAnimationDuration = value
        }
    }

    SettingsGroup {
        title: i18n("Badges")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Badge display")
            columns: 3

            // mode follows the BadgeDisplayMode kcfg enum (0..2).
            BadgeCard { mode: 0; text: i18n("Number") }
            BadgeCard { mode: 1; text: i18n("Dot") }
            BadgeCard { mode: 2; text: i18n("Off") }
        }

        SwatchRow {
            Layout.fillWidth: true
            visible: page.badgesShown
            settingName: i18n("Badge color")
            dialogTitle: i18n("Choose badge color")
            showAlphaChannel: false
            options: [{ id: "accent", text: i18n("Accent"), color: Kirigami.Theme.highlightColor }]
            currentOption: DockSettings.badgeUseAccentColor ? "accent" : ""
            colors: ["#e93a40", "#f67400", "#fdbc4b", "#27ae60", "#1d99f3", "#9b59b6", "#31363b"]
            current: page.customBadgeColor
            onOptionPicked: DockSettings.badgeUseAccentColor = true
            onPicked: color => {
                DockSettings.badgeCustomColor = color.toString()
                DockSettings.badgeUseAccentColor = false
            }
        }
    }
}
