// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of KremaSettings (KConfigXT). Defaults mirror src/config/krema.kcfg.
pragma Singleton
import QtQuick

QtObject {
    // 0=Top, 1=Bottom, 2=Left, 3=Right
    property int edge: 1
    property bool floating: true
    property int floatingMargin: 8
    // 0 = Panel Inherit, 1 = Transparent, 2 = Tinted, 3 = Acrylic, 4 = Liquid Glass
    property int backgroundStyle: 0
    property real backgroundOpacity: 0.6
    property int acrylicBlur: 30
    property real glassDiffusion: 0.5
    property int glassCornerRadius: -1
    // 0 = Round, 1 = Smooth
    property int cornerShape: 0
    property int glassCornerShape: 1
    property bool useAccentColor: false
    property bool useSystemColor: true
    property string tintColor: "#1e3a5f"
    property bool iconNormalization: true
    property int iconSize: 48
    property int iconSpacing: 4
    property real maxZoomFactor: 1.6
    // 0 = Parabolic (neighbours move aside), 1 = InPlace
    property bool shrinkToFit: true
    property int zoomStyle: 0
    property real zoomSpreadFactor: 1.2
    // 0 = Bell, 1 = Dome, 2 = Straight, 3 = Custom, with the control points in percent
    property int zoomShape: 0
    property list<int> zoomCurve: []
    // 0 = Natural, 1 = Quick, 2 = Relaxed, 3 = Instant, 4 = Custom
    property int zoomAnimationPreset: 0
    // Custom preset timing (unscaled ms) and easing indices (see ZoomAnimationProfile).
    property int zoomInDuration: 180
    property int zoomOutDuration: 240
    property int zoomInEasing: 3
    property int zoomOutEasing: 3
    property int zoomFollowDelay: 70
    property real iconOpacityActive: 1.0
    property real iconOpacityInactive: 0.8
    property real iconOpacityMinimized: 0.5
    property real iconScale: 1.0
    property int cornerRadius: 12
    // Floating gap reference: 0 = Screen edge, 1 = Panels (always-visible, space-reserving panels)
    property int floatingMarginReference: 1
    property bool reserveScreenSpace: true
    // 0 = Always visible, 1 = Auto hide, 2 = Dodge windows
    property int visibilityMode: 0
    property bool dodgeActiveOnly: false
    property int showDelay: 200
    property int hideDelay: 400
    property int revealTriggerLocation: 0
    property bool revealOnMinimize: false
    property bool revealOnAttention: false
    // Seconds; 0 = until the attention is cleared
    property int attentionRevealDuration: 5
    property var pinnedLaunchers: ["dolphin", "konsole", "kate", "firefox", "systemsettings"].map(app => "applications:" + app + ".desktop")
    property bool separateLaunchers: false
    property bool separateRest: false
    property int dividerMargin: 27
    property bool dividerMarginsSeparate: false
    property bool dividerMarginsSet: false
    property int launchersDividerMargin: 27
    property int restDividerMargin: 27
    property bool showRecentApps: false
    property int recentAppsCount: 3
    property int menuRecentCount: 5
    property var recentAppsExcluded: []
    property bool showTrash: false
    property bool showMinimizedWindows: false
    property int trashSlot: -1
    property var dockFolders: []
    property bool appMenuEnabled: false
    // 0 = Start, 1 = End of the dock
    property int appMenuPosition: 0
    property int attentionAnimation: 2
    property int attentionAnimationDuration: 5
    property real otherDesktopOpacity: 0.4
    property bool borderEnabled: false
    property int borderWidth: 1
    // 0 = System header, 1 = Accent, 2 = Custom
    property int borderColorSource: 1
    property string borderColor: "#80ffffff"
    property bool previewEnabled: true
    property bool previewMediaControls: true
    property bool backgroundPlayers: true
    property int previewHoverDelay: 500
    property int previewHideDelay: 200
    property int singleWindowClickAction: 0
    property int groupedWindowClickAction: 0
    property int previewThumbnailSize: 240
    property int previewStyle: 0
    property int previewOpenMotion: 0
    property int previewSwitchMotion: 0
    property int previewWindowMotion: 0
    property int previewPickMotion: 0
    property int previewMotionSpeed: 100
    property string language: ""
    property bool shadowEnabled: false
    property int shadowElevation: 15
    property int shadowIconElevation: 0
    property int shadowLightX: 0
    property int shadowLightY: -150
    property int shadowLightZ: 500
    property real shadowLightRadius: 5.0
    property color shadowColor: "#80000000"
    property real shadowIntensity: 0.3

    // Restores every property listed in _resettable to its declared value.
    readonly property var _resettable: ["language", "edge", "visibilityMode", "dodgeActiveOnly", "showDelay", "hideDelay", "revealTriggerLocation",
        "revealOnMinimize", "revealOnAttention", "attentionRevealDuration", "floating", "floatingMargin", "backgroundStyle", "backgroundOpacity", "acrylicBlur", "glassDiffusion", "glassCornerRadius", "cornerShape", "glassCornerShape", "useAccentColor", "useSystemColor", "tintColor", "iconNormalization", "iconSize", "iconSpacing", "shrinkToFit", "maxZoomFactor", "zoomStyle", "zoomSpreadFactor", "zoomShape", "zoomCurve", "zoomAnimationPreset", "zoomInDuration", "zoomOutDuration", "zoomInEasing", "zoomOutEasing", "zoomFollowDelay", "iconOpacityActive", "iconOpacityInactive", "iconOpacityMinimized", "iconScale", "cornerRadius", "floatingMarginReference", "reserveScreenSpace", "pinnedLaunchers", "separateLaunchers", "separateRest", "dividerMargin", "dividerMarginsSeparate", "dividerMarginsSet", "launchersDividerMargin", "restDividerMargin", "showMinimizedWindows", "showRecentApps", "recentAppsCount", "recentAppsExcluded", "showTrash", "trashSlot", "dockFolders", "appMenuEnabled", "appMenuPosition", "attentionAnimation", "attentionAnimationDuration", "otherDesktopOpacity", "borderEnabled", "borderWidth", "borderColorSource", "borderColor", "previewEnabled", "previewHoverDelay", "previewHideDelay", "singleWindowClickAction", "groupedWindowClickAction", "previewThumbnailSize", "previewStyle", "previewOpenMotion", "previewSwitchMotion", "previewWindowMotion", "previewPickMotion", "previewMotionSpeed", "previewMediaControls", "backgroundPlayers", "shadowEnabled", "shadowElevation", "shadowIconElevation", "shadowLightX", "shadowLightY", "shadowLightZ", "shadowLightRadius", "shadowColor", "shadowIntensity"]
    property var _defaults: ({})
    Component.onCompleted: {
        for (const k of _resettable) _defaults[k] = this[k]
    }
    function reset() {
        for (const k of _resettable) this[k] = _defaults[k]
    }
}
