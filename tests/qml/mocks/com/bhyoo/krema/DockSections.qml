// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockSections (folders, minimized windows, Trash).
pragma Singleton
import QtQuick

QtObject {
    property bool showTrash: false
    property bool trashFull: false
    property int activateRequests: 0
    property int lastActivatedRow: -1
    function kind(row) { return -1 }
    function title(row) { return "" }
    function trashIconThemes() { return [] }
    function trashIconForTheme(theme, full) { return full ? "user-trash-full" : "user-trash" }
    function folderEntry(url, sort, display, view) { return url + "\t" + sort + "\t" + display + "\t" + view }
    function isDirectoryUrl(url) { return true }
    function folderContents(row) { return null }
    function menuEntries(row) { return [{ id: "open", text: "Open" }] }
    function triggerMenuEntry(row, id) {}
    property var droppedUrls: []
    function acceptsDrop(row) { return true }
    function dropUrls(row, urls) { droppedUrls = Array.from(urls); return true }
    function activate(row) { lastActivatedRow = row; activateRequests++ }
    property var insertedUrls: []
    property int insertedAt: -1
    function iconNameForUrl(url) { return "folder" }
    function entryCount() { return 0 }
    function isEntry(row) { return false }
    function insertUrls(position, urls) { insertedAt = position; insertedUrls = Array.from(urls) }
    function moveEntry(fromRow, toRow) {}
    function publishWindowGeometry(row, delegate) {}
    function removeEntry(row) {}
    function reset() {
        showTrash = false
        trashFull = false
        activateRequests = 0
        lastActivatedRow = -1
        droppedUrls = []
        insertedUrls = []
        insertedAt = -1
    }
}
