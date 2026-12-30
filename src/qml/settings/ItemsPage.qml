// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."
import "dockapps.js" as DockApps
import "../dividers.js" as Dividers
import "../panelshape.js" as PanelShape

// What is in the dock: the stage is the dock to arrange, the cards below turn
// its kinds of items on and off, and the groups after them hold the options of
// those that are on.
SettingsPage {
    id: page

    title: i18n("Dock Items")
    subtitle: i18n("Drag an item to its place, or off the dock to remove it")
    hint: DockSettings.separateLaunchers && DockSettings.separateRest ? i18n("Pull at the space around a divider to change it")
        : i18n("Click between two groups to add a divider")
    // PinnedLaunchers is not among them: Restore Defaults must not take the
    // user's apps away.
    settingKeys: ["AppMenuEnabled", "AppMenuPosition", "ShowRecentApps", "RecentAppsCount", "RecentAppsExcluded", "BackgroundPlayers", "ShowMinimizedWindows",
                  "ShowTrash", "TrashSlot", "SeparateLaunchers", "SeparateRest", "DividerMargin", "DividerMarginsSeparate", "DividerMarginsSet",
                  "LaunchersDividerMargin", "RestDividerMargin"]

    // Settings shown only with some values of others: where a search for them
    // leads meanwhile, and why.
    hiddenSettingHints: {
        const recent = { group: i18n("Recent apps"), text: i18n("Applies while recent apps stay in the dock") }
        const margin = { group: i18n("Dividers"), text: i18n("Applies while the dock has a divider") }
        return {
            [i18n("Number of recent apps")]: recent,
            [i18n("Apps not to keep")]: recent,
            [i18n("Set each divider separately")]: margin,
            [i18n("Space around dividers")]: margin
        }
    }

    readonly property bool hasDivider: DockSettings.separateLaunchers || DockSettings.separateRest

    /// The kinds of items that can be turned on and off. `setting` is the
    /// DockSettings property.
    readonly property var kinds: [
        { setting: "appMenuEnabled", text: i18n("App menu"), description: i18n("Opens a searchable menu of all your apps"),
          icon: "applications-all", fallback: "start-here-kde", first: true },
        { setting: "showRecentApps", text: i18n("Recent apps"), description: i18n("Apps you did not pin stay a while after you close them"),
          icon: "okular", fallback: "x-office-document" },
        { setting: "backgroundPlayers", text: i18nc("@label an app that plays media", "Players"), description: i18n("Apps that play without a window"),
          icon: "applications-multimedia", fallback: "multimedia-player", plays: true },
        { setting: "showMinimizedWindows", text: i18nc("@option:check windows shown in the dock, plural", "Minimized windows"),
          description: i18nc("@info minimized windows in the dock", "One small picture for each, besides its app's icon"),
          icon: page._ownApps[0]?.icon ?? "org.kde.konsole", fallback: page._ownApps[0]?.fallback ?? "utilities-terminal",
          isWindow: true },
        { setting: "showTrash", text: i18n("Trash"), description: i18n("Moves files dropped on it to the Trash"),
          icon: "user-trash", fallback: "user-trash", available: SettingsWindow.trashAvailable,
          unavailableReason: i18n("Not available in the Flatpak package, which has no access to your files.") }
    ]

    /// The pinned apps by the launchers the list of apps has.
    function pinnedApps() {
        return SettingsWindow.resolvedLaunchers(DockSettings.pinnedLaunchers)
    }

    function pin(launcher) {
        // It may have been pinned in the dock since the list was opened.
        if (pinnedApps().includes(launcher)) return
        DockSettings.pinnedLaunchers = Array.from(DockSettings.pinnedLaunchers).concat([launcher])
    }

    exactValues: [
        { key: "recentAppsCount", label: i18n("Number of recent apps"), from: 1, to: 10, step: 1, decimals: 0, scale: 1, suffix: "",
          enabled: DockSettings.showRecentApps, disabledReason: i18n("Turn on Recent apps") },
        { key: "dividerMargin", label: i18n("Space around dividers"), description: i18n("On each side, in percent of the icon size"),
          from: 0, to: 100, step: 1, decimals: 0, scale: 1, suffix: i18nc("@label unit, percent of the icon size", "%"),
          enabled: page.hasDivider && !DockSettings.dividerMarginsSeparate,
          disabledReason: page.hasDivider ? i18n("Turn off Set each divider separately") : i18n("Add a divider") },
        { key: "launchersDividerMargin", label: i18n("Space around the divider after pinned apps"),
          from: 0, to: 100, step: 1, decimals: 0, scale: 1, suffix: i18nc("@label unit, percent of the icon size", "%"),
          enabled: DockSettings.separateLaunchers && DockSettings.dividerMarginsSeparate,
          disabledReason: DockSettings.separateLaunchers ? i18n("Turn on Set each divider separately") : i18n("Add this divider") },
        { key: "restDividerMargin", label: i18n("Space around the divider before the end"),
          from: 0, to: 100, step: 1, decimals: 0, scale: 1, suffix: i18nc("@label unit, percent of the icon size", "%"),
          enabled: DockSettings.separateRest && DockSettings.dividerMarginsSeparate,
          disabledReason: DockSettings.separateRest ? i18n("Turn on Set each divider separately") : i18n("Add this divider") }
    ]

    stage: Component {
        ItemsStage {
            bottomInset: page.hintInset
        }
    }

    // Part of a dock for a card: a few icons in a panel.
    component Strip: Item {
        id: strip

        /// { icon, fallback, wanted: how far it is there (0..1), plays, isWindow }, and
        /// `divider` for a line in front of it.
        property var icons: []
        readonly property real size: Math.min(Kirigami.Units.iconSizes.medium, height * 0.45,
            width / (icons.length * 1.2 + icons.filter(item => item.divider !== undefined).length * 0.6 + 0.8))

        anchors.fill: parent

        Rectangle {
            readonly property color base: SettingsWindow.systemPanelColor

            anchors.centerIn: parent
            width: row.width + strip.size * 0.5
            height: strip.size * 1.5
            radius: Math.min(height / 2, strip.size / DockSettings.iconSize
                * PanelShape.pictureRadius(DockSettings, DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing))
            color: base
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)

            Row {
                id: row
                anchors.centerIn: parent
                spacing: strip.size * 0.2

                Repeater {
                    model: strip.icons

                    Row {
                        id: cell

                        required property var modelData

                        spacing: strip.size * 0.2

                        Item {
                            visible: cell.modelData.divider !== undefined
                            width: strip.size * 0.4
                            height: strip.size

                            Rectangle {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 1
                                height: parent.height
                                visible: cell.modelData.divider === true
                                color: Kirigami.Theme.highlightColor
                            }
                            Column {
                                anchors.centerIn: parent
                                visible: cell.modelData.divider === false
                                spacing: 3
                                Repeater {
                                    model: Math.max(0, Math.floor(strip.size / 6))
                                    Rectangle { width: 1; height: 3; color: Qt.alpha(Kirigami.Theme.textColor, 0.35) }
                                }
                            }
                        }
                        Item {
                            width: strip.size
                            height: strip.size

                            Kirigami.Icon {
                                anchors.fill: parent
                                visible: !cell.modelData.isWindow
                                source: cell.modelData.icon
                                fallback: cell.modelData.fallback ?? "application-x-executable"
                                opacity: cell.modelData.shown === false ? 0.25 : 1
                                Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                            }
                            WindowSample {
                                anchors.fill: parent
                                visible: cell.modelData.isWindow === true
                                icon: cell.modelData.icon
                                fallback: cell.modelData.fallback ?? ""
                                opacity: cell.modelData.shown === false ? 0.25 : 1
                                Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                            }
                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: -3
                                visible: cell.modelData.shown === true
                                radius: 5
                                color: "transparent"
                                border.width: 1
                                border.color: Kirigami.Theme.highlightColor
                            }
                            SpeakerBadge {
                                visible: cell.modelData.plays === true && cell.modelData.shown === true
                                look: Decorations.audio
                                iconWidth: parent.width
                                x: parent.width - width
                            }
                        }
                    }
                }
            }
        }
    }

    readonly property var _ownApps: (SettingsWindow.dockApps ?? []).slice(0, 2)
    readonly property real _tileHeight: Kirigami.Units.gridUnit * 4

    SettingsGroup {
        title: i18n("Show in the dock")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Show in the dock")

            Repeater {
                model: page.kinds

                ChoiceCard {
                    id: kindCard

                    required property var modelData
                    readonly property bool on: DockSettings[modelData.setting] && available

                    toggle: true
                    text: modelData.text
                    description: modelData.description
                    available: modelData.available ?? true
                    unavailableReason: modelData.unavailableReason ?? ""
                    previewHeight: page._tileHeight
                    onChosen: DockSettings[modelData.setting] = checked

                    Binding {
                        target: kindCard
                        property: "checked"
                        value: kindCard.on
                    }

                    Strip {
                        icons: {
                            const own = page._ownApps.map(app => ({ icon: app.icon, fallback: app.fallback }))
                            const item = Object.assign({}, kindCard.modelData, { shown: kindCard.on })
                            return kindCard.modelData.first ? [item].concat(own) : own.concat([item])
                        }
                    }
                }
            }

            ChoiceCard {
                id: pinCard

                isButton: true
                text: i18n("Pin an app…")
                description: i18n("Always in the dock, running or not")
                previewHeight: page._tileHeight
                onChosen: {
                    if (picker.visible) {
                        picker.close()
                        return
                    }
                    picker.excluded = page.pinnedApps()
                    picker.open()
                }

                AppPicker {
                    id: picker
                    parent: pinCard
                    onPicked: launcher => page.pin(launcher)
                }

                Item {
                    anchors.fill: parent

                    Rectangle {
                        anchors.centerIn: parent
                        width: Kirigami.Units.iconSizes.medium * 1.4
                        height: width
                        radius: 8
                        color: Qt.alpha(Kirigami.Theme.highlightColor, 0.15)
                        border.width: 1
                        border.color: Kirigami.Theme.highlightColor
                        Kirigami.Icon {
                            anchors.centerIn: parent
                            width: Kirigami.Units.iconSizes.smallMedium
                            height: width
                            source: "list-add-symbolic"
                            color: Kirigami.Theme.textColor
                            isMask: true
                        }
                    }
                }
            }
        }
    }

    SettingsGroup {
        visible: DockSettings.showRecentApps
        title: i18n("Recent apps")

        SettingRow {
            text: i18nc("@label number of recent apps that stay", "How many stay")
            description: i18n("Newer ones take the place of older ones")

            VisualTrack {
                implicitWidth: Kirigami.Units.gridUnit * 16
                Layout.fillWidth: false
                settingName: i18n("Number of recent apps")
                exactKey: "recentAppsCount"
                value: DockSettings.recentAppsCount
                from: 1
                to: 10
                stepSize: 1
                onMoved: value => DockSettings.recentAppsCount = Math.round(value)

                track: Component {
                    Item {
                        id: recentTrack

                        Repeater {
                            model: DockApps.recents(SettingsWindow.dockApps ?? [], 10)

                            Kirigami.Icon {
                                required property int index
                                required property var modelData

                                // Under the knob at this number.
                                x: recentTrack.height / 2 + index / 9 * (recentTrack.width - recentTrack.height) - width / 2
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.round(recentTrack.height * 0.6)
                                height: width
                                source: modelData.icon
                                fallback: modelData.fallback
                                opacity: index < DockSettings.recentAppsCount ? 1 : 0.2
                            }
                        }
                    }
                }
            }
        }

        ExcludedApps {}
    }

    SettingsGroup {
        title: i18n("Dividers")

        ChoiceRow {
            Layout.fillWidth: true
            name: i18n("Dividers")
            columns: 2

            ChoiceCard {
                id: launchersCard

                toggle: true
                text: i18n("Divider after pinned apps")
                description: i18n("Apps that are only running follow after it")
                previewHeight: page._tileHeight
                onChosen: DockSettings.separateLaunchers = checked

                Binding {
                    target: launchersCard
                    property: "checked"
                    value: DockSettings.separateLaunchers
                }
                Strip {
                    icons: page._ownApps.map(app => ({ icon: app.icon, fallback: app.fallback })).concat([
                        { icon: "okular", fallback: "x-office-document", divider: DockSettings.separateLaunchers }
                    ])
                }
            }

            ChoiceCard {
                id: restCard

                toggle: true
                text: i18n("Divider before the end")
                description: DockSettings.showMinimizedWindows || DockSettings.showTrash && DockSettings.trashSlot < 0 || DockSettings.appMenuEnabled && DockSettings.appMenuPosition === 1
                    ? i18n("In front of minimized windows, the Trash and the app menu at the end")
                    : i18n("Shows once minimized windows, the Trash or the app menu are at the end")
                previewHeight: page._tileHeight
                onChosen: DockSettings.separateRest = checked

                Binding {
                    target: restCard
                    property: "checked"
                    value: DockSettings.separateRest
                }
                Strip {
                    icons: page._ownApps.map(app => ({ icon: app.icon, fallback: app.fallback })).concat([
                        { icon: "user-trash", divider: DockSettings.separateRest }
                    ])
                }
            }
        }

        SwitchRow {
            visible: page.hasDivider
            text: i18n("Set each divider separately")
            description: i18n("Pull at the space around a divider in the picture above to change it")
            checked: DockSettings.dividerMarginsSeparate
            onToggled: checked => {
                // Start from what is shown, unless they were in use before.
                if (checked && !DockSettings.dividerMarginsSet) {
                    DockSettings.launchersDividerMargin = DockSettings.dividerMargin
                    DockSettings.restDividerMargin = DockSettings.dividerMargin
                }
                DockSettings.dividerMarginsSet = true
                DockSettings.dividerMarginsSeparate = checked
            }
        }
    }
}
