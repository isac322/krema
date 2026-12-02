// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockRecents (recently closed apps).
pragma Singleton
import QtQuick

QtObject {
    property int activateRequests: 0
    property int lastActivatedRow: -1
    signal windowAppIdDetected(string appId, string caption)
    signal windowDetectFailed(string reason)
    function activate(row) { lastActivatedRow = row; activateRequests++ }
    function menuEntries(row) { return [{ id: "open", text: "Open" }] }
    function triggerMenuEntry(row, id) {}
    function detectWindowAppId() {}
    function isExcluded(url) { return false }
    function defaultExcludedApps() { return [] }
    function appDisplayName(pattern) { return String(pattern || "") }
    function appIconName(pattern) { return "application-x-executable" }
    function reset() {
        activateRequests = 0
        lastActivatedRow = -1
    }
}
