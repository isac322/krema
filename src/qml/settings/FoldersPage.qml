// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import com.bhyoo.krema 1.0

SettingsPage {
    id: page
    title: i18n("Folders & Files")
    subtitle: i18n("Folder stacks, file tiles and how they open from the dock")

    property int selectedFolderIndex: 0
    property int sampleFolderDisplay: 0
    property int sampleFolderView: 0
    property bool previewStackOpen: true
    property real previewProgress: previewStackOpen ? 1.0 : 0.0
    Behavior on previewProgress {
        NumberAnimation {
            duration: page.previewStackOpen ? 210 : (page.resolvedFolderPreviewView === 1 ? 225 : 130)
            easing.type: page.previewStackOpen
                ? (page.resolvedFolderPreviewView === 1 ? Easing.Bezier : Easing.OutCubic)
                : (page.resolvedFolderPreviewView === 1 ? Easing.Bezier : Easing.InQuad)
            easing.bezierCurve: page.previewStackOpen ? [0.4, 0, 0.45, 1, 1, 1] : [0.45, 0, 0.4, 1, 1, 1]
        }
    }
    onSelectedFolderIndexChanged: previewStackOpen = true
    onSampleFolderDisplayChanged: previewStackOpen = true
    onSampleFolderViewChanged: previewStackOpen = true

    readonly property var sampleFolderItems: [
        { name: i18n("Vacation.jpg"), icon: "image-jpeg", isDir: false },
        { name: i18n("Notes.md"), icon: "text-markdown", isDir: false },
        { name: i18n("Projects"), icon: "folder", isDir: true },
        { name: i18n("Budget.ods"), icon: "x-office-spreadsheet", isDir: false },
        { name: i18n("Slides.odp"), icon: "x-office-presentation", isDir: false },
        { name: i18n("Report.pdf"), icon: "application-pdf", isDir: false },
        { name: i18n("Design"), icon: "folder-pictures", isDir: true },
        { name: i18n("Track.flac"), icon: "audio-flac", isDir: false },
        { name: i18n("Archive.tar.gz"), icon: "package-x-generic", isDir: false },
        { name: i18n("Clip.mp4"), icon: "video-mp4", isDir: false },
        { name: i18n("Manual.pdf"), icon: "application-pdf", isDir: false },
        { name: i18n("Draft.odt"), icon: "x-office-document", isDir: false },
        { name: i18n("Mockup.png"), icon: "image-png", isDir: false },
        { name: i18n("Scripts"), icon: "folder-script", isDir: true },
        { name: i18n("Build.log"), icon: "text-plain", isDir: false },
        { name: i18n("Dataset.csv"), icon: "text-csv", isDir: false }
    ]

    function parseFolderEntry(entry) {
        const parts = String(entry || "").split("\t")
        const url = parts[0] || ""
        const sort = parts.length > 1 && parts[1] !== "" ? parseInt(parts[1], 10) : 1
        const display = parts.length > 2 && parts[2] !== "" ? parseInt(parts[2], 10) : 0
        const view = parts.length > 3 && parts[3] !== "" ? parseInt(parts[3], 10) : 0
        return {
            url: url,
            sort: isNaN(sort) ? 1 : sort,
            display: isNaN(display) ? 0 : display,
            view: isNaN(view) ? 0 : view
        }
    }

    function updateFolderEntry(idx, display, view) {
        if (idx < 0 || idx >= DockSettings.dockFolders.length) {
            return
        }
        const parsed = parseFolderEntry(DockSettings.dockFolders[idx])
        const nextEntry = DockSections.folderEntry(parsed.url, parsed.sort, display, view)
        let copy = DockSettings.dockFolders.slice()
        copy[idx] = nextEntry
        DockSettings.dockFolders = copy
        page.previewStackOpen = true
    }

    readonly property int _activeFolderIdx: DockSettings.dockFolders.length > 0
        ? Math.max(0, Math.min(selectedFolderIndex, DockSettings.dockFolders.length - 1))
        : -1
    readonly property var _activeFolderParsed: _activeFolderIdx >= 0
        ? parseFolderEntry(DockSettings.dockFolders[_activeFolderIdx])
        : { url: "", sort: 1, display: sampleFolderDisplay, view: sampleFolderView }
    readonly property string activeFolderTitle: {
        if (_activeFolderIdx < 0) {
            return i18n("Downloads")
        }
        const raw = decodeURIComponent(String(_activeFolderParsed.url).replace(/^file:\/\//, "")).replace(/\/+$/, "")
        const parts = raw.split("/")
        return parts[parts.length - 1] || i18n("Folder")
    }
    readonly property string activeFolderIcon: _activeFolderIdx >= 0
        ? DockSections.iconNameForUrl(_activeFolderParsed.url)
        : "folder-downloads"
    readonly property int activeFolderDisplay: _activeFolderParsed.display
    readonly property int activeFolderView: _activeFolderParsed.view
    readonly property int resolvedFolderPreviewView: activeFolderView === 0
        ? (sampleFolderItems.length <= DockSettings.stackFanCount ? 1 : 2)
        : activeFolderView

    // --- Live interactive Folder stack stage ---
    stage: Component {
        Item {
            implicitHeight: folderStage.implicitHeight

            DesktopStage {
                id: folderStage
                anchors.fill: parent
                maximumHeight: Kirigami.Units.gridUnit * 19
                edge: 1
                active: page.windowActive

                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Folder stack live preview")

                Item {
                    id: folderScene
                    width: folderStage.width
                    height: folderStage.height
                    x: (parent.width - width) / 2
                    y: parent.height - height

                    readonly property real dockTileSize: Math.round(Kirigami.Units.gridUnit * 2.2)
                    readonly property real dockBarHeight: dockTileSize + Kirigami.Units.smallSpacing * 2
                    readonly property real dockBottomY: height - Kirigami.Units.smallSpacing * 1.5 - dockBarHeight
                    readonly property real tileCenterX: Math.round(width / 2 + Kirigami.Units.gridUnit * 3)
                    readonly property real tileTopY: dockBottomY + Kirigami.Units.smallSpacing

                    // Clicking the wallpaper backdrop closes an open stack, matching the live dock.
                    MouseArea {
                        anchors.fill: parent
                        onClicked: if (page.previewStackOpen) page.previewStackOpen = false
                    }

                    // Status pill identifying the folder, view, and click state.
                    Rectangle {
                        z: 10
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.margins: Kirigami.Units.smallSpacing * 1.5
                        implicitWidth: statusRow.implicitWidth + Kirigami.Units.largeSpacing * 1.5
                        implicitHeight: statusRow.implicitHeight + Kirigami.Units.smallSpacing
                        radius: height / 2
                        Kirigami.Theme.colorSet: Kirigami.Theme.Window
                        Kirigami.Theme.inherit: false
                        color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.9)

                        RowLayout {
                            id: statusRow
                            anchors.centerIn: parent
                            spacing: Kirigami.Units.smallSpacing

                            Kirigami.Icon {
                                implicitWidth: Kirigami.Units.iconSizes.small
                                implicitHeight: implicitWidth
                                source: page.activeFolderIcon
                                fallback: "folder"
                            }
                            QQC2.Label {
                                readonly property string displayText: page.activeFolderDisplay === 0
                                    ? i18n("Stack") : i18n("Folder")
                                readonly property string viewText: page.resolvedFolderPreviewView === 1
                                    ? i18n("Fan")
                                    : page.resolvedFolderPreviewView === 2 ? i18n("Grid") : i18n("List")
                                readonly property string stateText: !page.previewStackOpen
                                    ? i18n("Closed")
                                    : page.activeFolderView === 0 ? i18n("%1 (Auto)", viewText) : viewText
                                text: i18n("%1 · %2 · %3", page.activeFolderTitle, displayText, stateText)
                                font.pointSize: Kirigami.Theme.smallFont.pointSize
                                color: Kirigami.Theme.textColor
                                Accessible.ignored: true
                            }
                        }
                    }

                    // Bottom miniature dock bar with an interactive folder/stack tile.
                    Rectangle {
                        id: previewDockBar
                        z: 4
                        readonly property real sidePad: Kirigami.Units.smallSpacing * 1.5
                        readonly property real tileGap: Kirigami.Units.smallSpacing
                        width: 4 * folderScene.dockTileSize + 4 * tileGap + 1 + 2 * sidePad
                        height: folderScene.dockBarHeight
                        x: Math.max(Kirigami.Units.smallSpacing,
                            Math.min(folderScene.width - width - Kirigami.Units.smallSpacing,
                                     folderScene.tileCenterX + folderScene.dockTileSize / 2 + sidePad - width))
                        y: folderScene.dockBottomY
                        radius: Math.min(height / 2, Kirigami.Units.cornerRadius * 2)
                        Kirigami.Theme.colorSet: Kirigami.Theme.Header
                        Kirigami.Theme.inherit: false
                        color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.85)
                        border.width: 1
                        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.14)

                        // Eat accidental dock bar clicks outside the folder tile.
                        MouseArea { anchors.fill: parent }

                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: previewDockBar.sidePad
                            spacing: previewDockBar.tileGap

                            Repeater {
                                model: [
                                    { icon: "org.kde.dolphin", fallback: "system-file-manager" },
                                    { icon: "org.kde.konsole", fallback: "utilities-terminal" },
                                    { icon: "org.kde.kate", fallback: "accessories-text-editor" }
                                ]
                                delegate: Kirigami.Icon {
                                    required property var modelData
                                    width: folderScene.dockTileSize
                                    height: width
                                    source: modelData.icon
                                    fallback: modelData.fallback
                                    opacity: 0.72
                                }
                            }

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 1
                                height: folderScene.dockTileSize * 0.75
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
                            }

                            // Interactive folder tile rendered as Stack (3-item pile) or Folder icon.
                            Item {
                                id: previewTile
                                width: folderScene.dockTileSize
                                height: width
                                scale: tileMouse.containsMouse ? 1.08 : 1.0
                                Behavior on scale {
                                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                                }

                                Rectangle {
                                    anchors.fill: parent
                                    anchors.margins: -3
                                    radius: Kirigami.Units.cornerRadius * 1.5
                                    color: tileMouse.containsMouse || page.previewStackOpen
                                        ? Qt.alpha(Kirigami.Theme.highlightColor, tileMouse.containsMouse ? 0.28 : 0.14)
                                        : "transparent"
                                }

                                Kirigami.Icon {
                                    anchors.centerIn: parent
                                    visible: page.activeFolderDisplay === 1
                                    width: parent.width
                                    height: width
                                    source: page.activeFolderIcon
                                    fallback: "folder"
                                }

                                Repeater {
                                    model: page.activeFolderDisplay === 0 ? 3 : 0
                                    delegate: Item {
                                        required property int index
                                        readonly property int depth: 2 - index
                                        readonly property real step: previewTile.width * 3.5 / 48
                                        width: previewTile.width * (depth === 0 ? 0.92 : 0.84)
                                        height: width
                                        x: (previewTile.width - width) / 2
                                            + (depth === 1 ? -step : depth === 2 ? step : 0)
                                        y: (previewTile.height - height) / 2 - depth * step * 0.7
                                        rotation: depth === 1 ? -6 : depth === 2 ? 6 : 0

                                        Kirigami.Icon {
                                            anchors.fill: parent
                                            source: page.sampleFolderItems[depth].icon
                                        }
                                    }
                                }

                                MouseArea {
                                    id: tileMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    Accessible.role: Accessible.Button
                                    Accessible.name: i18n("Toggle folder stack preview")
                                    onClicked: page.previewStackOpen = !page.previewStackOpen
                                }
                            }
                        }
                    }

                    // --- View 1: Realistic proportional Curved Fan (cropped at stage top if taller) ---
                    Item {
                        id: fanPreview
                        anchors.fill: parent
                        z: 2
                        visible: page.resolvedFolderPreviewView === 1 && page.previewProgress > 0.01

                        readonly property int shown: Math.min(page.sampleFolderItems.length, DockSettings.stackFanCount)
                        readonly property int hidden: page.sampleFolderItems.length - shown
                        readonly property real fanScale: 0.65
                        readonly property real vScale: (DockSettings.stackFanIconSize / 52) * fanScale
                        readonly property real iconD: DockSettings.stackFanIconSize * fanScale
                        readonly property real pitch: 64 * vScale
                        readonly property real startCenterX: folderScene.tileCenterX
                        readonly property real startCenterY: folderScene.tileTopY + folderScene.dockTileSize / 2
                        readonly property real baseCenterY: folderScene.tileTopY - 12 * fanScale - iconD * 0.5
                        readonly property real t: page.previewProgress
                        readonly property real labelScale: Math.max(0, Math.min(1, (t - 0.15) / 0.85))

                        Repeater {
                            model: fanPreview.shown
                            delegate: Item {
                                required property int index
                                readonly property var entry: page.sampleFolderItems[index]
                                readonly property real openCx: folderScene.tileCenterX + (1.93 * index + 0.681 * index * index) * fanPreview.vScale
                                readonly property real openCy: fanPreview.baseCenterY - index * fanPreview.pitch
                                readonly property real cx: fanPreview.startCenterX + (openCx - fanPreview.startCenterX) * fanPreview.t
                                readonly property real cy: fanPreview.startCenterY + (openCy - fanPreview.startCenterY) * fanPreview.t
                                width: fanPreview.iconD
                                height: width
                                x: cx - width / 2
                                y: cy - height / 2
                                z: fanPreview.shown - index
                                rotation: Math.atan((1.93 + 1.362 * index) / 64) * 180 / Math.PI * fanPreview.t
                                scale: fanMouse.containsMouse ? 1.06 : 1.0

                                Kirigami.Icon {
                                    anchors.fill: parent
                                    source: entry.icon
                                }

                                Rectangle {
                                    anchors.right: parent.left
                                    anchors.rightMargin: Math.max(4, 8 * fanPreview.vScale)
                                    anchors.verticalCenter: parent.verticalCenter
                                    height: fanRowLabel.implicitHeight + 6
                                    width: Math.min(fanRowLabel.implicitWidth + height, Kirigami.Units.gridUnit * 8.5)
                                    radius: height / 2
                                    visible: fanPreview.labelScale > 0.05
                                    scale: fanPreview.labelScale
                                    transformOrigin: Item.Right
                                    opacity: fanPreview.labelScale
                                    color: fanMouse.containsMouse
                                        ? Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
                                        : Qt.alpha(Kirigami.Theme.backgroundColor, 0.92)
                                    border.width: fanMouse.containsMouse ? 1 : 0
                                    border.color: Kirigami.Theme.highlightColor

                                    QQC2.Label {
                                        id: fanRowLabel
                                        anchors.centerIn: parent
                                        width: parent.width - parent.height * 0.7
                                        text: entry.name
                                        font.pointSize: Kirigami.Theme.smallFont.pointSize
                                        elide: Text.ElideMiddle
                                        horizontalAlignment: Text.AlignHCenter
                                        color: Kirigami.Theme.textColor
                                        Accessible.ignored: true
                                    }
                                }

                                MouseArea {
                                    id: fanMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.previewStackOpen = false
                                }
                            }
                        }

                        // Top action pill ("N More in File Manager" or "Open in File Manager").
                        Item {
                            readonly property int i: fanPreview.shown
                            readonly property real openCx: folderScene.tileCenterX + (1.93 * i + 0.681 * i * i) * fanPreview.vScale
                            readonly property real openCy: fanPreview.baseCenterY - i * fanPreview.pitch
                            readonly property real cx: fanPreview.startCenterX + (openCx - fanPreview.startCenterX) * fanPreview.t
                            readonly property real cy: fanPreview.startCenterY + (openCy - fanPreview.startCenterY) * fanPreview.t
                            width: fanPreview.iconD
                            height: width
                            x: cx - width / 2
                            y: cy - height / 2
                            rotation: Math.atan((1.93 + 1.362 * i) / 64) * 180 / Math.PI * fanPreview.t

                            Rectangle {
                                anchors.centerIn: parent
                                width: parent.width * 0.8
                                height: width
                                radius: width / 2
                                color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.92)
                                Kirigami.Icon {
                                    anchors.centerIn: parent
                                    width: Math.max(10, parent.width * 0.62)
                                    height: width
                                    source: "go-next-symbolic"
                                }
                            }
                            Rectangle {
                                anchors.right: parent.left
                                anchors.rightMargin: Math.max(4, 8 * fanPreview.vScale)
                                anchors.verticalCenter: parent.verticalCenter
                                height: fanMoreLabel.implicitHeight + 6
                                width: fanMoreLabel.implicitWidth + height
                                radius: height / 2
                                visible: fanPreview.labelScale > 0.05
                                scale: fanPreview.labelScale
                                transformOrigin: Item.Right
                                opacity: fanPreview.labelScale
                                color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.92)
                                QQC2.Label {
                                    id: fanMoreLabel
                                    anchors.centerIn: parent
                                    text: fanPreview.hidden > 0
                                        ? i18np("%1 More in File Manager", "%1 More in File Manager", fanPreview.hidden)
                                        : i18n("Open in File Manager")
                                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                                    color: Kirigami.Theme.textColor
                                    Accessible.ignored: true
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.previewStackOpen = false
                            }
                        }
                    }

                    // --- View 2 / 3: Interactive Grid (with edge/corner drag resize) & List panels ---
                    Item {
                        id: panelPreview
                        z: 3
                        visible: page.resolvedFolderPreviewView >= 2 && page.previewProgress > 0.01
                        readonly property bool isGrid: page.resolvedFolderPreviewView === 2
                        readonly property real gridScale: 0.5
                        readonly property real gridIconD: Math.max(16, Math.round(DockSettings.stackGridIconSize * gridScale))
                        readonly property real cellW: Math.round(Math.max(gridIconD * 1.75, gridIconD + Kirigami.Units.gridUnit * 2.5))
                        readonly property real cellH: Math.round(gridIconD + Kirigami.Units.gridUnit * 1.65)
                        readonly property real panelMargin: Kirigami.Units.smallSpacing * 1.5
                        readonly property real headerH: Math.max(gridHeaderRow.implicitHeight, Kirigami.Units.gridUnit * 1.4) + panelMargin
                        readonly property real autoGridW: 4 * cellW + 2 * panelMargin
                        readonly property real autoGridH: headerH + 2 * cellH + panelMargin + Kirigami.Units.smallSpacing
                        readonly property real minGridW: 3 * cellW + 2 * panelMargin
                        readonly property real minGridH: headerH + cellH + panelMargin + Kirigami.Units.smallSpacing
                        readonly property real maxGridW: Math.max(minGridW, folderScene.width - Kirigami.Units.largeSpacing * 2)
                        readonly property real maxGridH: Math.max(minGridH, folderScene.tileTopY - 12 - Kirigami.Units.gridUnit * 1.6)
                        readonly property int listShown: Math.min(page.sampleFolderItems.length, DockSettings.stackListCount)
                        readonly property int listExtra: Math.max(0, page.sampleFolderItems.length - DockSettings.stackListCount)

                        function clampGridW(w) { return Math.max(minGridW, Math.min(maxGridW, w)) }
                        function clampGridH(h) { return Math.max(minGridH, Math.min(maxGridH, h)) }

                        width: isGrid
                            ? clampGridW(DockSettings.stackGridWidth > 0 ? DockSettings.stackGridWidth * gridScale : autoGridW)
                            : Math.min(folderScene.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 13)
                        height: isGrid
                            ? clampGridH(DockSettings.stackGridHeight > 0 ? DockSettings.stackGridHeight * gridScale : autoGridH)
                            : Math.min(maxGridH, listPreviewContent.implicitHeight + Kirigami.Units.smallSpacing * 2)
                        x: Math.max(Kirigami.Units.smallSpacing,
                            Math.min(folderScene.width - width - Kirigami.Units.smallSpacing,
                                     folderScene.tileCenterX - width / 2))
                        y: folderScene.tileTopY - height - 10

                        readonly property real notchCenterX: Math.max(12, Math.min(width - 12, folderScene.tileCenterX - x))

                        transform: Scale {
                            origin.x: panelPreview.notchCenterX
                            origin.y: panelPreview.height + 5
                            xScale: 0.3 + 0.7 * page.previewProgress
                            yScale: xScale
                        }
                        opacity: page.previewStackOpen
                            ? Math.pow(page.previewProgress, 1.6)
                            : page.previewProgress * page.previewProgress

                        // Swallow clicks inside the panel body so they don't hit the backdrop.
                        MouseArea { anchors.fill: parent }

                        // Panel body
                        Rectangle {
                            anchors.fill: parent
                            radius: Kirigami.Units.cornerRadius * 2
                            color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.94)
                            border.width: 1
                            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
                            clip: true

                            // Grid content (scrollable + adaptive columns + resize handles)
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: panelPreview.panelMargin
                                spacing: Kirigami.Units.smallSpacing
                                visible: panelPreview.isGrid

                                RowLayout {
                                    id: gridHeaderRow
                                    Layout.fillWidth: true
                                    QQC2.Label {
                                        Layout.fillWidth: true
                                        text: page.activeFolderTitle
                                        font.bold: true
                                        font.pointSize: Kirigami.Theme.smallFont.pointSize
                                        elide: Text.ElideMiddle
                                        horizontalAlignment: Text.AlignHCenter
                                        color: Kirigami.Theme.textColor
                                    }
                                    QQC2.Label {
                                        text: DockSettings.stackGridWidth > 0 || DockSettings.stackGridHeight > 0
                                            ? i18nc("@label dimensions", "%1 × %2",
                                                    Math.round(panelPreview.width / panelPreview.gridScale),
                                                    Math.round(panelPreview.height / panelPreview.gridScale))
                                            : i18nc("@label icon size", "%1 px", DockSettings.stackGridIconSize)
                                        font.pointSize: Kirigami.Theme.smallFont.pointSize
                                        color: page.secondaryTextColor
                                        Accessible.ignored: true
                                    }
                                }

                                QQC2.ScrollView {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                                    GridView {
                                        clip: true
                                        readonly property int columns: Math.max(1, Math.floor(width / panelPreview.cellW))
                                        leftMargin: Math.max(0, (width - columns * panelPreview.cellW) / 2)
                                        cellWidth: panelPreview.cellW
                                        cellHeight: panelPreview.cellH
                                        model: panelPreview.visible && panelPreview.isGrid ? page.sampleFolderItems : []
                                        delegate: QQC2.ItemDelegate {
                                            required property var modelData
                                            width: panelPreview.cellW
                                            height: panelPreview.cellH
                                            padding: 2
                                            onClicked: page.previewStackOpen = false
                                            contentItem: Column {
                                                anchors.centerIn: parent
                                                width: parent.width - 4
                                                spacing: 3
                                                Kirigami.Icon {
                                                    anchors.horizontalCenter: parent.horizontalCenter
                                                    width: panelPreview.gridIconD
                                                    height: width
                                                    source: modelData.icon
                                                }
                                                QQC2.Label {
                                                    width: parent.width
                                                    text: modelData.name
                                                    font.pointSize: Math.max(7, Kirigami.Theme.smallFont.pointSize * 0.9)
                                                    horizontalAlignment: Text.AlignHCenter
                                                    elide: Text.ElideMiddle
                                                    color: Kirigami.Theme.textColor
                                                    Accessible.ignored: true
                                                }
                                            }
                                        }
                                    }
                                }
                            }

                            // Interactive Grid resize handles (top edge, sides, top corners)
                            Repeater {
                                model: panelPreview.isGrid ? [
                                    { h: false, v: true, side: 0 },
                                    { h: true, v: false, side: -1 },
                                    { h: true, v: false, side: 1 },
                                    { h: true, v: true, side: -1 },
                                    { h: true, v: true, side: 1 }
                                ] : []
                                delegate: MouseArea {
                                    required property var modelData
                                    readonly property real grip: Kirigami.Units.smallSpacing * 2
                                    readonly property bool resizesWidth: modelData.h
                                    readonly property bool resizesHeight: modelData.v
                                    readonly property int side: modelData.side
                                    property point pressPoint
                                    property real startW
                                    property real startH

                                    x: side < 0 ? 0 : side > 0 ? panelPreview.width - grip : grip
                                    y: resizesHeight ? 0 : grip
                                    width: resizesWidth ? grip : panelPreview.width - 2 * grip
                                    height: resizesHeight ? grip : panelPreview.height - 2 * grip
                                    hoverEnabled: true
                                    preventStealing: true
                                    cursorShape: resizesWidth && resizesHeight
                                        ? (side < 0 ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor)
                                        : resizesWidth ? Qt.SizeHorCursor : Qt.SizeVerCursor
                                    onPressed: (mouse) => {
                                        pressPoint = mapToItem(folderScene, mouse.x, mouse.y)
                                        startW = panelPreview.width
                                        startH = panelPreview.height
                                    }
                                    onPositionChanged: (mouse) => {
                                        if (!pressed) return
                                        let p = mapToItem(folderScene, mouse.x, mouse.y)
                                        if (resizesWidth) {
                                            let w = panelPreview.clampGridW(startW + 2 * side * (p.x - pressPoint.x))
                                            DockSettings.stackGridWidth = Math.round(w / panelPreview.gridScale)
                                        }
                                        if (resizesHeight) {
                                            let h = panelPreview.clampGridH(startH + (pressPoint.y - p.y))
                                            DockSettings.stackGridHeight = Math.round(h / panelPreview.gridScale)
                                        }
                                    }
                                }
                            }

                            // List content (scrollable + hoverable rows)
                            QQC2.ScrollView {
                                id: listPreviewScroll
                                anchors.fill: parent
                                anchors.margins: Kirigami.Units.smallSpacing
                                visible: !panelPreview.isGrid
                                QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                                Column {
                                    id: listPreviewContent
                                    width: listPreviewScroll.availableWidth
                                    spacing: 2

                                    Repeater {
                                        model: !panelPreview.isGrid ? panelPreview.listShown : 0
                                        delegate: QQC2.ItemDelegate {
                                            required property int index
                                            readonly property var entry: page.sampleFolderItems[index]
                                            width: listPreviewContent.width
                                            padding: Kirigami.Units.smallSpacing
                                            onClicked: page.previewStackOpen = false
                                            contentItem: RowLayout {
                                                spacing: Kirigami.Units.smallSpacing
                                                Kirigami.Icon {
                                                    implicitWidth: Kirigami.Units.iconSizes.smallMedium
                                                    implicitHeight: implicitWidth
                                                    source: entry.icon
                                                }
                                                QQC2.Label {
                                                    Layout.fillWidth: true
                                                    text: entry.name
                                                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                                                    elide: Text.ElideMiddle
                                                    color: Kirigami.Theme.textColor
                                                    Accessible.ignored: true
                                                }
                                                Kirigami.Icon {
                                                    visible: entry.isDir
                                                    implicitWidth: Kirigami.Units.iconSizes.small * 0.85
                                                    implicitHeight: implicitWidth
                                                    source: "go-next-symbolic"
                                                }
                                            }
                                        }
                                    }

                                    QQC2.Label {
                                        width: parent.width
                                        visible: panelPreview.listExtra > 0 || DockSettings.stackListCount > panelPreview.listShown
                                        leftPadding: Kirigami.Units.smallSpacing
                                        topPadding: 2
                                        text: panelPreview.listExtra > 0
                                            ? i18np("%1 more item", "%1 more items", panelPreview.listExtra)
                                            : i18n("Limit: %1 items", DockSettings.stackListCount)
                                        font.pointSize: Math.max(7, Kirigami.Theme.smallFont.pointSize * 0.9)
                                        color: page.secondaryTextColor
                                        elide: Text.ElideRight
                                        Accessible.ignored: true
                                    }

                                    Kirigami.Separator { width: parent.width }

                                    QQC2.ItemDelegate {
                                        width: listPreviewContent.width
                                        padding: Kirigami.Units.smallSpacing
                                        onClicked: page.previewStackOpen = false
                                        contentItem: RowLayout {
                                            spacing: Kirigami.Units.smallSpacing
                                            Kirigami.Icon {
                                                implicitWidth: Kirigami.Units.iconSizes.small
                                                implicitHeight: implicitWidth
                                                source: "system-file-manager"
                                            }
                                            QQC2.Label {
                                                Layout.fillWidth: true
                                                text: i18n("Open in File Manager")
                                                font.pointSize: Kirigami.Theme.smallFont.pointSize
                                                color: Kirigami.Theme.textColor
                                                Accessible.ignored: true
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // Downward notch pointing at the folder tile
                        Rectangle {
                            width: 10
                            height: 10
                            rotation: 45
                            color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.94)
                            x: panelPreview.notchCenterX - width / 2
                            y: parent.height - height / 2
                            z: -1
                        }
                    }
                }
            }
        }
    }

    // --- Folders and files ---
    FormCard.FormHeader {
        title: i18n("Folders and files")
    }

    FormCard.FormCard {
        // Sample preview selectors when no folders are pinned yet.
        FormCard.FormComboBoxDelegate {
            visible: DockSettings.dockFolders.length === 0
            text: i18n("Preview Display as")
            description: i18n("Add a folder below to customize each folder's Display as and View content as settings")
            displayMode: FormCard.FormComboBoxDelegate.Dialog
            model: [i18n("Stack"), i18n("Folder")]
            currentIndex: page.sampleFolderDisplay
            onActivated: function(idx) { page.sampleFolderDisplay = idx }
        }

        FormCard.FormDelegateSeparator { visible: DockSettings.dockFolders.length === 0 }

        FormCard.FormComboBoxDelegate {
            visible: DockSettings.dockFolders.length === 0
            text: i18n("Preview View content as")
            displayMode: FormCard.FormComboBoxDelegate.Dialog
            model: [i18n("Automatic"), i18n("Fan"), i18n("Grid"), i18n("List")]
            currentIndex: page.sampleFolderView
            onActivated: function(idx) { page.sampleFolderView = idx }
        }

        Repeater {
            model: DockSettings.dockFolders
            delegate: FormCard.AbstractFormDelegate {
                id: folderRow
                required property string modelData
                required property int index
                readonly property var parsed: page.parseFolderEntry(modelData)
                readonly property url folderUrl: parsed.url
                readonly property bool isDir: DockSections.isDirectoryUrl(folderUrl)
                readonly property bool selected: index === page._activeFolderIdx

                onClicked: page.selectedFolderIndex = index

                contentItem: ColumnLayout {
                    spacing: Kirigami.Units.smallSpacing

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.largeSpacing

                        Kirigami.Icon {
                            implicitWidth: Kirigami.Units.iconSizes.medium
                            implicitHeight: implicitWidth
                            source: DockSections.iconNameForUrl(folderRow.folderUrl)
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            QQC2.Label {
                                Layout.fillWidth: true
                                text: decodeURIComponent(String(folderRow.folderUrl).replace(/^file:\/\//, ""))
                                font.bold: folderRow.selected && DockSettings.dockFolders.length > 1
                                elide: Text.ElideMiddle
                                color: Kirigami.Theme.textColor
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: folderRow.isDir
                                    ? i18n("Click row to preview above, or adjust Display as and View content as")
                                    : i18n("File tile shown before minimized windows")
                                font: Kirigami.Theme.smallFont
                                color: page.secondaryTextColor
                                wrapMode: Text.Wrap
                            }
                        }

                        QQC2.ToolButton {
                            icon.name: "list-remove"
                            text: i18nc("@action:button", "Remove")
                            display: QQC2.AbstractButton.IconOnly
                            QQC2.ToolTip.text: text
                            QQC2.ToolTip.visible: hovered
                            onClicked: {
                                let folders = DockSettings.dockFolders.slice()
                                folders.splice(folderRow.index, 1)
                                DockSettings.dockFolders = folders
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.iconSizes.medium + Kirigami.Units.largeSpacing
                        visible: folderRow.isDir
                        spacing: Kirigami.Units.largeSpacing

                        RowLayout {
                            spacing: Kirigami.Units.smallSpacing
                            QQC2.Label {
                                text: i18n("Display as")
                                font: Kirigami.Theme.smallFont
                                color: page.secondaryTextColor
                            }
                            QQC2.ComboBox {
                                Accessible.name: i18n("Display as")
                                model: [i18n("Stack"), i18n("Folder")]
                                currentIndex: Math.max(0, Math.min(1, folderRow.parsed.display))
                                onActivated: function(idx) {
                                    page.selectedFolderIndex = folderRow.index
                                    page.updateFolderEntry(folderRow.index, idx, folderRow.parsed.view)
                                }
                            }
                        }

                        RowLayout {
                            spacing: Kirigami.Units.smallSpacing
                            QQC2.Label {
                                text: i18n("View content as")
                                font: Kirigami.Theme.smallFont
                                color: page.secondaryTextColor
                            }
                            QQC2.ComboBox {
                                Accessible.name: i18n("View content as")
                                model: [i18n("Automatic"), i18n("Fan"), i18n("Grid"), i18n("List")]
                                currentIndex: Math.max(0, Math.min(3, folderRow.parsed.view))
                                onActivated: function(idx) {
                                    page.selectedFolderIndex = folderRow.index
                                    page.updateFolderEntry(folderRow.index, folderRow.parsed.display, idx)
                                }
                            }
                        }
                    }
                }
            }
        }

        FormCard.FormButtonDelegate {
            text: i18n("Add Folder…")
            icon.name: "folder-new"
            onClicked: folderDialog.open()
        }

        FormCard.FormDelegateSeparator {}

        SliderDelegate {
            text: i18n("Grid icon size")
            description: i18n("Size of the icons when a stack opens as a grid, whatever the dock's icon size.")
            from: 32; to: 128; stepSize: 8
            value: DockSettings.stackGridIconSize
            valueText: i18nc("@label pixels", "%1 px", value)
            onMoved: (value) => DockSettings.stackGridIconSize = value
        }

        SliderDelegate {
            text: i18n("Fan icon size")
            description: i18n("Size of the icons when a stack opens as a fan, whatever the dock's icon size.")
            from: 32; to: 96; stepSize: 4
            value: DockSettings.stackFanIconSize
            valueText: i18nc("@label pixels", "%1 px", value)
            onMoved: (value) => DockSettings.stackFanIconSize = value
        }

        SliderDelegate {
            text: i18n("Items in a fan")
            description: i18n("A fan shows at most this many items; the rest open in the file manager.")
            from: 3; to: 20; stepSize: 1
            value: DockSettings.stackFanCount
            valueText: String(value)
            onMoved: (value) => DockSettings.stackFanCount = value
        }

        SliderDelegate {
            text: i18n("Items in a list")
            description: i18n("A list shows at most this many items before \"more items\".")
            from: 5; to: 100; stepSize: 5
            value: DockSettings.stackListCount
            valueText: String(value)
            onMoved: (value) => DockSettings.stackListCount = value
        }
    }

    FolderDialog {
        id: folderDialog
        title: i18n("Add a folder stack")
        onAccepted: {
            let entry = DockSections.folderEntry(selectedFolder, 1, 0, 0)
            let url = String(selectedFolder)
            if (DockSettings.dockFolders.some(e => e.split("\t")[0] === url))
                return
            DockSettings.dockFolders = DockSettings.dockFolders.concat([entry])
        }
    }
}
