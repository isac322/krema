// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "menurows.js" as MenuRows

// The entries of a group of the right-click menu: a switch for each, and a
// drag to order them. Those that can be under More are in two lists, and a drag
// also takes them from one to the other. Nothing is written before the release.
Item {
    id: list

    /// A group of MenuLayout.groups.
    required property var group
    signal ownEdited(var entry)

    readonly property bool _hasPlaces: group.entries.some(entry => entry.place !== "")
    readonly property bool _isOwn: group.id === "own"
    readonly property bool _canMove: group.entries.length > 1
    readonly property real _rowHeight: Math.round(Kirigami.Units.gridUnit * 2.5)
    readonly property real _headingHeight: Math.round(Kirigami.Units.gridUnit * 1.7)

    Layout.fillWidth: true
    implicitHeight: _drawn.height
    Accessible.role: Accessible.List
    Accessible.name: i18nc("@title:group menu entries", "Entries")

    // --- Order ---

    readonly property var _lists: {
        const inPlace = place => group.entries.filter(entry => entry.place === place).map(entry => entry.id)
        return _hasPlaces ? { menu: inPlace("menu"), more: inPlace("more") } : { "": inPlace("") }
    }
    /// { id, place, index } of the entry in the hand, where it would be dropped.
    property var held: null
    property real _heldY: 0
    property var _slots: []

    function _withHeld(id, place, index) {
        const result = {}
        for (const name in _lists) {
            result[name] = _lists[name].filter(other => other !== id)
            if (name === place) result[name].splice(index, 0, id)
        }
        return result
    }
    readonly property var _drawn: _placed(held ? _withHeld(held.id, held.place, held.index) : _lists)
    function _placed(lists) {
        const result = { y: {}, headings: {}, empty: {}, height: 0 }
        let y = 0
        for (const place in lists) {
            if (_hasPlaces) {
                result.headings[place] = y
                y += _headingHeight
            }
            if (lists[place].length === 0) {
                result.empty[place] = y
                y += _rowHeight
            }
            for (const id of lists[place]) {
                result.y[id] = y
                y += _rowHeight
            }
        }
        result.height = y
        return result
    }

    function _entry(id) { return group.entries.find(entry => entry.id === id) }
    function _write(id, place, index) {
        const all = group.entries.map(entry => entry.id)
        const order = _withHeld(id, place, index)[place]
        const target = order.length > 1 ? MenuRows.indexAmong(all, order, id) : all.indexOf(id)
        if (target === all.indexOf(id) && place === _entry(id).place) return
        MenuLayout.moveEntry(id, target, place)
        list.Accessible.announce(i18n("Moved %1 to position %2", _entry(id)?.text ?? "", index + 1), Accessible.Polite)
    }
    function step(id, steps) {
        const place = _entry(id).place
        const index = _lists[place].indexOf(id) + steps
        if (index >= 0 && index < _lists[place].length) return _write(id, place, index)
        // Past the end of one list is the other one.
        if (place === "menu" && steps > 0) _write(id, "more", 0)
        else if (place === "more" && steps < 0) _write(id, "menu", _lists.menu.length)
    }
    function _drag(id, y) {
        if (!held) {
            const slots = []
            const others = _withHeld(id, null, 0)
            for (const place in others) {
                for (let index = 0; index <= others[place].length; ++index) {
                    slots.push({ id: id, place: place, index: index, y: _placed(_withHeld(id, place, index)).y[id] })
                }
            }
            _slots = slots
        }
        _heldY = Math.max(0, Math.min(height - _rowHeight, y))
        const closest = _slots.reduce((best, slot) => Math.abs(slot.y - _heldY) < Math.abs(best.y - _heldY) ? slot : best)
        if (!held || held.place !== closest.place || held.index !== closest.index) held = closest
    }
    function _drop() {
        const slot = held
        held = null
        _write(slot.id, slot.place, slot.index)
    }
    on_ListsChanged: {
        held = null // its places are those of the old lists
        _sync()
    }

    property bool _glides: false
    Timer { interval: 50; running: true; onTriggered: list._glides = true }
    component Glide: NumberAnimation { duration: Kirigami.Units.shortDuration * 1.5; easing.type: Easing.OutCubic }

    Repeater {
        model: list._hasPlaces ? [
            { place: "menu", text: i18nc("@option where a menu entry is", "In the menu itself"), empty: i18n("Drag an entry here to have it one click closer") },
            { place: "more", text: i18nc("@option where a menu entry is: in the submenu More", "Under More"), empty: i18n("Without an entry here there is no More in the menu") }
        ] : []
        Item {
            id: section
            required property var modelData
            readonly property bool isEmpty: list._drawn.empty[modelData.place] !== undefined
            width: list.width
            height: list._headingHeight
            y: list._drawn.headings[modelData.place] ?? 0
            Behavior on y { enabled: list._glides; Glide {} }
            QQC2.Label {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: section.modelData.text
                font.pointSize: Kirigami.Theme.smallFont.pointSize
                font.weight: Font.DemiBold
                opacity: 0.7
                Accessible.role: Accessible.Heading
            }
            QQC2.Label {
                visible: section.isEmpty
                y: parent.height
                width: parent.width
                height: list._rowHeight
                verticalAlignment: Text.AlignVCenter
                text: section.modelData.empty
                font: Kirigami.Theme.smallFont
                elide: Text.ElideRight
                opacity: 0.7
            }
        }
    }

    ListModel { id: keys }
    function _sync() {
        const wanted = group.entries.map(entry => entry.id)
        for (let i = keys.count - 1; i >= 0; --i) if (!wanted.includes(keys.get(i).key)) keys.remove(i)
        // Tab goes through the entries in the order of the lists.
        const order = [].concat(...Object.values(_lists))
        order.forEach((key, index) => {
            let from = index
            while (from < keys.count && keys.get(from).key !== key) ++from
            if (from >= keys.count) keys.insert(index, { key: key })
            else if (from !== index) keys.move(from, index, 1)
        })
    }
    Component.onCompleted: _sync()

    Repeater {
        id: rows
        model: keys

        Item {
            id: row

            required property string key
            required property int index
            readonly property var _kept: ({})
            readonly property var entry: _kept.entry = list._entry(key) ?? _kept.entry
            readonly property bool isHeld: list.held?.id === key

            width: list.width
            height: list._rowHeight
            y: isHeld ? list._heldY : list._drawn.y[key] ?? 0
            z: isHeld ? 2 : 0
            Behavior on y { enabled: list._glides && !row.isHeld; Glide {} }

            function focusSwitch() { onSwitch.forceActiveFocus(Qt.TabFocusReason) }

            Keys.onShortcutOverride: event => event.accepted = isHeld && event.key === Qt.Key_Escape
            Keys.onPressed: event => {
                const steps = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1 : 0
                if (event.key === Qt.Key_Escape && isHeld) list.held = null
                else if (steps !== 0 && event.modifiers & (Qt.AltModifier | Qt.ControlModifier)) list.step(key, steps)
                else if (steps !== 0 && rows.itemAt(index + steps)) rows.itemAt(index + steps).focusSwitch()
                else if (event.key === Qt.Key_Delete) list._isOwn ? MenuLayout.removeOwn(key) : MenuLayout.setEnabled(key, false)
                else return
                event.accepted = true
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                anchors.leftMargin: -Kirigami.Units.smallSpacing
                anchors.rightMargin: anchors.leftMargin
                radius: 6
                color: row.isHeld ? Kirigami.Theme.backgroundColor : Qt.alpha(Kirigami.Theme.textColor, rowHover.hovered && !list.held ? 0.05 : 0)
                border.width: row.isHeld ? 1 : 0
                border.color: Kirigami.Theme.highlightColor
            }
            HoverHandler { id: rowHover }

            RowLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.largeSpacing

                Kirigami.Icon {
                    id: grip
                    visible: list._canMove
                    implicitWidth: Kirigami.Units.iconSizes.small
                    implicitHeight: implicitWidth
                    source: "handle-sort"
                    fallback: "application-menu-symbolic"
                    opacity: rowHover.hovered || row.isHeld ? 0.9 : 0.45
                }
                Kirigami.Icon {
                    implicitWidth: Kirigami.Units.iconSizes.smallMedium
                    implicitHeight: implicitWidth
                    source: row.entry.icon
                    fallback: "application-x-executable"
                    opacity: row.entry.enabled ? 1 : 0.4
                }
                ColumnLayout {
                    id: texts
                    Layout.fillWidth: true
                    spacing: 0
                    QQC2.Label {
                        Layout.fillWidth: true
                        text: row.entry.text
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        opacity: row.entry.enabled ? 1 : 0.6
                        Accessible.ignored: true
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        // Not what the group says already.
                        visible: text.length > 0 && text !== list.group.note
                        text: row.entry.note
                        elide: Text.ElideRight
                        font: Kirigami.Theme.smallFont
                        opacity: 0.7
                        Accessible.ignored: true
                    }
                }
                StageButton {
                    visible: list._hasPlaces
                    focusPolicy: Qt.TabFocus
                    text: row.entry.place === "more" ? i18nc("@action:button", "Show in the menu itself") : i18nc("@action:button", "Put under More")
                    icon.name: row.entry.place === "more" ? "go-top-symbolic" : "go-bottom-symbolic"
                    Accessible.name: i18nc("@action:button %1 is what the button does, %2 a menu entry", "%1: %2", text, row.entry.text)
                    onClicked: {
                        const place = row.entry.place === "more" ? "menu" : "more"
                        list._write(row.key, place, place === "menu" ? list._lists.menu.length : 0)
                    }
                }
                StageButton {
                    visible: list._isOwn
                    focusPolicy: Qt.TabFocus
                    text: i18nc("@action:button", "Change")
                    icon.name: "document-edit-symbolic"
                    Accessible.name: i18nc("@action:button %1 is what the button does, %2 a menu entry", "%1: %2", text, row.entry.text)
                    onClicked: list.ownEdited(row.entry)
                }
                StageButton {
                    visible: list._isOwn
                    focusPolicy: Qt.TabFocus
                    text: i18nc("@action:button", "Delete")
                    icon.name: "edit-delete-symbolic"
                    Accessible.name: i18nc("@action:button %1 is what the button does, %2 a menu entry", "%1: %2", text, row.entry.text)
                    onClicked: MenuLayout.removeOwn(row.key)
                }
                QQC2.Switch {
                    id: onSwitch
                    onActiveFocusChanged: if (!activeFocus && row.isHeld) list.held = null
                    visible: list.group.entries.length > 1 || list._isOwn
                    checked: row.entry.enabled
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: row.entry.text
                    Accessible.description: [row.entry.note, list._canMove ? i18n("Alt with an arrow key moves it.") : ""].filter(text => text.length > 0).join(". ")
                    onToggled: {
                        const requested = checked
                        checked = Qt.binding(() => row.entry.enabled)
                        MenuLayout.setEnabled(row.key, requested)
                    }
                }
            }

            // From anywhere before the buttons.
            MouseArea {
                property real pressY: 0
                property bool dragging: false
                x: LayoutMirroring.enabled ? texts.x : 0
                width: LayoutMirroring.enabled ? parent.width - x : texts.x + texts.width
                height: parent.height
                enabled: list._canMove
                preventStealing: true
                cursorShape: row.isHeld ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                onPressed: mouse => {
                    pressY = mouse.y
                    dragging = false
                    row.focusSwitch()
                }
                onPositionChanged: mouse => {
                    if (!pressed) return
                    if (!dragging) {
                        if (Math.abs(mouse.y - pressY) < Application.styleHints.startDragDistance) return
                        dragging = true
                    } else if (!row.isHeld) {
                        return // canceled
                    }
                    list._drag(row.key, mapToItem(list, 0, mouse.y).y - pressY)
                }
                onReleased: if (row.isHeld) list._drop()
                onCanceled: if (row.isHeld) list.held = null
            }
        }
    }
}
