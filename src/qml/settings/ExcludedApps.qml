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

            AppPicker {
                id: picker
                excluded: DockSettings.recentAppsExcluded
                onPicked: launcher => DockSettings.recentAppsExcluded = DockSettings.recentAppsExcluded.concat([launcher])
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
