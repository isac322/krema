// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "../shadowgeometry.js" as ShadowGeometry

SettingsPage {
    id: page

    title: i18n("Light & Shadow")
    subtitle: i18n("Move the lamp and watch the shadow answer")
    hint: !DockSettings.shadowEnabled ? i18n("Click the lamp to turn it on")
        : transparentStyle ? i18n("Drag the lamp, its stem, its halo or the icons")
        : i18n("Drag the lamp, its stem, its halo, the dock or its icons")
    settingKeys: ["ShadowEnabled", "ShadowLightX", "ShadowLightY", "ShadowLightZ", "ShadowLightRadius",
        "ShadowElevation", "ShadowIconElevation", "ShadowIntensity", "ShadowColor"]
    stageHeight: Kirigami.Units.gridUnit * 22

    // Transparent has no panel to lift; its saved height waits for another style.
    readonly property bool transparentStyle: DockSettings.backgroundStyle === 1

    exactValues: [
        { key: "shadowLightX", label: i18n("Light X"), from: -300, to: 300, step: 1, decimals: 0, scale: 1, suffix: i18n("px"), enabled: DockSettings.shadowEnabled, disabledReason: i18n("Turn on the light to edit") },
        { key: "shadowLightY", label: i18n("Light Y"), from: -300, to: 300, step: 1, decimals: 0, scale: 1, suffix: i18n("px"), enabled: DockSettings.shadowEnabled, disabledReason: i18n("Turn on the light to edit") },
        { key: "shadowLightZ", label: i18n("Light height"), from: 100, to: 2000, step: 10, decimals: 0, scale: 1, suffix: i18n("px"), enabled: DockSettings.shadowEnabled, disabledReason: i18n("Turn on the light to edit") },
        { key: "shadowLightRadius", label: i18n("Light radius"), from: 0.5, to: 20, step: 0.5, decimals: 1, scale: 1, suffix: i18n("px"), enabled: DockSettings.shadowEnabled, disabledReason: i18n("Turn on the light to edit") },
        { key: "shadowElevation", label: i18n("Panel elevation"), from: 0, to: 50, step: 1, decimals: 0, scale: 1, suffix: i18n("px"), enabled: DockSettings.shadowEnabled && !page.transparentStyle,
          disabledReason: DockSettings.shadowEnabled ? i18n("Transparent has no panel") : i18n("Turn on the light to edit") },
        { key: "shadowIconElevation", label: i18n("Icon elevation"), from: 0, to: 30, step: 1, decimals: 0, scale: 1, suffix: i18n("px"), enabled: DockSettings.shadowEnabled, disabledReason: i18n("Turn on the light to edit") },
        { key: "shadowIntensity", label: i18n("Shadow intensity"), from: 0, to: 1, step: 0.01, decimals: 0, scale: 100, suffix: "%", enabled: DockSettings.shadowEnabled, disabledReason: i18n("Turn on the light to edit") }
    ]

    mainSwitch: Component {
        QQC2.Switch {
            id: shadowSwitch
            Accessible.name: i18n("Enable shadow")
            // Clicking the switch would break a plain binding on `checked`.
            Binding {
                target: shadowSwitch
                property: "checked"
                value: DockSettings.shadowEnabled
            }
            onToggled: DockSettings.shadowEnabled = checked
        }
    }

    // --- Stage: the 3D light scene ---
    // The scene belongs to SettingsDialog, which parks it when this page is
    // unloaded so Loader teardown never destroys a live View3D. It stays
    // mounted while the shadow is off (unlit lamp).
    property Item _scene: null

    stage: Component {
        Item {
            id: sceneHost

            property var ownerWindow: null
            property Item fallbackScene: null

            function attachShadowScene() {
                const win = Window.window
                if (!win) {
                    return
                }
                if (win.acquireShadowScene) {
                    if (ownerWindow !== win) {
                        ownerWindow = win
                        page._scene = win.acquireShadowScene(sceneHost)
                    }
                } else if (!fallbackScene) {
                    const comp = Qt.createComponent("ShadowScene3D.qml", Component.PreferSynchronous, sceneHost)
                    if (comp.status === Component.Ready) {
                        fallbackScene = comp.createObject(sceneHost, {
                            "active": Qt.binding(() => page.windowActive)
                        })
                        if (fallbackScene) {
                            fallbackScene.anchors.fill = sceneHost
                            page._scene = fallbackScene
                        }
                    }
                }
            }

            function detachShadowScene() {
                if (!ownerWindow) {
                    return
                }
                const win = ownerWindow
                ownerWindow = null
                if (page) {
                    page._scene = null
                }
                win.releaseShadowScene(sceneHost)
            }

            Component.onCompleted: attachShadowScene()
            Window.onWindowChanged: {
                if (Window.window) {
                    attachShadowScene()
                } else {
                    detachShadowScene()
                }
            }
            Component.onDestruction: detachShadowScene()

            // The scene outlives the page, so it must not hold a binding on it.
            Binding {
                target: page._scene
                when: page._scene !== null
                property: "exactValuesShown"
                value: page.exactValuesShown
                restoreMode: Binding.RestoreNone
            }
        }
    }

    // --- Strength ---

    SettingsGroup {
        title: i18n("Strength")
        enabled: DockSettings.shadowEnabled

        VisualTrack {
            settingName: i18n("Shadow intensity")
            exactKey: "shadowIntensity"
            exactText: i18nc("@label percentage", "%1%", Math.round(DockSettings.shadowIntensity * 100))
            value: DockSettings.shadowIntensity
            from: 0
            to: 1
            stepSize: 0.01
            startLabel: i18n("Faint")
            endLabel: i18n("Dark")
            onMoved: (value) => DockSettings.shadowIntensity = value
            track: Component {
                // The shadow on a light ground, which shows its whole range
                // in dark color schemes too.
                Rectangle {
                    id: ground
                    readonly property color shadow: DockSettings.shadowColor
                    color: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Light
                        ? Kirigami.Theme.backgroundColor : Kirigami.Theme.textColor
                    Rectangle {
                        anchors.fill: parent
                        gradient: Gradient {
                            orientation: Gradient.Horizontal
                            GradientStop { position: 0; color: Qt.rgba(ground.shadow.r, ground.shadow.g, ground.shadow.b, 0) }
                            GradientStop { position: 1; color: Qt.rgba(ground.shadow.r, ground.shadow.g, ground.shadow.b, 1) }
                        }
                    }
                }
            }
        }
    }

    // --- Moods ---

    // One lighting preset: three of the user's icons on the wallpaper with
    // the shadow the real dock would cast. (Inline components can't see
    // this file's ids.)
    component MoodCard: ChoiceCard {
        id: mood
        required property int lightX
        required property int lightY
        required property int lightZ
        required property real lightRadius
        required property int elevation
        required property int iconElevation
        required property real intensity

        // A mood sets how high things float, not which: what lies flat stays
        // flat. With both flat there would be no shadow, so the panel rises.
        // Transparent has no panel: there the icons rise, and the panel's
        // saved height is left alone.
        readonly property bool noPanel: DockSettings.backgroundStyle === 1
        readonly property int iconHeight: noPanel || DockSettings.shadowIconElevation > 0 ? iconElevation : 0
        readonly property int panelHeight: !noPanel && (DockSettings.shadowElevation > 0 || iconHeight === 0) ? elevation : 0

        previewHeight: Kirigami.Units.gridUnit * 5

        onChosen: {
            DockSettings.shadowLightX = lightX
            DockSettings.shadowLightY = lightY
            DockSettings.shadowLightZ = lightZ
            DockSettings.shadowLightRadius = lightRadius
            // Both heights follow from the old ones.
            const heights = [panelHeight, iconHeight]
            if (!noPanel) {
                DockSettings.shadowElevation = heights[0]
            }
            DockSettings.shadowIconElevation = heights[1]
            DockSettings.shadowIntensity = intensity
            DockSettings.shadowEnabled = true
        }

        Binding {
            target: mood
            property: "checked"
            value: DockSettings.shadowEnabled
                && DockSettings.shadowLightX === mood.lightX
                && DockSettings.shadowLightY === mood.lightY
                && DockSettings.shadowLightZ === mood.lightZ
                && (mood.noPanel || DockSettings.shadowElevation === mood.panelHeight)
                && DockSettings.shadowIconElevation === mood.iconHeight
                && Math.abs(DockSettings.shadowLightRadius - mood.lightRadius) < 0.01
                && Math.abs(DockSettings.shadowIntensity - mood.intensity) < 0.001
        }

        DesktopStage {
            anchors.fill: parent
            magnification: 2.5
            active: false
        }
        // The shadows are what tells the moods apart, so the wallpaper steps
        // back: paler in a light scheme, dimmed like the stage in a dark one.
        Rectangle {
            id: veil
            readonly property bool lightScheme: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Light
            anchors.fill: parent
            color: Qt.alpha(Kirigami.Theme.backgroundColor, lightScheme ? 0.35 : 0.3)
        }
        // On the dimmed wallpaper a pool of lamplight around the dock keeps
        // its shadow visible: the shadow shader as a soft glow.
        ShaderEffect {
            readonly property real thickness: Math.min(tileDock.width, tileDock.height)
            readonly property color glow: Qt.tint("white", Qt.alpha(Kirigami.Theme.neutralTextColor, 0.22))
            property real panelWidth: tileDock.width + thickness * 0.6
            property real panelHeight: tileDock.height + thickness * 0.6
            property real cornerRadius: Math.min(panelWidth, panelHeight) / 2
            property real elevation: 0
            property real lightX: 0
            property real lightY: 0
            property real lightZ: 1000
            property real lightRadius: thickness * 0.4
            property real shadowR: glow.r
            property real shadowG: glow.g
            property real shadowB: glow.b
            property real shadowA: 0.5
            property real margin: Math.ceil(lightRadius * 3)
            property real maskPanel: 0

            visible: !veil.lightScheme
            anchors.centerIn: parent
            width: panelWidth + margin * 2
            height: panelHeight + margin * 2
            fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
            Accessible.ignored: true
        }

        Item {
            id: tile
            anchors.fill: parent

            Item {
                anchors.centerIn: parent
                width: tileDock.width
                height: tileDock.height

                // The dock's own shadow (main.qml dockShadow) in real
                // pixels, scaled like the miniature.
                ShaderEffect {
                    property real panelWidth: tileDock.width / tileDock.unit
                    property real panelHeight: tileDock.height / tileDock.unit
                    property real cornerRadius: Math.min(tileDock.glass ? tileDock.glassRadius : tileDock.cornerRadius,
                                                         panelWidth / 2, panelHeight / 2)
                    visible: elevation > 0
                    property real elevation: tileDock.panelElevation
                    property real lightX: mood.lightX
                    property real lightY: mood.lightY
                    property real lightZ: mood.lightZ
                    property real lightRadius: mood.lightRadius
                    property color _shadowColor: DockSettings.shadowColor
                    property real shadowR: _shadowColor.r
                    property real shadowG: _shadowColor.g
                    property real shadowB: _shadowColor.b
                    property real shadowA: mood.intensity
                    property real margin: ShadowGeometry.projectedMargin(
                        panelWidth, panelHeight, elevation, lightX, lightY, lightZ, lightRadius)
                    property real maskPanel: tileDock.glass ? 3 : tileDock.borderEnabled ? 2 : 1

                    anchors.centerIn: parent
                    width: panelWidth + margin * 2
                    height: panelHeight + margin * 2
                    scale: tileDock.unit
                    fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
                    Accessible.ignored: true
                }
                MiniDock {
                    id: tileDock
                    apps: SettingsWindow.previewApps.slice(0, 3)
                    // Fits the tile along and across the dock, with room for
                    // the shadow.
                    unit: Math.max(0.05, Math.min((vertical ? 0.76 * tile.height : 0.62 * tile.width) / restLengthReal,
                                                  0.45 * (vertical ? tile.width : tile.height)
                                                      / (DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing)))
                    floating: false
                    maxZoomFactor: 1.0
                    active: false
                    lightX: mood.lightX
                    lightY: mood.lightY
                    lightZ: mood.lightZ
                    lightRadius: mood.lightRadius
                    shadowIntensity: mood.intensity
                    panelCasts: true
                    panelElevation: mood.panelHeight
                    iconElevation: mood.iconHeight
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("Light mood")

        ChoiceRow {
            name: i18n("Light mood")
            columns: 5
            // Narrow enough for one line beside the open Exact Values.
            minimumCardWidth: Kirigami.Units.gridUnit * 4.5

            MoodCard {
                text: i18n("Noon")
                lightX: 0
                lightY: -200
                lightZ: 500
                lightRadius: 1.5
                elevation: 20
                iconElevation: 8
                intensity: 0.45
            }
            MoodCard {
                text: i18n("Morning")
                lightX: -300
                lightY: -120
                lightZ: 220
                lightRadius: 4
                elevation: 22
                iconElevation: 9
                intensity: 0.35
            }
            MoodCard {
                text: i18n("Evening")
                lightX: 300
                lightY: -150
                lightZ: 200
                lightRadius: 9
                elevation: 28
                iconElevation: 10
                intensity: 0.4
            }
            MoodCard {
                text: i18n("Studio")
                lightX: 0
                lightY: -150
                lightZ: 600
                lightRadius: 18
                elevation: 30
                iconElevation: 12
                intensity: 0.5
            }
            MoodCard {
                text: i18n("Night")
                lightX: -200
                lightY: -200
                lightZ: 500
                lightRadius: 12
                elevation: 35
                iconElevation: 12
                intensity: 0.28
            }
        }
    }

    // --- Color ---

    SettingsGroup {
        enabled: DockSettings.shadowEnabled

        SettingRow {
            text: i18n("Shadow color")

            SwatchRow {
                settingName: i18n("Shadow color")
                dialogTitle: i18n("Choose shadow color")
                showAlphaChannel: true

                readonly property color stored: DockSettings.shadowColor
                readonly property color accent: Kirigami.Theme.highlightColor
                // Hex strings have the 8 bits per channel the setting is
                // stored with, so a picked swatch compares equal to it.
                readonly property var swatches: [
                    { color: "#ff000000", name: i18nc("@item color", "Black") },
                    { color: "#ff0d1f52", name: i18nc("@item color", "Deep blue") },
                    { color: "#ff472914", name: i18nc("@item color", "Warm brown") },
                    { color: argb(Qt.alpha(accent, 1)), name: i18nc("@item color", "Accent") }
                ]
                colors: swatches
                // The shader ignores the stored alpha, so a swatch is the
                // current one whatever alpha is stored with it.
                current: {
                    const opaque = argb(Qt.alpha(stored, 1))
                    return swatches.some(swatch => swatch.color === opaque) ? opaque : stored
                }
                // Stored as #AARRGGBB; toString() drops an opaque alpha.
                function argb(color) {
                    const hex = channel => Math.round(channel * 255).toString(16).padStart(2, "0")
                    return "#" + hex(color.a) + hex(color.r) + hex(color.g) + hex(color.b)
                }
                onPicked: (color) => DockSettings.shadowColor = argb(color)
            }
        }
    }
}
