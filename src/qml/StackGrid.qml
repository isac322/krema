// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * A folder as a grid of icons or a list of names, in a panel.
 */
Kirigami.ShadowedRectangle {
    id: panel

    /// StackPopup.qml's root.
    required property Item popup
    property bool asList: false

    readonly property int count: popup.contents.count
    readonly property int columns: asList ? 1 : Math.max(1, Math.min(_wantedColumns, _roomForColumns))
    /// Rows the keys PageUp and PageDown move by.
    readonly property int pageRows: Math.max(1, Math.floor(view.height / view.cellHeight))

    readonly property real margin: Kirigami.Units.largeSpacing + border.width
    readonly property real cellWidth: asList ? Kirigami.Units.gridUnit * 17 : Kirigami.Units.gridUnit * 6
    readonly property real cellHeight: asList
        ? Math.round(Kirigami.Units.gridUnit * 1.9)
        : Kirigami.Units.iconSizes.huge + labelMetrics.height * 2 + Kirigami.Units.smallSpacing * 5
    readonly property int _wantedColumns: Math.max(3, Math.min(6, Math.ceil(Math.sqrt(count * 1.4))))
    readonly property int _roomForColumns: Math.floor((popup.room.width - 2 * margin - _barWidth) / cellWidth)
    readonly property int _rows: Math.ceil(count / columns)
    readonly property int _wantedRows: Math.min(_rows, asList ? 14 : 4)
    readonly property bool _scrolls: _rows > _wantedRows || _fullHeight > popup.room.height
    readonly property real _barWidth: scroll.QQC2.ScrollBar.vertical.implicitWidth
    readonly property real _fullHeight: _head + _wantedRows * cellHeight
    readonly property real _head: header.implicitHeight + Kirigami.Units.smallSpacing + 2 * margin
        + (cutNote.visible ? cutNote.implicitHeight + Kirigami.Units.smallSpacing : 0)

    implicitWidth: count > 0 ? columns * cellWidth + 2 * margin + (_scrolls ? _barWidth : 0) : Kirigami.Units.gridUnit * 18
    implicitHeight: count > 0 ? _fullHeight : _head + Kirigami.Units.gridUnit * 9

    function show(row) { view.positionViewAtIndex(row, GridView.Contain) }
    function showFirst() { view.positionViewAtBeginning() }

    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false
    radius: Math.min(DockSettings.cornerRadius, Kirigami.Units.gridUnit)
    color: Kirigami.Theme.backgroundColor
    border.width: 1
    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
    shadow.size: Kirigami.Units.gridUnit
    shadow.yOffset: 2
    shadow.color: Qt.alpha("black", 0.35)

    FontMetrics {
        id: labelMetrics
        font: Kirigami.Theme.defaultFont
    }

    // Keeps clicks beside the entries from closing the popup.
    MouseArea { anchors.fill: parent }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: panel.margin
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            id: header
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            QQC2.ToolButton {
                visible: panel.popup.contents.depth > 0
                icon.name: panel.popup.LayoutMirroring.enabled ? "go-previous-symbolic-rtl" : "go-previous-symbolic"
                display: QQC2.AbstractButton.IconOnly
                text: i18nc("@action:button", "Back")
                focusPolicy: Qt.TabFocus
                onClicked: panel.popup.back()
            }
            QQC2.Label {
                Layout.fillWidth: true
                Layout.leftMargin: Kirigami.Units.smallSpacing
                text: panel.popup.contents.title
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.weight: Font.DemiBold
            }
            QQC2.ToolButton {
                icon.name: "system-file-manager"
                display: QQC2.AbstractButton.IconOnly
                text: i18nc("@action:button", "Open in File Manager")
                focusPolicy: Qt.TabFocus
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                onClicked: DockStack.openInFileManager()
            }
        }

        QQC2.Label {
            id: cutNote
            visible: panel.popup.contents.cut
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            text: i18ncp("@info", "Only %1 item of this folder is shown. Open it in the file manager to see all.",
                "Only %1 items of this folder are shown. Open it in the file manager to see all.", panel.count)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font: Kirigami.Theme.smallFont
        }
        QQC2.ScrollView {
            id: scroll

            // The panel knows its size. Without this, a layout that has none yet makes
            // the view as high as all entries together, and it creates them all.
            implicitWidth: 0
            implicitHeight: 0
            // Still the folder before, until the next one has been read.
            opacity: panel.popup.late ? 0.4 : 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            QQC2.ScrollBar.vertical.policy: panel._scrolls ? QQC2.ScrollBar.AsNeeded : QQC2.ScrollBar.AlwaysOff

            GridView {
                id: view
                objectName: "stackGrid"
                clip: true
                model: panel.visible ? panel.popup.contents : null
                // The columns fill what there is, whatever the scroll bar takes.
                cellWidth: Math.max(1, Math.floor(width / panel.columns))
                cellHeight: panel.cellHeight
                currentIndex: panel.popup.current
                highlightFollowsCurrentItem: false
                keyNavigationEnabled: false
                boundsBehavior: Flickable.StopAtBounds
                Accessible.role: Accessible.List
                Accessible.name: panel.popup.contents.title

                delegate: Item {
                    id: cell

                    required property int index
                    required property string display
                    required property string iconName
                    required property string preview
                    required property bool isDir
                    readonly property bool current: panel.popup.current === index

                    width: view.cellWidth
                    height: view.cellHeight

                    Accessible.role: Accessible.ListItem
                    Accessible.name: display
                    Accessible.description: isDir ? i18nc("@info:whatsthis", "Folder") : ""
                    Accessible.selectable: true
                    Accessible.selected: current
                    Accessible.focusable: true
                    Accessible.focused: current && panel.popup.activeFocus
                    Accessible.onPressAction: panel.popup.activate(index)

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 2
                        radius: Kirigami.Units.cornerRadius
                        visible: cell.current
                        color: Qt.alpha(Kirigami.Theme.highlightColor, mouse.pressed ? 0.4 : 0.22)
                        border.width: 1
                        border.color: Qt.alpha(Kirigami.Theme.highlightColor, 0.7)
                    }
                    StackIcon {
                        id: icon
                        x: panel.asList ? Kirigami.Units.largeSpacing : (cell.width - width) / 2
                        y: panel.asList ? (cell.height - height) / 2 : Kirigami.Units.smallSpacing * 2
                        size: panel.asList ? Kirigami.Units.iconSizes.smallMedium : Kirigami.Units.iconSizes.huge
                        iconName: cell.iconName
                        preview: cell.preview
                    }
                    QQC2.Label {
                        anchors {
                            left: panel.asList ? icon.right : parent.left
                            right: chevron.visible ? chevron.left : parent.right
                            top: panel.asList ? parent.top : icon.bottom
                            bottom: panel.asList ? parent.bottom : undefined
                            leftMargin: panel.asList ? Kirigami.Units.largeSpacing : Kirigami.Units.smallSpacing * 1.5
                            rightMargin: Kirigami.Units.smallSpacing * 1.5
                            topMargin: panel.asList ? 0 : Kirigami.Units.smallSpacing
                        }
                        text: cell.display
                        textFormat: Text.PlainText
                        horizontalAlignment: panel.asList ? Text.AlignLeft : Text.AlignHCenter
                        verticalAlignment: panel.asList ? Text.AlignVCenter : Text.AlignTop
                        wrapMode: panel.asList ? Text.NoWrap : Text.Wrap
                        maximumLineCount: panel.asList ? 1 : 2
                        elide: panel.asList ? Text.ElideMiddle : Text.ElideRight
                        Accessible.ignored: true
                    }
                    Kirigami.Icon {
                        id: chevron
                        anchors.right: parent.right
                        anchors.rightMargin: Kirigami.Units.smallSpacing
                        anchors.verticalCenter: parent.verticalCenter
                        visible: panel.asList && cell.isDir
                        width: Kirigami.Units.iconSizes.small
                        height: width
                        source: "go-next-symbolic"
                        opacity: 0.6
                        Accessible.ignored: true
                    }
                    StackMouse {
                        id: mouse
                        popup: panel.popup
                        row: cell.index
                        picture: icon
                    }
                }
            }
        }
    }

    Kirigami.PlaceholderMessage {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: header.height / 2
        width: parent.width - Kirigami.Units.gridUnit * 3
        visible: panel.count === 0 && !panel.popup.contents.loading
        icon.name: panel.popup.contents.problem.length > 0 ? "dialog-warning-symbolic" : "folder-open-symbolic"
        text: panel.popup.contents.problem || i18nc("@info", "This folder is empty")
    }
    QQC2.BusyIndicator {
        anchors.centerIn: parent
        // Only for what takes long enough to be noticed.
        running: visible
        visible: panel.popup.late
    }
}
