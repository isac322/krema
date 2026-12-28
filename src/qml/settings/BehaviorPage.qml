// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "dockapps.js" as DockApps
import ".."

SettingsPage {
    id: page

    title: i18n("Behavior")
    // Coaches here rather than in `hint`, which would cover the dock and the
    // edge the pointer has to reach.
    subtitle: [
        DockSettings.reserveScreenSpace ? i18n("Drag the window up to see the space the dock keeps free")
                                        : i18n("Drag the window up and it fills the screen behind the dock"),
        i18n("Touch the glowing edge and the dock comes back"),
        i18n("Drag a window over the dock and it slips away")
    ][DockSettings.visibilityMode] ?? ""
    settingKeys: ["VisibilityMode", "ReserveScreenSpace", "DodgeActiveOnly", "ShowDelay", "HideDelay",
                  "RevealTriggerLocation", "RevealOnMinimize", "RevealOnAttention", "AttentionRevealDuration",
                  "SeparateLaunchers", "ShowTrash", "TrashSlot",
                  "ShowRecentApps", "RecentAppsCount", "RecentAppsExcluded", "SingleWindowClickAction", "GroupedWindowClickAction"]

    // Settings shown only with some values of others: where a search for them
    // leads meanwhile, and why.
    hiddenSettingHints: {
        const group = i18n("Visibility")
        const whenHiding = i18n("Applies to Auto hide and Dodge windows")
        const recent = { group: i18n("Keep recently closed apps"), text: i18n("Applies while closed apps stay in the dock") }
        return {
            [i18n("Number of closed apps")]: recent,
            [i18n("Apps not to keep")]: recent,
            [i18n("Show delay")]: { group: group, text: whenHiding },
            [i18n("Hide delay")]: { group: group, text: whenHiding },
            [i18n("Reveal trigger")]: { group: group, text: whenHiding },
            [i18n("Only dodge active window")]: { group: group, text: i18n("Applies to Dodge windows") },
            [i18n("Reserve screen space")]: { group: group, text: i18n("Applies to Always visible") },
            [i18n("Trash position")]: { group: i18n("Show Trash in the dock"), text: i18n("Applies while the dock shows the Trash") }
        }
    }

    /// Never inside a Flatpak, whatever the setting says.
    readonly property bool trashShown: DockSettings.showTrash && SettingsWindow.trashAvailable

    readonly property bool canHide: DockSettings.visibilityMode !== 0
    /// Tiles picturing the dock on its edge: a side dock needs their height.
    readonly property real dockTileHeight: Kirigami.Units.gridUnit * (DockSettings.edge >= 2 ? 8 : 5)
    // How the dock marks open windows; the small pictures follow.
    readonly property bool countsWindows: Decorations.windows.shown && Decorations.windows.style === Decoration.Number
    readonly property bool dotsWindows: Decorations.windows.shown && Decorations.windows.style === Decoration.Dots
    /// Tile corner away from the dock.
    readonly property int tileBadgeCorner: DockSettings.edge === 0 ? Qt.BottomLeftCorner
        : DockSettings.edge === 2 ? Qt.TopRightCorner
        : Qt.TopLeftCorner
    readonly property bool animate: windowActive && Kirigami.Units.longDuration > 0
    /// Time the ghost pointer takes to its place before a delay starts.
    readonly property int ghostTravel: animate ? 800 : 0

    /// The option under the pointer or the keyboard focus that the stage acts
    /// out for as long.
    readonly property string stageAction: !animate ? ""
        : activateCard.previewActive ? "activate"
        : minimizeSingleCard.previewActive ? "minimize"
        : cycleCard.previewActive ? "cycle"
        : previewsCard.previewActive ? "previews"
        : minimizeGroupedCard.previewActive ? "minimizeGrouped"
        : zonesHover.hovered ? "zones" : ""
    onStageActionChanged: {
        if (stageAction.length > 0) {
            actOut(stageAction)
        } else {
            stageItem?.scenes.leaveOption()
        }
    }

    function actOut(scene) {
        const scenes = stageItem?.scenes
        if (scenes && scenes.acting !== scene) {
            scenes.actOut(scene)
        }
    }

    exactValues: [
        { key: "showDelay", label: i18n("Show delay"), from: 0, to: 2000, step: 50, decimals: 0, scale: 1,
          suffix: i18n("ms"), enabled: page.canHide, disabledReason: i18n("Applies to Auto hide and Dodge windows") },
        { key: "hideDelay", label: i18n("Hide delay"), from: 0, to: 2000, step: 50, decimals: 0, scale: 1,
          suffix: i18n("ms"), enabled: page.canHide, disabledReason: i18n("Applies to Auto hide and Dodge windows") },
        { key: "attentionRevealDuration", label: i18n("Reveal duration"), description: i18n("0 = until the app is answered"),
          from: 0, to: 60, step: 1, decimals: 0, scale: 1, suffix: i18nc("@label unit, seconds", "s"),
          enabled: page.canHide && DockSettings.revealOnAttention,
          disabledReason: page.canHide ? i18n("Turn on Show the dock when an app calls")
              : i18n("Applies to Auto hide and Dodge windows") },
        { key: "recentAppsCount", label: i18n("Number of closed apps"), from: 1, to: 10, step: 1, decimals: 0, scale: 1, suffix: "",
          enabled: DockSettings.showRecentApps, disabledReason: i18n("Turn on Keep recently closed apps") }
    ]

    // --- Drawing ---

    // Miniature app window: title bar in the Header colors with the app icon,
    // title and buttons (Breeze order: minimize, maximize, close) and content
    // matching the app: a terminal, a file manager or a text document.
    component SceneWindow: Item {
        id: win

        property real unit: 0.1
        property bool maximized: false
        property bool focused: true
        property string appIcon: "org.kde.dolphin"
        property string appFallback: "system-file-manager"
        property string windowTitle

        /// Scale of everything in the window. A window that changes its size
        /// has to bind this to something that stays.
        property real titleHeight: Math.max(5, Math.round(Math.min(height * 0.16, Kirigami.Units.gridUnit * 2 * unit)))
        readonly property real s: titleHeight * 0.3
        readonly property string kind: {
            const names = (appIcon + " " + appFallback).toLowerCase()
            if (/terminal|konsole|console|yakuake|alacritty|kitty|ghostty|wezterm|\bfoot\b/.test(names)) {
                return "terminal"
            }
            return /dolphin|file-?manager|nautilus|thunar|nemo/.test(names) ? "files" : "document"
        }
        readonly property real cornerRadius: maximized ? 0 : Math.max(2, titleHeight * 0.35)

        /// The middle of the minimize button, from the window's right edge.
        readonly property real minimizeInset: s + buttons.width * 5 / 6
        /// Whether a point (in this item) is on the maximize button.
        function overMaximizeButton(px, py) {
            const p = buttons.mapFromItem(win, px, py)
            const cell = buttons.width / 3
            return py <= titleHeight && p.x >= cell && p.x < cell * 2
        }

        Kirigami.ShadowedRectangle {
            id: windowFrame
            anchors.fill: parent
            radius: win.cornerRadius
            color: Kirigami.Theme.backgroundColor
            border.width: win.maximized ? 0 : 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            shadow.size: win.maximized ? 0 : Kirigami.Units.gridUnit * (win.focused ? 0.8 : 0.4)
            shadow.yOffset: 2
            shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4.0), 0.4)

            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false

            Kirigami.ShadowedRectangle {
                id: header
                x: windowFrame.border.width
                y: windowFrame.border.width
                width: parent.width - 2 * x
                height: win.titleHeight * (win.kind === "terminal" ? 1 : 1.9)
                radius: 0
                corners.topLeftRadius: Math.max(0, win.cornerRadius - 1)
                corners.topRightRadius: Math.max(0, win.cornerRadius - 1)
                color: Kirigami.Theme.backgroundColor

                Kirigami.Theme.colorSet: Kirigami.Theme.Header
                Kirigami.Theme.inherit: false

                Item {
                    id: titleRow
                    width: parent.width
                    height: win.titleHeight
                    opacity: win.focused ? 1 : 0.5

                    Kirigami.Icon {
                        anchors.left: parent.left
                        anchors.leftMargin: win.s
                        anchors.verticalCenter: parent.verticalCenter
                        width: win.titleHeight * 0.62
                        height: width
                        source: win.appIcon
                        fallback: win.appFallback
                    }

                    QQC2.Label {
                        anchors.centerIn: parent
                        width: parent.width - 2 * (buttons.width + win.s * 2)
                        text: win.windowTitle
                        textFormat: Text.PlainText
                        font.pixelSize: Math.max(1, win.titleHeight * 0.5)
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        color: Kirigami.Theme.textColor
                        Accessible.ignored: true
                    }

                    Row {
                        id: buttons
                        anchors.right: parent.right
                        anchors.rightMargin: win.s
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: win.s * 0.8

                        Repeater {
                            model: 3
                            delegate: Rectangle {
                                required property int index
                                width: Math.max(2, win.titleHeight * 0.42)
                                height: width
                                radius: width / 2
                                color: index === 2 ? Kirigami.Theme.negativeTextColor
                                                   : Qt.alpha(Kirigami.Theme.textColor, 0.35)
                            }
                        }
                    }
                }

                Row {
                    visible: win.kind !== "terminal"
                    anchors.top: titleRow.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: win.s
                    anchors.rightMargin: win.s
                    spacing: win.s

                    Repeater {
                        model: 2
                        delegate: Rectangle {
                            width: win.s * 2.4
                            height: Math.max(1, win.s * 1.6)
                            radius: height / 2
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.22)
                        }
                    }
                    Rectangle {
                        width: Math.max(win.s * 4, parent.width - win.s * 6.8)
                        height: Math.max(1, win.s * 1.6)
                        radius: height / 2
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
                    }
                }
            }

            Kirigami.ShadowedRectangle {
                anchors.top: header.bottom
                anchors.left: header.left
                anchors.right: header.right
                anchors.bottom: parent.bottom
                anchors.bottomMargin: windowFrame.border.width
                radius: 0
                corners.bottomLeftRadius: Math.max(0, win.cornerRadius - 1)
                corners.bottomRightRadius: Math.max(0, win.cornerRadius - 1)
                color: Kirigami.Theme.backgroundColor

                // Terminals are dark in light schemes too.
                Kirigami.Theme.colorSet: win.kind === "terminal" ? Kirigami.Theme.Complementary : Kirigami.Theme.View
                Kirigami.Theme.inherit: false

                Loader {
                    anchors.fill: parent
                    anchors.margins: win.s * 1.2
                    clip: true
                    sourceComponent: win.kind === "terminal" ? terminalContent
                        : win.kind === "files" ? filesContent : documentContent
                }
            }
        }

        // Lists are longer than a floating window, so a maximized one is
        // filled as well.

        Component {
            id: terminalContent

            Item {
                id: terminal

                Column {
                    spacing: win.s * 0.9

                    Repeater {
                        // Output lines; negative ones are commands behind a
                        // prompt, 0 is the prompt waiting with its cursor.
                        model: [-0.3, 0.72, 0.58, 0.66, -0.42, 0.5, 0.8, 0]
                        delegate: Row {
                            id: line
                            required property real modelData
                            readonly property real thickness: Math.max(1, win.s * 0.9)
                            spacing: win.s * 0.7

                            Rectangle {
                                visible: line.modelData <= 0
                                width: win.s * 4
                                height: line.thickness
                                radius: height / 2
                                color: Kirigami.Theme.positiveTextColor
                            }
                            Rectangle {
                                visible: line.modelData <= 0
                                width: win.s * 2
                                height: line.thickness
                                radius: height / 2
                                color: Kirigami.Theme.linkColor
                            }
                            Rectangle {
                                width: line.modelData === 0 ? win.s : terminal.width * Math.abs(line.modelData)
                                height: line.thickness
                                radius: line.modelData === 0 ? 0 : height / 2
                                color: Qt.alpha(Kirigami.Theme.textColor, line.modelData > 0 ? 0.4 : 0.85)
                            }
                        }
                    }
                }
            }
        }

        Component {
            id: filesContent

            Item {
                Column {
                    id: places
                    width: parent.width * 0.28
                    spacing: win.s * 0.9

                    Repeater {
                        model: [0.9, 0.7, 0.8, 0.6, 0.75]
                        delegate: Rectangle {
                            required property int index
                            required property real modelData
                            width: places.width * modelData
                            height: Math.max(1, win.s * 0.9)
                            radius: height / 2
                            color: index === 0 && win.focused ? Kirigami.Theme.highlightColor
                                                              : Qt.alpha(Kirigami.Theme.textColor, 0.18)
                        }
                    }
                }

                Column {
                    id: fileList

                    readonly property var lengths: [0.95, 0.7, 0.85, 0.5, 0.75, 0.6, 0.9, 0.65, 0.8, 0.55]

                    anchors.right: parent.right
                    width: parent.width * 0.64
                    spacing: win.s * 0.9

                    Repeater {
                        model: 24
                        delegate: Row {
                            id: fileRow
                            required property int index
                            spacing: win.s * 0.6

                            Rectangle {
                                width: Math.max(1, win.s * 0.9)
                                height: width
                                radius: width * 0.25
                                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.45)
                            }
                            Rectangle {
                                width: fileList.width * fileList.lengths[fileRow.index % fileList.lengths.length] * 0.85
                                height: Math.max(1, win.s * 0.8)
                                radius: height / 2
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
                            }
                        }
                    }
                }
            }
        }

        Component {
            id: documentContent

            Item {
                Column {
                    id: paragraphs

                    // 0 separates two paragraphs.
                    readonly property var lengths: [0.4, 0, 0.96, 0.9, 0.98, 0.55, 0, 0.93, 0.97, 0.88, 0.35, 0]

                    width: parent.width
                    spacing: win.s * 0.9

                    Repeater {
                        model: 24
                        delegate: Rectangle {
                            required property int index
                            width: paragraphs.width * paragraphs.lengths[index % paragraphs.lengths.length]
                            height: Math.max(1, win.s * 0.9)
                            radius: height / 2
                            color: Qt.alpha(Kirigami.Theme.textColor, index === 0 ? 0.55 : 0.25)
                        }
                    }
                }
            }
        }
    }

    // Arrow pointer; its tip is the item's origin (the hotspot).
    component PointerGlyph: Shape {
        id: glyph

        property real size: 10
        /// Visible area in the parent's coordinates. Near its bottom or right
        /// edge the arrow turns about its tip, so that its body stays inside
        /// while the tip touches the edge. Empty: never turns.
        property rect area: Qt.rect(0, 0, 0, 0)

        // 0..1: how far the upright arrow would reach out.
        readonly property real _turnBottom: area.height > 0
            ? Math.max(0, Math.min(1, 1 - (area.y + area.height - y) / (size * 0.95))) : 0
        readonly property real _turnRight: area.width > 0
            ? Math.max(0, Math.min(1, 1 - (area.x + area.width - x) / (size * 0.6))) : 0

        transformOrigin: Item.TopLeft
        rotation: _turnBottom > 0 ? -135 * _turnBottom : 60 * _turnRight
        width: size * 0.55
        height: size
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Kirigami.Theme.backgroundColor
            strokeWidth: Math.max(1, glyph.size * 0.08)
            fillColor: Kirigami.Theme.textColor
            joinStyle: ShapePath.RoundJoin

            PathPolyline {
                path: [
                    Qt.point(0, 0),
                    Qt.point(0, glyph.size * 0.76),
                    Qt.point(glyph.size * 0.18, glyph.size * 0.6),
                    Qt.point(glyph.size * 0.31, glyph.size * 0.9),
                    Qt.point(glyph.size * 0.42, glyph.size * 0.85),
                    Qt.point(glyph.size * 0.29, glyph.size * 0.56),
                    Qt.point(glyph.size * 0.53, glyph.size * 0.56),
                    Qt.point(0, 0)
                ]
            }
        }
    }

    // --- Geometry ---

    // The visible part of a DesktopStage. Positions are given as depth (from
    // the dock's screen edge) and along (along that edge), for any edge.
    component EdgeFrame: Item {
        property int edge: DockSettings.edge

        readonly property bool vertical: edge === 2 || edge === 3
        readonly property real depth: vertical ? width : height
        readonly property real along: vertical ? height : width

        function pointAt(d, a) {
            switch (edge) {
            case 0: return Qt.point(a, d)
            case 2: return Qt.point(d, a)
            case 3: return Qt.point(width - d, a)
            default: return Qt.point(a, height - d)
            }
        }
        function rectAt(d, a, depthSize, alongSize) {
            switch (edge) {
            case 0: return Qt.rect(a, d, alongSize, depthSize)
            case 2: return Qt.rect(d, a, depthSize, alongSize)
            case 3: return Qt.rect(width - d - depthSize, a, depthSize, alongSize)
            default: return Qt.rect(a, height - d - depthSize, alongSize, depthSize)
            }
        }
        function depthOf(px, py) {
            switch (edge) {
            case 0: return py
            case 2: return px
            case 3: return width - px
            default: return height - py
            }
        }
        function alongOf(px, py) {
            return vertical ? py : px
        }
    }

    // DesktopStage with a dock that takes a set share of the picture and always
    // fits into it, unless `closeUp` crops it to its middle. The wallpaper
    // follows the dock's scale only as far as it still covers the stage.
    component DockStage: DesktopStage {
        id: dockStage

        property real alongShare: 0.6
        property real depthShare: 0.3
        property real maximumUnit: Infinity
        /// Space kept free at both ends of the dock.
        property real endMargin: 0
        /// Longest the dock gets, in real pixels.
        property real dockLengthReal: 320
        /// Real pixels between the dock and the screen edge besides its own margin.
        property real insetReal: 0
        /// Crop a dock of ordinary proportions, so that it is `depthShare` deep
        /// whatever its length.
        property bool closeUp: false

        readonly property bool sideways: edge === 2 || edge === 3
        // Proportions the dock in the picture has to take.
        readonly property real dockIconSize: closeUp ? 48 : DockSettings.iconSize
        readonly property real dockIconSpacing: closeUp ? 4 : DockSettings.iconSpacing
        readonly property bool dockFloating: !closeUp && DockSettings.floating
        readonly property real dockDepthReal: insetReal + dockIconSize + 2 * Kirigami.Units.largeSpacing
            + (dockFloating ? DockSettings.floatingMargin : 0)
        readonly property real _along: sideways ? height : width
        /// Preview pixels per real pixel for the dock.
        readonly property real dockUnit: Math.max(0.01, Math.min(maximumUnit,
            closeUp ? Infinity : Math.min(alongShare * _along, _along - 2 * endMargin) / Math.max(1, dockLengthReal),
            depthShare * (sideways ? width : height) / Math.max(1, dockDepthReal)))

        active: false
        unit: Math.max(width / screenSize.width, height / screenSize.height, dockUnit)
    }

    // MiniDock that can slide past its screen edge (`hidden` 0..1) or be moved
    // off it by another panel (`inset` pixels).
    component SlidingDock: MiniDock {
        id: sliding

        property real hidden: 0
        property real inset: 0

        readonly property real edgeOffset: floatPx + inset - (thickness + floatPx + inset + 2) * hidden

        /// The dock's apps with windows, the active one first.
        readonly property var runningApps: {
            const running = []
            for (const app of apps) {
                if (app.state === "active") {
                    running.unshift(app)
                } else if (app.state !== "launcher") {
                    running.push(app)
                }
            }
            return running
        }

        /// Length in real pixels with the middle icon magnified and the
        /// divider, if there can be one, open.
        readonly property real grownLengthReal: {
            const content = count * iconSize + Math.max(0, count - 1) * iconSpacing
            const padding = Kirigami.Units.largeSpacing
            const grown = SettingsWindow.zoomLayout(count, 0, iconSize, iconSpacing, -1, 0, -padding, content + padding,
                                                    maxZoomFactor, zoomStyle, zoomSpreadFactor, maxZoomFactor > 1,
                                                    middleIndex * (iconSize + iconSpacing) + iconSize / 2,
                                                    -Infinity, Infinity)
            return content + 2 * padding + (zoneBoundary > 0 ? iconSpacing + 1 : 0)
                + (grown.leadingGrowth ?? 0) + (grown.trailingGrowth ?? 0)
        }

        visible: hidden < 1
        x: !parent ? 0 : vertical ? (edge === 2 ? edgeOffset : parent.width - width - edgeOffset)
                                  : (parent.width - width) / 2
        y: !parent ? 0 : vertical ? (parent.height - height) / 2
                                  : (edge === 0 ? edgeOffset : parent.height - height - edgeOffset)
    }

    // --- Playground ---

    // A window of the playground: floats around `home` displaced by dx/dy
    // (fractions of the area, so it survives resizing), or fills
    // `maximizedRect`.
    component PlayWindow: SceneWindow {
        id: play

        property Item area: null
        /// Resting centre.
        property point home: Qt.point(0, 0)
        property size floatSize: Qt.size(100, 70)
        property rect maximizedRect: Qt.rect(0, 0, 0, 0)

        property real dx: 0
        property real dy: 0
        property bool wantsMaximized: false
        property real growth: wantsMaximized ? 1 : 0
        property bool dragging: false
        /// 1 = minimized into the icon at `awayPoint`.
        property real away: 0
        property point awayPoint: Qt.point(0, 0)
        /// Releasing now would maximize.
        readonly property bool snapping: dragging && _pointerY <= Kirigami.Units.gridUnit * 0.6

        property point _grab: Qt.point(0, 0)
        property real _startDx: 0
        property real _startDy: 0
        property real _pointerY: 0

        readonly property real _floatX: home.x + dx * (area ? area.width : 0) - floatSize.width / 2
        readonly property real _floatY: home.y + dy * (area ? area.height : 0) - floatSize.height / 2
        readonly property real _openX: _floatX + (maximizedRect.x - _floatX) * growth
        readonly property real _openY: _floatY + (maximizedRect.y - _floatY) * growth

        /// The user took hold of the window.
        signal touched()

        function beginDrag(px, py) {
            glide.stop()
            _startDx = dx
            _startDy = dy
            _pointerY = py
            _grab = wantsMaximized
                ? Qt.point(floatSize.width * (px - x) / Math.max(1, width), Math.min(py - y, titleHeight / 2))
                : Qt.point(px - _floatX, py - _floatY)
        }
        function moveDrag(px, py) {
            if (!area || area.width <= 0 || area.height <= 0) {
                return
            }
            dragging = true
            wantsMaximized = false
            _pointerY = Math.max(0, Math.min(area.height, py))
            const left = Math.max(0, Math.min(area.width, px)) - _grab.x
            const top = Math.max(0, Math.min(area.height - titleHeight, _pointerY - _grab.y))
            dx = (left + floatSize.width / 2 - home.x) / area.width
            dy = (top + floatSize.height / 2 - home.y) / area.height
        }
        function endDrag() {
            const snap = snapping
            dragging = false
            if (snap) {
                wantsMaximized = true
                glideTo(_startDx, _startDy)
            }
        }
        function park() {
            dragging = false
            wantsMaximized = false
            glideTo(0, 0)
        }
        function glideTo(toX, toY) {
            glide.stop()
            glideX.to = toX
            glideY.to = toY
            glide.start()
        }

        maximized: growth > 0.98
        // Not in the dock's scale, which gets small with a long dock.
        titleHeight: Math.max(5, Math.round(Math.min(floatSize.height * 0.2, Kirigami.Units.gridUnit * 1.6)))
        x: _openX + (awayPoint.x - width / 2 - _openX) * away
        y: _openY + (awayPoint.y - height / 2 - _openY) * away
        scale: 1 - 0.85 * away
        width: floatSize.width + (maximizedRect.width - floatSize.width) * growth
        height: floatSize.height + (maximizedRect.height - floatSize.height) * growth

        Behavior on growth {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on away {
            NumberAnimation { duration: Kirigami.Units.longDuration * 1.5; easing.type: Easing.InOutCubic }
        }

        ParallelAnimation {
            id: glide
            NumberAnimation {
                id: glideX
                target: play
                property: "dx"
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                id: glideY
                target: play
                property: "dy"
                duration: Kirigami.Units.longDuration
                easing.type: Easing.OutCubic
            }
        }

        MouseArea {
            id: grabArea

            property point pressPoint: Qt.point(0, 0)
            property bool moved: false

            anchors.fill: parent
            // The page scrolls; a drag that starts on the window stays with it.
            preventStealing: true
            cursorShape: play.dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor

            onPressed: mouse => {
                pressPoint = mapToItem(play.area, mouse.x, mouse.y)
                moved = false
                play.touched()
                play.beginDrag(pressPoint.x, pressPoint.y)
            }
            onPositionChanged: mouse => {
                if (!pressed) {
                    return
                }
                const p = mapToItem(play.area, mouse.x, mouse.y)
                if (!moved && Math.hypot(p.x - pressPoint.x, p.y - pressPoint.y) < Application.styleHints.startDragDistance) {
                    return
                }
                moved = true
                play.moveDrag(p.x, p.y)
            }
            onReleased: {
                if (play.dragging) {
                    play.endDrag()
                }
            }
            onCanceled: play.dragging = false
            onClicked: mouse => {
                if (!moved && play.overMaximizeButton(mouse.x, mouse.y)) {
                    play.wantsMaximized = !play.wantsMaximized
                }
            }
            onDoubleClicked: mouse => {
                if (mouse.y <= play.titleHeight && !play.overMaximizeButton(mouse.x, mouse.y)) {
                    play.wantsMaximized = !play.wantsMaximized
                }
            }
        }
    }

    component GhostMove: ParallelAnimation {
        id: ghostMove

        property Item ghost: null
        property point destination: Qt.point(0, 0)
        property int time: 900

        NumberAnimation {
            target: ghostMove.ghost
            property: "ghostX"
            to: ghostMove.destination.x
            duration: ghostMove.time
            easing.type: Easing.InOutCubic
        }
        NumberAnimation {
            target: ghostMove.ghost
            property: "ghostY"
            to: ghostMove.destination.y
            duration: ghostMove.time
            easing.type: Easing.InOutCubic
        }
    }

    // The desktop's windows plus the rules that show and hide the dock,
    // following DockVisibilityController: the show delay runs while the pointer
    // rests on the edge, the hide delay after it left the dock, and windows
    // moving over the dock are judged after a short debounce.
    component Playground: EdgeFrame {
        id: ground

        property SlidingDock dock: null
        property int mode: 0
        property bool reserve: true
        property bool activeOnly: false
        /// Pinned and running apps are apart.
        property bool separated: false
        /// Changes when the Trash comes, goes or moves.
        property int trashPlace: -1
        /// Self-running demonstrations may play.
        property bool live: false
        property bool pointerInside: false
        property point pointerPosition: Qt.point(0, 0)

        property bool dockShown: mode !== 1
        property real dockHidden: dockShown ? 0 : 1

        readonly property real dockZone: dock ? dock.thickness + dock.floatPx : 0
        readonly property real dockLength: dock ? dock.length : 0

        // Ghost pointer, driven by the demonstrations.
        property bool ghosting: false
        property bool ghostDragging: false
        property real ghostX: 0
        property real ghostY: 0
        property real ghostOpacity: 0
        property real ghostPress: 0
        property int travelTime: 800

        /// The scene played for an option or a delay below the stage: "show",
        /// "hide", "call", "activate", "minimize", "cycle", "previews",
        /// "minimizeGrouped", "minimizeReveal" (the hidden dock comes out for a
        /// window being minimized), "zones" (the divider opens) or "itemsSet"
        /// (the divider and the Trash as set). The dock does not follow the
        /// pointer meanwhile.
        property string acting: ""
        /// Scene that starts over when it ends.
        property string repeated: ""

        readonly property bool _delayScene: acting === "show" || acting === "hide"
        /// The show delay is running, for the pointer or in the "show" scene.
        readonly property bool revealing: showTimer.running || (acting === "show" && !approach.running && !dockShown)
        readonly property bool _groupScene: acting === "cycle" || acting === "previews" || acting === "minimizeGrouped"
        /// Icon the ghost pointer is on, -1 for none.
        readonly property int ghostIcon: !ghosting || !dockShown || dock === null || acting === "minimizeReveal" || !_onDock(ghostX, ghostY) ? -1
            : acting.length > 0 && !_delayScene ? _appIndex : dock.middleIndex

        // The clicked app: the one of the main window, or the one that calls.
        readonly property int _appIndex: acting === "call" ? _callIndex
            : Math.max(0, (dock?.apps ?? []).findIndex(app => app.state === "active"))
        readonly property real _appAlong: dock ? (along - dock.length) / 2 + dock.restStart + _appIndex * dock.pitch + dock.iconPx / 2
            + (_appIndex >= dock.zoneBoundary ? dock.zoneGapPx : 0) : 0
        readonly property point _appPoint: pointAt(dock ? dock.floatPx + dock.thickness / 2 : 0, _appAlong)
        /// In the "call" scene the dock stays until the ghost pointer answers
        /// the app, not until delayReached().
        property bool callUntilAnswered: false
        /// The app that calls: the one of the second window.
        readonly property int _callIndex: {
            const apps = dock?.apps ?? []
            const others = []
            let active = false
            apps.forEach((app, index) => {
                if (app.state === "active") {
                    active = true
                } else if (app.state !== "launcher") {
                    others.push(index)
                }
            })
            return others[active ? 0 : 1] ?? dock?.middleIndex ?? 0
        }
        property bool _calling: false
        property bool _answered: false
        readonly property int callingIndex: _calling ? _callIndex : -1
        /// The calling app's animation, as long as the dock plays it.
        property bool callPlaying: false

        // Windows of the app brought to the front by cycling.
        property int _turn: 0
        property bool _previewsOpen: false
        property bool _zonesOpen: false

        /// 0..1: gap between pinned and running apps.
        property real zoneOpening: (acting === "zones" ? _zonesOpen : separated) ? 1 : 0

        property bool _ready: false
        property bool _demonstrated: false
        property bool _modeChanged: false
        property point _ghostStart: Qt.point(0, 0)
        property point _ghostGrab: Qt.point(0, 0)
        property point _ghostDrop: Qt.point(0, 0)

        /// The show delay started running, or was abandoned.
        signal revealStarted()
        signal revealCanceled()
        /// The hide delay started running, or was abandoned.
        signal hideStarted()
        signal hideCanceled()
        /// The "call" scene ended other than by delayReached().
        signal callEnded()

        property PlayWindow activeWindow: mainWindow
        readonly property bool _dragging: mainWindow.dragging || secondWindow.dragging
        readonly property point _pointer: ghosting ? Qt.point(ghostX, ghostY) : pointerPosition

        /// The pointer rests on the dock or, while it is hidden, on its edge.
        readonly property bool dockTouched: {
            if (_dragging || acting.length > 0 || !(ghosting || pointerInside)) {
                return false
            }
            return _onDock(_pointer.x, _pointer.y)
                || (dockShown && !ghosting && dock !== null && dock.hovered)
        }

        readonly property rect _dockRect: rectAt(dock ? dock.floatPx : 0, (along - dockLength) / 2,
                                                 dock ? dock.thickness : 0, dockLength)
        readonly property bool covered: _covers(mainWindow) || (secondWindow.visible && _covers(secondWindow))
        readonly property bool _restsVisible: mode === 0 || (mode === 2 && !covered)

        // Depth maximized windows leave to the dock.
        property real reservedDepth: mode === 0 && reserve ? dockZone : 0
        readonly property rect _maximizedRect: rectAt(reservedDepth, 0, depth - reservedDepth, along)

        // Dodge windows brings a second window onto the desktop, and so does
        // activating a window that is behind another one.
        property real company: acting === "activate" || _answered || (mode === 2 && !_groupScene) ? 1 : 0
        // It waits over the dock when only the active window matters, or to
        // cover the dock after the main window is gone.
        property real companyOverDock: mode === 2 && (activeOnly || acting === "minimizeReveal") && acting !== "activate" ? 1 : 0
        property real companyOverlap: acting === "activate" ? 1 : 0
        // Other windows of the main window's app.
        property real mates: _groupScene ? 1 : 0

        readonly property real _free: Math.max(1, depth - dockZone)
        readonly property real _windowDepth: vertical ? Math.min(_free * 0.7, along * 0.95) : _free * 0.72
        readonly property real _windowAlong: vertical ? Math.min(along * 0.62, _windowDepth * 0.8)
                                                      : Math.min(along * 0.44, _windowDepth * 1.6)

        /// Whether a point is on the dock or, while it is hidden, on its edge.
        function _onDock(px, py) {
            return depthOf(px, py) <= (dockShown ? dockZone : Math.max(6, Kirigami.Units.gridUnit * 0.6))
                && Math.abs(alongOf(px, py) - along / 2) <= dockLength / 2
        }
        /// Position of a window of the app in the stack; 0 is in front.
        function _place(index) {
            return (index + 3 - _turn % 3) % 3
        }
        function _covers(win) {
            return (win === activeWindow || !activeOnly)
                && win.x < _dockRect.x + _dockRect.width && win.x + win.width > _dockRect.x
                && win.y < _dockRect.y + _dockRect.height && win.y + win.height > _dockRect.y
        }

        function _parkWindows() {
            activeWindow = mainWindow
            mainWindow.park()
            secondWindow.park()
        }
        /// The user took over: no demonstration, unless the mode changes.
        function interrupt() {
            _demonstrated = true
            if (!ghosting && acting.length === 0) {
                return
            }
            const callCut = acting === "call" && !epilogue.running
            alwaysDemo.stop()
            autoHideDemo.stop()
            dodgeDemo.stop()
            approach.stop()
            clickScene.stop()
            minimizeRevealScene.stop()
            zonesScene.stop()
            callScene.stop()
            answerScene.stop()
            callAnimationTimer.stop()
            epilogue.stop()
            _calling = false
            callPlaying = false
            _answered = false
            ghostDragging = false
            // Before `acting`, or the ghost would touch the dock once more.
            ghosting = false
            ghostOpacity = 0
            ghostPress = 0
            acting = ""
            _turn = 0
            _previewsOpen = false
            mainWindow.away = 0
            _parkWindows()
            judgeTimer.restart()
            if (callCut) {
                callEnded()
            }
        }

        /// Plays a scene (see `acting`). "show" and "hide" set the opposite
        /// state and move the pointer; the dock follows in delayReached().
        function actOut(scene) {
            interrupt()
            acting = scene
            showTimer.stop()
            hideTimer.stop()
            if (scene === "zones") {
                dockShown = true
                zonesScene.restart()
                return
            }
            if (scene === "itemsSet") {
                dockShown = true
                epilogue.restart()
                return
            }
            _parkWindows()
            const start = pointAt(dockZone + _free * 0.45, along * 0.82)
            _ghostStart = scene === "hide" ? pointAt(dockZone * 0.5, along / 2) : start
            _ghostDrop = scene === "show" ? pointAt(1, along / 2) : scene === "hide" ? start : _appPoint
            ghostX = _ghostStart.x
            ghostY = _ghostStart.y
            if (scene === "call") {
                dockShown = false
                if (mode === 2) {
                    _coverDock()
                }
                callScene.restart()
                return
            }
            ghostOpacity = 1
            ghosting = true
            if (scene === "minimizeReveal") {
                dockShown = false
                _ghostDrop = _minimizeButton()
                if (mode === 2) {
                    _coverDock()
                }
                minimizeRevealScene.restart()
                return
            }
            if (_delayScene) {
                dockShown = scene === "hide"
                if (mode === 2) {
                    _coverDock()
                }
                approach.restart()
            } else {
                dockShown = true
                _beforeClick()
                clickScene.restart()
            }
        }
        /// The delay of the "show", "hide" or "call" scene is over.
        function delayReached(scene) {
            if (acting === scene) {
                dockShown = scene === "show"
                epilogue.restart()
            }
        }
        /// The delay was stopped early.
        function delayStopped(scene) {
            if (acting === scene && !epilogue.running) {
                interrupt()
            }
        }
        /// The pointer left the option whose scene is playing.
        function leaveOption() {
            if (acting.length > 0 && !_delayScene && acting !== "call" && acting !== "minimizeReveal" && acting !== "itemsSet") {
                interrupt()
            }
        }
        function _call() {
            _calling = true
            callPlaying = true
            if (callAnimationTimer.interval > 0) {
                callAnimationTimer.restart()
            }
            dockShown = true
        }
        function _answer() {
            callAnimationTimer.stop()
            _calling = false
            callPlaying = false
            _answered = true
            activeWindow = secondWindow
        }
        // The way of the main window to where the dock dodges it.
        function _wayOverDock() {
            const from = pointAt(dockZone + (_free - _windowDepth) / 2, 0)
            const to = pointAt(dockZone * 0.3, 0)
            return Qt.point(to.x - from.x, to.y - from.y)
        }
        function _coverDock() {
            const way = _wayOverDock()
            mainWindow.glideTo(way.x / width, way.y / height)
        }
        // Where the "minimizeReveal" scene has the main window's button once
        // every window has arrived.
        function _minimizeButton() {
            const centre = pointAt(dockZone + _free * 0.5, along * (mode === 2 ? 0.34 : 0.5))
            const way = mode === 2 ? _wayOverDock() : Qt.point(0, 0)
            return Qt.point(centre.x + way.x + mainWindow.floatSize.width / 2 - mainWindow.minimizeInset,
                            centre.y + way.y - mainWindow.floatSize.height / 2 + mainWindow.titleHeight / 2)
        }
        function _minimizeAndReveal() {
            mainWindow.away = 1
            if (mode === 2) {
                activeWindow = secondWindow
            }
            dockShown = true
        }
        function _beforeClick() {
            mainWindow.away = 0
            _previewsOpen = false
            activeWindow = acting === "activate" ? secondWindow : mainWindow
        }
        function _click() {
            switch (acting) {
            case "activate":
                activeWindow = mainWindow
                break
            case "minimize":
            case "minimizeGrouped":
                mainWindow.away = 1
                break
            case "cycle":
                _turn += 1
                break
            case "previews":
                _previewsOpen = true
                break
            }
        }
        function _demonstrate() {
            _demonstrated = true
            _ghostStart = pointAt(dockZone + _free * 0.45, along * 0.82)
            _ghostGrab = Qt.point(mainWindow.x + mainWindow.width * 0.35, mainWindow.y + mainWindow.titleHeight / 2)
            ghostX = _ghostStart.x
            ghostY = _ghostStart.y
            if (mode === 0) {
                _ghostDrop = Qt.point(_ghostGrab.x, 0)
                alwaysDemo.start()
            } else if (mode === 1) {
                _ghostDrop = pointAt(1, along / 2)
                autoHideDemo.start()
            } else {
                const near = Math.min(depthOf(mainWindow.x, mainWindow.y),
                                      depthOf(mainWindow.x + mainWindow.width, mainWindow.y + mainWindow.height))
                const from = pointAt(near, 0)
                const to = pointAt(dockZone * 0.3, 0)
                _ghostDrop = Qt.point(_ghostGrab.x + to.x - from.x, _ghostGrab.y + to.y - from.y)
                dodgeDemo.start()
            }
        }
        function _ghostTake() {
            mainWindow.beginDrag(ghostX, ghostY)
            ghostDragging = true
        }
        function _ghostRelease() {
            ghostDragging = false
            mainWindow.endDrag()
        }
        function _ghostMoved() {
            if (ghostDragging) {
                mainWindow.moveDrag(ghostX, ghostY)
            }
        }

        onGhostXChanged: _ghostMoved()
        onGhostYChanged: _ghostMoved()

        onPointerInsideChanged: {
            if (pointerInside) {
                interrupt()
            }
        }
        // The scene's window and ghost pointer go where its start placed them.
        function _sceneGeometryChanged() {
            if (acting === "call" || acting === "minimizeReveal") {
                interrupt()
            }
        }
        onDepthChanged: _sceneGeometryChanged()
        onAlongChanged: _sceneGeometryChanged()
        onDockZoneChanged: _sceneGeometryChanged()
        onLiveChanged: {
            if (!live && (ghosting || acting === "call")) {
                interrupt()
            }
        }
        Component.onCompleted: _ready = true
        // The settings arriving at creation are not changes.
        onModeChanged: {
            if (!_ready) {
                return
            }
            interrupt()
            showTimer.stop()
            hideTimer.stop()
            revealCanceled()
            hideCanceled()
            _parkWindows()
            dockShown = mode !== 1
            judgeTimer.restart()
            _modeChanged = true
            _demonstrated = false
        }
        onReserveChanged: {
            if (_ready && mode === 0) {
                interrupt()
                activeWindow = mainWindow
                mainWindow.wantsMaximized = true
            }
        }
        onActiveOnlyChanged: {
            if (_ready && mode === 2) {
                interrupt()
                _parkWindows()
            }
        }
        onSeparatedChanged: _showItems()
        onTrashPlaceChanged: _showItems()
        function _showItems() {
            if (_ready) {
                actOut("itemsSet")
            }
        }
        onCoveredChanged: judgeTimer.restart()
        onDockTouchedChanged: {
            if (acting.length > 0) {
                return
            }
            if (dockTouched) {
                if (hideTimer.running) {
                    hideTimer.stop()
                    hideCanceled()
                }
                if (!dockShown) {
                    showTimer.restart()
                    revealStarted()
                }
                return
            }
            if (showTimer.running) {
                showTimer.stop()
                revealCanceled()
            }
            if (dockShown && !_restsVisible) {
                hideTimer.restart()
                hideStarted()
            }
        }

        Behavior on dockHidden {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on reservedDepth {
            enabled: mainWindow.wantsMaximized
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on company {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on companyOverDock {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on companyOverlap {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on mates {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on zoneOpening {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }

        Timer {
            id: showTimer
            interval: DockSettings.showDelay
            onTriggered: ground.dockShown = true
        }
        Timer {
            id: hideTimer
            interval: DockSettings.hideDelay
            onTriggered: ground.dockShown = ground._restsVisible
        }
        Timer {
            id: callAnimationTimer
            interval: DockSettings.attentionAnimationDuration * 1000
            onTriggered: ground.callPlaying = false
        }
        Timer {
            id: judgeTimer
            interval: 300
            onTriggered: {
                if (!ground.dockTouched && !hideTimer.running && ground.acting.length === 0) {
                    ground.dockShown = ground._restsVisible
                }
            }
        }
        Timer {
            id: idleTimer
            interval: ground._modeChanged ? 1200 : 4000
            running: ground.live && !ground._demonstrated && !ground.pointerInside && ground.width > 0
            onTriggered: ground._demonstrate()
        }

        GhostMove {
            id: approach
            ghost: ground
            destination: ground._ghostDrop
            time: ground.travelTime
        }
        // Goes to the app's icon and clicks it.
        SequentialAnimation {
            id: clickScene
            GhostMove { ghost: ground; destination: ground._ghostDrop; time: ground.travelTime }
            PauseAnimation { duration: 200 }
            NumberAnimation { target: ground; property: "ghostPress"; to: 1; duration: Kirigami.Units.shortDuration }
            ScriptAction { script: ground._click() }
            NumberAnimation { target: ground; property: "ghostPress"; to: 0; duration: Kirigami.Units.shortDuration }
            PauseAnimation { duration: 1400 }
            onFinished: {
                if (ground.repeated === ground.acting) {
                    ground._beforeClick()
                    clickScene.restart()
                } else {
                    ground.interrupt()
                }
            }
        }
        // Minimizes the main window; the dock comes out for as long as the real one.
        SequentialAnimation {
            id: minimizeRevealScene
            GhostMove { ghost: ground; destination: ground._ghostDrop; time: ground.travelTime }
            PauseAnimation { duration: 200 }
            NumberAnimation { target: ground; property: "ghostPress"; to: 1; duration: Kirigami.Units.shortDuration }
            ScriptAction { script: ground._minimizeAndReveal() }
            NumberAnimation { target: ground; property: "ghostPress"; to: 0; duration: Kirigami.Units.shortDuration }
            PauseAnimation { duration: 1500 }
            onFinished: {
                ground.dockShown = false
                epilogue.restart()
            }
        }
        // The app calls and the dock comes out.
        SequentialAnimation {
            id: callScene
            PauseAnimation { duration: ground.travelTime }
            ScriptAction { script: ground._call() }
            onFinished: {
                if (ground.callUntilAnswered) {
                    answerScene.restart()
                }
            }
        }
        // Clicks the calling app; the dock leaves once the pointer has.
        SequentialAnimation {
            id: answerScene
            PauseAnimation { duration: 2400 }
            PropertyAction { target: ground; property: "ghosting"; value: true }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 1; duration: 250 }
            GhostMove { ghost: ground; destination: ground._ghostDrop }
            PauseAnimation { duration: 200 }
            NumberAnimation { target: ground; property: "ghostPress"; to: 1; duration: Kirigami.Units.shortDuration }
            ScriptAction { script: ground._answer() }
            NumberAnimation { target: ground; property: "ghostPress"; to: 0; duration: Kirigami.Units.shortDuration }
            PauseAnimation { duration: 500 }
            GhostMove { ghost: ground; destination: ground._ghostStart }
            PauseAnimation { duration: 500 }
            onFinished: {
                ground.dockShown = false
                epilogue.restart()
                ground.callEnded()
            }
        }
        SequentialAnimation {
            id: zonesScene
            PropertyAction { target: ground; property: "_zonesOpen"; value: false }
            PauseAnimation { duration: 700 }
            PropertyAction { target: ground; property: "_zonesOpen"; value: true }
            PauseAnimation { duration: 1800 }
            onFinished: ground.interrupt()
        }
        // Leaves the result of a scene to be seen.
        SequentialAnimation {
            id: epilogue
            PauseAnimation { duration: 1400 }
            onFinished: ground.interrupt()
        }

        // Always visible: carry the window to the top, then let it go back.
        SequentialAnimation {
            id: alwaysDemo
            PropertyAction { target: ground; property: "ghosting"; value: true }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 1; duration: 250 }
            GhostMove { ghost: ground; destination: ground._ghostGrab }
            PauseAnimation { duration: 200 }
            ScriptAction { script: ground._ghostTake() }
            GhostMove { ghost: ground; destination: ground._ghostDrop }
            PauseAnimation { duration: 350 }
            ScriptAction { script: ground._ghostRelease() }
            PauseAnimation { duration: 1600 }
            ScriptAction { script: mainWindow.park() }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 0; duration: 250 }
            PropertyAction { target: ground; property: "ghosting"; value: false }
        }
        // Auto hide: rest on the edge until the dock is there, then leave.
        SequentialAnimation {
            id: autoHideDemo
            PropertyAction { target: ground; property: "ghosting"; value: true }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 1; duration: 250 }
            GhostMove { ghost: ground; destination: ground._ghostDrop }
            PauseAnimation { duration: DockSettings.showDelay + 1200 }
            GhostMove { ghost: ground; destination: ground._ghostStart }
            PauseAnimation { duration: DockSettings.hideDelay + 300 }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 0; duration: 250 }
            PropertyAction { target: ground; property: "ghosting"; value: false }
        }
        // Dodge windows: carry the window over the dock and back.
        SequentialAnimation {
            id: dodgeDemo
            PropertyAction { target: ground; property: "ghosting"; value: true }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 1; duration: 250 }
            GhostMove { ghost: ground; destination: ground._ghostGrab }
            PauseAnimation { duration: 200 }
            ScriptAction { script: ground._ghostTake() }
            GhostMove { ghost: ground; destination: ground._ghostDrop }
            PauseAnimation { duration: 1400 }
            GhostMove { ghost: ground; destination: ground._ghostGrab }
            ScriptAction { script: ground._ghostRelease() }
            PauseAnimation { duration: 600 }
            NumberAnimation { target: ground; property: "ghostOpacity"; to: 0; duration: 250 }
            PropertyAction { target: ground; property: "ghosting"; value: false }
        }

        // Where a window dropped at the top will land.
        Rectangle {
            readonly property bool shown: mainWindow.snapping || secondWindow.snapping

            x: ground._maximizedRect.x + Kirigami.Units.smallSpacing
            y: ground._maximizedRect.y + Kirigami.Units.smallSpacing
            width: ground._maximizedRect.width - 2 * Kirigami.Units.smallSpacing
            height: ground._maximizedRect.height - 2 * Kirigami.Units.smallSpacing
            radius: Kirigami.Units.cornerRadius
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
            border.width: 1
            border.color: Kirigami.Theme.highlightColor
            opacity: shown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
        }

        PlayWindow {
            id: secondWindow

            readonly property var app: ground.dock?.runningApps[1] ?? {}

            z: ground.activeWindow === secondWindow ? 1 : 0
            visible: opacity > 0
            opacity: ground.company
            area: ground
            focused: ground.activeWindow === secondWindow
            appIcon: app.icon ?? "org.kde.konsole"
            appFallback: app.fallback ?? "utilities-terminal"
            windowTitle: app.name ?? ""
            floatSize: Qt.size(mainWindow.floatSize.width * 0.8, mainWindow.floatSize.height * 0.8)
            home: {
                const size = ground._windowDepth * 0.8
                const clear = ground.dockZone + ground._free * 0.5
                const over = ground.dockZone * 0.25 + size / 2
                return ground.pointAt(clear + (over - clear) * ground.companyOverDock,
                                      ground.along * (0.72 - 0.14 * ground.companyOverlap))
            }
            maximizedRect: ground._maximizedRect
            onTouched: ground.activeWindow = secondWindow
        }

        Repeater {
            model: ground.mates > 0 ? 2 : 0
            delegate: SceneWindow {
                required property int index
                readonly property int place: ground._place(index + 1)
                readonly property int side: index === 0 ? -1 : 1
                readonly property point center: ground.pointAt(ground.dockZone + ground._free * (0.5 + 0.07 * side),
                                                               ground.along * (0.5 + 0.13 * side))

                z: ground._groupScene ? 3 - place : 0
                opacity: ground.mates
                focused: place === 0
                appIcon: mainWindow.appIcon
                appFallback: mainWindow.appFallback
                windowTitle: mainWindow.windowTitle
                titleHeight: mainWindow.titleHeight
                width: mainWindow.floatSize.width
                height: mainWindow.floatSize.height
                x: center.x - width / 2
                y: center.y - height / 2
            }
        }

        // The app's windows side by side at its icon.
        Rectangle {
            id: previews

            readonly property real pad: Kirigami.Units.smallSpacing * 1.5
            readonly property real thumbWidth: Math.min(ground.width * 0.15, ground._free * 0.5, Kirigami.Units.gridUnit * 7)
            readonly property real thumbHeight: thumbWidth * 0.66
            readonly property size boxSize: Qt.size(3 * thumbWidth + 4 * pad, thumbHeight + 2 * pad)
            readonly property real alongSize: ground.vertical ? boxSize.height : boxSize.width
            readonly property rect place: ground.rectAt(
                ground.dockZone + (ground.dock?.zoomOverflow ?? 0) + pad,
                Math.max(pad, Math.min(ground.along - alongSize - pad, ground._appAlong - alongSize / 2)),
                ground.vertical ? boxSize.width : boxSize.height, alongSize)

            z: 5
            x: place.x
            y: place.y
            width: place.width
            height: place.height
            radius: Kirigami.Units.cornerRadius
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
            opacity: ground._previewsOpen ? 1 : 0
            visible: opacity > 0
            scale: 0.9 + 0.1 * opacity
            transformOrigin: [Item.Top, Item.Bottom, Item.Left, Item.Right][ground.edge] ?? Item.Bottom

            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
            }

            Row {
                anchors.centerIn: parent
                spacing: previews.pad

                Repeater {
                    model: previews.visible ? 3 : 0
                    delegate: SceneWindow {
                        width: previews.thumbWidth
                        height: previews.thumbHeight
                        maximized: true
                        titleHeight: Math.max(5, height * 0.18)
                        appIcon: mainWindow.appIcon
                        appFallback: mainWindow.appFallback
                    }
                }
            }
        }

        PlayWindow {
            id: mainWindow

            readonly property var app: ground.dock?.runningApps[0] ?? {}

            z: ground._groupScene ? 3 - ground._place(0) : ground.activeWindow === mainWindow ? 1 : 0
            opacity: 1 - away * away
            visible: opacity > 0
            awayPoint: ground._appPoint
            area: ground
            focused: ground.activeWindow === mainWindow && ground._place(0) === 0
            appIcon: app.icon ?? "org.kde.dolphin"
            appFallback: app.fallback ?? "system-file-manager"
            windowTitle: app.name ?? ""
            floatSize: ground.vertical ? Qt.size(ground._windowDepth, ground._windowAlong)
                                       : Qt.size(ground._windowAlong, ground._windowDepth)
            home: ground.pointAt(ground.dockZone + ground._free * 0.5, ground.along * (0.5 - 0.16 * ground.company))
            maximizedRect: ground._maximizedRect
            onTouched: ground.activeWindow = mainWindow
        }
    }

    stage: Component {
        DockStage {
            id: stage

            readonly property alias scenes: playground

            active: page.windowActive
            // A vertical dock has the short side of the stage and fills it.
            alongShare: sideways ? 1 : 0.85
            endMargin: Kirigami.Units.gridUnit
            depthShare: 0.26
            maximumUnit: sideways ? Infinity : width / framedLength
            dockLengthReal: stageDock.grownLengthReal

            Accessible.role: Accessible.Graphic
            Accessible.name: i18n("Visibility preview")
            Accessible.description: [
                i18n("The dock always stays visible; with reserved screen space a maximized window ends above it"),
                i18n("The dock slides in when the pointer reaches the screen edge and hides again when it leaves"),
                i18n("The dock slides away while a window covers it")
            ][DockSettings.visibilityMode] ?? ""

            Playground {
                id: playground
                x: -stage.desktop.x
                y: -stage.desktop.y
                width: stage.width
                height: stage.height
                edge: stage.edge
                dock: stageDock
                mode: DockSettings.visibilityMode
                reserve: DockSettings.reserveScreenSpace
                activeOnly: DockSettings.dodgeActiveOnly
                separated: DockSettings.separateLaunchers
                trashPlace: stageDock.trashIndex
                repeated: page.stageAction
                travelTime: page.ghostTravel
                live: page.animate
                pointerInside: stagePointer.hovered
                pointerPosition: Qt.point(stagePointer.point.position.x - x, stagePointer.point.position.y - y)

                onRevealStarted: showDelayTimeline.follow()
                onRevealCanceled: showDelayTimeline.stop()
                onHideStarted: hideDelayTimeline.follow()
                onHideCanceled: hideDelayTimeline.stop()
                callUntilAnswered: attentionTimeline.infinite
                onCallEnded: attentionTimeline.stop()
            }

            // The edge that brings a hidden dock back.
            Item {
                x: playground.x
                y: playground.y
                width: playground.width
                height: playground.height
                opacity: 0.9 * playground.dockHidden
                visible: opacity > 0

                // Glow that swells into the screen while the delay runs.
                Rectangle {
                    id: edgeGlow

                    property real pulse: 0
                    readonly property real reach: Kirigami.Units.gridUnit * (0.4 + 0.5 * pulse)
                    readonly property rect strip: playground.rectAt(-reach, playground.along / 2 - playground.dockLength * 0.4 - reach / 2,
                                                                    2 * reach, playground.dockLength * 0.8 + reach)
                    x: strip.x
                    y: strip.y
                    width: strip.width
                    height: strip.height
                    radius: reach
                    color: Kirigami.Theme.highlightColor
                    opacity: 0.5 * pulse
                    visible: pulse > 0

                    SequentialAnimation {
                        running: playground.revealing && page.animate
                        loops: Animation.Infinite
                        onStopped: edgeGlow.pulse = 0
                        NumberAnimation { target: edgeGlow; property: "pulse"; from: 0; to: 1; duration: 350; easing.type: Easing.InOutSine }
                        NumberAnimation { target: edgeGlow; property: "pulse"; to: 0; duration: 350; easing.type: Easing.InOutSine }
                    }
                }

                Rectangle {
                    readonly property real thickness: Math.max(3, Kirigami.Units.smallSpacing)
                    readonly property rect strip: playground.rectAt(0, playground.along / 2 - playground.dockLength * 0.4,
                                                                    thickness, playground.dockLength * 0.8)
                    x: strip.x
                    y: strip.y
                    width: strip.width
                    height: strip.height
                    radius: thickness / 2
                    color: Kirigami.Theme.highlightColor
                    border.width: 1
                    border.color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
                }
            }

            SlidingDock {
                id: stageDock
                unit: stage.dockUnit
                edge: stage.edge
                backdrop: stage.backdrop
                active: stage.active
                hidden: playground.dockHidden
                hoveredIndex: playground.ghostIcon
                callingIndex: playground.callingIndex
                callPlaying: playground.callPlaying && page.animate
                // The Trash joins the zone it sits in or next to.
                zoneBoundary: {
                    const pinned = DockApps.pinnedCount(ownApps)
                    return pinned === 0 || pinned === ownApps.length ? -1
                        : trashIndex >= 0 && trashIndex <= pinned ? pinned + 1 : pinned
                }
                zoneOpening: playground.zoneOpening
                /// The dock's apps, without the last pinned ones where the
                /// icons would get too small.
                readonly property var ownApps: {
                    const apps = SettingsWindow.dockApps.filter(app => app.launcher < (stage.sideways ? 4 : 10))
                    const closed = DockSettings.showRecentApps ? Math.min(DockSettings.recentAppsCount, stage.sideways ? 2 : 6) : 0
                    return apps.concat(DockApps.recents(SettingsWindow.dockApps, closed))
                }
                /// Apps in front of the Trash; -1 without it.
                readonly property int trashIndex: page.trashShown
                    ? DockApps.trashIndex(ownApps, DockSettings.trashSlot) : -1
                apps: page.trashShown ? DockApps.withTrash(ownApps, DockSettings.trashSlot) : ownApps
            }

            // Belongs to stage.desktop, the parent of windows and dock. On an
            // item above them it would keep the hover from the dock.
            HoverHandler {
                id: stagePointer
            }

            // The ghost pointer, above everything.
            Item {
                x: playground.x
                y: playground.y
                width: playground.width
                height: playground.height

                PointerGlyph {
                    x: playground.ghostX
                    y: playground.ghostY
                    area: Qt.rect(0, 0, playground.width, playground.height)
                    size: Kirigami.Units.gridUnit * 1.4
                    scale: 1 - 0.14 * playground.ghostPress
                    opacity: playground.ghostOpacity
                    visible: opacity > 0
                }
            }
        }
    }

    // --- Option tiles ---

    // Still picture of one visibility mode. All three share the framing; only
    // the dock's and the window's places differ: the dock at rest, half in
    // under the pointer, or leaving its place to the window.
    component VisibilityTile: DockStage {
        id: tile

        property int mode: 0

        anchors.fill: parent
        closeUp: sideways
        dockLengthReal: tileDock.restLengthReal
        Accessible.ignored: true

        EdgeFrame {
            id: tileFrame

            readonly property real zone: tileDock.thickness + tileDock.floatPx
            readonly property real windowDepth: Math.max(1, (depth - zone) * 0.8)
            readonly property real windowAlong: vertical ? along * 0.66 : Math.min(along * 0.6, windowDepth * 1.7)
            readonly property rect windowRect: rectAt(tile.mode === 2 ? zone * 0.25 : zone + (depth - zone) * 0.1,
                                                      (along - windowAlong) / 2, windowDepth, windowAlong)
            readonly property rect dockPlace: rectAt(tileDock.floatPx, (along - tileDock.length) / 2,
                                                     tileDock.thickness, tileDock.length)
            readonly property point pointer: pointAt(1, along * 0.5)

            x: -tile.desktop.x
            y: -tile.desktop.y
            width: tile.width
            height: tile.height
            edge: tile.edge

            // The window the stage shows.
            SceneWindow {
                readonly property var app: tileDock.runningApps[0] ?? {}

                appIcon: app.icon ?? "org.kde.dolphin"
                appFallback: app.fallback ?? "system-file-manager"
                windowTitle: app.name ?? ""
                x: tileFrame.windowRect.x
                y: tileFrame.windowRect.y
                width: tileFrame.windowRect.width
                height: tileFrame.windowRect.height
                unit: tile.dockUnit
            }

            // The place the dock is leaving.
            Rectangle {
                visible: tile.mode === 2
                x: tileFrame.dockPlace.x
                y: tileFrame.dockPlace.y
                width: tileFrame.dockPlace.width
                height: tileFrame.dockPlace.height
                radius: Math.min(tileDock.thickness / 2, tileDock.cornerRadius * tileDock.unit)
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.2)
                border.width: 1
                border.color: Kirigami.Theme.highlightColor
            }
        }

        SlidingDock {
            id: tileDock
            unit: tile.dockUnit
            edge: tile.edge
            backdrop: tile.backdrop
            active: false
            iconSize: tile.dockIconSize
            iconSpacing: tile.dockIconSpacing
            floating: tile.dockFloating
            maxZoomFactor: 1
            hidden: [0, 0.5, 0.7][tile.mode] ?? 0
        }

        PointerGlyph {
            // Kept partly inside the picture on the bottom and right edges,
            // where the arrow would hang past the screen.
            visible: tile.mode === 1
            size: Math.max(12, tile.height * 0.22)
            x: tileFrame.x + Math.min(tileFrame.pointer.x, tile.width - width * 0.5)
            y: tileFrame.y + Math.min(tileFrame.pointer.y, tile.height - height * 0.45)
        }
    }

    // A panel sits between the screen edge and the hidden dock; the glowing
    // strip is where the pointer brings the dock back.
    component RevealTile: DockStage {
        id: reveal

        /// 0 Screen edge, 1 Dock position.
        property int location: 0

        anchors.fill: parent
        closeUp: sideways
        dockLengthReal: revealDock.restLengthReal
        depthShare: 0.55
        insetReal: 44
        Accessible.ignored: true

        EdgeFrame {
            id: revealFrame

            readonly property real panelDepth: Math.max(8, reveal.insetReal * reveal.dockUnit)
            readonly property real stripDepth: Math.max(3, Kirigami.Units.smallSpacing)
            readonly property rect panelRect: rectAt(0, 0, panelDepth, along)
            readonly property rect startRect: rectAt(panelDepth * 0.25, panelDepth * 0.4, panelDepth * 0.5, panelDepth * 0.5)
            readonly property real clockLength: Math.min(panelDepth * 1.8, along * 0.3)
            readonly property rect clockRect: rectAt(panelDepth * 0.35, along - panelDepth * 0.4 - clockLength,
                                                     panelDepth * 0.3, clockLength)
            readonly property real triggerDepth: reveal.location === 0 ? 0 : panelDepth
            readonly property rect stripRect: rectAt(triggerDepth, along * 0.15, stripDepth, along * 0.7)
            readonly property rect glowRect: rectAt(Math.max(0, triggerDepth - stripDepth), along * 0.15 - stripDepth,
                                                    stripDepth * 3, along * 0.7 + stripDepth * 2)
            readonly property point pointer: pointAt(triggerDepth + stripDepth / 2, along * 0.5)

            x: -reveal.desktop.x
            y: -reveal.desktop.y
            width: reveal.width
            height: reveal.height
            edge: reveal.edge

            Rectangle {
                x: revealFrame.panelRect.x
                y: revealFrame.panelRect.y
                width: revealFrame.panelRect.width
                height: revealFrame.panelRect.height
                color: Kirigami.Theme.backgroundColor

                Kirigami.Theme.colorSet: Kirigami.Theme.Header
                Kirigami.Theme.inherit: false
            }
            Rectangle {
                x: revealFrame.startRect.x
                y: revealFrame.startRect.y
                width: revealFrame.startRect.width
                height: revealFrame.startRect.height
                radius: width * 0.25
                color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
            }
            Rectangle {
                x: revealFrame.clockRect.x
                y: revealFrame.clockRect.y
                width: revealFrame.clockRect.width
                height: revealFrame.clockRect.height
                radius: Math.min(width, height) / 2
                color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
            }
        }

        SlidingDock {
            id: revealDock
            unit: reveal.dockUnit
            edge: reveal.edge
            active: false
            iconSize: reveal.dockIconSize
            iconSpacing: reveal.dockIconSpacing
            floating: reveal.dockFloating
            maxZoomFactor: 1
            inset: revealFrame.panelDepth
            opacity: 0.45
        }

        Item {
            x: revealFrame.x
            y: revealFrame.y
            width: revealFrame.width
            height: revealFrame.height

            Rectangle {
                x: revealFrame.glowRect.x
                y: revealFrame.glowRect.y
                width: revealFrame.glowRect.width
                height: revealFrame.glowRect.height
                radius: Math.min(width, height) / 2
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.35)
            }
            Rectangle {
                x: revealFrame.stripRect.x
                y: revealFrame.stripRect.y
                width: revealFrame.stripRect.width
                height: revealFrame.stripRect.height
                radius: Math.min(width, height) / 2
                color: Kirigami.Theme.highlightColor
            }
            PointerGlyph {
                size: Math.max(12, reveal.height * 0.22)
                x: Math.min(revealFrame.pointer.x, reveal.width - width * 0.5)
                y: Math.min(revealFrame.pointer.y, reveal.height - height * 0.45)
            }
        }
    }

    // Small schematic window for the click tiles.
    component PictWindow: Rectangle {
        id: pict

        property bool accented: false

        radius: Math.max(2, height * 0.08)
        color: Kirigami.Theme.backgroundColor
        border.width: accented ? 2 : 1
        border.color: accented ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.3)

        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false

        Rectangle {
            x: pict.border.width
            y: pict.border.width
            width: parent.width - 2 * x
            height: Math.max(2, parent.height * 0.18)
            radius: Math.max(0, pict.radius - pict.border.width)
            color: Qt.alpha(pict.accented ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor,
                            pict.accented ? 0.5 : 0.15)
        }
        Column {
            x: parent.width * 0.12
            y: parent.height * 0.36
            width: parent.width * 0.76
            spacing: Math.max(1, parent.height * 0.09)

            Repeater {
                model: [0.9, 0.6, 0.75]
                delegate: Rectangle {
                    required property real modelData
                    width: pict.width * 0.76 * modelData
                    height: Math.max(1, pict.height * 0.07)
                    radius: height / 2
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
                }
            }
        }
    }

    // What a click on an app does, as a still result; `playing` acts it out.
    component ClickTile: Item {
        id: click

        /// "activate", "minimize", "cycle" or "previews".
        property string action: "activate"
        /// The app has several windows.
        property bool grouped: false
        property bool playing: false

        // Result of the click: 0 before, 1 after.
        property real t: 1
        property real press: 0
        property int turn: 0

        readonly property real iconSize: height * 0.26
        readonly property real iconX: width / 2
        readonly property real iconY: height - dockPanel.height / 2 - height * 0.05
        readonly property real windowWidth: Math.min(height * 0.72, width * 0.5)
        readonly property real windowHeight: windowWidth * 0.64
        readonly property real windowX: width / 2
        readonly property real windowY: height * 0.06 + windowHeight / 2 + height * 0.04

        anchors.fill: parent

        onPlayingChanged: {
            if (!playing) {
                t = 1
                press = 0
                turn = 0
            }
        }

        SequentialAnimation {
            running: click.playing
            loops: Animation.Infinite
            PropertyAction { target: click; property: "t"; value: 0 }
            PauseAnimation { duration: 450 }
            NumberAnimation { target: click; property: "press"; from: 0; to: 1; duration: 140; easing.type: Easing.OutCubic }
            ScriptAction { script: click.turn += 1 }
            ParallelAnimation {
                NumberAnimation { target: click; property: "t"; to: 1; duration: 360; easing.type: Easing.OutCubic }
                NumberAnimation { target: click; property: "press"; to: 0; duration: 300; easing.type: Easing.OutCubic }
            }
            PauseAnimation { duration: 1000 }
        }

        // Activate: the app's window comes in front of another one.
        PictWindow {
            visible: click.action === "activate"
            z: 1
            width: click.windowWidth
            height: click.windowHeight
            x: click.windowX - width / 2 + width * 0.22
            y: click.windowY - height / 2 - height * 0.08
        }
        PictWindow {
            visible: click.action === "activate"
            z: click.t > 0 ? 2 : 0
            accented: click.t > 0
            width: click.windowWidth
            height: click.windowHeight
            x: click.windowX - width / 2 - width * 0.22
            y: click.windowY - height / 2 + height * 0.08
            scale: 0.92 + 0.08 * click.t
        }

        // Minimize: the window shrinks into its icon; at rest its trail
        // shows the way.
        PictWindow {
            visible: click.action === "minimize" && click.grouped
            width: click.windowWidth
            height: click.windowHeight
            x: click.windowX - width / 2 + width * 0.24
            y: click.windowY - height / 2 - height * 0.08
        }
        Repeater {
            model: click.action === "minimize" ? [0, 0.4, 0.72] : []
            delegate: PictWindow {
                required property int index
                required property real modelData
                readonly property real way: click.playing ? click.t : modelData

                visible: index === 0 || !click.playing
                z: 1
                accented: true
                width: click.windowWidth
                height: click.windowHeight
                scale: 1 - 0.82 * way
                x: click.windowX + (click.iconX - click.windowX) * way - width / 2 - (click.grouped ? width * 0.12 * (1 - way) : 0)
                y: click.windowY + (click.iconY - click.windowY) * way - height / 2
                opacity: click.playing ? 1 - way * way : [0.45, 0.65, 1][index]
            }
        }

        // Cycle: every click brings the next window of the app to the front.
        Repeater {
            model: click.action === "cycle" ? 3 : 0
            delegate: PictWindow {
                required property int index
                readonly property int place: (index + click.turn) % 3

                z: 3 - place
                accented: place === 0
                width: click.windowWidth * 0.86
                height: click.windowHeight * 0.86
                x: click.windowX - width / 2 + (place - 1) * width * 0.3
                y: click.windowY - height / 2 + (1 - place) * height * 0.13
                Behavior on x {
                    enabled: click.playing
                    NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
                }
                Behavior on y {
                    enabled: click.playing
                    NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
                }
            }
        }

        // Previews: the app's windows side by side above the icon.
        Rectangle {
            visible: click.action === "previews"
            anchors.horizontalCenter: parent.horizontalCenter
            y: dockPanel.y - height - click.height * 0.07
            width: thumbnails.width + click.height * 0.12
            height: thumbnails.height + click.height * 0.12
            radius: Kirigami.Units.cornerRadius
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
            opacity: click.t
            scale: 0.85 + 0.15 * click.t
            transformOrigin: Item.Bottom

            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false

            Row {
                id: thumbnails
                anchors.centerIn: parent
                spacing: click.height * 0.06

                Repeater {
                    model: 3
                    delegate: PictWindow {
                        required property int index
                        accented: index === 0
                        height: click.height * 0.32
                        width: Math.min(height * 1.4, click.width * 0.25)
                    }
                }
            }
        }

        // The dock with the clicked app in the middle.
        Rectangle {
            id: dockPanel
            z: 4
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - height - parent.height * 0.05
            width: click.iconSize * 4
            height: click.iconSize * 1.25
            radius: height * 0.3
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)

            Kirigami.Theme.colorSet: Kirigami.Theme.Header
            Kirigami.Theme.inherit: false

            Repeater {
                model: 3
                delegate: Rectangle {
                    required property int index
                    readonly property bool clicked: index === 1
                    anchors.verticalCenter: parent.verticalCenter
                    x: parent.width / 2 + (index - 1) * click.iconSize * 1.2 - width / 2
                    width: click.iconSize * 0.9
                    height: width
                    radius: width * 0.25
                    color: clicked ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.18)
                    scale: clicked ? 1 - 0.14 * click.press : 1
                }
            }
            // Window indicators of the clicked app.
            WindowCount {
                visible: page.countsWindows
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 1
                look: Decorations.windows
                iconSize: click.iconSize
                count: click.grouped ? 3 : 1
                active: true
            }
            Row {
                visible: page.dotsWindows
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 1
                spacing: 2
                Repeater {
                    model: click.grouped ? 3 : 1
                    delegate: Rectangle {
                        width: Math.max(2, click.iconSize * 0.1)
                        height: width
                        radius: width / 2
                        color: Kirigami.Theme.textColor
                    }
                }
            }
        }

        PointerGlyph {
            visible: click.playing
            z: 5
            size: Math.max(12, click.height * 0.22)
            x: click.iconX
            y: click.iconY
            scale: 1 - 0.12 * click.press
        }
    }

    // The whole dock at rest: pinned apps, the other running ones, the closed
    // ones, whose end is pulled for more of them, and the Trash, which is
    // dragged to its place. The divider opens between pinned and running apps.
    component DockItems: Item {
        id: items

        property bool separated: false
        property bool trashShown: false
        property bool closedShown: false

        readonly property var apps: SettingsWindow.dockApps ?? []
        readonly property var closedApps: DockApps.recents(apps, 10)
        /// Slots the closed apps take up.
        property real closedLength: closedShown ? DockSettings.recentAppsCount : 0
        property real closedRoom: closedShown ? 1 : 0
        readonly property int pinnedCount: DockApps.pinnedCount(apps)
        /// Apps in front of the Trash.
        readonly property int trashIndex: DockApps.trashIndex(apps, DockSettings.trashSlot)
        // Shrinks to fit a long dock. The Trash always has its room, so showing
        // it moves the icons but does not resize them; so do the closed apps
        // while they are shown.
        readonly property real iconSize: Math.floor(Math.min(Kirigami.Units.iconSizes.medium,
            (width - Kirigami.Units.gridUnit) / ((apps.length + 1 + 10 * closedRoom) * 1.25 + 0.75)))
        readonly property real gap: Math.min(Kirigami.Units.largeSpacing, iconSize / 4)
        readonly property real pitch: iconSize + gap
        readonly property bool divided: pinnedCount > 0 && pinnedCount < apps.length
        property real opening: separated && divided ? 1 : 0
        property real trashOpening: trashShown ? 1 : 0

        // Places the Trash can take: before each pinned app, after the last one
        // and, with running apps there, at the end of the dock.
        readonly property int lastPlace: Math.max(1, pinnedCount + (pinnedCount < apps.length ? 1 : 0))
        readonly property int place: trashIndex >= apps.length ? lastPlace : Math.min(trashIndex, lastPlace)

        function indexOfPlace(place) {
            return place >= lastPlace ? apps.length : place
        }
        function putTrash(place) {
            DockSettings.trashSlot = place >= lastPlace ? -1 : place === 0 ? 0 : apps[place - 1].launcher + 1
        }
        function placeName(place) {
            return place >= lastPlace ? i18nc("@info position in the dock", "At the end")
                : place === 0 ? i18nc("@info position in the dock", "At the start")
                : i18nc("@info position in the dock, %1 is an app", "After %1", apps[place - 1].name)
        }
        /// Start of the Trash with `index` apps in front of it.
        function trashStart(index) {
            return gap + (index + (index < apps.length ? 0 : closedLength)) * pitch + (index > pinnedCount ? opening * gap * 2 : 0)
        }

        // The handle of the closed apps is below the dock.
        implicitHeight: panel.y + panel.height + Kirigami.Units.gridUnit * (0.75 + 2 * closedRoom)

        Behavior on closedLength {
            NumberAnimation { id: closedMotion; duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }
        Behavior on closedRoom {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }

        Behavior on opening {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }
        Behavior on trashOpening {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }

        Rectangle {
            id: panel

            anchors.horizontalCenter: parent.horizontalCenter
            // Room for the handle and its bubble.
            y: Kirigami.Units.gridUnit * 1.75
            width: items.gap + (items.apps.length + items.closedLength + items.trashOpening) * items.pitch
                + items.opening * items.gap * 2
            height: items.iconSize + items.gap * 2
            radius: Kirigami.Units.cornerRadius * 2
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.1)

            Kirigami.Theme.colorSet: Kirigami.Theme.Header
            Kirigami.Theme.inherit: false

            Repeater {
                model: items.apps
                delegate: Item {
                    id: slot

                    required property int index
                    required property var modelData
                    // 1 behind the Trash.
                    property real behindTrash: index >= items.trashIndex ? 1 : 0

                    Behavior on behindTrash {
                        NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                    }

                    x: items.gap + (index + behindTrash * items.trashOpening) * items.pitch
                        + (index >= items.pinnedCount ? items.opening * items.gap * 2 : 0)
                    y: items.gap
                    width: items.iconSize
                    height: items.iconSize

                    Kirigami.Icon {
                        anchors.fill: parent
                        source: slot.modelData.icon
                        fallback: slot.modelData.fallback
                    }
                    // Some of the pinned apps run too; the others only run.
                    readonly property bool running: index === 1 || index >= items.pinnedCount
                    Row {
                        visible: slot.running && page.dotsWindows
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.bottom
                        anchors.topMargin: (items.gap - height) / 2
                        spacing: Kirigami.Units.smallSpacing

                        Repeater {
                            model: Math.min(slot.modelData.windows ?? 1, 3)

                            Rectangle {
                                width: Kirigami.Units.smallSpacing
                                height: width
                                radius: width / 2
                                color: Kirigami.Theme.highlightColor
                            }
                        }
                    }
                    WindowCount {
                        visible: slot.running && page.countsWindows
                        x: (parent.width - width) / 2
                        y: parent.height + items.gap - edgeMargin - height
                        look: Decorations.windows
                        iconSize: items.iconSize
                        indicatorSpace: items.gap
                        count: slot.modelData.windows ?? 1
                    }
                }
            }

            Repeater {
                model: items.closedRoom > 0 ? items.closedApps : []
                delegate: Kirigami.Icon {
                    id: closedApp

                    required property int index
                    required property var modelData

                    x: items.gap + (items.apps.length + index + (items.trashIndex < items.apps.length ? items.trashOpening : 0)) * items.pitch
                        + items.opening * items.gap * 2
                    y: items.gap
                    width: items.iconSize
                    height: items.iconSize
                    scale: Math.max(0, Math.min(1, items.closedLength - index))
                    opacity: scale
                    visible: scale > 0
                    source: closedApp.modelData.icon
                    fallback: closedApp.modelData.fallback
                }
            }

            StageHandle {
                settingName: i18n("Number of closed apps")
                exactKey: "recentAppsCount"
                visible: items.closedShown
                value: DockSettings.recentAppsCount
                minimumValue: 1
                maximumValue: 10
                stepSize: 1
                valueText: value <= 1 ? i18nc("@info how many closed apps stay in the dock", "Only the last one")
                    : value < 5 ? i18nc("@info how many closed apps stay in the dock", "A few")
                    : value < 8 ? i18nc("@info how many closed apps stay in the dock", "Several")
                    : i18nc("@info how many closed apps stay in the dock", "Many")
                kind: StageHandle.HorizontalGrip
                // The dock is centered, so its end moves half as far.
                pixelsPerUnit: items.pitch / 2
                centerX: items.gap / 2 + (items.apps.length + items.closedLength
                    + (items.trashIndex < items.apps.length ? items.trashOpening : 0)) * items.pitch + items.opening * items.gap * 2
                centerY: panel.height + items.gap / 2
                bubbleBelow: true
                onMoved: value => DockSettings.recentAppsCount = Math.round(value)
            }

            Rectangle {
                // 1 with the Trash in front of the divider.
                property real trashBefore: items.trashIndex <= items.pinnedCount ? 1 : 0

                Behavior on trashBefore {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                x: (items.pinnedCount + trashBefore * items.trashOpening) * items.pitch + items.gap / 2
                    + items.opening * items.gap - width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: items.iconSize * items.opening
                color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
                visible: items.opening > 0
            }

            Kirigami.Icon {
                id: trash

                /// Start of the icon, under the pointer during a drag.
                property real start: trashGrab.dragging ? trashGrab.start : items.trashStart(items.trashIndex)

                Behavior on start {
                    enabled: !trashGrab.dragging && !closedMotion.running
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }

                x: start
                y: items.gap
                z: 1
                width: items.iconSize
                height: items.iconSize
                scale: items.trashOpening
                visible: scale > 0
                source: "user-trash"
            }

            StageHandle {
                id: trashHandle

                settingName: i18n("Trash position")
                visible: items.trashShown
                held: trashGrab.dragging
                heldPoint: trashGrab.pointer
                value: items.place
                minimumValue: 0
                maximumValue: items.lastPlace
                stepSize: 1
                valueText: items.placeName(items.place)
                exactText: valueText
                kind: StageHandle.HorizontalGrip
                centerX: trash.start + items.iconSize / 2
                centerY: -items.gap / 2
                onMoved: value => items.putTrash(value)

                // Escape during a drag; otherwise it closes the window.
                Keys.onShortcutOverride: event => {
                    event.accepted = trashGrab.dragging && event.key === Qt.Key_Escape
                }
                Keys.onEscapePressed: event => {
                    event.accepted = trashGrab.dragging
                    trashGrab.cancel()
                }
            }

            // The Trash and its handle are one thing to grab. Its places are
            // not evenly spaced, so the handle's own drag does not fit.
            MouseArea {
                id: trashGrab

                property bool dragging: false
                property point pointer
                property real start: 0
                property real _grabOffset: 0
                property int _pressSlot: -1

                function cancel() {
                    if (dragging) {
                        dragging = false
                        DockSettings.trashSlot = _pressSlot
                    }
                }

                x: Math.min(trash.x, trashHandle.x)
                y: trashHandle.y
                // StageHandle raises itself up to 2.
                z: 3
                width: Math.max(trash.width, trashHandle.width)
                height: items.gap + items.iconSize - y
                visible: items.trashShown
                preventStealing: true
                cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

                onPressed: mouse => {
                    pointer = mapToItem(panel, mouse.x, mouse.y)
                    start = trash.start
                    _grabOffset = pointer.x - start
                    _pressSlot = DockSettings.trashSlot
                    trashHandle.forceActiveFocus(Qt.MouseFocusReason)
                    dragging = true
                }
                onPositionChanged: mouse => {
                    if (!dragging) {
                        return
                    }
                    pointer = mapToItem(panel, mouse.x, mouse.y)
                    start = Math.max(items.gap, Math.min(items.trashStart(items.apps.length), pointer.x - _grabOffset))
                    let nearest = items.place
                    for (let place = 0; place <= items.lastPlace; ++place) {
                        if (Math.abs(items.trashStart(items.indexOfPlace(place)) - start)
                                < Math.abs(items.trashStart(items.indexOfPlace(nearest)) - start)) {
                            nearest = place
                        }
                    }
                    if (nearest !== items.place) {
                        items.putTrash(nearest)
                    }
                }
                onReleased: dragging = false
                onCanceled: cancel()
            }
        }
    }

    // ChoiceRow under a visible caption, for a group holding several.
    component CaptionedChoices: ColumnLayout {
        id: captioned

        property string caption
        property alias name: choices.name
        property alias columns: choices.columns
        default property alias cards: choices.data

        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing

        QQC2.Label {
            Layout.fillWidth: true
            text: captioned.caption
            color: Kirigami.Theme.textColor
            Accessible.ignored: true
        }
        ChoiceRow {
            id: choices
        }
    }

    // --- Below the stage ---

    SettingsGroup {
        title: i18n("Visibility")

        ChoiceRow {
            name: i18n("Visibility mode")
            columns: 3

            ChoiceCard {
                id: alwaysCard
                text: i18n("Always visible")
                description: i18n("Stays on screen")
                previewHeight: page.dockTileHeight
                badgeCorner: page.tileBadgeCorner
                Binding { target: alwaysCard; property: "checked"; value: DockSettings.visibilityMode === 0 }
                onChosen: DockSettings.visibilityMode = 0
                VisibilityTile { mode: 0 }
            }
            ChoiceCard {
                id: autoHideCard
                text: i18n("Auto hide")
                description: i18n("Shows at the screen edge")
                previewHeight: page.dockTileHeight
                badgeCorner: page.tileBadgeCorner
                Binding { target: autoHideCard; property: "checked"; value: DockSettings.visibilityMode === 1 }
                onChosen: DockSettings.visibilityMode = 1
                VisibilityTile { mode: 1 }
            }
            ChoiceCard {
                id: dodgeCard
                text: i18n("Dodge windows")
                description: i18n("Hides under windows")
                previewHeight: page.dockTileHeight
                badgeCorner: page.tileBadgeCorner
                Binding { target: dodgeCard; property: "checked"; value: DockSettings.visibilityMode === 2 }
                onChosen: DockSettings.visibilityMode = 2
                VisibilityTile { mode: 2 }
            }
        }

        SwitchRow {
            visible: DockSettings.visibilityMode === 0
            text: i18n("Reserve screen space")
            description: i18n("Maximized windows avoid the dock")
            checked: DockSettings.reserveScreenSpace
            onToggled: (checked) => DockSettings.reserveScreenSpace = checked
        }

        SwitchRow {
            visible: DockSettings.visibilityMode === 2
            text: i18n("Only dodge active window")
            description: i18n("When off, hides for any overlapping window")
            checked: DockSettings.dodgeActiveOnly
            onToggled: (checked) => DockSettings.dodgeActiveOnly = checked
        }
    }

    SettingsGroup {
        visible: page.canHide
        title: i18n("Timing")

        Timeline {
            id: showDelayTimeline
            startLabel: i18n("Pointer reaches the edge")
            startIcon: "input-mouse"
            endLabel: i18n("Dock appears")
            settingName: i18n("Show delay")
            exactKey: "showDelay"
            from: 0
            to: 2000
            stepSize: 50
            value: DockSettings.showDelay
            leadIn: page.ghostTravel
            onMoved: (value) => DockSettings.showDelay = value
            onPlayStarted: {
                hideDelayTimeline.stop()
                attentionTimeline.stop()
                page.stageItem?.scenes.actOut("show")
            }
            onReached: page.stageItem?.scenes.delayReached("show")
            onPlayStopped: page.stageItem?.scenes.delayStopped("show")
        }

        Timeline {
            id: hideDelayTimeline
            startLabel: i18n("Pointer leaves the dock")
            startIcon: "input-mouse"
            endLabel: i18n("Dock hides")
            settingName: i18n("Hide delay")
            exactKey: "hideDelay"
            from: 0
            to: 2000
            stepSize: 50
            value: DockSettings.hideDelay
            leadIn: page.ghostTravel
            onMoved: (value) => DockSettings.hideDelay = value
            onPlayStarted: {
                showDelayTimeline.stop()
                attentionTimeline.stop()
                page.stageItem?.scenes.actOut("hide")
            }
            onReached: page.stageItem?.scenes.delayReached("hide")
            onPlayStopped: page.stageItem?.scenes.delayStopped("hide")
        }
    }

    SettingsGroup {
        visible: page.canHide
        title: i18n("Reveal trigger")
        description: i18n("When a panel shares the dock's edge")

        ChoiceRow {
            name: i18n("Reveal trigger")
            columns: 2

            ChoiceCard {
                id: screenEdgeCard
                text: i18n("Screen edge")
                previewHeight: page.dockTileHeight
                badgeCorner: page.tileBadgeCorner
                Binding { target: screenEdgeCard; property: "checked"; value: DockSettings.revealTriggerLocation === 0 }
                onChosen: DockSettings.revealTriggerLocation = 0
                RevealTile { location: 0 }
            }
            ChoiceCard {
                id: dockPositionCard
                text: i18n("Dock position")
                previewHeight: page.dockTileHeight
                badgeCorner: page.tileBadgeCorner
                Binding { target: dockPositionCard; property: "checked"; value: DockSettings.revealTriggerLocation === 1 }
                onChosen: DockSettings.revealTriggerLocation = 1
                RevealTile { location: 1 }
            }
        }
    }

    SettingsGroup {
        enabled: page.canHide
        title: i18n("When a window is minimized")
        description: page.canHide ? "" : i18n("Applies to Auto hide and Dodge windows")

        SwitchRow {
            text: i18n("Show the dock when a window is minimized")
            description: i18n("The hidden dock comes out while the window flies to its icon")
            checked: DockSettings.revealOnMinimize
            onToggled: (checked) => {
                DockSettings.revealOnMinimize = checked
                if (checked) {
                    showDelayTimeline.stop()
                    hideDelayTimeline.stop()
                    attentionTimeline.stop()
                    page.actOut("minimizeReveal")
                }
            }
            // Undo and Restore Defaults switch it off as well.
            onCheckedChanged: {
                const scenes = page.stageItem?.scenes
                if (!checked && scenes?.acting === "minimizeReveal") {
                    scenes.interrupt()
                }
            }
        }
    }

    SettingsGroup {
        enabled: page.canHide
        title: i18n("When an app calls")
        description: page.canHide ? "" : i18n("Applies to Auto hide and Dodge windows")

        SwitchRow {
            text: i18n("Show the dock when an app calls")
            description: i18n("The hidden dock comes out, except during Do Not Disturb")
            checked: DockSettings.revealOnAttention
            onToggled: (checked) => {
                DockSettings.revealOnAttention = checked
                if (checked) {
                    attentionTimeline.play()
                }
            }
        }
        Timeline {
            id: attentionTimeline
            enabled: DockSettings.revealOnAttention
            startLabel: i18n("App calls")
            startIcon: "notifications-symbolic"
            endLabel: i18n("Dock hides again")
            settingName: i18n("Reveal duration")
            exactKey: "attentionRevealDuration"
            from: 0
            to: 60
            stepSize: 1
            infiniteAtZero: true
            infiniteText: i18n("Once I answer")
            millisecondsPerUnit: 1000
            suffix: i18nc("@label unit, seconds", "s")
            words: value => lastingWords(value)
            value: DockSettings.attentionRevealDuration
            leadIn: page.ghostTravel
            onMoved: (value) => DockSettings.attentionRevealDuration = value
            onPlayStarted: {
                showDelayTimeline.stop()
                hideDelayTimeline.stop()
                page.stageItem?.scenes.actOut("call")
            }
            onReached: page.stageItem?.scenes.delayReached("call")
            onPlayStopped: page.stageItem?.scenes.delayStopped("call")
        }
    }

    SettingsGroup {
        title: i18n("Clicking an app")

        CaptionedChoices {
            caption: i18n("With one window")
            name: i18n("Single window click action")
            columns: 2

            ChoiceCard {
                id: activateCard
                text: i18n("Activate window")
                previewHeight: Kirigami.Units.gridUnit * 5
                Binding { target: activateCard; property: "checked"; value: DockSettings.singleWindowClickAction === 0 }
                onChosen: {
                    DockSettings.singleWindowClickAction = 0
                    page.actOut("activate")
                }
                ClickTile {
                    action: "activate"
                    playing: page.windowActive && activateCard.previewActive
                }
            }
            ChoiceCard {
                id: minimizeSingleCard
                text: i18n("Minimize active window")
                previewHeight: Kirigami.Units.gridUnit * 5
                Binding { target: minimizeSingleCard; property: "checked"; value: DockSettings.singleWindowClickAction === 1 }
                onChosen: {
                    DockSettings.singleWindowClickAction = 1
                    page.actOut("minimize")
                }
                ClickTile {
                    action: "minimize"
                    playing: page.windowActive && minimizeSingleCard.previewActive
                }
            }
        }

        CaptionedChoices {
            caption: i18n("With several windows")
            name: i18n("Grouped window click action")
            columns: 3

            ChoiceCard {
                id: cycleCard
                text: i18n("Cycle through windows")
                previewHeight: Kirigami.Units.gridUnit * 5
                Binding { target: cycleCard; property: "checked"; value: DockSettings.groupedWindowClickAction === 0 }
                onChosen: {
                    DockSettings.groupedWindowClickAction = 0
                    page.actOut("cycle")
                }
                ClickTile {
                    action: "cycle"
                    grouped: true
                    playing: page.windowActive && cycleCard.previewActive
                }
            }
            ChoiceCard {
                id: previewsCard
                text: i18n("Show window previews")
                previewHeight: Kirigami.Units.gridUnit * 5
                Binding { target: previewsCard; property: "checked"; value: DockSettings.groupedWindowClickAction === 1 }
                onChosen: {
                    DockSettings.groupedWindowClickAction = 1
                    page.actOut("previews")
                }
                ClickTile {
                    action: "previews"
                    grouped: true
                    playing: page.windowActive && previewsCard.previewActive
                }
            }
            ChoiceCard {
                id: minimizeGroupedCard
                text: i18n("Minimize active window")
                previewHeight: Kirigami.Units.gridUnit * 5
                Binding { target: minimizeGroupedCard; property: "checked"; value: DockSettings.groupedWindowClickAction === 2 }
                onChosen: {
                    DockSettings.groupedWindowClickAction = 2
                    page.actOut("minimizeGrouped")
                }
                ClickTile {
                    action: "minimize"
                    grouped: true
                    playing: page.windowActive && minimizeGroupedCard.previewActive
                }
            }
        }
    }

    SettingsGroup {
        title: i18n("Items in the dock")

        // The picture is for the Trash to be dragged in.
        HoverHandler {
            id: zonesHover
            parent: zonesRow
        }

        DockItems {
            Layout.fillWidth: true
            separated: DockSettings.separateLaunchers
            trashShown: page.trashShown
            closedShown: DockSettings.showRecentApps
        }

        SwitchRow {
            id: zonesRow
            text: i18n("Separate pinned and running apps")
            description: i18n("Apps that are only running follow after a divider")
            checked: DockSettings.separateLaunchers
            onToggled: (checked) => DockSettings.separateLaunchers = checked
        }

        SwitchRow {
            text: i18n("Keep recently closed apps")
            description: i18n("Apps you did not pin stay a while after you close them. Turning this off forgets them.")
            checked: DockSettings.showRecentApps
            onToggled: (checked) => DockSettings.showRecentApps = checked
        }

        ExcludedApps {
            visible: DockSettings.showRecentApps
        }

        SwitchRow {
            text: i18n("Show Trash in the dock")
            description: SettingsWindow.trashAvailable
                    ? i18n("Moves files dropped on it to the Trash. Drag it here or in the dock to place it.")
                    : i18n("Not available in the Flatpak package, which has no access to your files.")
            checked: page.trashShown
                enabled: SettingsWindow.trashAvailable
            onToggled: (checked) => DockSettings.showTrash = checked
        }
    }
}
