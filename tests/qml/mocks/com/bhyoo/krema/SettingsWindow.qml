// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of SettingsWindow (production: context property of the settings
// window's engine). Holds what MiniDock, DesktopStage and SettingsPage read;
// nothing here changes, so there is nothing to reset.
pragma Singleton
import QtQuick
import krema.test

QtObject {
    readonly property var previewApps: [
        { icon: "org.kde.dolphin", fallback: "system-file-manager", name: "Dolphin", state: "inactive", windows: 3, badge: 0, padding: 1.0, launcher: 0 },
        { icon: "org.kde.konsole", fallback: "utilities-terminal", name: "Konsole", state: "active", badge: 0, padding: 1.0, launcher: 1 },
        { icon: "org.kde.kate", fallback: "accessories-text-editor", name: "Kate", state: "minimized", badge: 0, padding: 0.82, launcher: 2 },
        { icon: "firefox", fallback: "org.kde.falkon", name: "Firefox", state: "inactive", windows: 2, badge: 0, padding: 1.0, launcher: 3 },
        { icon: "systemsettings", fallback: "preferences-system", name: "System Settings", state: "launcher", badge: 3, padding: 0.88, launcher: 4 }
    ]
    // The pinned ones in the order of DockSettings, and two that only run.
    readonly property var dockApps: Array.from(DockSettings.pinnedLaunchers).map((launcher, index) => {
        const app = previewApps.find(app => launcher.includes(app.icon.replace("org.kde.", "")))
        return Object.assign({}, app ?? { icon: launcher, fallback: "", name: launcher, state: "launcher", badge: 0, padding: 1.0 }, { launcher: index })
    }).concat([
        { icon: "okular", fallback: "x-office-document", name: "Okular", state: "inactive", badge: 0, padding: 1.0, launcher: -1 },
        { icon: "gwenview", fallback: "image-x-generic", name: "Gwenview", state: "inactive", badge: 3, padding: 1.0, launcher: -1 }
    ])
    property bool trashAvailable: true
    readonly property bool glassLight: false
    readonly property real blurRadius: 88
    readonly property real blurSaturation: 1.5
    readonly property bool materialDrawn: false
    readonly property color systemPanelColor: "#31363b"
    readonly property color acrylicPanelColor: "#2c2c2c"
    readonly property real acrylicColorRatio: 0.15625
    readonly property color accentPanelColor: "#3daee9"
    readonly property color customBorderColor: "#80ffffff"

    readonly property url wallpaperUrl: ""
    readonly property size screenSize: Qt.size(1920, 1080)
    readonly property real screenAspect: screenSize.width / screenSize.height

    readonly property var zoomOverrides: []
    readonly property real highestZoomFactor: 8.0
    readonly property bool canUndo: false
    readonly property bool canRedo: false
    readonly property var undoKeys: []
    readonly property var redoKeys: []
    readonly property int revision: 0

    // Only installed: its name must show as it is written.
    readonly property var markupApp: ({ icon: "org.example.markup", name: "<b>Bold</b><img src='x.png'>" })

    function installedApps() {
        return previewApps.concat([markupApp]).map(app => installedApp("applications:" + app.icon + ".desktop"))
    }

    function resolvedLaunchers(launchers) {
        return Array.from(launchers).map(launcher => launcher.split("\n").pop())
    }
    function installedApp(launcher) {
        const app = previewApps.concat([markupApp]).find(app => launcher === "applications:" + app.icon + ".desktop")
        return { launcher: launcher, name: app?.name ?? launcher, icon: app?.icon ?? "" }
    }
    signal pickedForDock(url url, bool isFolder)

    function isStyleAvailable(style) { return true }
    function unmetKWin(minimum) { return "" }
    function isDefault(keys) {
        return true
    }

    // Production SettingsWindow::zoomLayout (krema::computeDockZoom), not a copy.
    function zoomLayout(count, restStart, iconSize, spacing, boundary, boundaryGap,
                        restBackgroundStart, restBackgroundEnd, maxZoomFactor, style, spread, shape, points,
                        active, cursor, minEdge, maxEdge, endBoundary = -1, endGap = 0) {
        return ZoomLayoutEngine.zoomLayout(count, restStart, iconSize, spacing, boundary,
                                           boundaryGap, restBackgroundStart, restBackgroundEnd,
                                           maxZoomFactor, style, spread, shape, points, active, cursor,
                                           minEdge, maxEdge, endBoundary, endGap)
    }
}
