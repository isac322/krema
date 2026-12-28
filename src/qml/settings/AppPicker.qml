// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Search for an installed app, below the button that opens it.
QQC2.Popup {
    id: picker

    /// Launcher URLs not to offer.
    property var excluded: []
    property var apps: []

    signal picked(string launcher)

    function pick(index) {
        const app = list.model[index]
        if (app) {
            picked(app.launcher)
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
        apps = SettingsWindow.installedApps().filter(app => !excluded.includes(app.launcher))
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
