// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// Lays ChoiceCards (direct children or a Repeater's) out in equal columns and
// is their accessible group. Wraps when a card would get narrower than
// `minimumCardWidth`, into lines as even as possible on one grid: 7 cards go
// 7 or 4 + 3. Three or more cards always get at least three columns, and no
// card is left alone on the last line, so 4 cards stay on one line; cards get
// narrower than the minimum for that. Lines start at the leading edge.
//
//     ChoiceRow {
//         name: i18n("Zoom style")
//         ChoiceCard { ... }
//         ChoiceCard { ... }
//     }
Item {
    id: root

    /// Accessible name of the group; not drawn.
    property string name
    /// Most cards on one line; 0 puts all of them on one line if they fit.
    property int columns: 0
    property real spacing: Kirigami.Units.largeSpacing
    property real minimumCardWidth: Kirigami.Units.gridUnit * 7
    property real maximumCardWidth: Kirigami.Units.gridUnit * 24

    // A Repeater puts its cards in their place after it has added them.
    property int _revision: 0
    onChildrenChanged: Qt.callLater(() => { ++_revision })

    readonly property var _cards: {
        const revision = _revision
        const result = []
        for (let i = 0; i < children.length; ++i) {
            const child = children[i]
            // Everything is invisible while the page is hidden; keep the
            // layout then.
            if (child.chosen !== undefined && (child.visible || !visible)) {
                result.push(child)
            }
        }
        return result
    }
    readonly property int _columnCount: {
        const count = _cards.length
        const most = Math.min(count, columns > 0 ? columns : count,
            Math.floor((width + spacing) / (minimumCardWidth + spacing)))
        if (count < 3) {
            return Math.max(1, most)
        }
        for (let fitting = Math.max(3, most); fitting >= 3; --fitting) {
            // Fewest columns that need no more lines than `fitting`.
            const even = Math.max(3, Math.ceil(count / Math.ceil(count / fitting)))
            if (count % even !== 1) {
                return even
            }
        }
        // Too narrow for a grid without a lone card: squeeze in more columns.
        let squeezed = Math.max(3, most) + 1
        while (squeezed < count && count % squeezed === 1) {
            ++squeezed
        }
        return Math.min(count, squeezed)
    }
    readonly property real _cardWidth: Math.max(0, Math.min(maximumCardWidth,
        Math.floor((width - (_columnCount - 1) * spacing) / _columnCount)))

    function _cardX(index) {
        const x = Math.round((index % _columnCount) * (_cardWidth + spacing))
        return LayoutMirroring.enabled ? width - x - _cardWidth : x
    }

    function _lineHeight(line) {
        let height = 0
        const end = Math.min(_cards.length, (line + 1) * _columnCount)
        for (let i = line * _columnCount; i < end; ++i) {
            // A Repeater may be removing the card.
            height = Math.max(height, _cards[i] ? _cards[i].implicitHeight : 0)
        }
        return height
    }

    function _lineY(line) {
        let y = 0
        for (let i = 0; i < line; ++i) {
            y += _lineHeight(i) + spacing
        }
        return y
    }

    function _place() {
        for (let i = 0; i < _cards.length; ++i) {
            const card = _cards[i]
            const index = i
            card.width = Qt.binding(() => root._cardWidth)
            card.height = Qt.binding(() => root._lineHeight(Math.floor(index / root._columnCount)))
            card.x = Qt.binding(() => root._cardX(index))
            card.y = Qt.binding(() => root._lineY(Math.floor(index / root._columnCount)))
        }
    }

    on_CardsChanged: _place()
    Component.onCompleted: _place()

    implicitWidth: Kirigami.Units.gridUnit * 24
    implicitHeight: {
        const lines = Math.ceil(_cards.length / _columnCount)
        return lines > 0 ? _lineY(lines) - spacing : 0
    }
    Layout.fillWidth: true

    Accessible.role: Accessible.Grouping
    Accessible.name: name

    // Arrow keys move between the cards; Space or Return selects.
    Keys.onPressed: event => {
        const direction = event.key === Qt.Key_Right ? 1 : event.key === Qt.Key_Left ? -1 : 0
        const index = _cards.findIndex(card => card.activeFocus)
        const next = _cards[index + (LayoutMirroring.enabled ? -direction : direction)]
        if (direction !== 0 && index >= 0 && next) {
            next.forceActiveFocus(Qt.TabFocusReason)
            event.accepted = true
        }
    }
}
