// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import com.bhyoo.krema 1.0

SettingsPage {
    id: page
    title: i18n("Presets")
    subtitle: i18n("Switch between the macOS Dock layout and the original Krema feature set")

    readonly property var kremaValues: ({
        iconOpacityActive: 1.0,
        iconOpacityInactive: 0.8,
        iconOpacityMinimized: 0.5,
        separateLaunchers: false,
        singleRunningIndicator: false,
        showRecentApps: false,
        showMinimizedWindows: false,
        showTrash: false,
        spaciousSeparators: false,
        stillSeparators: false,
        separatorHeight: 75,
        resizeFromSeparators: false,
        macMagnification: false,
        previewEnabled: true,
        virtualDesktopMode: 1
    })

    readonly property var macValues: ({
        iconOpacityActive: 1.0,
        iconOpacityInactive: 1.0,
        iconOpacityMinimized: 1.0,
        separateLaunchers: true,
        singleRunningIndicator: true,
        showRecentApps: true,
        recentAppsCount: 3,
        showMinimizedWindows: true,
        showTrash: true,
        trashIconTheme: "krema",
        spaciousSeparators: true,
        stillSeparators: true,
        separatorHeight: 104,
        resizeFromSeparators: true,
        macMagnification: true,
        previewEnabled: false,
        virtualDesktopMode: 0
    })

    function matchesPreset(values) {
        for (const key of Object.keys(values)) {
            const target = values[key]
            const current = DockSettings[key]
            if (typeof target === "number") {
                if (Math.abs(current - target) >= 0.01) {
                    return false
                }
            } else if (current !== target) {
                return false
            }
        }
        return true
    }

    function applyPreset(values) {
        for (const key of Object.keys(values)) {
            DockSettings[key] = values[key]
        }
    }

    readonly property bool isKremaPreset: matchesPreset(kremaValues)
    readonly property bool isMacOSPreset: matchesPreset(macValues)

    // Thumbnail stage inside each preset ChoiceCard.
    component PresetTile: DesktopStage {
        id: tile

        property alias dock: tileDock

        anchors.fill: parent
        elevated: false
        radius: 0
        active: page.windowActive
        unit: Math.min(0.86 * (tileDock.vertical ? height : width)
                           / (tileDock.restLengthReal + tileDock.iconSize * Math.max(0, tileDock.effectiveMaxZoom - 1.0) * 2.2),
                       0.68 * (tileDock.vertical ? width : height)
                           / (tileDock.iconSize * Math.max(1.0, tileDock.effectiveMaxZoom) + 2 * Kirigami.Units.largeSpacing + 8))
        Accessible.ignored: true

        MiniDock {
            id: tileDock
            unit: tile.unit
            edge: 1
            backdrop: tile.backdrop
            active: tile.active
            showSections: true
            interactive: false
        }
    }

    // --- Live interactive stage ---
    stage: Component {
        Item {
            implicitHeight: stage.implicitHeight

            DesktopStage {
                id: stage

                readonly property real coverUnit: Math.max(width / screenSize.width, height / screenSize.height)

                anchors.fill: parent
                active: page.windowActive
                unit: Math.max(coverUnit, Math.min(framingUnit,
                    0.85 * (dock.vertical ? height : width) / dock.restLengthReal))

                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Dock preset preview")
                Accessible.description: i18n("Interactive miniature of the dock showing sections, separators, indicators and magnification")

                MiniDock {
                    id: dock
                    unit: stage.unit
                    edge: stage.edge
                    backdrop: stage.backdrop
                    active: stage.active
                    showSections: true
                }
            }
        }
    }

    // --- Preset picker ---
    FormCard.FormHeader {
        title: i18n("Dock Preset")
    }

    FormCard.FormCard {
        FormCard.AbstractFormDelegate {
            id: presetPickerDelegate
            background: null
            focusPolicy: Qt.NoFocus
            activeFocusOnTab: false
            Accessible.role: Accessible.Grouping
            Accessible.name: i18n("Dock Preset")

            contentItem: GridLayout {
                Layout.fillWidth: true
                columns: Math.max(1, Math.min(2, Math.floor(width / (Kirigami.Units.gridUnit * 11))))
                columnSpacing: Kirigami.Units.largeSpacing * 2
                rowSpacing: Kirigami.Units.largeSpacing

                ChoiceCard {
                    id: kremaCard
                    text: i18n("Krema")
                    description: i18n("Unified app row, per-window dots, parabolic zoom and hover window previews.")
                    previewHeight: Kirigami.Units.gridUnit * 5.5
                    Binding { target: kremaCard; property: "checked"; value: page.isKremaPreset }
                    onChosen: page.applyPreset(page.kremaValues)

                    PresetTile {
                        dock.separateLaunchers: false
                        dock.singleRunningIndicator: false
                        dock.showRecentApps: false
                        dock.showMinimizedWindows: false
                        dock.showTrash: false
                        dock.spaciousSeparators: false
                        dock.stillSeparators: false
                        dock.separatorHeight: 75
                        dock.macMagnification: false
                        dock.zoomStyle: 0
                        dock.maxZoomFactor: Math.max(DockSettings.maxZoomFactor, 1.4)
                        dock.opacityActive: 1.0
                        dock.opacityInactive: 0.8
                        dock.opacityMinimized: 0.5
                        dock.hoveredIndex: 1
                    }
                }

                ChoiceCard {
                    id: macCard
                    text: i18n("macOS")
                    description: i18n("Pinned, recent & running, and minimized/Trash sections with spacious dividers, single dots and macOS magnification.")
                    previewHeight: Kirigami.Units.gridUnit * 5.5
                    Binding { target: macCard; property: "checked"; value: page.isMacOSPreset }
                    onChosen: page.applyPreset(page.macValues)

                    PresetTile {
                        dock.separateLaunchers: true
                        dock.singleRunningIndicator: true
                        dock.showRecentApps: true
                        dock.showMinimizedWindows: true
                        dock.showTrash: true
                        dock.spaciousSeparators: true
                        dock.stillSeparators: true
                        dock.separatorHeight: 104
                        dock.macMagnification: true
                        dock.magnificationSize: Math.max(DockSettings.magnificationSize, DockSettings.iconSize * 1.5)
                        dock.opacityActive: 1.0
                        dock.opacityInactive: 1.0
                        dock.opacityMinimized: 1.0
                        dock.hoveredIndex: 1
                    }
                }
            }
        }

        FormCard.FormDelegateSeparator {}

        FormCard.FormTextDelegate {
            text: page.isMacOSPreset
                ? i18n("Current configuration: macOS preset")
                : page.isKremaPreset
                    ? i18n("Current configuration: Krema preset")
                    : i18n("Current configuration: Custom")
            description: (!page.isMacOSPreset && !page.isKremaPreset)
                ? i18n("Individual options differ from the built-in presets. Select Krema or macOS above to apply a preset, or keep fine-tuning across Icons, Layout & Position, and Behavior.")
                : i18n("Fine-tune individual options anytime in Icons, Layout & Position, and Behavior.")
        }
    }
}
