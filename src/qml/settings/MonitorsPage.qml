// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

SettingsPage {
    id: page

    title: i18n("Displays & Desktops")
    subtitle: i18n("Choose where the dock lives")
    // A single display leaves little to choose on the stage.
    stageHeight: Kirigami.Units.gridUnit * (singleDisplay ? 13 : 20)
    settingKeys: ["MonitorMode", "SelectedOutputs", "FollowActiveTrigger", "ScreenTransition", "VirtualDesktopMode", "OtherDesktopOpacity"]
    hint: {
        // The stage's own message takes the place of the hint; a single
        // display has its own caption and nothing to choose between.
        if (choiceMissing || refusing || singleDisplay) {
            return ""
        }
        if (!following) {
            return i18n("Click a display to show or hide the dock there")
        }
        return pointerLeads ? i18n("Move over a display and the dock follows") : i18n("Click a display and the dock follows")
    }

    exactValues: [
        {
            key: "otherDesktopOpacity",
            label: i18n("Other desktop opacity"),
            from: 0.1,
            to: 0.9,
            step: 0.05,
            decimals: 0,
            scale: 100,
            suffix: i18nc("@label percent sign after a number", "%"),
            enabled: DockSettings.virtualDesktopMode === 1,
            disabledReason: i18n("Applies to Dim other desktops")
        }
    ]

    // MonitorMode: 0 Primary, 1 All, 2 Follow active, 3 Selected outputs.
    readonly property bool following: DockSettings.monitorMode === 2
    // FollowActiveTrigger: 0 Mouse, 1 Focus, 2 Composite.
    readonly property bool pointerLeads: DockSettings.followActiveTrigger !== 1

    // Connected outputs, left to right as on the desk.
    readonly property var displays: {
        const screens = Application.screens
        const result = []
        for (const output of SettingsWindow.availableScreens) {
            if (!output.available) {
                continue
            }
            const display = {
                name: output.name,
                label: output.label,
                primary: output.primary,
                x: 0,
                y: 0,
                width: SettingsWindow.screenSize.width,
                height: SettingsWindow.screenSize.height
            }
            for (let i = 0; i < screens.length; ++i) {
                const screen = screens[i]
                if (screen.name === output.name && screen.width > 0 && screen.height > 0) {
                    display.x = screen.virtualX
                    display.y = screen.virtualY
                    display.width = screen.width
                    display.height = screen.height
                    break
                }
            }
            result.push(display)
        }
        return result.sort((a, b) => a.x - b.x || a.y - b.y)
    }
    readonly property bool singleDisplay: displays.length < 2
    // Stands in for a delegate whose output was just unplugged.
    readonly property var noDisplay: ({ name: "", label: "", primary: false, x: 0, y: 0, width: 16, height: 9 })

    readonly property string primaryName: (displays.find(display => display.primary) ?? displays[0] ?? noDisplay).name
    readonly property var disconnectedOutputs: SettingsWindow.availableScreens
        .filter(output => !output.available && DockSettings.selectedOutputs.indexOf(output.name) !== -1)
        .map(output => output.name)
    readonly property bool selectionConnected: displays.some(display => DockSettings.selectedOutputs.indexOf(display.name) !== -1)
    // The primary display hosts a temporary dock until one is chosen.
    readonly property bool choiceMissing: DockSettings.monitorMode === 3 && SettingsWindow.hasSelectedMonitorFallback

    // The user just tried to take the dock off the last display showing it.
    property bool refusing: false
    readonly property string refusalText: i18n("The dock needs at least one display")
    Timer {
        id: refusalTimer
        interval: Kirigami.Units.humanMoment * 2
        onTriggered: page.refusing = false
    }

    // Where the demonstrated dock was last called to in follow mode.
    property string calledTo
    readonly property string followedName: displays.some(display => display.name === calledTo) ? calledTo : primaryName

    // Badges would only be noise at this size.
    readonly property var quietApps: SettingsWindow.previewApps.map(app => Object.assign({}, app, { badge: 0 }))
    // Tiles prefer colourful icons: a dimmed dark one vanishes on a dark dock.
    readonly property var sampleApps: {
        const dark = /konsole|terminal|systemsettings|preferences-system/i
        return quietApps.filter(app => !dark.test(app.icon)).concat(quietApps.filter(app => dark.test(app.icon)))
    }

    readonly property bool sideDock: DockSettings.edge === 2 || DockSettings.edge === 3
    /// Tile corner away from the dock.
    readonly property int tileBadgeCorner: DockSettings.edge === 0 ? Qt.BottomLeftCorner
        : DockSettings.edge === 2 ? Qt.TopRightCorner
        : Qt.TopLeftCorner
    // The tiles' dock has a fixed shape, so that extreme sizes and spacings
    // do not hide what a tile explains.
    readonly property real sampleIconSize: 48
    readonly property real sampleSpacing: 4
    readonly property real sampleMargin: 8
    readonly property real sampleThickness: sampleIconSize + 2 * Kirigami.Units.largeSpacing

    readonly property bool motionAllowed: windowActive && Kirigami.Units.longDuration > 0
    readonly property color bezelColor: Kirigami.ColorUtils.linearInterpolation(
        Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.2)
    readonly property color clearColor: Qt.alpha(Kirigami.Theme.backgroundColor, 0)

    function isChosen(name: string): bool {
        switch (DockSettings.monitorMode) {
        case 0:
            return name === primaryName
        case 1:
            return true
        case 2:
            return name === followedName
        default:
            return DockSettings.selectedOutputs.indexOf(name) !== -1
        }
    }

    function chooseMode(mode: int) {
        refusing = false
        if (mode === 3 && DockSettings.monitorMode !== 3 && !selectionConnected) {
            // Start from the displays showing the dock now, so nothing moves.
            DockSettings.selectedOutputs = displays.map(display => display.name)
                .filter(output => isChosen(output))
                .concat(disconnectedOutputs)
        }
        DockSettings.monitorMode = mode
    }

    /// False when the dock would be left without a connected display.
    function activateDisplay(name: string): bool {
        if (following) {
            calledTo = name
            return true
        }
        if (isChosen(name) && !displays.some(display => display.name !== name && isChosen(display.name))) {
            refusing = true
            refusalTimer.restart()
            return false
        }
        refusing = false
        const saved = DockSettings.selectedOutputs
        let selected
        if (DockSettings.monitorMode === 3) {
            selected = saved.filter(output => output !== name)
        } else {
            // Unplugged outputs the user picked earlier stay remembered.
            selected = displays.map(display => display.name)
                .filter(output => output !== name && isChosen(output))
                .concat(disconnectedOutputs)
        }
        if (!isChosen(name)) {
            selected.push(name)
        }
        // The names first, so the mode never applies to an outdated selection.
        DockSettings.selectedOutputs = selected
        DockSettings.monitorMode = 3
        return true
    }

    function forgetOutput(name: string) {
        DockSettings.selectedOutputs = DockSettings.selectedOutputs.filter(output => output !== name)
    }

    // Check box behaviour without a look of its own. Not an AbstractButton:
    // that writes its own checked state over Accessible.checked.
    component CheckArea: QQC2.Control {
        id: area

        property string outputName
        property bool checked: false
        signal activated()

        padding: 0
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        background: null

        readonly property alias pressed: clickArea.pressed

        Accessible.role: Accessible.CheckBox
        Accessible.name: outputName
        Accessible.checkable: true
        Accessible.checked: checked
        Accessible.focusable: true
        Accessible.onPressAction: activated()
        Accessible.onToggleAction: activated()

        Keys.onPressed: event => {
            if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (!event.isAutoRepeat) {
                    area.activated()
                }
                event.accepted = true
            }
        }

        MouseArea {
            id: clickArea
            anchors.fill: parent
            z: 1
            cursorShape: Qt.PointingHandCursor
            onPressed: area.forceActiveFocus(Qt.MouseFocusReason)
            onClicked: area.activated()
        }
    }

    component CheckMark: Shape {
        id: mark
        property color color: Kirigami.Theme.highlightedTextColor
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: mark.color
            strokeWidth: Math.max(1.5, mark.width * 0.13)
            fillColor: Qt.alpha(mark.color, 0)
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathPolyline {
                path: [
                    Qt.point(mark.width * 0.28, mark.height * 0.52),
                    Qt.point(mark.width * 0.44, mark.height * 0.68),
                    Qt.point(mark.width * 0.74, mark.height * 0.34)
                ]
            }
        }
    }

    // Filled tick when on, quiet ring when off.
    component TickBadge: Rectangle {
        id: badge
        property bool on: false
        radius: width / 2
        color: on ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
        border.width: on ? 0 : 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.4)
        CheckMark {
            anchors.fill: parent
            visible: badge.on
        }
    }

    component PointerMark: Shape {
        id: pointer
        width: height * 0.7
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Kirigami.Theme.backgroundColor
            strokeWidth: 1.5
            fillColor: Kirigami.Theme.textColor
            joinStyle: ShapePath.RoundJoin
            PathPolyline {
                path: [
                    Qt.point(0, 0),
                    Qt.point(0, pointer.height * 0.85),
                    Qt.point(pointer.height * 0.2, pointer.height * 0.67),
                    Qt.point(pointer.height * 0.34, pointer.height),
                    Qt.point(pointer.height * 0.48, pointer.height * 0.94),
                    Qt.point(pointer.height * 0.35, pointer.height * 0.62),
                    Qt.point(pointer.height * 0.62, pointer.height * 0.6),
                    Qt.point(0, 0)
                ]
            }
        }
    }

    // A thin-bezel display showing the wallpaper and, as far as `presence`
    // says (0 none .. 1 there), the dock.
    component DisplayScreen: Kirigami.ShadowedRectangle {
        id: display

        property real bezel: 2
        property real screenRadius: 0
        property real presence: 0
        /// ScreenTransition: 0 Fade, 1 Slide, 2 Instant.
        property int transitionKind: 1
        property real dockOpacity: 1
        /// Part of the screen edge a miniature dock is enlarged to.
        property real dockShare: 0.5
        property var apps: page.quietApps
        property bool blurred: false
        property bool windowShown: false
        property bool windowFocused: false
        /// Picker tile: the sample dock, on a side edge as a close-up that
        /// fills over half of the screen's width.
        property bool sample: false
        readonly property bool closeUp: sample && page.sideDock

        property real shown: presence
        Behavior on shown {
            enabled: display.transitionKind !== 2
            NumberAnimation {
                duration: Kirigami.Units.longDuration * 2
                easing.type: Easing.OutCubic
            }
        }

        color: page.bezelColor
        radius: screenRadius + bezel
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.18)

        DesktopStage {
            id: screen
            anchors.fill: parent
            anchors.margins: display.bezel
            framed: false
            radius: display.screenRadius
            active: page.windowActive

            Rectangle {
                visible: display.windowShown
                // The stage's children live on a screen that may be cropped.
                // In a close-up it reaches out from under the dock.
                x: Math.round(-screen.desktop.x + screen.width * (!display.closeUp ? 0.26 : dock.edge === 2 ? 0.3 : 0.04))
                y: Math.round(-screen.desktop.y + screen.height * 0.2)
                width: Math.round(screen.width * (display.closeUp ? 0.66 : 0.48))
                height: Math.round(screen.height * 0.46)
                radius: Math.min(Kirigami.Units.cornerRadius, height * 0.12)
                color: Kirigami.Theme.backgroundColor
                opacity: display.windowFocused ? 1 : 0.6
                border.width: display.windowFocused ? 2 : 1
                border.color: display.windowFocused ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.3)

                Kirigami.Icon {
                    anchors.centerIn: parent
                    anchors.horizontalCenterOffset: !display.closeUp ? 0
                        : Math.round(screen.width * (dock.edge === 2 ? 0.17 : -0.17))
                    width: Math.round(Math.min(parent.height * 0.5, screen.width * 0.26))
                    height: width
                    source: page.quietApps[0]?.icon ?? ""
                    fallback: page.quietApps[0]?.fallback ?? "application-x-executable"
                }
            }

            Item {
                id: dockHost
                anchors.fill: parent

                readonly property real away: display.transitionKind === 1 ? 1 - display.shown : 0
                readonly property real distance: (dock.thickness + dock.floatPx + 2) * away

                visible: display.shown > 0.001
                opacity: display.dockOpacity * (display.transitionKind === 0 ? display.shown : 1)
                transform: Translate {
                    x: dock.edge === 2 ? -dockHost.distance : dock.edge === 3 ? dockHost.distance : 0
                    y: dock.edge === 0 ? -dockHost.distance : dock.edge === 1 ? dockHost.distance : 0
                }

                MiniDock {
                    id: dock
                    unit: display.closeUp
                        ? Math.min(0.94 * screen.height / restLengthReal, 0.58 * screen.width / page.sampleThickness)
                        : Math.max(screen.unit, Math.min(screen.unit * 8,
                            display.dockShare * (vertical ? screen.height : screen.width) / restLengthReal))
                    iconSize: display.sample ? page.sampleIconSize : DockSettings.iconSize
                    iconSpacing: display.sample ? page.sampleSpacing : DockSettings.iconSpacing
                    floating: display.sample || DockSettings.floating
                    floatingMargin: display.sample ? page.sampleMargin : DockSettings.floatingMargin
                    maxZoomFactor: 1
                    apps: display.apps
                    backdrop: display.blurred ? screen.backdrop : null
                    active: screen.active
                }
            }
        }
    }

    // Tile picture: a few equal displays. Either `docks` lists which have the
    // dock, or one dock travels between them while the tile is `engaged`.
    component MiniDisplays: Item {
        id: mini

        property int count: 2
        property var docks: []
        property bool ticks: false
        property bool travelling: false
        property bool engaged: false
        property bool showPointer: false
        property bool showFocus: false
        /// At rest, picture the middle of the transition.
        property bool restHalfway: false
        property int transitionKind: 1

        readonly property bool playing: travelling && engaged && page.motionAllowed
        property int host: 1
        readonly property real gap: Kirigami.Units.smallSpacing
        readonly property real bezel: 2
        readonly property real availableWidth: (width - gap * (count + 1)) / count - bezel * 2
        readonly property real availableHeight: height - gap * 2 - bezel * 2
        // Side docks are close-ups, cropped to the whole tile.
        readonly property real screenWidth: Math.max(1, Math.floor(page.sideDock ? availableWidth
            : Math.min(availableWidth, availableHeight * SettingsWindow.screenAspect)))
        readonly property real screenHeight: Math.max(1, Math.round(page.sideDock ? availableHeight
            : screenWidth / SettingsWindow.screenAspect))

        anchors.fill: parent
        Accessible.ignored: true

        onPlayingChanged: if (!playing) host = 1

        SequentialAnimation {
            running: mini.playing
            loops: Animation.Infinite
            ScriptAction { script: mini.host = 0 }
            PauseAnimation { duration: Kirigami.Units.longDuration * 5 }
            ScriptAction { script: mini.host = 1 }
            PauseAnimation { duration: Kirigami.Units.longDuration * 5 }
        }

        Row {
            id: miniRow
            anchors.centerIn: parent
            spacing: mini.gap

            Repeater {
                model: mini.count
                DisplayScreen {
                    id: miniDisplay
                    required property int index

                    width: mini.screenWidth + bezel * 2
                    height: mini.screenHeight + bezel * 2
                    bezel: mini.bezel
                    sample: true
                    dockShare: 0.7
                    apps: page.sampleApps.slice(0, page.sideDock ? 2 : 3)
                    transitionKind: mini.transitionKind
                    presence: {
                        if (!mini.travelling) {
                            return mini.docks.indexOf(index) !== -1 ? 1 : 0
                        }
                        if (mini.restHalfway && !mini.playing) {
                            return 0.5
                        }
                        return index === mini.host ? 1 : 0
                    }
                    windowShown: mini.showFocus
                    windowFocused: index === mini.host

                    // Away from the dock and from the card's own checkmark.
                    TickBadge {
                        readonly property real inset: miniDisplay.bezel + 2
                        visible: mini.ticks
                        on: mini.docks.indexOf(miniDisplay.index) !== -1
                        width: Math.max(10, Math.round(Math.min(mini.screenHeight * 0.34, Kirigami.Units.gridUnit)))
                        height: width
                        x: DockSettings.edge === 3 ? inset : miniDisplay.width - width - inset
                        y: DockSettings.edge === 1 ? inset : miniDisplay.height - height - inset
                    }
                }
            }
        }

        PointerMark {
            visible: mini.showPointer
            height: Math.max(10, Math.round(Math.min(mini.screenHeight * 0.4, Kirigami.Units.gridUnit * 1.4)))
            // Beside a side dock, not on it.
            x: miniRow.x + mini.host * (mini.screenWidth + mini.bezel * 2 + mini.gap)
                + mini.screenWidth * (!page.sideDock ? 0.6 : DockSettings.edge === 2 ? 0.72 : 0.12)
            y: miniRow.y + mini.screenHeight * 0.4
            Behavior on x {
                enabled: page.motionAllowed
                NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
            }
        }
    }

    // Close-up of the dock with apps of this and of another desktop.
    component DesktopTile: DesktopStage {
        id: tile

        property int desktopMode: 0
        // All tiles are framed for the full dock, so the short one reads short.
        readonly property int appCount: page.sideDock ? 3 : 4
        /// Leading apps that run on the current desktop.
        readonly property int ownCount: page.sideDock ? 1 : 2
        readonly property real fullLength: appCount * page.sampleIconSize + (appCount - 1) * page.sampleSpacing
            + 2 * Kirigami.Units.largeSpacing

        anchors.fill: parent
        framed: false
        active: page.windowActive
        unit: Math.max(framingUnit, Math.min(
            (page.sideDock ? 0.96 * height : 0.85 * width) / fullLength,
            (page.sideDock ? 0.5 * width : 0.85 * height) / (page.sampleThickness + page.sampleMargin)))
        Accessible.ignored: true

        MiniDock {
            id: tileDock
            unit: tile.unit
            edge: tile.edge
            iconSize: page.sampleIconSize
            iconSpacing: page.sampleSpacing
            floating: true
            floatingMargin: page.sampleMargin
            maxZoomFactor: 1
            backdrop: tile.backdrop
            active: tile.active
            opacityActive: 1
            opacityInactive: 1
            // Apps of the other desktop use the "minimized" opacity slot; the
            // middle icon is one of them. The picture stays clearly dimmed at
            // any setting: the track below shows the real strength.
            opacityMinimized: Math.min(0.4, DockSettings.otherDesktopOpacity)
            opaqueFocus: false
            apps: page.sampleApps.slice(0, tile.desktopMode === 2 ? tile.ownCount : tile.appCount).map((app, index) => Object.assign({}, app, {
                state: index === 0 ? "active" : index >= tile.ownCount && tile.desktopMode === 1 ? "minimized" : "inactive"
            }))
        }
    }

    component OptionCard: ChoiceCard {
        id: option
        required property int value
        required property int current
        readonly property bool engaged: hovered || visualFocus
        /// Tile height per card width with a side dock, whose length is the
        /// tile's height.
        property real sideDockShape: 0.58
        previewHeight: page.sideDock ? Math.round(width * sideDockShape) : Kirigami.Units.gridUnit * 4
        badgeCorner: page.tileBadgeCorner
        Binding {
            target: option
            property: "checked"
            value: option.current === option.value
        }
    }

    component MonitorModeCard: OptionCard {
        required property string accessibleName
        current: DockSettings.monitorMode
        onChosen: page.chooseMode(value)
        Accessible.name: accessibleName
    }

    component TriggerCard: OptionCard {
        id: triggerCard
        current: DockSettings.followActiveTrigger
        onChosen: DockSettings.followActiveTrigger = value
        MiniDisplays {
            travelling: true
            engaged: triggerCard.engaged
            showPointer: triggerCard.value !== 1
            showFocus: triggerCard.value !== 0
            transitionKind: DockSettings.screenTransition
        }
    }

    component TransitionCard: OptionCard {
        id: transitionCard
        current: DockSettings.screenTransition
        onChosen: DockSettings.screenTransition = value
        MiniDisplays {
            travelling: true
            engaged: transitionCard.engaged
            restHalfway: transitionCard.value !== 2
            transitionKind: transitionCard.value
        }
    }

    component DesktopModeCard: OptionCard {
        id: desktopCard
        current: DockSettings.virtualDesktopMode
        sideDockShape: 0.68
        onChosen: DockSettings.virtualDesktopMode = value
        DesktopTile { desktopMode: desktopCard.value }
    }

    stage: Component {
        Item {
            id: scene

            readonly property int count: page.displays.length
            readonly property real bezel: Math.max(3, Math.round(Kirigami.Units.smallSpacing * 0.9))
            readonly property real gap: Kirigami.Units.gridUnit * 1.25
            readonly property real labelSpace: Math.round(Kirigami.Units.gridUnit * 1.8)
            readonly property real topSpace: Kirigami.Units.gridUnit * (page.singleDisplay ? 0.75 : 1.25)
            // Always reserved for the hint, the single display's caption or
            // the message, which replace each other without moving the displays.
            readonly property real bottomSpace: message.height + 2 * Kirigami.Units.largeSpacing
            readonly property real tallest: page.displays.reduce((height, display) => Math.max(height, display.height), 1)
            // Sum of the displays' widths at a screen height of 1.
            readonly property real shapeSum: page.displays.reduce(
                (sum, display) => sum + relativeHeight(display) * display.width / display.height, 0)
            readonly property real screenHeight: Math.max(1, Math.min(
                height - topSpace - bottomSpace - labelSpace - bezel * 2,
                (width - Kirigami.Units.gridUnit * 3 - gap * (count - 1) - bezel * 2 * count) / Math.max(0.1, shapeSum)))

            // Real relative sizes, but a small screen stays big enough to hit.
            function relativeHeight(display: var): real {
                return Math.max(0.6, display.height / tallest)
            }

            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    GradientStop {
                        position: 0
                        color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.03)
                    }
                    GradientStop {
                        position: 1
                        color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.1)
                    }
                }
            }

            Row {
                id: displayRow

                anchors.horizontalCenter: parent.horizontalCenter
                // Centred in the stage unless that would reach the hint.
                y: Math.round(Math.max(scene.topSpace,
                    Math.min((scene.height - height) / 2, scene.height - scene.bottomSpace - height)))
                spacing: scene.gap

                Repeater {
                    // A count, not the list: a changed list must not recreate
                    // the displays under the pointer and the keyboard focus.
                    model: scene.count

                    Item {
                        id: slot

                        required property int index
                        readonly property var info: page.displays[index] ?? page.noDisplay
                        readonly property bool chosen: page.isChosen(info.name)
                        // With no selected output connected the primary hosts a
                        // temporary dock.
                        readonly property bool temporary: DockSettings.monitorMode === 3 && !page.selectionConnected
                            && info.name === page.primaryName
                        // After a click the result shows plainly until the
                        // pointer has left.
                        property bool answered: false
                        readonly property bool peeking: area.hovered && !answered && !page.following

                        property real shake: 0
                        SequentialAnimation {
                            id: shakeAnimation
                            NumberAnimation { target: slot; property: "shake"; to: -6; duration: Kirigami.Units.shortDuration / 2; easing.type: Easing.OutCubic }
                            NumberAnimation { target: slot; property: "shake"; to: 5; duration: Kirigami.Units.shortDuration; easing.type: Easing.InOutQuad }
                            NumberAnimation { target: slot; property: "shake"; to: -3; duration: Kirigami.Units.shortDuration; easing.type: Easing.InOutQuad }
                            NumberAnimation { target: slot; property: "shake"; to: 0; duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                        }

                        width: monitor.width
                        height: scene.screenHeight + scene.bezel * 2 + scene.labelSpace

                        DisplayScreen {
                            id: monitor

                            readonly property real innerHeight: scene.screenHeight * scene.relativeHeight(slot.info)

                            width: Math.round(innerHeight * slot.info.width / slot.info.height) + bezel * 2
                            height: Math.round(innerHeight) + bezel * 2
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: scene.labelSpace
                            bezel: scene.bezel
                            screenRadius: Kirigami.Units.cornerRadius
                            blurred: true
                            dockShare: 0.55
                            transitionKind: page.following ? DockSettings.screenTransition : 1
                            presence: slot.chosen || slot.temporary ? 1 : slot.peeking ? 0.45 : 0
                            dockOpacity: slot.temporary ? 0.55 : 1
                            windowShown: page.following && DockSettings.followActiveTrigger !== 0
                            windowFocused: slot.chosen
                            border.color: area.hovered ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.18)
                            shadow.size: Kirigami.Units.gridUnit
                            shadow.yOffset: Kirigami.Units.smallSpacing
                            shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4.0), 0.3)
                            transform: Translate { x: slot.shake }
                            scale: area.pressed ? 0.985 : 1
                            Behavior on scale {
                                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                            }
                        }

                        Rectangle {
                            anchors.fill: monitor
                            anchors.margins: -4
                            visible: area.visualFocus
                            transform: Translate { x: slot.shake }
                            radius: monitor.radius + 4
                            color: page.clearColor
                            border.width: 2
                            border.color: Kirigami.Theme.focusColor
                        }

                        Row {
                            id: caption
                            anchors.horizontalCenter: monitor.horizontalCenter
                            anchors.bottom: parent.bottom
                            spacing: Kirigami.Units.smallSpacing

                            TickBadge {
                                id: captionTick
                                visible: !page.following
                                on: slot.chosen
                                width: Math.round(Kirigami.Units.gridUnit * 0.85)
                                height: width
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            QQC2.Label {
                                width: Math.min(implicitWidth, slot.width - (captionTick.visible ? captionTick.width + caption.spacing : 0))
                                text: slot.info.primary && scene.count > 1
                                    ? i18nc("@label output name, marked as the primary display", "%1 · Primary", slot.info.label)
                                    : slot.info.label
                                textFormat: Text.PlainText // the monitor names itself
                                elide: Text.ElideRight
                                color: slot.chosen ? Kirigami.Theme.textColor : page.secondaryTextColor
                                Accessible.ignored: true
                            }
                        }

                        CheckArea {
                            id: area
                            anchors.fill: parent
                            z: 1
                            outputName: slot.info.name
                            checked: slot.chosen
                            Accessible.description: slot.info.primary ? i18n("Primary display") : ""
                            onActivated: {
                                slot.answered = hovered
                                if (!page.activateDisplay(slot.info.name)) {
                                    if (page.motionAllowed) {
                                        shakeAnimation.restart()
                                    }
                                    area.Accessible.announce(page.refusalText)
                                }
                            }
                            onHoveredChanged: {
                                if (!hovered) {
                                    slot.answered = false
                                } else if (page.following && page.pointerLeads) {
                                    page.calledTo = slot.info.name
                                }
                            }
                        }
                    }
                }

            }

            QQC2.Label {
                id: singleCaption
                // Gives its place to the message while that shows.
                visible: scene.count === 1 && opacity > 0
                opacity: 1 - message.opacity
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: message.verticalCenter
                width: Math.min(implicitWidth, scene.width - Kirigami.Units.gridUnit * 2)
                text: i18n("Connect another display to choose between them")
                font: Kirigami.Theme.smallFont
                color: page.secondaryTextColor
                elide: Text.ElideRight
            }

            // Same place and shape as the page's hint.
            Rectangle {
                id: message

                readonly property bool shown: page.choiceMissing || page.refusing
                // Kept while fading out.
                property bool refusal: false
                Binding on refusal {
                    when: message.shown
                    value: !page.choiceMissing
                    restoreMode: Binding.RestoreNone
                }
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Kirigami.Units.largeSpacing
                width: Math.min(messageRow.implicitWidth + Kirigami.Units.largeSpacing * 3, parent.width - Kirigami.Units.gridUnit * 2)
                height: messageLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                radius: height / 2
                color: Kirigami.Theme.backgroundColor
                border.width: 1
                border.color: Kirigami.Theme.neutralTextColor
                opacity: shown ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.longDuration }
                }

                Accessible.role: Accessible.AlertMessage
                Accessible.name: refusal ? page.refusalText
                    : i18n("Choose at least one display. Showing a temporary dock on the primary display.")

                RowLayout {
                    id: messageRow
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - Kirigami.Units.largeSpacing * 2)
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Icon {
                        Layout.preferredWidth: messageLabel.implicitHeight
                        Layout.preferredHeight: messageLabel.implicitHeight
                        source: "data-warning-symbolic"
                        fallback: "dialog-warning"
                    }
                    QQC2.Label {
                        id: messageLabel
                        Layout.fillWidth: true
                        text: message.refusal ? page.refusalText : i18n("Choose at least one display")
                        font: Kirigami.Theme.smallFont
                        color: Kirigami.Theme.textColor
                        elide: Text.ElideRight
                        Accessible.ignored: true
                    }
                }
            }
        }
    }

    // Virtual desktops lead while there is only one display. Two places
    // instead of a layout order, so that Tab follows what is seen.
    Loader {
        Layout.fillWidth: true
        active: page.singleDisplay
        visible: active
        sourceComponent: DesktopsGroup {}
    }

    SettingsGroup {
        title: i18nc("@title:group monitors", "Displays")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Monitor mode")
            columns: 4

            MonitorModeCard {
                value: 0
                text: i18n("Primary display only")
                accessibleName: i18n("Primary monitor only")
                MiniDisplays { docks: [0] }
            }
            MonitorModeCard {
                value: 1
                text: i18n("All displays")
                accessibleName: i18n("All monitors")
                MiniDisplays { docks: [0, 1] }
            }
            MonitorModeCard {
                id: followCard
                value: 2
                text: i18n("Follow active display")
                accessibleName: i18n("Follow active screen")
                MiniDisplays {
                    travelling: true
                    engaged: followCard.engaged
                    showPointer: true
                    transitionKind: DockSettings.screenTransition
                }
            }
            MonitorModeCard {
                value: 3
                text: i18n("Selected displays")
                accessibleName: i18n("Selected monitors")
                MiniDisplays {
                    docks: [1]
                    ticks: true
                }
            }
        }

        SettingRow {
            visible: DockSettings.monitorMode === 3 && page.disconnectedOutputs.length > 0
            text: i18nc("@info monitor", "Not connected")
            description: i18n("The dock returns when they do")

            GridLayout {
                columns: 2
                columnSpacing: Kirigami.Units.smallSpacing
                rowSpacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: page.disconnectedOutputs

                    CheckArea {
                        id: chip
                        required property string modelData

                        outputName: modelData
                        checked: true
                        Accessible.description: i18n("Disconnected. Turn off to remove from the selection.")
                        onActivated: page.forgetOutput(modelData)

                        topPadding: Kirigami.Units.smallSpacing
                        bottomPadding: Kirigami.Units.smallSpacing
                        leftPadding: Kirigami.Units.largeSpacing
                        rightPadding: Kirigami.Units.largeSpacing

                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                        QQC2.ToolTip.text: i18nc("@info:tooltip %1 is an output name", "Remove %1", modelData)

                        background: Rectangle {
                            radius: height / 2
                            color: Qt.alpha(Kirigami.Theme.textColor, chip.hovered ? 0.1 : 0.05)
                            border.width: chip.visualFocus ? 2 : 1
                            border.color: chip.visualFocus ? Kirigami.Theme.focusColor : Qt.alpha(Kirigami.Theme.textColor, 0.12)
                        }

                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing
                            opacity: chip.hovered || chip.visualFocus ? 1 : 0.65

                            QQC2.Label {
                                Layout.maximumWidth: Kirigami.Units.gridUnit * 9
                                text: chip.modelData
                                textFormat: Text.PlainText
                                elide: Text.ElideMiddle
                                color: Kirigami.Theme.textColor
                                Accessible.ignored: true
                            }
                            Kirigami.Icon {
                                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                                source: "window-close-symbolic"
                                fallback: "window-close"
                            }
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        visible: page.following
        title: i18n("What the dock follows")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Follow trigger")
            columns: 3

            TriggerCard {
                value: 0
                text: i18nc("@option:radio what the dock follows", "Mouse position")
                description: i18n("Reach for the dock's edge")
            }
            TriggerCard {
                value: 1
                text: i18nc("@option:radio what the dock follows", "Active window focus")
                description: i18n("Goes where you work")
            }
            TriggerCard {
                value: 2
                text: i18n("Window or pointer")
                Accessible.name: i18n("Composite (focus + mouse)")
                description: i18n("Whichever comes first")
            }
        }
    }

    SettingsGroup {
        visible: page.following
        title: i18n("How it travels")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Screen transition")
            columns: 3

            TransitionCard {
                value: 0
                text: i18nc("@option:radio how the dock moves to another display", "Fade")
            }
            TransitionCard {
                value: 1
                text: i18nc("@option:radio how the dock moves to another display", "Slide")
            }
            TransitionCard {
                value: 2
                text: i18nc("@option:radio how the dock moves to another display", "Instant")
            }
        }
    }

    Loader {
        Layout.fillWidth: true
        active: !page.singleDisplay
        visible: active
        sourceComponent: DesktopsGroup {}
    }

    component DesktopsGroup: SettingsGroup {
        title: i18n("Virtual desktops")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Display mode")
            columns: 3

            DesktopModeCard {
                value: 0
                text: i18nc("@option:radio windows of other desktops", "Show all windows")
            }
            DesktopModeCard {
                value: 1
                text: i18nc("@option:radio windows of other desktops", "Dim other desktops")
            }
            DesktopModeCard {
                value: 2
                text: i18nc("@option:radio windows of other desktops", "Current desktop only")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: DockSettings.virtualDesktopMode === 1
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Other desktops")
                color: Kirigami.Theme.textColor
                elide: Text.ElideRight
                Accessible.ignored: true
            }

            VisualTrack {
                id: opacityTrack
                Layout.fillWidth: true
                settingName: i18n("Other desktop opacity")
                exactKey: "otherDesktopOpacity"
                exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
                value: DockSettings.otherDesktopOpacity
                from: 0.1
                to: 0.9
                stepSize: 0.05
                startLabel: i18nc("@label opacity", "Faint")
                endLabel: i18nc("@label opacity", "Solid")
                onMoved: value => DockSettings.otherDesktopOpacity = value

                track: Component {
                    Item {
                        id: fadeTrack

                        Rectangle {
                            anchors.fill: parent
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: Qt.alpha(Kirigami.Theme.textColor, 0.03) }
                                GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.textColor, 0.35) }
                            }
                        }

                        // An app of another desktop, carried inside the ring
                        // knob (same travel) and as solid as in the dock.
                        Kirigami.Icon {
                            readonly property real position: Math.max(0, Math.min(1,
                                (opacityTrack.value - opacityTrack.from) / (opacityTrack.to - opacityTrack.from)))

                            width: Kirigami.Units.iconSizes.small
                            height: width
                            x: fadeTrack.height / 2 + position * (fadeTrack.width - fadeTrack.height) - width / 2
                            y: (fadeTrack.height - height) / 2
                            source: page.quietApps[2]?.icon ?? ""
                            fallback: page.quietApps[2]?.fallback ?? "application-x-executable"
                            opacity: opacityTrack.value
                        }
                    }
                }
            }
        }
    }
}
