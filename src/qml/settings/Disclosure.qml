// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Settings most people never need, behind a line that opens them. The default
// children are stacked below it.
//
//     Disclosure {
//         text: i18n("Fine-tune the curve")
//         description: i18n("Shape, spread and making room")
//         ColumnLayout { ... }
//     }
ColumnLayout {
    id: root

    property string text
    property string description
    property bool expanded: false
    default property alias content: column.data

    /// The user opened it, and the content has grown a little: keep it in view.
    signal unfolding()

    property bool _opened: false

    /// Opens without the animation, for whoever measures the content next.
    function openAtOnce() {
        slide.enabled = false
        expanded = true
        slide.enabled = true
    }

    // Without the animation this is the only step, so the page has to be laid
    // out before anyone scrolls it. It gets its new length after this item.
    onHeightChanged: {
        if (_opened) {
            Qt.callLater(unfolding)
            _opened = reveal.shown < 1
        }
    }

    Layout.fillWidth: true
    spacing: 0

    QQC2.AbstractButton {
        id: header

        Layout.fillWidth: true
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        activeFocusOnTab: true
        text: root.text
        Accessible.name: text
        Accessible.description: root.description
        Accessible.checkable: true
        Accessible.checked: root.expanded
        onClicked: {
            root._opened = !root.expanded
            root.expanded = !root.expanded
        }
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        padding: Kirigami.Units.smallSpacing
        background: Rectangle {
            radius: Kirigami.Units.cornerRadius
            color: Qt.alpha(Kirigami.Theme.textColor, header.down ? 0.1 : header.hovered ? 0.06 : 0)
            border.width: header.visualFocus ? 2 : 0
            border.color: Kirigami.Theme.focusColor
        }
        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                source: "arrow-right-symbolic"
                rotation: 90 * reveal.shown
            }
            QQC2.Label {
                text: header.text
                Accessible.ignored: true
            }
            QQC2.Label {
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.smallSpacing
                text: root.description
                font: Kirigami.Theme.smallFont
                color: Qt.alpha(Kirigami.Theme.textColor, 0.7)
                elide: Text.ElideRight
                Accessible.ignored: true
            }
        }
    }

    Item {
        id: reveal

        property real shown: root.expanded ? 1 : 0
        Behavior on shown {
            id: slide
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }

        Layout.fillWidth: true
        implicitHeight: (column.implicitHeight + column.y) * shown
        visible: shown > 0
        opacity: shown
        // Value bubbles may reach past the content once it is open.
        clip: shown < 1

        ColumnLayout {
            id: column
            y: Kirigami.Units.largeSpacing
            width: parent.width
            spacing: Kirigami.Units.largeSpacing * 2
        }
    }
}
