// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQml
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

SettingsPage {
    id: page

    title: i18n("Attention & Badges")
    subtitle: i18n("How an app calls for you")
    settingKeys: ["AttentionAnimation", "AttentionAnimationDuration", "WindowDecoration", "BadgeDecoration",
        "StatusDecoration", "ProgressDecoration", "AudioDecoration"]
    hint: i18n("Drag a badge to another place, or off the icon to hide it")
    exactValues: {
        const rows = [
            { key: "attentionAnimationDuration", label: i18n("Attention duration"), description: i18n("0 = until seen"),
              from: 0, to: 60, step: 1, decimals: 0, scale: 1,
              suffix: i18nc("@label unit, seconds", "s"), enabled: DockSettings.attentionAnimation > 0,
              disabledReason: i18n("Choose an animation to edit") }
        ]
        for (const part of parts) {
            const decoration = Decorations.at(part.kind)
            rows.push({ key: part.id + ".size", target: decoration, property: "size",
                label: i18nc("@label %1 is a kind of badge", "%1: size", part.name),
                from: 0.7, to: 1.6, step: 0.05, decimals: 0, scale: 100, suffix: i18n("%"),
                enabled: decoration.shown, disabledReason: i18nc("@info why a value cannot be changed: the badge is hidden", "Hidden") })
            if (decoration.allowsStyle(Decoration.Number)) {
                rows.push({ key: part.id + ".weight", target: decoration, property: "weight",
                    label: i18nc("@label %1 is a kind of badge", "%1: font weight", part.name),
                    from: 100, to: 900, step: 100, decimals: 0, scale: 1,
                    enabled: decoration.shown && decoration.style === Decoration.Number,
                    disabledReason: decoration.shown ? i18n("Choose Number to edit") : i18nc("@info why a value cannot be changed: the badge is hidden", "Hidden") })
            }
        }
        return rows
    }

    /// The decorations, in the order of the Tab key. Every page part that
    /// lists them takes them from here.
    readonly property var parts: [
        { kind: Decoration.Badge, id: "badge", icon: "notifications-symbolic", name: i18n("Notification badge"),
          about: i18n("Unread notifications, or a dot when the app calls for you") },
        { kind: Decoration.Windows, id: "windows", icon: "window-symbolic", name: i18n("Open windows"),
          about: i18n("How many windows the app has open") },
        { kind: Decoration.Status, id: "status", icon: "mail-unread-symbolic", name: i18n("Tray icon"),
          about: i18n("The mark the app puts on its icon in the system tray") },
        { kind: Decoration.Progress, id: "progress", icon: "folder-download-symbolic", name: i18n("Task progress"),
          about: i18n("Downloads, copies and other running tasks") },
        { kind: Decoration.Audio, id: "audio", icon: "audio-volume-high-symbolic", name: i18n("Speaker badge"),
          about: i18n("The app plays sound; click the badge to mute it") }
    ]
    /// Kind of the decoration whose controls are shown.
    property int selected: Decoration.Badge

    // A search result that is on the stage gets selected, too.
    on_HighlightTargetChanged: {
        const part = parts.find(entry => entry.name === _highlightName)
        if (_highlightTarget && part) selected = part.kind
    }

    // Animations may run: the window is shown and motion is not reduced.
    readonly property bool motion: windowActive && Kirigami.Units.longDuration > 0

    // The app is calling right now: the stage and the "Attention duration"
    // timeline play as one.
    readonly property bool calling: durationTimeline.playing
    // "Dot color" has nothing to color while the open windows are hidden.
    readonly property bool attentionUnseen: DockSettings.attentionAnimation === 5 && !Decorations.windows.shown
    readonly property int attentionType: attentionUnseen ? 0 : DockSettings.attentionAnimation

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
        const available = Math.min(3, source.length)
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
            windows: app.windows ?? 1,
            // MiniDock gives launchers no running indicator: the stage draws
            // the calling app's, which "Dot color" recolors.
            state: index === middle ? "launcher" : app.state
        }))
    }
    readonly property var sampleApp: sampleApps[Math.floor(sampleApps.length / 2)]
    readonly property string sampleIcon: sampleApp?.icon ?? "internet-mail"
    readonly property string sampleIconFallback: sampleApp?.fallback ?? "applications-internet"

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
                iconSource: page.sampleIcon
                iconFallback: page.sampleIconFallback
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
            WindowCount {
                visible: Decorations.windows.shown && Decorations.windows.style === Decoration.Number
                look: Decorations.windows
                x: Math.round(tileSample.x + (tileSample.width - width) / 2)
                y: Math.round(tileSample.y + tileSample.height + (art.height - tileSample.y - tileSample.height - height) / 2)
                iconSize: art.iconSize
                attention: tileDot.calls
                blinkOpacity: tileSample.dotBlinkOpacity
            }
            Rectangle {
                id: tileDot

                readonly property bool calls: attentionCard.animationType === 5

                visible: Decorations.windows.shown && Decorations.windows.style === Decoration.Dots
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

    // One complete look on a large icon.
    component LookCard: ChoiceCard {
        id: lookCard

        /// The DecorationSet the card applies.
        property var look

        previewHeight: Kirigami.Units.gridUnit * 6
        onChosen: Decorations.assign(look)

        Binding {
            target: lookCard
            property: "checked"
            // The revision is read to compare again after every change.
            value: page._settingsRevision >= 0 && Decorations.equals(lookCard.look)
        }

        Item {
            anchors.fill: parent

            Item {
                id: closeUp
                anchors.centerIn: parent
                width: Math.round(Math.min(parent.width, parent.height) * 0.64)
                height: width

                Kirigami.Icon {
                    anchors.fill: parent
                    roundToIconSize: false
                    source: page.sampleIcon
                    fallback: page.sampleIconFallback
                }
                SampleDecorations {
                    look: lookCard.look
                    cell: closeUp.width
                }
            }
        }
    }

    DecorationSet { id: standardLook }
    DecorationSet {
        id: countingLook
        windows.spec: "style=number"
        badge.spec: "background=pill"
        progress.spec: "style=number;slot=top-left"
        audio.spec: "slot=bottom-left"
    }
    DecorationSet {
        id: calmLook
        badge.spec: "style=dot"
        status.spec: "style=urgent"
        audio.spec: "background=none;size=0.8"
    }
    DecorationSet {
        id: largeLook
        windows.spec: "style=number;size=1.2"
        badge.spec: "background=pill;size=1.25"
        status.spec: "background=circle;size=1.4"
        progress.spec: "size=1.6"
        audio.spec: "size=1.2"
    }

    stage: Component {
        Item {
            id: scene

            // 0 on the full stage, 1 on the small one above scrolled controls.
            readonly property real closeUp: page.fullStageHeight > page._compactStageHeight
                ? Math.max(0, Math.min(1, (page.fullStageHeight - height) / (page.fullStageHeight - page._compactStageHeight))) : 0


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
                    height: parent.height - (dock.edge === 1 ? page.hintInset * (1 - scene.closeUp) : 0)

                    MiniDock {
                        id: dock

                        // The whole dock fits along its edge with a margin.
                        // Across, it leaves room for a bounce and "Auto". On
                        // the small stage above the controls, the edited icon
                        // fills the height instead; its neighbours may leave.
                        readonly property real lengthRoom: Math.max(0, (vertical ? scene.height : scene.width)
                            - 2 * Kirigami.Units.gridUnit)
                        readonly property real depthRoom: Math.max(0, vertical ? scene.width : scene.height - page.hintInset)
                        readonly property real wholeUnit: Math.min(lengthRoom / restLengthReal, depthRoom * 0.58 / depthReal)
                        readonly property real closeUnit: vertical ? Math.min(scene.height * 0.56 / iconSize, scene.width * 0.6 / depthReal)
                            : scene.height * 0.84 / depthReal
                        readonly property real depthReal: iconSize + 2 * Kirigami.Units.largeSpacing
                            + (floating ? floatingMargin : 0)

                        unit: wholeUnit + Math.max(0, closeUnit - wholeUnit) * scene.closeUp
                        maxZoomFactor: 1.0
                        backdrop: desktopStage.backdrop
                        backdropCached: true
                        active: desktopStage.active
                        apps: page.sampleApps
                        // Drawn by `attentionIcon` and `decorations`, so a
                        // bounce or blink leaves nothing behind.
                        hiddenIconIndex: dock.focusIndex
                        standIn: attentionIcon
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

                    iconSource: page.sampleIcon
                    iconFallback: page.sampleIconFallback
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
                    playing: page.motion && page.calling && handles.dragged < 0
                }

                // The calling app has something to say about everything. "Dot
                // color" turns its open windows red.
                MiniDockDecorations {
                    id: decorations

                    miniDock: dock
                    visible: attentionIcon.boxSize > 0
                    iconX: attentionIcon.boxPos.x
                    iconY: attentionIcon.boxPos.y
                    liftX: attentionIcon.bounceX / scale
                    liftY: attentionIcon.bounceY / scale
                    windowState: "active"
                    windowCount: 3
                    attention: page.attentionType === 5 && page.calling
                    blinkOpacity: attentionIcon.dotBlinkOpacity
                    badgeCount: 8
                    urgent: true
                    statusIcon: "mail-unread"
                    statusUrgent: true
                    progressVisible: true
                    progress: 60
                    audio: 1
                }

                DecorationHandles {
                    id: handles

                    anchors.fill: parent
                    visible: decorations.visible
                    icon: decorations
                    parts: page.parts
                    selected: page.selected
                    onPicked: kind => page.selected = kind
                }
            }

            // What is hidden waits here; a click brings it back.
            Flow {
                id: shelf

                // In the free corner opposite to the play button, or below it
                // beside a dock on the left or right.
                x: dock.edge === 2 ? scene.width - width - Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing
                y: dock.edge === 1 ? Kirigami.Units.largeSpacing : scene.height - height - Kirigami.Units.largeSpacing
                width: Math.min(shelfWidth, scene.width * (dock.vertical ? 0.4 : 0.7))
                readonly property real shelfWidth: {
                    let sum = 0
                    for (const child of children) sum += child.visible ? child.width + spacing : 0
                    return sum
                }
                spacing: Kirigami.Units.smallSpacing
                Accessible.role: Accessible.Grouping
                Accessible.name: i18nc("@label group of hidden badges", "Hidden")

                Repeater {
                    model: page.parts

                    QQC2.AbstractButton {
                        id: chip

                        required property var modelData
                        /// For SettingsPage.highlightSetting().
                        readonly property string settingName: modelData.name

                        objectName: "hiddenDecoration"
                        visible: !Decorations.at(modelData.kind).shown && handles.dragged !== modelData.kind
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        activeFocusOnTab: true
                        horizontalPadding: Kirigami.Units.largeSpacing
                        verticalPadding: Kirigami.Units.smallSpacing
                        text: modelData.name
                        Accessible.name: i18nc("@action:button %1 is a kind of badge", "Show %1", text)
                        QQC2.ToolTip.text: i18n("Hidden. Click to bring it back.")
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        onClicked: {
                            Decorations.at(modelData.kind).shown = true
                            page.selected = modelData.kind
                        }
                        Keys.onReturnPressed: clicked()
                        Keys.onEnterPressed: clicked()
                        background: Rectangle {
                            radius: height / 2
                            color: Qt.alpha(Kirigami.Theme.backgroundColor, chip.hovered || chip.down ? 0.95 : 0.75)
                            border.width: chip.visualFocus ? 2 : 1
                            border.color: chip.visualFocus ? Kirigami.Theme.focusColor : Qt.alpha(Kirigami.Theme.textColor, 0.15)
                        }
                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing

                            Kirigami.Icon {
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                source: chip.modelData.icon
                                color: Kirigami.Theme.textColor
                            }
                            QQC2.Label {
                                text: chip.text
                                color: Kirigami.Theme.textColor
                                Accessible.ignored: true
                            }
                            Kirigami.Icon {
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                source: "list-add-symbolic"
                                color: Kirigami.Theme.textColor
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
        title: i18nc("@title:group presets for the badges, noun", "Looks")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18nc("@title:group presets for the badges, noun", "Looks")

            LookCard { look: standardLook; text: i18nc("@option:radio look of the badges", "Krema"); description: i18n("Dots and round badges") }
            LookCard { look: countingLook; text: i18nc("@option:radio look of the badges", "Numbers"); description: i18n("Counts and percentages") }
            LookCard { look: calmLook; text: i18nc("@option:radio look of the badges", "Calm"); description: i18n("Small marks, no counts") }
            LookCard { look: largeLook; text: i18nc("@option:radio look of the badges", "Large"); description: i18n("Easy to read from afar") }
        }
    }

    DecorationControls {
        part: page.parts.find(part => part.kind === page.selected)
        iconSource: page.sampleIcon
        iconFallback: page.sampleIconFallback
    }

    SettingsGroup {
        title: i18nc("@title:group animation when an app needs attention", "Attention")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Attention animation")
            // All seven fit on one line of the default window.
            minimumCardWidth: Kirigami.Units.gridUnit * 5

            // animationType follows the AttentionAnimation kcfg enum (0..6).
            AttentionCard { animationType: 0; text: i18nc("@option:radio attention animation, noun", "None") }
            AttentionCard { animationType: 1; text: i18nc("@option:radio attention animation, noun", "Bounce") }
            AttentionCard { animationType: 2; text: i18nc("@option:radio attention animation, noun", "Wiggle") }
            AttentionCard { animationType: 3; text: i18nc("@option:radio attention animation, noun", "Pulse") }
            AttentionCard { animationType: 4; text: i18nc("@option:radio attention animation, noun", "Glow") }
            AttentionCard {
                animationType: 5
                text: i18nc("@option:radio attention animation, noun", "Dot color")
                available: Decorations.windows.shown
                unavailableReason: i18n("Open windows are hidden")
            }
            AttentionCard { animationType: 6; text: i18nc("@option:radio attention animation, noun", "Blink") }
        }

        Kirigami.InlineMessage {
            objectName: "attentionUnseen"
            Layout.fillWidth: true
            visible: page.attentionUnseen
            type: Kirigami.MessageType.Warning
            text: i18n("An app that calls does not stand out: Dot color blinks the open windows, and they are hidden.")
            actions: Kirigami.Action {
                text: i18nc("@action:button", "Show Open Windows")
                icon.name: "view-visible-symbolic"
                onTriggered: Decorations.windows.shown = true
            }
        }

        Timeline {
            id: durationTimeline
            Layout.fillWidth: true
            playable: Kirigami.Units.longDuration > 0
            visible: page.attentionType > 0
            settingName: i18n("Attention duration")
            exactKey: "attentionAnimationDuration"
            startLabel: i18nc("@label moment on a timeline: an app needs attention", "App calls")
            startIcon: "notifications-symbolic"
            endLabel: i18nc("@title:group moment when the attention animation ends", "Dock calms down")
            value: DockSettings.attentionAnimationDuration
            from: 0
            to: 60
            stepSize: 1
            infiniteAtZero: true
            millisecondsPerUnit: 1000
            suffix: i18nc("@label unit, seconds", "s")
            words: value => lastingWords(value)
            onMoved: value => DockSettings.attentionAnimationDuration = value
        }
    }
}
