// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of PreviewController (production: context property).
pragma Singleton
import QtQuick

QtObject {
    // Recorded calls: [{ name, args }]. Reassigned (not mutated) so bindings notify.
    property var calls: []
    function _record(name, args) { calls = calls.concat([{ name: name, args: Array.from(args) }]) }
    function callsTo(name) { return calls.filter(c => c.name === name) }
    property bool visible: false
    property int parentIndex: -1
    property string appName: ""
    property real contentX: 0
    property real contentY: 0
    property real contentWidth: 0
    property real contentHeight: 0
    property real maxContentLength: 10000
    property real maxContentDepth: 10000
    property real popupDistance: 0
    property bool previewHovered: false
    property bool previewKeyboardActive: false
    property bool frosted: false
    property real cornerRadius: 0
    function setCornerRadius(r) { cornerRadius = r }
    property rect panelRect: Qt.rect(0, 0, 0, 0)
    function setPanelRect(r) { panelRect = r }
    readonly property int shadowRoom: 20
    property bool listed: false
    property real itemCenter: 0
    property real lift: 0
    signal thumbnailChosen(int thumbnail)

    // Mock of MediaSession; invokables are recorded in `calls` as "media.<name>".
    readonly property QtObject media: QtObject {
        readonly property bool hasMedia: hasPlayer || hasAudio
        property bool hasPlayer: false
        property string title: ""
        property string artist: ""
        property bool playing: false
        property bool canPlayPause: true
        property bool canSeek: true
        property bool canGoPrevious: true
        property bool canGoNext: true
        property real length: 0
        property real position: 0
        property bool positionKnown: true
        property int playerCount: 1
        property int playerIndex: 0
        property bool hasAudio: false
        property bool volumeWritable: true
        property bool muted: false
        property int volume: 100
        property real track: 1
        property real player: 1

        function playPause() { _record("media.playPause", arguments); playing = !playing }
        function play() { _record("media.play", arguments); playing = true }
        function pause() { _record("media.pause", arguments); playing = false }
        function previous() { _record("media.previous", arguments) }
        function next() { _record("media.next", arguments) }
        function seekBy(s) { _record("media.seekBy", arguments) }
        function seekTo(s) { _record("media.seekTo", arguments); position = s }
        function toggleMute() { _record("media.toggleMute", arguments); muted = !muted }
        function setVolume(v) { _record("media.setVolume", arguments); volume = v }
        function adjustVolume(delta) {
            _record("media.adjustVolume", arguments)
            _exact = Math.max(0, Math.min(Math.max(100, volume), (Math.round(_exact) === volume ? _exact : volume) + delta))
            volume = Math.round(_exact)
        }
        property real _exact: 100
        function cyclePlayer(d) { _record("media.cyclePlayer", arguments) }
        function refreshPosition() { _record("media.refreshPosition", arguments) }
    }
    readonly property var _mediaDefaults: ({
        hasPlayer: false, title: "", artist: "", playing: false, canPlayPause: true, canSeek: true,
        canGoPrevious: true, canGoNext: true, length: 0, position: 0, positionKnown: true,
        playerCount: 1, playerIndex: 0, hasAudio: false, volumeWritable: true, muted: false, volume: 100, track: 1, player: 1
    })
    property int focusedThumbnailIndex: -1
    function showPreview(i, pos, ext) { _record("showPreview", arguments); parentIndex = i; visible = true }
    function movePreview(pos, ext) { _record("movePreview", arguments); return !previewHovered }
    function hidePreview() { _record("hidePreview", arguments); visible = false }
    function hidePreviewDelayed() { _record("hidePreviewDelayed", arguments) }
    // Row the item is found at when followItem() runs (-1: unchanged).
    property int followedIndex: -1
    function followItem() { if (followedIndex >= 0) parentIndex = followedIndex }
    function cancelHide() { _record("cancelHide", arguments) }
    function setPreviewHovered(v) { previewHovered = v }
    function setContentSize(w, h, along, up) {
        contentWidth = w
        contentHeight = h
        if (!previewHovered) return
        if (DockView.isVertical) contentY = along
        else contentX = along
        // Not into the dock.
        lift = Math.max(0, up)
    }
    function startPreviewKeyboardNav() { _record("startPreviewKeyboardNav", arguments); previewKeyboardActive = true; focusedThumbnailIndex = 0 }
    function endPreviewKeyboardNav() { _record("endPreviewKeyboardNav", arguments); previewKeyboardActive = false }
    function navigatePreviewThumbnail(d) { _record("navigatePreviewThumbnail", arguments) }
    function activatePreviewThumbnail() { _record("activatePreviewThumbnail", arguments) }
    function closePreviewThumbnail() { _record("closePreviewThumbnail", arguments) }
    function focusedThumbnailTitle() { return "" }
    function focusedThumbnailIsActive() { return false }
    function focusedThumbnailIsMinimized() { return false }
    property int thumbnailCount: 1
    function previewThumbnailCount() { return parentIndex >= 0 ? thumbnailCount : 0 }

    // Restores every property listed in _resettable to its declared value.
    readonly property var _resettable: ["calls", "followedIndex", "visible", "parentIndex", "appName", "contentX", "contentY", "contentWidth", "contentHeight", "maxContentLength", "maxContentDepth", "popupDistance", "previewHovered", "previewKeyboardActive", "focusedThumbnailIndex",
        "frosted", "cornerRadius", "lift", "thumbnailCount"]
    property var _defaults: ({})
    Component.onCompleted: {
        for (const k of _resettable) _defaults[k] = this[k]
    }
    function reset() {
        for (const k of _resettable) this[k] = _defaults[k]
        for (const k in _mediaDefaults) media[k] = _mediaDefaults[k]
    }
}
