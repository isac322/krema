// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import "menurows.js" as MenuRows

// Rows of a pictured menu on the ground of a menu, as large as they need.
Rectangle {
    id: slip

    property var rows: []
    /// Height of an entry.
    property real size: Kirigami.Units.gridUnit
    property bool bars: false
    property real maximumWidth: Infinity
    readonly property var _places: MenuRows.place(rows)

    /// Width for the widest of the rows.
    readonly property real wantedWidth: {
        let widest = 0
        for (let i = 0; i < repeater.count; ++i) widest = Math.max(widest, repeater.itemAt(i)?.wantedWidth ?? 0)
        return widest
    }

    Kirigami.Theme.inherit: false
    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    width: Math.min(maximumWidth, wantedWidth)
    height: _places.height * size
    radius: Math.min(5, size * 0.2)
    color: Kirigami.Theme.backgroundColor
    border.width: 1
    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)

    Repeater {
        id: repeater
        model: slip.rows
        MenuRow {
            required property var modelData
            row: modelData
            size: slip.size
            bars: slip.bars
            y: (slip._places.y[modelData.key] ?? 0) * slip.size
            width: slip.width
        }
    }
}
