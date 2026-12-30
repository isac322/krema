// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of AppMenuController (production: context property).
pragma Singleton
import QtQuick

QtObject {
    // Recorded calls: [{ name, args }]. Reassigned (not mutated) so bindings notify.
    property var calls: []
    function _record(name, args) { calls = calls.concat([{ name: name, args: Array.from(args) }]) }
    function callsTo(name) { return calls.filter(c => c.name === name) }
    property bool open: false
    property string iconName: "applications-all"
    function toggle(center) { _record("toggle", arguments); open = !open }
    function close() { _record("close", arguments); open = false }

    function mayMissSearch() { return false }
    // Whichever popup is open, as in production.
    function closeAny() { _record("closeAny", arguments); open = false; if (DockStack.open) DockStack.close() }

    // Restores every property listed in _resettable to its declared value.
    readonly property var _resettable: ["calls", "open"]
    property var _defaults: ({})
    Component.onCompleted: {
        for (const k of _resettable) _defaults[k] = this[k]
    }
    function reset() {
        for (const k of _resettable) this[k] = _defaults[k]
    }
}
