// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * An open folder stack, in its own overlay surface beside the dock: the
 * macOS-style Fan, and a Grid or List in a panel whose arrow points at the
 * folder's tile (following it while the dock magnifies).
 *
 * Backgrounds use the dock's own colour, corner radius, compositor effects
 * (DockStack.setBlurShapes, per the dock's background style) and drop shadow
 * (PanelShadow). Icon sizes are the stack's own settings, not the dock's.
 *
 * The fan follows the macOS Dock's measured arc and motion: it rises out of
 * the tile's pile of three icons and collapses back into it; nothing
 * overshoots or fades.
 *
 * DockStack (context property): the StackPopupController. (Not named
 * StackPopup: this file's own type name would shadow it.)
 *
 * The surface covers the dock's bar as well (without taking input there), so
 * a closing fan sinks back into its tile; open stacks stay in `area`, the
 * screen beside the bar.
 */
Item {
    id: root

    // Cache capitalized context properties to avoid repeated QQmlImports type
    // lookups while an open Fan tracks live dock magnification.
    readonly property var dockView: DockView
    readonly property var dockStack: DockStack

    // DockView.edge: 0 top, 1 bottom, 2 left, 3 right.
    readonly property int edge: dockView.edge
    readonly property bool bottomEdge: edge === 1
    // The screen beside the dock's bar.
    readonly property real ext: dockStack.dockExtent
    readonly property rect area: Qt.rect(edge === 2 ? ext : 0, edge === 0 ? ext : 0,
                                         width - (edge >= 2 ? ext : 0),
                                         height - (edge <= 1 ? ext : 0))

    readonly property var contents: dockStack.contents
    readonly property int itemCount: contents ? contents.count : 0
    readonly property color panelColor: dockView.backgroundStyleType === 3
        ? Qt.rgba(dockView.backgroundColor.r, dockView.backgroundColor.g, dockView.backgroundColor.b,
                  Math.max(0.6, dockView.backgroundColor.a))
        : dockView.backgroundColor

    // The tile, live (it moves and grows as the dock magnifies), and where it
    // was when the stack opened (Grid/List panels stay put while their arrow
    // tracks the tile; Fan moves live with its tile).
    readonly property real tileX: dockStack.anchorX
    readonly property real tileY: dockStack.anchorY
    readonly property real tileSize: dockStack.tileExtent
    readonly property real tileFar: edge === 0 ? tileY + tileSize / 2
        : edge === 2 ? tileX + tileSize / 2
        : edge === 3 ? tileX - tileSize / 2
        : tileY - tileSize / 2
    property real openTileX: 0
    property real openTileY: 0
    property real openTileSize: 0
    onTileXChanged: if (dockStack.visible && resolvedView === 1 && progress >= 1 && !closing) scheduleBlurUpdate()
    onTileYChanged: if (dockStack.visible && resolvedView === 1 && progress >= 1 && !closing) scheduleBlurUpdate()
    onTileSizeChanged: if (dockStack.visible && resolvedView === 1 && progress >= 1 && !closing) scheduleBlurUpdate()
    // The tile's far side (away from the screen edge) when the stack opened:
    // Grid and List panels keep fixed distances from it (macOS).
    readonly property real openTileFar: edge === 0 ? openTileY + openTileSize / 2
        : edge === 2 ? openTileX + openTileSize / 2
        : edge === 3 ? openTileX - openTileSize / 2
        : openTileY - openTileSize / 2

    // macOS distances (pt, the same whatever the dock size): the arrow's tip
    // above the tile, and the arrow (a rounded V).
    readonly property bool listView: resolvedView === 3
    readonly property real tipGap: listView ? 12 : 10
    readonly property real notchWidth: 24
    readonly property real notchDepth: listView ? 9.5 : 7

    // --- Fan ---
    // v: 1/52 of the "Fan icon size" setting (macOS: 52 pt icons, 64 pt pitch).
    readonly property real v: DockSettings.stackFanIconSize / 52
    readonly property real fanPitch: 64 * v
    // The first item's centre: its art's bottom about 20 pt above the live tile.
    readonly property real fanBaseY: tileFar - 20 - 26 * v
    readonly property int fanCapacity: Math.min(DockSettings.stackFanCount,
        Math.max(1, Math.floor((openTileFar - 20 - 26 * v - area.y - fanPitch / 2) / fanPitch) + 1))

    // Automatic: a fan when everything fits, a grid otherwise. Fans are drawn
    // for a dock at the bottom; other edges use the grid.
    readonly property int resolvedView: {
        let view = dockStack.view
        if (view === 0)
            view = itemCount <= fanCapacity ? 1 : 2
        if (view === 1 && !bottomEdge)
            view = 2
        return view
    }

    // 0 = at the tile, 1 = open. Closing animates before the surface unmaps.
    property real progress: 0
    property bool closing: false
    onClosingChanged: dockStack.collapsing = closing
    function requestClose() {
        if (closing && closeAnimation.running) return
        closing = true
        openAnimation.stop()
        dockStack.setBlurShapes([])
        closeAnimation.restart()
    }
    NumberAnimation {
        id: openAnimation
        target: root
        property: "progress"
        to: 1
        // macOS: fan ease-in-out (cubic-bezier(0.4, 0, 0.45, 1)), panels ease-out.
        duration: 210
        easing.type: root.resolvedView === 1 ? Easing.Bezier : Easing.OutCubic
        easing.bezierCurve: [0.4, 0, 0.45, 1, 1, 1]
        onFinished: root.updateBlur()
    }
    NumberAnimation {
        id: closeAnimation
        target: root
        property: "progress"
        to: 0
        // macOS: a fan slides back down the arc and settles into the slot by
        // about 225 ms (slowing at the end, no bounce); panels shrink away in
        // about 130 ms, ease-in.
        duration: root.resolvedView === 1 ? 225 : 130
        easing.type: root.resolvedView === 1 ? Easing.Bezier : Easing.InQuad
        easing.bezierCurve: [0.45, 0, 0.4, 1, 1, 1]
        onFinished: root.dockStack.close()
    }
    Connections {
        target: root.dockStack
        function onCloseRequested() { root.requestClose() }
        function onReopenRequested() {
            if (!root.closing) return
            closeAnimation.stop()
            root.closing = false
            openAnimation.restart() // from the current progress
            root.forceActiveFocus()
        }
        function onOpenedChanged() {
            nav.clear()
            root.closing = false
            closeAnimation.stop()
            if (root.dockStack.visible) {
                root.openTileX = root.tileX
                root.openTileY = root.tileY
                root.openTileSize = root.tileSize
                root.progress = 0
                openAnimation.restart()
                root.forceActiveFocus()
            }
        }
        function onVisibleChanged() {
            if (!root.dockStack.visible) {
                root.closing = false
                root.progress = 0
                root.dockStack.setBlurShapes([])
            }
        }
    }

    // Compositor blur behind the open stack's backgrounds (not while moving),
    // shaped like them: rounded, turned with the fan's labels, and with the
    // panel's arrow.
    function shapeOf(item, radius, rotation) {
        let c = item.mapToItem(root, item.width / 2, item.height / 2)
        return { cx: c.x, cy: c.y, width: item.width, height: item.height, radius: radius, rotation: rotation }
    }
    function scheduleBlurUpdate() {
        Qt.callLater(root.updateBlur)
    }
    function updateBlur() {
        if (!dockStack.visible || root.closing || root.progress < 1) return
        // Hidden while an item is dragged out: no blur either, though the
        // stack still follows its tile as the dock magnifies under the drag.
        if (root.draggingOut) return
        let shapes = []
        if (root.resolvedView === 1) {
            for (let i = 0; i < fanItems.count; ++i) {
                let item = fanItems.itemAt(i)
                if (item && item.visible)
                    shapes.push(shapeOf(item.background, item.background.radius, item.rotation))
            }
            shapes.push(shapeOf(morePill, morePill.radius, moreItem.rotation))
        } else {
            shapes.push(shapeOf(panel, panel.radius, 0))
            let points = []
            for (let p of panel.notchPoints())
                points.push(panel.mapToItem(root, p.x, p.y))
            shapes.push({ points: points })
        }
        dockStack.setBlurShapes(shapes)
    }

    // --- Dragging an item out (to a folder, the desktop, an app...) ---
    // The stack hides and lets the pointer through to the drop targets below;
    // it closes when the drag ends.
    property bool draggingOut: false
    opacity: draggingOut ? 0 : 1
    // The grabbed item (as shown in the stack) follows the pointer as the
    // drag's icon, held where it was pressed, like the dock's own icons.
    function startItemDrag(item, url, pressPosition) {
        if (draggingOut) return
        item.grabToImage(function(result) {
            root.draggingOut = true
            dockStack.setBlurShapes([])
            dockStack.setPassThrough(true)
            dockStack.startFileDrag(url, result.image, pressPosition)
        })
    }
    Connections {
        target: root.dockStack
        function onFileDragFinished() {
            root.dockStack.setPassThrough(false)
            root.draggingOut = false
            root.dockStack.close()
        }
    }
    // Starts a drag of `url` from its parent (an item of the stack) once
    // the pointer moves past the drag threshold.
    component DragOut: DragHandler {
        property url url
        target: null
        onActiveChanged: if (active) root.startItemDrag(parent, url, centroid.pressPosition)
    }

    focus: true
    Keys.onEscapePressed: root.requestClose()

    // A click anywhere outside the stack closes it.
    MouseArea {
        anchors.fill: parent
        onClicked: root.requestClose()
    }

    // The file's preview (KIO thumbnail: images, documents, videos...), else
    // its type icon. (Self-contained: inline components cannot see this
    // file's ids.)
    component ItemIcon: Item {
        id: itemIcon
        property string iconName
        property url url
        property real size
        /// Folders show their icon, not a preview.
        property bool isDir: false
        /// How much of the preview shows over the type icon (the dock tile's
        /// pile shows type icons).
        property real thumbnailOpacity: 1
        readonly property bool isImage: !isDir
        width: size
        height: size
        Image {
            id: thumb
            anchors.fill: parent
            visible: itemIcon.isImage && status === Image.Ready && opacity > 0
            opacity: itemIcon.thumbnailOpacity
            source: itemIcon.isImage ? "image://filepreview/" + encodeURIComponent(String(itemIcon.url)) : ""
            sourceSize: Qt.size(itemIcon.size * 2, itemIcon.size * 2)
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }
        Kirigami.Icon {
            anchors.fill: parent
            source: itemIcon.iconName
            // Exactly this size (not a standard icon size), so a collapsing
            // fan matches the tile's pile.
            roundToIconSize: false
            visible: !thumb.visible || thumb.opacity < 1
        }
    }

    // A menu-like row of the List view: small icon, a name shortened to
    // nameWidth, and a chevron for folders.
    component ListRow: QQC2.ItemDelegate {
        id: listRow
        property bool folder: false
        property real nameWidth
        width: parent ? parent.width : implicitWidth
        contentItem: Row {
            spacing: Kirigami.Units.smallSpacing
            Kirigami.Icon {
                anchors.verticalCenter: parent.verticalCenter
                width: Kirigami.Units.iconSizes.small
                height: width
                source: listRow.icon.name
            }
            QQC2.Label {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, listRow.nameWidth)
                text: listRow.text
                elide: Text.ElideMiddle
                enabled: listRow.enabled
            }
            Kirigami.Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: listRow.folder
                width: Kirigami.Units.iconSizes.small
                height: width
                source: "go-next-symbolic"
            }
        }
    }

    // ======================= Fan =======================
    Item {
        id: fan
        anchors.fill: parent
        visible: root.resolvedView === 1
        readonly property int shown: Math.min(root.itemCount, root.fanCapacity)
        readonly property int hidden: root.itemCount - shown
        readonly property real p: root.progress
        readonly property real iconSize: 52 * root.v
        // Closing, labels shrink and fade first, gone well before the pile lands.
        readonly property real labelScale: root.closing ? Math.max(0, (p - 0.35) / 0.65)
                                                        : (p < 0.3 ? 0 : 0.35 + 0.65 * (p - 0.3) / 0.7)

        // Open: macOS arc, item i at (1.93 i + 0.681 i^2, 64 i)v from the
        // first, tilted to the tangent. Icons cast the dock's shadow (macOS:
        // the items do, their labels do not).
        function drift(i) { return (1.93 * i + 0.681 * i * i) * root.v }
        function angle(i) { return Math.atan((1.93 + 1.362 * i) / 64) * 180 / Math.PI }
        function openY(i) { return root.fanBaseY - i * root.fanPitch }

        // Closed: the tile's pile (FolderStackTile): the first item in front,
        // the next two behind it, offset up and to either side and tilted;
        // later items tuck in smaller right behind the first, so none peeks out.
        function depth(i) { return i < 3 ? i : 0 }
        function pileX(i) {
            let off = root.tileSize * 4 / 48
            return root.tileX + (depth(i) === 1 ? -off : depth(i) === 2 ? off : 0)
        }
        function pileY(i) { return root.tileY - depth(i) * root.tileSize * 3 / 48 }
        function pileAngle(i) { return depth(i) === 1 ? -6 : depth(i) === 2 ? 6 : 0 }
        function pileScale(i) { return root.tileSize * (i === 0 ? 1 : i < 3 ? 0.92 : 0.75) / iconSize }

        // In between, items travel the arc together (slot i sits at slot i·p).
        function centreX(i) { return pileX(i) + (root.tileX - pileX(i)) * p + drift(i * p) }
        function centreY(i) { return pileY(i) + (openY(i) - pileY(i)) * p }
        function rotationAt(i) { return pileAngle(i) + (angle(i) - pileAngle(i)) * p }
        function scaleAt(i) { return pileScale(i) + (1 - pileScale(i)) * p }

        Repeater {
            id: fanItems
            model: fan.visible ? root.contents : null
            delegate: Item {
                id: fanItem
                required property int index
                required property string display
                required property string iconName
                required property url url
                required property bool isDir
                readonly property alias background: pill
                visible: index < fan.shown
                z: -index // the first item on top of the pile
                width: fan.iconSize
                height: width
                x: fan.centreX(index) - width / 2
                y: fan.centreY(index) - height / 2
                rotation: fan.rotationAt(index)

                ItemIcon {
                    anchors.centerIn: parent
                    size: parent.width
                    scale: fan.scaleAt(fanItem.index)
                    iconName: fanItem.iconName
                    url: fanItem.url
                    isDir: fanItem.isDir
                    layer.enabled: DockSettings.shadowEnabled
                    layer.effect: MultiEffect {
                        shadowEnabled: true
                        shadowColor: DockSettings.shadowColor
                        // Gone as the pile lands: the tile's own pile has none.
                        shadowOpacity: Math.min(1, DockSettings.shadowIntensity * 1.5) * Math.min(1, fan.p / 0.3)
                        shadowBlur: 0.5
                        shadowVerticalOffset: 3
                        autoPaddingEnabled: true
                    }
                }
                Rectangle {
                    id: pill
                    anchors.right: parent.left
                    anchors.rightMargin: 4 * root.v
                    anchors.verticalCenter: parent.verticalCenter
                    height: pillLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                    width: Math.min(pillLabel.implicitWidth, Kirigami.Units.gridUnit * 14) + height
                    radius: height / 2
                    color: root.panelColor
                    transformOrigin: Item.Right
                    scale: fan.labelScale
                    opacity: root.closing ? fan.labelScale : 1
                    visible: scale > 0
                    QQC2.Label {
                        id: pillLabel
                        anchors.centerIn: parent
                        width: parent.width - parent.height
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideMiddle
                        text: fanItem.display
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: root.dockStack.openItem(root.contents, fanItem.index)
                }
                DragOut { url: fanItem.url }
            }
        }

        // Top of the fan: "Open in File Manager" or "N More in File Manager".
        Item {
            id: moreItem
            visible: fan.visible
            z: -fan.shown - 1
            width: fan.iconSize
            height: width
            x: fan.centreX(fan.shown) - width / 2
            y: fan.centreY(fan.shown) - height / 2
            rotation: fan.rotationAt(fan.shown)
            Rectangle {
                anchors.centerIn: parent
                width: parent.width * 0.8
                height: width
                radius: width / 2
                scale: fan.p
                color: root.panelColor
                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: Kirigami.Units.iconSizes.small
                    height: width
                    source: "go-next-symbolic"
                }
            }
            Rectangle {
                id: morePill
                anchors.right: parent.left
                anchors.rightMargin: 4 * root.v
                anchors.verticalCenter: parent.verticalCenter
                height: moreLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                width: moreLabel.implicitWidth + height
                radius: height / 2
                color: root.panelColor
                transformOrigin: Item.Right
                scale: fan.labelScale
                opacity: root.closing ? fan.labelScale : 1
                visible: scale > 0
                QQC2.Label {
                    id: moreLabel
                    anchors.centerIn: parent
                    text: fan.hidden > 0
                        ? i18np("%1 More in File Manager", "%1 More in File Manager", fan.hidden)
                        : i18n("Open in File Manager")
                }
            }
            MouseArea {
                anchors.fill: parent
                onClicked: root.dockStack.openInFileManager(root.contents.url)
            }
        }
    }

    // ================== Grid and List: one panel ==================
    // Subfolder navigation inside the panel: a stack of FolderContentsModels.
    QtObject {
        id: nav
        property var stack: []
        readonly property var current: stack.length > 0 ? stack[stack.length - 1] : root.contents
        readonly property string title: stack.length > 0
            ? decodeURIComponent(String(current.url).split("/").pop()) : root.dockStack.title
        function push(url) {
            stack = stack.concat([root.dockStack.subfolderContents(url, root.contents ? root.contents.sortOrder : 1)])
        }
        function pop() { stack = stack.slice(0, -1) }
        function clear() { stack = [] }
    }

    Item {
        id: panel
        visible: root.resolvedView >= 2
        readonly property bool isGrid: root.resolvedView === 2
        readonly property real radius: DockSettings.cornerRadius
        readonly property real margin: Kirigami.Units.largeSpacing
        readonly property real header: Kirigami.Units.gridUnit * 2
        readonly property int count: nav.current ? nav.current.count : 0

        // Grid: Dolphin-like cells around the "Grid icon size" setting.
        readonly property real iconSize: DockSettings.stackGridIconSize
        readonly property real cellWidth: Math.round(Math.max(iconSize * 1.5, iconSize + Kirigami.Units.gridUnit * 3))
        readonly property real cellHeight: Math.round(iconSize + Kirigami.Units.gridUnit * 2.6)
        readonly property int autoColumns: Math.max(3, Math.min(8, Math.ceil(Math.sqrt(1.5 * count))))
        readonly property real autoWidth: isGrid ? autoColumns * cellWidth + 2 * margin
                                                 : listContent.widest + 2 * Kirigami.Units.smallSpacing
        readonly property real autoHeight: isGrid
            ? Math.ceil(Math.max(1, count) / autoColumns) * cellHeight + header + 2 * margin
            : listContent.implicitHeight + 2 * Kirigami.Units.smallSpacing
        readonly property real minWidth: isGrid ? 3 * cellWidth + 2 * margin : Kirigami.Units.gridUnit * 8
        readonly property real minHeight: isGrid ? cellHeight + header + 2 * margin : 0
        // The panel's dock side: the arrow's tip tipGap beyond the tile, the
        // arrow's depth further on, and never over the dock's bar.
        readonly property real clear: root.tipGap + root.notchDepth
        readonly property real nearBottom: Math.min(root.area.y + root.area.height, root.openTileFar - clear)
        readonly property real nearTop: Math.max(root.area.y, root.openTileFar + clear)
        readonly property real nearRight: Math.min(root.area.x + root.area.width, root.openTileFar - clear)
        readonly property real nearLeft: Math.max(root.area.x, root.openTileFar + clear)
        readonly property real maxWidth: (root.edge === 2 ? root.area.x + root.area.width - nearLeft
                                          : root.edge === 3 ? nearRight - root.area.x : root.area.width) - Kirigami.Units.gridUnit
        readonly property real maxHeight: (root.bottomEdge ? nearBottom - root.area.y
                                           : root.edge === 0 ? root.area.y + root.area.height - nearTop : root.area.height) - Kirigami.Units.gridUnit

        // A grid size dragged by the user is kept (settings); 0 fits the contents.
        function clampWidth(w) { return Math.max(minWidth, Math.min(maxWidth, w)) }
        function clampHeight(h) { return Math.max(minHeight, Math.min(maxHeight, h)) }

        width: clampWidth(isGrid && DockSettings.stackGridWidth > 0 ? DockSettings.stackGridWidth : autoWidth)
        height: clampHeight(isGrid && DockSettings.stackGridHeight > 0 ? DockSettings.stackGridHeight : autoHeight)
        // Beside the dock, centred on where the tile was when it opened and
        // kept on screen.
        x: root.edge === 2 ? nearLeft
           : root.edge === 3 ? nearRight - width
           : Math.max(Kirigami.Units.gridUnit / 2, Math.min(root.width - width - Kirigami.Units.gridUnit / 2, root.openTileX - width / 2))
        y: root.bottomEdge ? nearBottom - height
           : root.edge === 0 ? nearTop
           : Math.max(Kirigami.Units.gridUnit / 2, Math.min(root.height - height - Kirigami.Units.gridUnit / 2, root.openTileY - height / 2))

        // The arrow follows the live tile along the panel's dock side.
        readonly property real notchAt: {
            let inset = radius + root.notchWidth / 2
            let along = root.edge <= 1 ? root.tileX - x : root.tileY - y
            return Math.max(inset, Math.min((root.edge <= 1 ? width : height) - inset, along))
        }
        // A point at `along` on the panel's dock side, `out` beyond it.
        function sidePoint(along, out) {
            switch (root.edge) {
            case 0: return Qt.point(along, -out)
            case 2: return Qt.point(-out, along)
            case 3: return Qt.point(width + out, along)
            default: return Qt.point(along, height + out)
            }
        }
        // The arrow's base corners and tip, in outline order (blur region).
        function notchPoints() {
            // The outline runs clockwise: along +x on top, +y on the right,
            // -x at the bottom, -y on the left.
            let s = root.edge === 0 || root.edge === 3 ? 1 : -1
            let half = root.notchWidth / 2
            return [sidePoint(notchAt - s * half, 0), sidePoint(notchAt, root.notchDepth), sidePoint(notchAt + s * half, 0)]
        }
        // The arrow as SVG path commands: a rounded V whose shoulders curve
        // into the edge (macOS: tip radius about 3, shoulder fillets about 5).
        function notchPath() {
            let s = root.edge === 0 || root.edge === 3 ? 1 : -1
            let half = root.notchWidth / 2
            let d = root.notchDepth
            let c = notchAt
            let pt = (along, out) => { let p = sidePoint(c + s * along, out); return p.x + "," + p.y }
            return "L" + pt(-half, 0)
                + " C" + pt(-half + 6, 0) + " " + pt(-5, d - 4) + " " + pt(-2.5, d - 1.2)
                + " Q" + pt(0, d) + " " + pt(2.5, d - 1.2)
                + " C" + pt(5, d - 4) + " " + pt(half - 6, 0) + " " + pt(half, 0) + " "
        }
        // SVG outline: the rounded rectangle with the arrow on its dock side.
        function outline() {
            let w = width, h = height, r = Math.min(radius, w / 2, h / 2)
            let n = notchPath()
            let arc = (x, y) => "A" + r + "," + r + " 0 0 1 " + x + "," + y + " "
            return "M" + r + ",0 " + (root.edge === 0 ? n : "")
                + "L" + (w - r) + ",0 " + arc(w, r) + (root.edge === 3 ? n : "")
                + "L" + w + "," + (h - r) + " " + arc(w - r, h) + (root.bottomEdge ? n : "")
                + "L" + r + "," + h + " " + arc(0, h - r) + (root.edge === 2 ? n : "")
                + "L0," + r + " " + arc(r, 0) + "Z"
        }
        onNotchAtChanged: root.scheduleBlurUpdate()
        onWidthChanged: root.scheduleBlurUpdate()
        onHeightChanged: root.scheduleBlurUpdate()
        onXChanged: root.scheduleBlurUpdate()
        onYChanged: root.scheduleBlurUpdate()

        // Grows from the arrow's tip (macOS: from about 0.3), the fade lagging.
        transform: Scale {
            readonly property point tip: panel.notchPoints()[1]
            origin.x: tip.x
            origin.y: tip.y
            xScale: 0.3 + 0.7 * root.progress
            yScale: xScale
        }
        opacity: root.closing ? root.progress * root.progress : Math.pow(root.progress, 1.6)

        // Swallow clicks so they do not close the stack.
        MouseArea { anchors.fill: parent }

        // The dock's own shadow, under the background.
        PanelShadow {
            x: -margin
            y: -margin
            z: -1
            panelWidth: panel.width
            panelHeight: panel.height
            cornerRadius: panel.radius
        }

        // Background and arrow as one shape, in the dock's colour.
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: -1
                fillColor: root.panelColor
                PathSvg { path: panel.outline() }
            }
        }

        // --- Grid ---
        Item {
            anchors.fill: parent
            visible: panel.isGrid

            QQC2.ToolButton {
                visible: nav.stack.length > 0
                anchors.left: parent.left
                anchors.leftMargin: panel.margin
                anchors.verticalCenter: title.verticalCenter
                icon.name: "go-previous"
                display: QQC2.AbstractButton.IconOnly
                text: i18nc("@action:button", "Back")
                onClicked: nav.pop()
            }
            Kirigami.Heading {
                id: title
                level: 4
                anchors.top: parent.top
                anchors.topMargin: panel.margin
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, parent.width - 2 * (panel.margin + Kirigami.Units.iconSizes.medium * 2))
                elide: Text.ElideMiddle
                text: nav.title
            }
            QQC2.ToolButton {
                anchors.right: parent.right
                anchors.rightMargin: panel.margin
                anchors.verticalCenter: title.verticalCenter
                icon.name: "system-file-manager"
                display: QQC2.AbstractButton.IconOnly
                text: i18n("Open in File Manager")
                QQC2.ToolTip.text: text
                QQC2.ToolTip.visible: hovered
                onClicked: root.dockStack.openInFileManager(nav.current.url)
            }

            QQC2.ScrollView {
                anchors.fill: parent
                anchors.topMargin: panel.header + panel.margin
                anchors.margins: panel.margin
                QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
                GridView {
                    clip: true
                    // Centre the columns that fit in the panel.
                    readonly property int columns: Math.max(1, Math.floor(width / panel.cellWidth))
                    leftMargin: (width - columns * panel.cellWidth) / 2
                    cellWidth: panel.cellWidth
                    cellHeight: panel.cellHeight
                    model: panel.isGrid && panel.visible ? nav.current : null
                    delegate: QQC2.ItemDelegate {
                        id: gridItem
                        // ItemDelegate's own FINAL "display" property would clash
                        // with the model role, so roles are read through model.
                        required property int index
                        required property var model
                        width: panel.cellWidth
                        height: panel.cellHeight
                        contentItem: Column {
                            spacing: Kirigami.Units.smallSpacing
                            ItemIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                size: panel.iconSize
                                iconName: gridItem.model.iconName
                                url: gridItem.model.url
                                isDir: gridItem.model.isDir
                            }
                            QQC2.Label {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: gridItem.model.display
                                elide: Text.ElideMiddle
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                            }
                        }
                        onClicked: {
                            if (gridItem.model.isDir)
                                nav.push(gridItem.model.url)
                            else
                                root.dockStack.openItem(nav.current, gridItem.index)
                        }
                        DragOut { url: gridItem.model.url }
                    }
                }
            }

            // Resize handles: the edge away from the dock, the sides and the
            // far corners.
            Repeater {
                // h: resizes width (side -1 left / 1 right); v: resizes height.
                model: [
                    { h: false, v: true, side: 0 },
                    { h: true, v: false, side: -1 },
                    { h: true, v: false, side: 1 },
                    { h: true, v: true, side: -1 },
                    { h: true, v: true, side: 1 },
                ]
                delegate: MouseArea {
                    required property var modelData
                    readonly property real grip: Kirigami.Units.smallSpacing * 2
                    readonly property bool resizesWidth: modelData.h
                    readonly property bool resizesHeight: modelData.v
                    readonly property int side: modelData.side
                    readonly property real farY: root.bottomEdge ? 0 : panel.height - grip
                    property point pressPoint
                    property real startWidth
                    property real startHeight
                    x: side < 0 ? 0 : side > 0 ? panel.width - grip : grip
                    y: resizesHeight ? farY : grip
                    width: resizesWidth ? grip : panel.width - 2 * grip
                    height: resizesHeight ? grip : panel.height - 2 * grip
                    hoverEnabled: true
                    preventStealing: true
                    cursorShape: resizesWidth && resizesHeight
                        ? ((side < 0) === root.bottomEdge ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor)
                        : resizesWidth ? Qt.SizeHorCursor : Qt.SizeVerCursor
                    onPressed: (mouse) => {
                        pressPoint = mapToItem(root, mouse.x, mouse.y)
                        startWidth = panel.width
                        startHeight = panel.height
                    }
                    onPositionChanged: (mouse) => {
                        if (!pressed) return
                        let p = mapToItem(root, mouse.x, mouse.y)
                        // The panel stays centred on its tile: a side grows both ways.
                        if (resizesWidth)
                            DockSettings.stackGridWidth = Math.round(panel.clampWidth(startWidth + 2 * side * (p.x - pressPoint.x)))
                        if (resizesHeight) {
                            let dy = root.bottomEdge ? pressPoint.y - p.y : p.y - pressPoint.y
                            DockSettings.stackGridHeight = Math.round(panel.clampHeight(startHeight + dy))
                        }
                    }
                }
            }
        }

        // --- List: menu-like rows, at most "Items in a list" ---
        QQC2.ScrollView {
            id: listScroll
            anchors.fill: parent
            anchors.margins: Kirigami.Units.smallSpacing
            visible: !panel.isGrid
            QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff
            Column {
                id: listContent
                readonly property int limit: DockSettings.stackListCount
                readonly property real nameWidth: listMetrics.averageCharacterWidth * 40
                // The widest row's natural width, which sizes the panel.
                readonly property real widest: {
                    let w = Math.max(backRow.implicitWidth, moreRow.implicitWidth, openRow.implicitWidth)
                    for (let i = 0; i < listRows.count; ++i) {
                        let row = listRows.itemAt(i)
                        if (row && row.visible)
                            w = Math.max(w, row.implicitWidth)
                    }
                    return w
                }
                width: listScroll.availableWidth
                FontMetrics { id: listMetrics }

                // Inside a subfolder: back to its parent.
                ListRow {
                    id: backRow
                    visible: nav.stack.length > 0
                    nameWidth: listContent.nameWidth
                    icon.name: "go-previous-symbolic"
                    text: nav.title
                    onClicked: nav.pop()
                }
                Kirigami.Separator {
                    visible: nav.stack.length > 0
                    width: parent.width
                }
                Repeater {
                    id: listRows
                    model: !panel.isGrid && panel.visible ? nav.current : null
                    delegate: ListRow {
                        required property int index
                        required property var model
                        visible: index < listContent.limit
                        nameWidth: listContent.nameWidth
                        folder: model.isDir
                        icon.name: model.iconName
                        text: model.display
                        onClicked: {
                            if (folder)
                                nav.push(model.url)
                            else
                                root.dockStack.openItem(nav.current, index)
                        }
                        DragOut { url: model.url }
                    }
                }
                ListRow {
                    id: moreRow
                    visible: panel.count === 0 || panel.count > listContent.limit
                    nameWidth: listContent.nameWidth
                    enabled: false
                    text: panel.count === 0 ? i18nc("@item:inmenu empty folder", "Empty")
                        : i18ncp("@item:inmenu", "%1 more item", "%1 more items", panel.count - listContent.limit)
                }
                Kirigami.Separator { width: parent.width }
                ListRow {
                    id: openRow
                    nameWidth: listContent.nameWidth
                    icon.name: "system-file-manager"
                    text: i18nc("@action:inmenu", "Open in File Manager")
                    onClicked: root.dockStack.openInFileManager(nav.current.url)
                }
            }
        }
    }
}
