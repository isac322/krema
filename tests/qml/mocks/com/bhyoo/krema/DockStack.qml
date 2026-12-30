// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of StackPopupController (production: per-engine singleton). The popup is
// placed over the middle of the anchor, as large as it wants to be.
pragma Singleton
import QtQuick
import krema.test

QtObject {
    id: root

    property var calls: []
    function _record(name, args) { calls = calls.concat([{ name: name, args: Array.from(args) }]) }
    function callsTo(name) { return calls.filter(c => c.name === name) }

    property bool open: false
    property bool revealed: false
    property string itemId: ""
    property int view: 0
    readonly property TestFolder contents: TestFolder {}
    property size room: Qt.size(800, 600)
    property real anchor: 400
    property rect popupRect: Qt.rect(0, 0, 0, 0)
    property var dragged: []
    /// The popup, for its preferred size.
    property Item popup: null

    signal itemChanged()
    signal hidden()
    signal dragStarted()

    // As the user sees it: opened on a folder with these names.
    function showFolder(names, how) {
        itemId = "stack:file:///folder"
        view = how
        contents.fill(names)
        itemChanged()
        open = true
        revealed = true
    }
    function placeAgain() {
        const w = Math.min(room.width, popup.preferredWidth)
        const h = Math.min(room.height, popup.preferredHeight)
        popupRect = Qt.rect(Math.max(0, anchor - w / 2), 600 - h, w, h)
    }
    function show(id, center) { _record("show", arguments); itemId = id; open = true }
    function close() { _record("close", arguments); open = false; revealed = false; itemId = "" }
    function closeAny() { close() }
    function activate(token) {
        _record("activate", arguments)
        const row = contents.rowOf(token)
        if (contents.entry(row).isDir) contents.enter(row)
    }
    function openInFileManager() { _record("openInFileManager", arguments) }
    function dragOut(token, picture, hotSpot) { _record("dragOut", [token]); dragStarted() }
    function draggedUrls() { return dragged }
    // Another file has the name of the dragged one by the time of the drop.
    property bool replaced: false
    function releaseDragged(act) { _record("releaseDragged", []); if (!replaced) act(dragged) }

    readonly property var _resettable: ["calls", "open", "revealed", "itemId", "view", "room", "anchor", "dragged", "replaced"]
    property var _defaults: ({})
    Component.onCompleted: {
        for (const k of _resettable) _defaults[k] = this[k]
    }
    function reset() {
        for (const k of _resettable) this[k] = _defaults[k]
    }
}
