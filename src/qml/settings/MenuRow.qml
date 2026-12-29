// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import "menurows.js" as MenuRows

// One row of a pictured menu, drawn like the style draws it in a real one.
// `row` comes from MenuLayout.picture().
Item {
    id: root

    required property var row
    /// Height of an entry.
    property real size: Kirigami.Units.gridUnit * 1.6
    property int pixelSize: Math.round(size * 0.46)
    /// Bars in place of the texts, for a menu too small to read.
    property bool bars: false
    /// Its submenu is open.
    property bool open: false

    readonly property bool _isEntry: row.kind === "entry"
    readonly property bool _opensMenu: _isEntry && (row.submenu === true || (row.more?.length ?? 0) > 0)
    readonly property bool _hasIcon: (row.icon ?? "").length > 0
    readonly property real _inset: size * 0.26 // of the lines and titles
    readonly property real _iconStart: size * 0.6
    readonly property real _iconSize: Math.round(size * 0.56)
    readonly property real _textStart: _iconStart + _iconSize + size * 0.2
    readonly property color _ink: Kirigami.Theme.textColor
    readonly property real _labelStart: row.kind === "section" ? _inset : _textStart
    // Beside the text, for the arrow of a submenu.
    readonly property real _end: _inset * (_opensMenu ? 3 : 1)
    /// Place of a part that begins @p start after the edge where a line begins.
    function _at(start, width) { return LayoutMirroring.enabled ? root.width - start - width : start }

    /// Width that shows the whole text.
    readonly property real wantedWidth: row.kind === "separator" ? 0
        : _labelStart + label.implicitWidth + _inset + _end

    height: MenuRows.rowHeight(row) * size

    Rectangle {
        visible: root.open
        anchors.fill: parent
        anchors.leftMargin: root.size * 0.12
        anchors.rightMargin: anchors.leftMargin
        radius: 4
        color: Qt.alpha(Kirigami.Theme.highlightColor, 0.3)
        border.width: 1
        border.color: Kirigami.Theme.highlightColor
    }

    Kirigami.Icon {
        visible: root._isEntry && root._hasIcon
        x: root._at(root._iconStart, width)
        anchors.verticalCenter: parent.verticalCenter
        width: root._iconSize
        height: width
        source: root.row.icon ?? ""
        fallback: "application-x-executable"
    }

    QQC2.Label {
        id: label

        visible: !root.bars && root.row.kind !== "separator"
        x: root._at(root._labelStart, width)
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, root.width - root._labelStart - root._end)
        text: root.row.text ?? ""
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.pixelSize: root.pixelSize
        font.weight: root._isEntry ? root.row.bold ? Font.Bold : Font.Normal : Font.Bold
        color: root._ink
        opacity: root._isEntry ? 1 : root.row.kind === "title" ? 0.5 : 0.7
        Accessible.ignored: true
    }
    Rectangle {
        visible: root.bars && root.row.kind !== "separator"
        x: root._at(root._labelStart, width)
        anchors.verticalCenter: parent.verticalCenter
        // As long as the text would be.
        width: Math.min(root.width - root._labelStart - root._inset, (root.row.text ?? "").length * root.size * 0.26)
        height: Math.max(1, Math.round(root.size * 0.3))
        radius: height / 2
        color: Qt.alpha(root._ink, root._isEntry ? 0.5 : 0.3)
    }

    // Separator, also behind the title of a section.
    Rectangle {
        visible: root.row.kind === "separator" || root.row.kind === "section" && !root.bars
        readonly property real start: root.row.kind === "section" ? root._labelStart + label.width + root._inset * 0.8 : root._inset
        x: root._at(start, width)
        anchors.verticalCenter: parent.verticalCenter
        width: root.width - start - root._inset
        height: 1
        color: Qt.alpha(root._ink, 0.2)
    }

    Kirigami.Icon {
        visible: root._opensMenu && !root.bars
        anchors.right: parent.right
        anchors.rightMargin: root._inset
        anchors.verticalCenter: parent.verticalCenter
        width: Math.round(root.size * 0.45)
        height: width
        source: LayoutMirroring.enabled ? "go-previous-symbolic" : "go-next-symbolic"
        color: root._ink
        isMask: true
    }
}
