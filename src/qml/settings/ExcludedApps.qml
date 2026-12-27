// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// The apps that are not kept in the dock after they are closed, each with its
// icon. A click takes one off the list; the button adds an installed app.
ColumnLayout {
    id: root

    /// Name the search finds this control by.
    readonly property string settingName: i18n("Apps not to keep")

    spacing: Kirigami.Units.largeSpacing
    Layout.fillWidth: true

    SettingRow {
        text: root.settingName
        description: i18n("They leave the dock with their last window")

        QQC2.Button {
            id: addButton
            text: i18nc("@action:button", "Add App…")
            icon.name: "list-add-symbolic"
            down: pressed || picker.visible
            onClicked: picker.visible ? picker.close() : picker.open()

            QQC2.Popup {
                id: picker

                property var apps: []

                function pick(index) {
                    const app = list.model[index]
                    if (app) {
                        DockSettings.recentAppsExcluded = DockSettings.recentAppsExcluded.concat([app.launcher])
                        close()
                    }
                }

                width: Kirigami.Units.gridUnit * 16
                height: Kirigami.Units.gridUnit * 18
                x: parent.width - width
                y: parent.height
                margins: Kirigami.Units.largeSpacing
                padding: Kirigami.Units.smallSpacing
                focus: true
                closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutsideParent

                onAboutToShow: {
                    apps = SettingsWindow.installedApps().filter(app => !DockSettings.recentAppsExcluded.includes(app.launcher))
                    search.clear()
                }
                onOpened: search.forceActiveFocus(Qt.PopupFocusReason)
                onClosed: apps = []

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.SearchField {
                        id: search
                        Layout.fillWidth: true
                        Accessible.name: i18n("Search applications")
                        autoAccept: false
                        onAccepted: picker.pick(list.currentIndex)
                        Keys.onDownPressed: list.incrementCurrentIndex()
                        Keys.onUpPressed: list.decrementCurrentIndex()
                    }
                    ListView {
                        id: list

                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: picker.apps.filter(app => app.name.toLowerCase().includes(search.text.trim().toLowerCase()))
                        onModelChanged: currentIndex = count > 0 ? 0 : -1
                        QQC2.ScrollBar.vertical: QuietScrollBar {}
                        Accessible.role: Accessible.List
                        Accessible.name: i18n("Applications")

                        delegate: QQC2.ItemDelegate {
                            id: entry

                            required property var modelData
                            required property int index

                            width: ListView.view.width
                            text: modelData.name
                            highlighted: ListView.isCurrentItem
                            onClicked: picker.pick(index)
                            // The style's label and tooltip would read a name as markup.
                            QQC2.ToolTip.visible: false
                            contentItem: RowLayout {
                                spacing: Kirigami.Units.largeSpacing

                                Kirigami.Icon {
                                    implicitWidth: Kirigami.Units.iconSizes.smallMedium
                                    implicitHeight: implicitWidth
                                    source: entry.modelData.icon
                                    fallback: "application-x-executable"
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: entry.text
                                    textFormat: Text.PlainText
                                    color: entry.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                                    elide: Text.ElideRight
                                    Accessible.ignored: true
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Flow {
        Layout.fillWidth: true
        visible: DockSettings.recentAppsExcluded.length > 0
        spacing: Kirigami.Units.smallSpacing

        Repeater {
            model: DockSettings.recentAppsExcluded

            QQC2.Button {
                id: chip

                required property string modelData
                readonly property var app: SettingsWindow.installedApp(modelData)

                // Not as `text`, which some styles read as markup.
                contentItem: RowLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Kirigami.Icon {
                        implicitWidth: Kirigami.Units.iconSizes.small
                        implicitHeight: implicitWidth
                        source: chip.app.icon
                        fallback: "application-x-executable"
                    }
                    QQC2.Label {
                        Layout.maximumWidth: Kirigami.Units.gridUnit * 14
                        text: chip.app.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        Accessible.ignored: true
                    }
                }
                onClicked: DockSettings.recentAppsExcluded = DockSettings.recentAppsExcluded.filter(other => other !== modelData)
                Accessible.name: i18nc("@action:button %1 is an app", "Keep %1 again", app.name)
                // Without the name, which a tooltip would read as markup.
                QQC2.ToolTip.text: i18nc("@info:tooltip", "Keep this app again")
                QQC2.ToolTip.visible: hovered || visualFocus
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }
}
