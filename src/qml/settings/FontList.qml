// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// The installed fonts, each with digits written in it: that is what a badge
// shows, and a symbol font cannot write its own name. Opens above or below the
// item that holds it, where there is room.
QQC2.Popup {
    id: root

    property string current
    signal picked(string family)

    width: Kirigami.Units.gridUnit * 16
    height: Kirigami.Units.gridUnit * 16
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? parent.height : 0
    margins: Kirigami.Units.largeSpacing
    padding: 1
    focus: true

    onOpened: {
        list.currentIndex = Math.max(0, list.model.indexOf(current))
        list.positionViewAtIndex(list.currentIndex, ListView.Center)
        list.forceActiveFocus(Qt.PopupFocusReason)
    }

    contentItem: ListView {
        id: list

        clip: true
        // Names a decoration can store.
        model: root.visible ? Qt.fontFamilies().filter(family => family.length <= 64 && !/[;=]/.test(family)) : []
        QQC2.ScrollBar.vertical: QuietScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: i18nc("@label typeface", "Font")

        Keys.onReturnPressed: choose(currentIndex)
        Keys.onEnterPressed: choose(currentIndex)
        Keys.onSpacePressed: choose(currentIndex)

        function choose(index) {
            if (index >= 0) root.picked(model[index])
            root.close()
        }

        delegate: QQC2.ItemDelegate {
            id: entry

            required property string modelData
            required property int index

            width: ListView.view.width
            text: modelData
            highlighted: ListView.isCurrentItem
            onClicked: list.choose(index)

            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing
                QQC2.Label {
                    Layout.fillWidth: true
                    text: entry.text
                    color: entry.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                    elide: Text.ElideRight
                    Accessible.ignored: true
                }
                QQC2.Label {
                    text: "123"
                    font.family: entry.modelData
                    color: entry.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                    Accessible.ignored: true
                }
            }
        }
    }
}
