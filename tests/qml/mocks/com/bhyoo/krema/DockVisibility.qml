// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockVisibilityController (production: context property).
pragma Singleton
import QtQuick

QtObject {
    // Recorded calls: [{ name, args }]. Reassigned (not mutated) so bindings notify.
    property var calls: []
    function _record(name, args) { calls = calls.concat([{ name: name, args: Array.from(args) }]) }
    function callsTo(name) { return calls.filter(c => c.name === name) }
    property bool dockVisible: true
    // App ids whose attention reveals the dock (production: keys by launcher URL)
    property var attentionApps: []
    function isAttentionPending(launcherUrl, appId) { return attentionApps.includes(appId) }
    property bool hovered: false
    property bool interacting: false
    property bool keyboardActive: false
    property bool dragActive: false
    property rect panelRect
    property var extraInputRects: []
    property int panelReports: 0
    function setPanelRect(x, y, w, h, extra) { panelRect = Qt.rect(x, y, w, h); extraInputRects = extra; ++panelReports }
    property var restExtent: null
    function setRestExtent(start, length, thickness) { restExtent = { start: start, length: length, thickness: thickness } }
    function setHovered(v) { _record("setHovered", arguments); hovered = v }
    function setInteracting(v) { _record("setInteracting", arguments); interacting = v }
    function setKeyboardActive(v) { _record("setKeyboardActive", arguments); keyboardActive = v }
    signal pointerMovedDuringKeyboardNavigation()

    // Production: holds the interaction lock and the keyboard grab for the drag.
    function setDragActive(v) { _record("setDragActive", arguments); dragActive = v; interacting = v }

    // Restores every property listed in _resettable to its declared value.
    readonly property var _resettable: ["calls", "dockVisible", "attentionApps", "hovered", "interacting", "keyboardActive", "dragActive", "panelRect", "restExtent", "extraInputRects", "panelReports"]
    property var _defaults: ({})
    Component.onCompleted: {
        for (const k of _resettable) _defaults[k] = this[k]
    }
    function reset() {
        for (const k of _resettable) this[k] = _defaults[k]
    }
}
