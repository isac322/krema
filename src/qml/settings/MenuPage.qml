// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "menurows.js" as MenuRows

// What is in the right-click menu of an app: the stage is the menu to arrange,
// its selected group opens below it, and the cards turn whole groups on and off.
SettingsPage {
    id: page

    title: i18n("Right-Click Menu")
    subtitle: i18n("Drag a group to its place, or out of the menu to remove it. Click it for its entries")

    // MenuOwn is not among them: Restore Defaults must not delete what the user
    // has made.
    settingKeys: ["MenuGroups", "MenuHidden", "MenuOrder", "MenuInline", "MenuRecentCount"]

    hiddenSettingHints: {
        const entries = { group: i18n("Groups in the menu"), text: i18n("Click a group in the menu for its entries") }
        const recent = groups.find(group => group.id === "recent")
        return {
            [i18nc("@title:group menu entries", "Entries")]: entries,
            [i18n("Number of recent files")]: {
                group: recent.title,
                text: recent.enabled ? i18n("Click %1 in the menu above", recent.title)
                    : i18n("Turn on %1, then click it in the menu above", recent.title)
            }
        }
    }

    exactValues: [
        { key: "menuRecentCount", label: i18n("Number of recent files"), from: 1, to: 10, step: 1, decimals: 0, scale: 1, suffix: "" }
    ]

    readonly property var groups: MenuLayout.groups
    readonly property string _selected: stageItem?.selected ?? ""
    readonly property var _group: groups.find(group => group.id === _selected) ?? null
    readonly property var _app: stageItem?.app ?? null

    // The menu is tall.
    stageHeight: Kirigami.Units.gridUnit * 32
    stageShare: 0.7
    compactStageHeight: Kirigami.Units.gridUnit * 13
    stage: Component {
        MenuStage {
            fullHeight: page.fullStageHeight
            compactHeight: page.compactStageHeight
        }
    }

    // Right below the stage, where the click that opens it can see it.
    SettingsGroup {
        visible: page._group !== null
        title: page._group?.title ?? ""
        description: page._group?.note ?? ""

        Loader {
            Layout.fillWidth: true
            active: page._group !== null
            sourceComponent: MenuEntries {
                group: page._group ?? { id: "", entries: [] }
                onOwnEdited: entry => ownDialog.edit(entry)
            }
        }
        SettingRow {
            visible: page._selected === "recent"
            text: i18nc("@label number of recent files", "How many")
            description: i18n("The files you opened last")
            VisualTrack {
                implicitWidth: Kirigami.Units.gridUnit * 16
                Layout.fillWidth: false
                settingName: i18n("Number of recent files")
                exactKey: "menuRecentCount"
                value: MenuLayout.recentCount
                from: 1
                to: 10
                stepSize: 1
                onMoved: value => MenuLayout.recentCount = Math.round(value)
                track: Component {
                    Item {
                        id: filesTrack
                        Repeater {
                            model: ["text-plain", "image-x-generic", "application-pdf", "x-office-spreadsheet", "text-x-generic",
                                    "x-office-document", "audio-x-generic", "text-markdown", "x-office-presentation", "video-x-generic"]
                            Kirigami.Icon {
                                required property int index
                                required property string modelData
                                // Under the knob at this number.
                                x: filesTrack.height / 2 + index / 9 * (filesTrack.width - filesTrack.height) - width / 2
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.round(filesTrack.height * 0.6)
                                height: width
                                source: modelData
                                fallback: "text-plain"
                                opacity: index < MenuLayout.recentCount ? 1 : 0.2
                            }
                        }
                    }
                }
            }
        }
        QQC2.Button {
            visible: page._selected === "own"
            text: i18nc("@action:button", "Add an entry...")
            icon.name: "list-add-symbolic"
            onClicked: ownDialog.edit(null)
        }
    }

    SettingsGroup {
        title: i18nc("@title:group menu to start from, a preset", "Start from")
        description: page.groups.some(group => group.id === "own" && group.entries.length > 0) ? i18n("Your own entries stay as they are") : ""

        ChoiceRow {
            Layout.fillWidth: true
            name: i18nc("@title:group menu to start from, a preset", "Start from")
            Repeater {
                model: MenuLayout.presets
                ChoiceCard {
                    id: presetCard
                    required property var modelData
                    text: modelData.title
                    description: modelData.description
                    previewHeight: Kirigami.Units.gridUnit * 7
                    onChosen: MenuLayout.applyPreset(modelData.id)
                    Binding { target: presetCard; property: "checked"; value: MenuLayout.preset === presetCard.modelData.id }
                    MenuSlip {
                        anchors.centerIn: parent
                        bars: true
                        rows: page._app ? MenuRows.shortened(MenuLayout.presetPicture(presetCard.modelData.id, page._app), 2, "") : []
                        size: Math.min(Kirigami.Units.gridUnit * 0.6, (parent.height - Kirigami.Units.largeSpacing) / Math.max(1, _places.height))
                        width: Kirigami.Units.gridUnit * 5
                    }
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("Show in the menu")

        ChoiceRow {
            id: groupCards

            // The stage shows the group of the card that is looked at, and stays
            // there on the way from one card to the next.
            property string looked
            HoverHandler { id: cardsHover }
            readonly property string pointed: cardsHover.hovered || activeFocus ? looked : ""
            onPointedChanged: page.stageItem?.point(pointed)

            Layout.fillWidth: true
            name: i18n("Show in the menu")
            Repeater {
                model: page.groups.filter(group => group.id !== "own" || group.entries.length > 0).map(group => group.id)

                ChoiceCard {
                    id: groupCard
                    required property string modelData
                    readonly property var group: page.groups.find(group => group.id === modelData) ?? { title: "", note: "", icon: "", enabled: false }

                    toggle: true
                    text: group.title
                    description: group.note
                    previewHeight: Kirigami.Units.gridUnit * 4
                    badgeCorner: Qt.TopRightCorner
                    onHoveredChanged: if (hovered) groupCards.looked = modelData
                    onActiveFocusChanged: if (activeFocus) groupCards.looked = modelData
                    onChosen: MenuLayout.setEnabled(modelData, checked)
                    Binding { target: groupCard; property: "checked"; value: groupCard.group.enabled }

                    // The tile is the ground of the menu.
                    Column {
                        x: -Kirigami.Units.smallSpacing / 2
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - Kirigami.Units.gridUnit * 1.4 // beside the check mark
                        opacity: groupCard.group.enabled ? 1 : 0.35
                        Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }
                        Repeater {
                            model: {
                                page.groups
                                return page._app ? MenuLayout.picture([groupCard.modelData], page._app)
                                    .filter(row => row.group === groupCard.modelData && row.kind === "entry").slice(0, 3) : []
                            }
                            MenuRow {
                                required property var modelData
                                row: modelData
                                size: Math.round(Kirigami.Units.gridUnit * 1.2)
                                pixelSize: Math.round(Kirigami.Units.gridUnit * 0.6)
                                width: parent.width
                            }
                        }
                    }
                }
            }
            ChoiceCard {
                isButton: true
                onHoveredChanged: if (hovered) groupCards.looked = ""
                text: i18n("Add an entry...")
                description: i18n("Opens an app or runs a command")
                previewHeight: Kirigami.Units.gridUnit * 4
                onChosen: ownDialog.edit(null)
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

    OwnEntryDialog { id: ownDialog }
}
