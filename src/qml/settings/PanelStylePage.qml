// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "../panelshape.js" as PanelShape

SettingsPage {
    id: page
    title: i18nc("@title page of settings, noun", "Look")
    subtitle: i18n("Shape the panel and choose what it is made of")
    hint: borderShown ? i18n("Pull the corner to round it, the edge to thicken its border")
        : i18n("Pull the corner to round it")
    settingKeys: [
        "CornerRadius", "GlassCornerRadius", "CornerShape", "GlassCornerShape", "BackgroundStyle", "BackgroundOpacity", "AcrylicBlur", "GlassDiffusion", "UseAccentColor", "UseSystemColor", "TintColor",
        "BorderEnabled", "BorderWidth", "BorderColorSource", "BorderColor",
        "IconOpacityActive", "IconOpacityInactive", "IconOpacityMinimized", "IconScale", "IconNormalization"
    ]
    exactValues: [
        { key: page.cornerKey, value: page.cornerRadius, label: i18n("Corner radius"), from: 0, to: page.maxCornerRadius, step: 1,
          decimals: 0, scale: 1, suffix: i18n("px") },
        { key: "backgroundOpacity", label: i18n("Opacity"), from: 0, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: i18n("%"),
          enabled: page.fillShown, disabledReason: page.noFill },
        { key: "acrylicBlur", label: i18nc("@label strength of the blur, noun", "Blur"), from: 0, to: 30, step: 1, decimals: 0, scale: 1, suffix: i18n("px"),
          enabled: page.acrylicStyle && !page.effectMissing,
          disabledReason: page.acrylicStyle ? i18n("Needs KWin 6.6 or newer") : page.onlyAcrylic },
        { key: "glassDiffusion", label: i18nc("@label how much the glass scatters light", "Diffusion"), from: 0, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: i18n("%"),
          enabled: page.glassStyle && !page.effectMissing,
          disabledReason: page.glassStyle ? i18n("Needs KWin 6.6 or newer") : page.onlyGlass },
        { key: "borderWidth", label: i18n("Border width"), from: 1, to: 6, step: 1, decimals: 0, scale: 1, suffix: i18n("px"),
          enabled: page.borderShown, disabledReason: page.glassStyle ? page.glassRim : i18n("The border is off") },
        { key: "iconOpacityActive", label: i18n("Active window icon opacity"), from: 0.1, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: i18n("%") },
        { key: "iconOpacityInactive", label: i18n("Inactive window and launcher icon opacity"), from: 0.1, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: i18n("%") },
        { key: "iconOpacityMinimized", label: i18n("Minimized window icon opacity"), from: 0.1, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: i18n("%") },
        { key: "iconScale", label: i18n("Icon scale"), from: 0.5, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: i18n("%") }
    ]

    hiddenSettingHints: {
        const style = i18nc("@title:group background of the dock", "Style")
        const border = glassStyle ? { group: style, text: glassRim }
            : { group: i18n("Panel border"), text: i18n("Applies to Outline") }
        const hints = {
            [i18n("Opacity")]: { group: style, text: noFill },
            [i18nc("@label strength of the blur, noun", "Blur")]: { group: style, text: onlyAcrylic },
            [i18nc("@label how much the glass scatters light", "Diffusion")]: { group: style, text: onlyGlass },
            [i18n("Panel border")]: border,
            [i18n("Border width")]: border,
            [i18n("Border color")]: border
        }
        // Tinted shows it under another name.
        if (!fillShown) {
            hints[i18n("Panel color")] = { group: style, text: noFill }
        }
        return hints
    }

    // BackgroundStyleType: 0 Panel Inherit, 1 Transparent, 2 Tinted, 3 Acrylic,
    // 4 Liquid Glass.
    readonly property bool transparentStyle: DockSettings.backgroundStyle === 1
    readonly property bool tintedStyle: DockSettings.backgroundStyle === 2
    readonly property bool acrylicStyle: DockSettings.backgroundStyle === 3
    readonly property bool glassStyle: DockSettings.backgroundStyle === 4
    /// The panel is filled with a colour of a chosen opacity.
    readonly property bool fillShown: !transparentStyle && !glassStyle
    readonly property bool borderShown: DockSettings.borderEnabled && !glassStyle
    // Liquid Glass has corners of its own: until others are chosen they are those
    // of the macOS Dock.
    readonly property string cornerKey: glassStyle ? "glassCornerRadius" : "cornerRadius"
    readonly property real panelThickness: DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing
    readonly property real cornerRadius: PanelShape.panelRadius(DockSettings, DockSettings.backgroundStyle, panelThickness)
    readonly property real maxCornerRadius: PanelShape.maxRadius(panelThickness)
    readonly property string cornerShapeKey: glassStyle ? "glassCornerShape" : "cornerShape"
    // Why a setting does not apply.
    readonly property string noFill: glassStyle ? i18n("Liquid Glass takes its color from what is behind")
        : i18n("Transparent has no background")
    readonly property string glassRim: i18n("Liquid Glass brings its own rim")
    readonly property string onlyAcrylic: i18n("Applies to Acrylic")
    readonly property string onlyGlass: i18n("Applies to Liquid Glass")
    readonly property bool customTint: tintedStyle && !DockSettings.useSystemColor
    // The user chose the system colour, as opposed to never having chosen
    // one. The settings cannot tell the two apart; an accent colour is always
    // a choice. Only without a choice does Tinted switch to its tint.
    property bool systemColorChosen: false
    readonly property bool keepsPanelColor: DockSettings.useAccentColor || systemColorChosen
    readonly property bool untouched: {
        SettingsWindow.revision
        return SettingsWindow.isDefault(settingKeys)
    }
    onUntouchedChanged: {
        if (untouched) {
            systemColorChosen = false
        }
    }
    Component.onCompleted: systemColorChosen = tintedStyle && DockSettings.useSystemColor

    function chooseStyle(style) {
        // Colour first, so the dock never flashes the old one.
        if (style === 2 && !tintedStyle && !keepsPanelColor) {
            DockSettings.useSystemColor = false
        }
        if (style >= 3 && style !== DockSettings.backgroundStyle) {
            effectGrace.restart()
        }
        DockSettings.backgroundStyle = style
    }
    /// The dock has only KWin's blur, which stands in for Acrylic and Liquid Glass.
    readonly property bool effectMissing: DockSettings.backgroundStyle >= 3 && !SettingsWindow.materialDrawn && !effectGrace.running
    // KWin loads the effect only once the style is chosen: the page waits
    // before it says that it is missing, instead of flickering until it has
    // arrived.
    Timer {
        id: effectGrace
        interval: Kirigami.Units.toolTipDelay
    }
    // Opaque panel colour, as computeBackgroundColor() resolves it.
    readonly property color panelColor: customTint ? DockSettings.tintColor
        : DockSettings.useAccentColor ? SettingsWindow.accentPanelColor
        : ownColor
    /// What the style has without a chosen colour.
    readonly property color ownColor: DockSettings.backgroundStyle === 3 ? SettingsWindow.acrylicPanelColor : SettingsWindow.systemPanelColor

    function toHundredths(value) {
        return Math.round(value * 100) / 100
    }

    function cornerWords(radius) {
        return radius < 2 ? i18nc("@label corner shape", "Square")
            : radius < 9 ? i18nc("@label corner shape", "Slightly rounded")
            : radius < 17 ? i18nc("@label corner shape", "Rounded")
            : radius < maxCornerRadius ? i18nc("@label corner shape", "Very round")
            : i18nc("@label corner shape", "Half circle")
    }

    function widthWords(width) {
        return width < 2 ? i18nc("@label border width", "Hairline")
            : width < 3 ? i18nc("@label border width", "Fine")
            : width < 5 ? i18nc("@label border width", "Medium")
            : i18nc("@label border width", "Bold")
    }

    function scaleWords(scale) {
        return scale < 0.65 ? i18nc("@label icon in its cell", "Airy")
            : scale < 0.85 ? i18nc("@label icon in its cell", "Relaxed")
            : scale < 0.98 ? i18nc("@label icon in its cell", "Snug")
            : i18nc("@label icon in its cell", "Fills its place")
    }

    // The user's own app shown in `state`, or a common one.
    function previewApp(state, fallbackApp) {
        const apps = SettingsWindow.previewApps ?? []
        for (let i = 0; i < apps.length; ++i) {
            if (apps[i].state === state) {
                return apps[i]
            }
        }
        return fallbackApp
    }

    // --- Stage: the dock up close, its corner to take hold of ---

    stage: Component {
        Item {
            DesktopStage {
                id: scene

                readonly property real coverUnit: Math.max(width / screenSize.width, height / screenSize.height)
                readonly property real margin: Kirigami.Units.gridUnit * 1.25
                // The page draws its hint over the bottom of the stage.
                readonly property real freeHeight: height - page.hintInset
                readonly property real dockThickness: dock.iconSize + 2 * Kirigami.Units.largeSpacing
                // With the roundest ends, so that pulling the corner does not
                // change the scale.
                readonly property real dockLength: dock.restLengthReal
                    + 2 * (PanelShape.endPadding(page.maxCornerRadius, Kirigami.Units.largeSpacing) - dock.endPadding)

                anchors.fill: parent
                elevated: false
                radius: 0
                active: page.windowActive
                // A vertical dock is a close-up of its upper end that runs
                // out of the stage, which is too low to show it whole.
                unit: Math.max(coverUnit, dock.vertical
                    ? Math.min(4, 0.55 * freeHeight / dockThickness, 0.3 * width / dockThickness)
                    : Math.min(4, (width - 2 * margin) / dockLength,
                        (freeHeight - 2 * margin) / dockThickness))

                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Dock preview")

                MiniDock {
                    id: dock
                    materialDrawn: !page.effectMissing
                    unit: scene.unit
                    edge: scene.edge
                    backdrop: scene.backdrop
                    active: scene.active
                    // Off its edge: the panel itself is the subject here. A
                    // vertical dock keeps to its side, clear of the hint.
                    x: {
                        const inset = Math.max(scene.margin, 0.24 * scene.width - width / 2)
                        return (!vertical ? (scene.width - width) / 2
                            : edge === 2 ? inset : scene.width - width - inset) - scene.desktop.x
                    }
                    y: (vertical ? scene.margin : (scene.freeHeight - height) / 2) - scene.desktop.y
                    // The icon opacities are set on this page.
                    opaqueFocus: false
                    // A badge would lie under the corner handle.
                    badges: false
                    // Hover zoom grows the panel, which would carry the
                    // corner away from the pointer reaching for it.
                    maxZoomFactor: 1.0
                }
            }
            // The panel corner away from the screen edge.
            Item {
                id: corner

                // Outward direction of the corner.
                readonly property int outX: dock.edge === 3 ? -1 : 1
                readonly property int outY: dock.edge === 0 ? 1 : -1
                readonly property real panelX: scene.desktop.x + dock.x + dock.panelItem.x
                readonly property real panelY: scene.desktop.y + dock.y + dock.panelItem.y
                readonly property real tipX: panelX + (outX > 0 ? dock.panelItem.width : 0)
                readonly property real tipY: panelY + (outY > 0 ? dock.panelItem.height : 0)
                // Drawn radius; the panel is never rounder than a pill.
                readonly property real arc: Math.min(dock.thickness / 2, dock.cornerRadius * dock.unit)
                // Insets, per axis, from the sharp corner: the arc's middle
                // and the handle. The handle runs linearly from a small rest
                // inset to the circle's centre at the full radius, so it
                // stays exactly under the pointer.
                readonly property real arcInset: arc * (1 - Math.SQRT1_2)
                readonly property real restInset: Kirigami.Units.gridUnit * 0.6
                readonly property real fullArc: dock.smoothCorners ? PanelShape.circleRadius(page.maxCornerRadius) : page.maxCornerRadius
                readonly property real insetPerUnit: (fullArc * dock.unit - restInset) / page.maxCornerRadius
                readonly property real handleInset: restInset + page.cornerRadius * insetPerUnit
                // Very round ends make a centered dock longer. The handle does
                // not go along.
                readonly property real endGrowth: dock.vertical ? 0 : (dock.endPadding - Kirigami.Units.largeSpacing) * dock.unit
                readonly property real handleX: tipX - outX * (handleInset + endGrowth)

                anchors.fill: parent

                // Transparent has no panel to see. Only while the corner is
                // held or pointed at, show the outline it rounds: at rest the
                // stage looks like the dock.
                Rectangle {
                    x: corner.panelX
                    y: corner.panelY
                    width: dock.panelItem.width
                    height: dock.panelItem.height
                    visible: page.transparentStyle && !DockSettings.borderEnabled && cornerHandle.active
                    radius: corner.arc
                    color: "transparent"
                    border.width: 1
                    border.color: Kirigami.Theme.highlightColor
                }

                // Radius from the handle to the arc.
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer

                    ShapePath {
                        strokeColor: Kirigami.Theme.highlightColor
                        strokeWidth: 1.5
                        fillColor: "transparent"
                        startX: corner.handleX
                        startY: corner.tipY - corner.outY * corner.handleInset

                        PathLine {
                            x: corner.tipX - corner.outX * corner.arcInset
                            y: corner.tipY - corner.outY * corner.arcInset
                        }
                    }
                }

                // The rounded corner itself.
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    opacity: cornerHandle.active && corner.arc >= 1 ? 1 : 0
                    visible: opacity > 0

                    ShapePath {
                        strokeColor: Kirigami.Theme.highlightColor
                        strokeWidth: 3
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap

                        PathAngleArc {
                            centerX: corner.tipX - corner.outX * corner.arc
                            centerY: corner.tipY - corner.outY * corner.arc
                            radiusX: corner.arc
                            radiusY: corner.arc
                            // Clockwise from three o'clock.
                            startAngle: corner.outY > 0 ? 0 : corner.outX > 0 ? 270 : 180
                            sweepAngle: 90
                        }
                    }

                    Behavior on opacity {
                        NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                    }
                }

                StageHandle {
                    id: cornerHandle
                    settingName: i18n("Corner radius")
                    exactKey: page.cornerKey
                    kind: StageHandle.Dot
                    value: page.cornerRadius
                    storedValue: DockSettings[page.cornerKey]
                    minimumValue: 0
                    maximumValue: page.maxCornerRadius
                    stepSize: 1
                    valueText: page.cornerWords(value)
                    suffix: i18n("px")
                    centerX: corner.handleX
                    centerY: corner.tipY - corner.outY * corner.handleInset
                    axis: Qt.vector2d(-corner.outX, -corner.outY)
                    // Diagonal travel of the handle per radius unit.
                    pixelsPerUnit: corner.insetPerUnit * Math.SQRT2
                    bubbleBelow: DockSettings.edge === 0
                    onMoved: (value) => DockSettings[page.cornerKey] = Math.round(value)
                }
            }
            // The border on the panel's inner edge: pull it into the panel.
            Item {
                id: edge

                // Inward direction across that edge.
                readonly property vector2d inward: dock.edge === 0 ? Qt.vector2d(0, -1)
                    : dock.edge === 1 ? Qt.vector2d(0, 1)
                    : dock.edge === 2 ? Qt.vector2d(-1, 0) : Qt.vector2d(1, 0)
                // Between two icons: in the middle of a horizontal dock, at
                // the visible end of a vertical one, past the farthest place
                // of the corner handle.
                readonly property int gapIndex: dock.vertical ? 1 : Math.floor(dock.count / 2)
                readonly property real gapCenter: dock.restStart + gapIndex * dock.pitch - dock.gapPx / 2
                readonly property real along: dock.vertical
                    ? Math.max(gapCenter, 24 * dock.unit + cornerHandle.height) : gapCenter
                readonly property real edgeX: corner.panelX + (!dock.vertical ? along : dock.edge === 2 ? dock.thickness : 0)
                readonly property real edgeY: corner.panelY + (dock.vertical ? along : dock.edge === 0 ? dock.thickness : 0)
                // A long dock is drawn small; its border would move by less
                // than a pixel per step.
                readonly property real travelPerUnit: Math.max(dock.unit, Kirigami.Units.gridUnit / 3)
                readonly property real handleInset: DockSettings.borderWidth * travelPerUnit

                anchors.fill: parent
                visible: page.borderShown

                // From the edge to the handle.
                Rectangle {
                    x: Math.min(edge.edgeX, widthHandle.centerX) - (dock.vertical ? 0 : width / 2)
                    y: Math.min(edge.edgeY, widthHandle.centerY) - (dock.vertical ? height / 2 : 0)
                    width: dock.vertical ? edge.handleInset : 1.5
                    height: dock.vertical ? 1.5 : edge.handleInset
                    color: Kirigami.Theme.highlightColor
                }

                StageHandle {
                    id: widthHandle
                    settingName: i18n("Border width")
                    exactKey: "borderWidth"
                    kind: dock.vertical ? StageHandle.HorizontalGrip : StageHandle.VerticalGrip
                    value: DockSettings.borderWidth
                    minimumValue: 1
                    maximumValue: 6
                    stepSize: 1
                    valueText: page.widthWords(value)
                    suffix: i18n("px")
                    centerX: edge.edgeX + edge.inward.x * edge.handleInset
                    centerY: edge.edgeY + edge.inward.y * edge.handleInset
                    axis: edge.inward
                    pixelsPerUnit: edge.travelPerUnit
                    bubbleBelow: DockSettings.edge === 0
                    onMoved: (value) => DockSettings.borderWidth = Math.round(value)
                }
            }
        }
    }

    // Wallpaper swatch: the desktop around the dock's edge, without chrome.
    component WallpaperCrop: DesktopStage {
        property real closeness: 1.0

        elevated: false
        radius: 0
        active: page.windowActive
        unit: closeness * Math.max(width / screenSize.width, height / screenSize.height)
        Accessible.ignored: true
    }

    // A whole small dock over a page of text on the wallpaper: the lines stay
    // sharp behind clear materials and melt behind frosted ones. The same
    // framing for every style, in the colour and opacity it will really have.
    component StyleCard: ChoiceCard {
        id: styleCard

        required property int styleIndex
        // Kept off the extremes, where every material looks alike.
        readonly property real sampleOpacity: Math.max(0.35, Math.min(0.75, DockSettings.backgroundOpacity))

        /// Oldest KWin with the style, such as "6.6".
        property string minimumKWin
        readonly property string unmetKWin: {
            SettingsWindow.kwinVersion
            return minimumKWin.length > 0 ? SettingsWindow.unmetKWin(minimumKWin) : ""
        }

        available: SettingsWindow.isStyleAvailable(styleIndex) && unmetKWin.length === 0
        unavailableReason: unmetKWin || i18n("Unavailable: not supported in this session")
        previewHeight: Kirigami.Units.gridUnit * (tileDock.vertical ? 7.5 : 5)
        onChosen: page.chooseStyle(styleIndex)

        Binding {
            target: styleCard
            property: "checked"
            value: DockSettings.backgroundStyle === styleCard.styleIndex
        }

        Item {
            id: tile
            anchors.fill: parent

            // One item, so that the dock blurs the text with the wallpaper.
            Item {
                id: tileGround
                anchors.fill: parent

                WallpaperCrop {
                    anchors.fill: parent
                    closeness: 1.5
                }

                Rectangle {
                    id: sheet

                    readonly property real linePitch: Math.max(5, Math.round(Kirigami.Units.gridUnit * 0.4))

                    x: Math.round(parent.width * 0.42)
                    width: Math.round(parent.width * 0.44)
                    height: parent.height
                    // Unlike the panel in light and dark, so that it shows
                    // through.
                    color: Kirigami.Theme.highlightColor

                    Repeater {
                        model: Math.max(0, Math.floor(sheet.height / sheet.linePitch))

                        Rectangle {
                            required property int index

                            x: sheet.linePitch
                            y: Math.round((index + 0.5) * sheet.linePitch)
                            width: Math.max(0, sheet.width - 2 * x) * [1.0, 0.82, 0.94, 0.55][index % 4]
                            height: 2
                            color: Qt.alpha(Kirigami.Theme.highlightedTextColor, 0.85)
                        }
                    }
                }
            }
            MiniDock {
                id: tileDock
                materialDrawn: !page.effectMissing

                // Clears the checkmark in the tile's corner.
                readonly property real margin: Kirigami.Units.gridUnit * 1.1

                x: (tile.width - width) / 2
                y: (tile.height - height) / 2
                unit: Math.max(0.1, Math.min(
                    ((vertical ? tile.height : tile.width) - 2 * margin) / restLengthReal,
                    ((vertical ? tile.width : tile.height) - 2 * margin) / (iconSize + 2 * Kirigami.Units.largeSpacing)))
                apps: {
                    const own = SettingsWindow.previewApps
                    return (own && own.length > 0 ? own : fallbackApps).slice(0, 3)
                }
                iconSize: 48
                iconSpacing: 8
                maxZoomFactor: 1.0
                floating: false
                badges: false
                opacityActive: 1.0
                opacityInactive: 1.0
                opacityMinimized: 1.0
                backdrop: tileGround
                active: page.windowActive
                backgroundStyle: styleCard.styleIndex
                backgroundOpacity: styleCard.sampleOpacity
                // What chooseStyle() will leave Tinted with.
                useSystemColor: page.tintedStyle ? DockSettings.useSystemColor
                    : page.keepsPanelColor && DockSettings.useSystemColor
            }
        }
    }

    // Ground of a track's scale. Neutral: the wallpaper's colours would read
    // as part of the scale.
    component Checkers: Canvas {
        property real inkStrength: 0.18
        readonly property color ground: Kirigami.Theme.backgroundColor
        readonly property color ink: Qt.alpha(Kirigami.Theme.textColor, inkStrength)

        onGroundChanged: requestPaint()
        onInkChanged: requestPaint()
        onPaint: {
            const context = getContext("2d")
            const cell = Math.max(1, height / 4)
            context.reset()
            context.fillStyle = ground
            context.fillRect(0, 0, width, height)
            context.fillStyle = ink
            for (let row = 0; row < 4; ++row) {
                for (let x = (row % 2) * cell; x < width; x += 2 * cell) {
                    context.fillRect(x, row * cell, cell, cell)
                }
            }
        }
    }

    // How much a material blurs what is behind it.
    component BlurControl: ColumnLayout {
        id: blurControl

        property alias settingName: blurTrack.settingName
        property alias exactKey: blurTrack.exactKey
        property alias exactText: blurTrack.exactText
        property alias suffix: blurTrack.suffix
        property alias to: blurTrack.to
        property alias stepSize: blurTrack.stepSize
        property alias value: blurTrack.value
        signal moved(real value)

        Layout.fillWidth: true
        enabled: !page.effectMissing
        spacing: Kirigami.Units.smallSpacing

        QQC2.Label {
            Layout.fillWidth: true
            text: blurControl.settingName
            color: Kirigami.Theme.textColor
            elide: Text.ElideRight
            Accessible.ignored: true
        }
        VisualTrack {
            id: blurTrack
            Layout.fillWidth: true
            startLabel: i18nc("@label blur of the panel", "Clear")
            endLabel: i18nc("@label blur of the panel", "Frosted")
            onMoved: (value) => blurControl.moved(value)

            // One pattern, sharp at one end and melted at the other.
            track: Component {
                Item {
                    // Reaches past the track, so that the blur does not
                    // fade out at its edges.
                    Item {
                        anchors.fill: parent
                        anchors.margins: -parent.height / 2

                        Checkers {
                            id: sharpScale
                            anchors.fill: parent
                            inkStrength: 0.35
                        }
                        Rectangle {
                            id: frostShare
                            anchors.fill: parent
                            visible: false
                            layer.enabled: true
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: Qt.alpha(Kirigami.Theme.textColor, 0) }
                                GradientStop { position: 1.0; color: Kirigami.Theme.textColor }
                            }
                        }
                        MultiEffect {
                            anchors.fill: parent
                            source: sharpScale
                            autoPaddingEnabled: false
                            blurEnabled: true
                            blur: 1.0
                            blurMax: 32
                            maskEnabled: true
                            maskSource: frostShare
                            maskThresholdMin: 0.5
                            maskSpreadAtMin: 1.0
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: i18nc("@title:group background of the dock", "Material")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18nc("@title:group background of the dock", "Style")
            columns: 5

            StyleCard {
                styleIndex: 0
                text: i18nc("@option:radio material of the dock", "Match Plasma")
                description: i18n("Smooth blur, no grain")
            }
            StyleCard {
                styleIndex: 1
                text: i18nc("@option:radio material of the dock", "Transparent")
                description: DockSettings.borderEnabled ? i18n("Icons and border") : i18n("Only the icons")
            }
            StyleCard {
                styleIndex: 2
                text: i18nc("@option:radio material of the dock", "Tinted")
                description: i18n("Colored glass without blur")
            }
            StyleCard {
                styleIndex: 3
                text: i18nc("@option:radio material of the dock", "Acrylic")
                description: i18n("Frosted blur, fine grain")
            }
            StyleCard {
                styleIndex: 4
                text: i18n("Liquid Glass")
                minimumKWin: "6.6"
                description: i18n("Bends what is behind")
            }
        }

        Kirigami.InlineMessage {
            objectName: "glassNotRefracting"
            Layout.fillWidth: true
            visible: page.effectMissing
            type: Kirigami.MessageType.Information
            text: page.glassStyle ? i18n("Bending and diffusion need KWin 6.6 or newer with OpenGL compositing.")
                : i18n("Acrylic has the blur of KWin here. Its own needs KWin 6.6 or newer with OpenGL compositing.")
        }

        BlurControl {
            visible: page.glassStyle
            settingName: i18nc("@label how much the glass scatters light", "Diffusion")
            exactKey: "glassDiffusion"
            to: 1
            stepSize: 0.01
            value: DockSettings.glassDiffusion
            exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
            onMoved: (value) => DockSettings.glassDiffusion = page.toHundredths(value)
        }

        BlurControl {
            visible: page.acrylicStyle
            settingName: i18nc("@label strength of the blur, noun", "Blur")
            exactKey: "acrylicBlur"
            to: 30
            stepSize: 1
            value: DockSettings.acrylicBlur
            suffix: i18n("px")
            onMoved: (value) => DockSettings.acrylicBlur = Math.round(value)
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: page.fillShown
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Opacity")
                color: Kirigami.Theme.textColor
                elide: Text.ElideRight
                Accessible.ignored: true
            }
            VisualTrack {
                Layout.fillWidth: true
                settingName: i18n("Opacity")
                exactKey: "backgroundOpacity"
                from: 0
                to: 1
                stepSize: 0.01
                value: DockSettings.backgroundOpacity
                exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
                startLabel: i18nc("@label panel opacity", "Clear")
                endLabel: i18nc("@label panel opacity", "Solid")
                onMoved: (value) => DockSettings.backgroundOpacity = page.toHundredths(value)

                track: Component {
                    Item {
                        Checkers {
                            anchors.fill: parent
                        }
                        Rectangle {
                            anchors.fill: parent
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0.0; color: Qt.alpha(page.panelColor, 0) }
                                GradientStop { position: 1.0; color: page.panelColor }
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: page.fillShown
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Panel color")
                color: Kirigami.Theme.textColor
                elide: Text.ElideRight
                Accessible.ignored: true
            }
            SwatchRow {
                settingName: page.tintedStyle ? i18n("Tint color") : i18n("Panel color")
                dialogTitle: i18n("Choose tint color")
                // Only Tinted takes a colour of its own.
                colors: page.tintedStyle
                    ? [
                        { color: "#1e3a5f", name: i18nc("@item color", "Navy") },
                        { color: "#3f6b45", name: i18nc("@item color", "Forest green") },
                        { color: "#8a5a2b", name: i18nc("@item color", "Brown") },
                        { color: "#8c2f39", name: i18nc("@item color", "Burgundy") },
                        { color: "#5b3a78", name: i18nc("@item color", "Plum") },
                        { color: "#30343b", name: i18nc("@item color", "Graphite") }
                    ]
                    : []
                current: DockSettings.tintColor
                options: [
                    { id: "system", text: i18nc("@option:radio panel color", "System"), color: page.ownColor },
                    { id: "accent", text: i18nc("@option:radio panel color", "Accent"), color: SettingsWindow.accentPanelColor }
                ]
                currentOption: page.customTint ? "" : DockSettings.useAccentColor ? "accent" : "system"
                onOptionPicked: (id) => {
                    DockSettings.useAccentColor = id === "accent"
                    // Also for the other styles, so that Tinted follows the
                    // latest choice instead of an earlier tint.
                    DockSettings.useSystemColor = true
                    page.systemColorChosen = id === "system"
                }
                onPicked: (color) => {
                    // Colour first, so the dock never flashes the old tint.
                    page.systemColorChosen = false
                    DockSettings.tintColor = color.toString()
                    DockSettings.useSystemColor = false
                }
            }
        }
    }

    // --- Border ---

    // The panel's corner up close.
    component CornerCloseUp: Item {
        id: closeUp

        property alias dock: closeUpDock

        WallpaperCrop {
            id: closeUpGround
            anchors.fill: parent
            closeness: 1.5
        }
        MiniDock {
            id: closeUpDock
            // The rest of the dock runs out of the tile.
            x: vertical ? (closeUp.width - width) / 2 : Kirigami.Units.gridUnit * 2
            y: edge === 0 ? closeUp.height - height - Kirigami.Units.gridUnit * 1.5 : Kirigami.Units.gridUnit * 1.5
            unit: 1.6
            iconSize: 48
            iconSpacing: 8
            maxZoomFactor: 1.0
            floating: false
            badges: false
            opacityActive: 1.0
            opacityInactive: 1.0
            opacityMinimized: 1.0
            backdrop: closeUpGround
            active: page.windowActive
        }
    }

    component BorderCard: ChoiceCard {
        id: borderCard

        required property bool bordered

        previewHeight: Kirigami.Units.gridUnit * 5.5
        badgeCorner: Qt.TopRightCorner
        onChosen: DockSettings.borderEnabled = bordered

        Binding {
            target: borderCard
            property: "checked"
            value: DockSettings.borderEnabled === borderCard.bordered
        }

        CornerCloseUp {
            anchors.fill: parent
            dock.borderEnabled: borderCard.bordered
        }
    }

    SettingsGroup {
        title: i18nc("@title:group outline of the dock, noun", "Border")
        visible: !page.glassStyle

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Panel border")
            columns: 2

            BorderCard {
                bordered: false
                text: i18nc("@option:radio panel border", "None")
                description: i18n("No line at the edge")
            }
            BorderCard {
                bordered: true
                text: i18nc("@option:radio panel border", "Outline")
                description: i18n("Stands out on any wallpaper")
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: DockSettings.borderEnabled
            spacing: Kirigami.Units.smallSpacing

            QQC2.Label {
                Layout.fillWidth: true
                text: i18n("Border color")
                color: Kirigami.Theme.textColor
                elide: Text.ElideRight
                Accessible.ignored: true
            }
            SwatchRow {
                settingName: i18n("Border color")
                dialogTitle: i18n("Choose border color")
                showAlphaChannel: true
                colors: [
                    { color: "#80ffffff", name: i18nc("@item color", "Frosted white") },
                    { color: "#80000000", name: i18nc("@item color", "Smoke") },
                    { color: "#ffffff", name: i18nc("@item color", "White") },
                    { color: "#d9a441", name: i18nc("@item color", "Gold") },
                    { color: "#e0604c", name: i18nc("@item color", "Coral") },
                    { color: "#2f9e8f", name: i18nc("@item color", "Teal") }
                ]
                current: SettingsWindow.customBorderColor
                options: [
                    { id: "system", text: i18nc("@option:radio border color", "System"), color: SettingsWindow.systemPanelColor },
                    { id: "accent", text: i18nc("@option:radio border color", "Accent"), color: SettingsWindow.accentPanelColor }
                ]
                currentOption: ["system", "accent"][DockSettings.borderColorSource] ?? ""
                onOptionPicked: (id) => DockSettings.borderColorSource = id === "accent" ? 1 : 0
                onPicked: (color) => {
                    // Colour first, so the dock never flashes the old one.
                    DockSettings.borderColor = color.toString()
                    DockSettings.borderColorSource = 2
                }
            }
        }
    }

    // --- Corners ---

    component ShapeCard: ChoiceCard {
        id: shapeCard

        required property int shape

        previewHeight: Kirigami.Units.gridUnit * 5.5
        badgeCorner: Qt.TopRightCorner
        onChosen: DockSettings[page.cornerShapeKey] = shape

        Binding {
            target: shapeCard
            property: "checked"
            value: DockSettings[page.cornerShapeKey] === shapeCard.shape
        }

        CornerCloseUp {
            anchors.fill: parent
            dock.unit: 3
            dock.smoothCorners: shapeCard.shape === 1
            // Both shapes look alike with small corners, and nearly so with the
            // largest ones.
            dock.panelRadius: 28
            // Transparent has nothing else to show corners on.
            dock.borderEnabled: page.borderShown || page.transparentStyle
        }
    }

    SettingsGroup {
        title: i18n("Corners")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Corner shape")
            columns: 2

            ShapeCard {
                shape: 0
                text: i18nc("@option:radio corner shape", "Round")
                description: i18n("Part of a circle")
            }
            ShapeCard {
                shape: 1
                text: i18nc("@option:radio corner shape", "Smooth")
                description: i18n("Eases into the sides, as on macOS")
            }
        }
    }

    // --- Icon presence ---

    // One icon over the wallpaper: slide on the picture or on the rail below
    // to fade it.
    component PresenceIcon: ColumnLayout {
        id: presence

        required property string label
        required property string settingName
        required property string exactKey
        required property real value
        required property var app

        signal moved(real newValue)

        Layout.fillWidth: true
        // Equal columns whatever the label lengths.
        Layout.preferredWidth: 1
        spacing: Kirigami.Units.smallSpacing

        Item {
            id: area

            readonly property real railInset: Kirigami.Units.gridUnit

            Layout.fillWidth: true
            implicitHeight: well.height + Kirigami.Units.gridUnit * 2

            WallpaperCrop {
                id: well
                width: parent.width
                height: Kirigami.Units.gridUnit * 7
                radius: Kirigami.Units.cornerRadius * 2
                closeness: 1.5
            }
            Kirigami.Icon {
                anchors.centerIn: well
                width: Math.min(Kirigami.Units.gridUnit * 5, well.width * 0.8)
                height: width
                source: presence.app.icon
                fallback: presence.app.fallback ?? "application-x-executable"
                opacity: presence.value
            }
            MouseArea {
                id: picture

                property real pressX: 0
                property real pressValue: 0
                property bool sliding: false

                anchors.fill: well
                cursorShape: Qt.SizeHorCursor
                preventStealing: true
                onPressed: mouse => {
                    pressX = mouse.x
                    pressValue = presence.value
                    sliding = true
                    forceActiveFocus(Qt.MouseFocusReason)
                }
                // Moves the knob below exactly as far as the pointer.
                onPositionChanged: mouse => {
                    if (sliding) {
                        presence.moved(Math.max(0.1, Math.min(1.0,
                            pressValue + (mouse.x - pressX) / handle.pixelsPerUnit)))
                    }
                }
                onReleased: {
                    sliding = false
                    handle.forceActiveFocus(Qt.MouseFocusReason)
                }
                onCanceled: sliding = false

                // Escape undoes the slide instead of closing the window.
                Keys.onShortcutOverride: event => {
                    event.accepted = picture.sliding && event.key === Qt.Key_Escape
                }
                Keys.onEscapePressed: event => {
                    event.accepted = picture.sliding
                    if (picture.sliding) {
                        picture.sliding = false
                        presence.moved(picture.pressValue)
                    }
                }
            }
            Rectangle {
                x: area.railInset
                y: handle.centerY - height / 2
                width: parent.width - 2 * area.railInset
                height: 4
                radius: 2
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: Qt.alpha(Kirigami.Theme.textColor, 0.08) }
                    GradientStop { position: 1.0; color: Qt.alpha(Kirigami.Theme.textColor, 0.55) }
                }
            }
            StageHandle {
                id: handle
                settingName: presence.settingName
                exactKey: presence.exactKey
                kind: StageHandle.Dot
                value: presence.value
                minimumValue: 0.1
                maximumValue: 1.0
                stepSize: 0.01
                valueText: value < 0.3 ? i18nc("@label icon opacity", "Barely there")
                    : value < 0.65 ? i18nc("@label icon opacity", "Faded")
                    : value < 0.95 ? i18nc("@label icon opacity", "Softened")
                    : i18nc("@label icon opacity", "Solid")
                exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
                axis: Qt.vector2d(1, 0)
                pixelsPerUnit: Math.max(1, area.width - 2 * area.railInset) / 0.9
                centerX: area.railInset + (presence.value - 0.1) * pixelsPerUnit
                centerY: well.height + Kirigami.Units.gridUnit
                onMoved: (value) => presence.moved(value)
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            text: presence.label
            color: Kirigami.Theme.textColor
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
    }

    SettingsGroup {
        title: i18nc("@label how strongly the icons are drawn", "Icon presence")
        description: i18nc("@action drag the handle", "Slide to fade")

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            PresenceIcon {
                label: i18nc("@label window state", "Active")
                settingName: i18n("Active window icon opacity")
                exactKey: "iconOpacityActive"
                app: page.previewApp("active", { icon: "utilities-terminal" })
                value: DockSettings.iconOpacityActive
                onMoved: (newValue) => DockSettings.iconOpacityActive = page.toHundredths(newValue)
            }
            PresenceIcon {
                label: i18nc("@label window state", "In the background")
                settingName: i18n("Inactive window and launcher icon opacity")
                exactKey: "iconOpacityInactive"
                app: page.previewApp("inactive", { icon: "system-file-manager" })
                value: DockSettings.iconOpacityInactive
                onMoved: (newValue) => DockSettings.iconOpacityInactive = page.toHundredths(newValue)
            }
            PresenceIcon {
                label: i18nc("@label window state", "Minimized")
                settingName: i18n("Minimized window icon opacity")
                exactKey: "iconOpacityMinimized"
                app: page.previewApp("minimized", { icon: "accessories-text-editor" })
                value: DockSettings.iconOpacityMinimized
                onMoved: (newValue) => DockSettings.iconOpacityMinimized = page.toHundredths(newValue)
            }
        }
    }

    // --- Icon fit ---

    // Three neighbouring icons, the middle one shipped with a margin around
    // its artwork; hairlines show the height the others reach.
    component EvennessCard: ChoiceCard {
        id: sample

        required property bool evened

        previewHeight: Kirigami.Units.gridUnit * 6.5
        onChosen: DockSettings.iconNormalization = evened

        Binding {
            target: sample
            property: "checked"
            value: DockSettings.iconNormalization === sample.evened
        }

        Item {
            id: icons

            readonly property real gap: Kirigami.Units.smallSpacing
            readonly property real cell: Math.max(0, Math.min(Kirigami.Units.gridUnit * 3,
                (width - 2 * gap - 2 * Kirigami.Units.largeSpacing) / 3))
            readonly property real rowWidth: 3 * cell + 2 * gap

            anchors.fill: parent

            Repeater {
                model: [
                    { icon: "system-file-manager", fill: 1.0 },
                    { icon: "accessories-text-editor", fill: 0.68 },
                    { icon: "utilities-terminal", fill: 1.0 }
                ]

                Kirigami.Icon {
                    id: sampleIcon
                    required property var modelData
                    required property int index

                    x: (icons.width - icons.rowWidth) / 2 + index * (icons.cell + icons.gap)
                    y: (icons.height - height) / 2
                    width: icons.cell
                    height: icons.cell
                    source: sampleIcon.modelData.icon
                    scale: sample.evened ? 1.0 : sampleIcon.modelData.fill
                }
            }
            Repeater {
                model: 2

                Rectangle {
                    required property int index

                    x: (icons.width - width) / 2
                    y: Math.round(icons.height / 2 + (index === 0 ? -1 : 1) * (icons.cell / 2 + 2))
                    width: icons.rowWidth
                    height: 1
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
                }
            }
        }
    }

    SettingsGroup {
        title: i18nc("@label how the icon fills its place, noun", "Icon fit")

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.gridUnit

            ColumnLayout {
                Layout.fillWidth: false
                Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                Layout.alignment: Qt.AlignTop
                spacing: Kirigami.Units.smallSpacing

                Item {
                    id: fit

                    readonly property real cell: Kirigami.Units.gridUnit * 5.5

                    Layout.fillWidth: true
                    // As tall as the cards' tiles with their selection ring.
                    implicitHeight: Kirigami.Units.gridUnit * 6.5 + 10

                    // The place the icon has in the dock.
                    Rectangle {
                        anchors.centerIn: parent
                        width: fit.cell
                        height: fit.cell
                        radius: Kirigami.Units.cornerRadius
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.04)
                        border.width: 1
                        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
                    }

                    // Scaled rather than resized: icons snap to whole sizes,
                    // which would make the drag stutter.
                    Kirigami.Icon {
                        readonly property var app: page.previewApp("inactive", { icon: "system-file-manager" })

                        anchors.centerIn: parent
                        width: fit.cell
                        height: fit.cell
                        source: app.icon
                        fallback: app.fallback ?? "application-x-executable"
                        scale: DockSettings.iconScale
                    }

                    StageHandle {
                        settingName: i18n("Icon scale")
                        exactKey: "iconScale"
                        kind: StageHandle.Corner
                        value: DockSettings.iconScale
                        minimumValue: 0.5
                        maximumValue: 1.0
                        stepSize: 0.01
                        valueText: page.scaleWords(value)
                        exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
                        centerX: fit.width / 2 + fit.cell / 2 * DockSettings.iconScale
                        centerY: fit.height / 2 + fit.cell / 2 * DockSettings.iconScale
                        axis: Qt.vector2d(1, 1)
                        // Half the cell's diagonal per whole unit.
                        pixelsPerUnit: fit.cell * Math.SQRT1_2
                        // Below, it would cover the caption.
                        bubbleBelow: false
                        onMoved: (value) => DockSettings.iconScale = page.toHundredths(value)
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    text: i18n("Icon scale")
                    color: Kirigami.Theme.textColor
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    Accessible.ignored: true
                }
            }
            Rectangle {
                Layout.fillHeight: true
                implicitWidth: 1
                color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
            }
            ChoiceRow {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                name: i18n("Icon size normalization")
                minimumCardWidth: Kirigami.Units.gridUnit * 5

                EvennessCard {
                    evened: false
                    text: i18nc("@option:radio icon sizes", "As shipped")
                    description: i18n("Keeps built-in margins")
                }
                EvennessCard {
                    evened: true
                    text: i18nc("@option:radio icon sizes", "Evened out")
                    description: i18n("Removes built-in margins")
                }
            }
        }
    }
}
