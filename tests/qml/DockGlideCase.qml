// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// What the tests of the pointer glide share: a dock of eight apps on `stage`,
// and what is seen on it.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import krema.test
import "TestUtils.js" as T

TestCase {
    id: tc

    /// The window's item and the item the dock fills.
    required property Item window
    required property Item stage

    property int settledTurns: 0
    property int shortDuration
    property int longDuration

    function init() {
        KremaMocks.resetAll()
        shortDuration = Kirigami.Units.shortDuration
        longDuration = Kirigami.Units.longDuration
        // Keep hover timers short so condition waits finish quickly.
        DockSettings.previewHoverDelay = 50
    }

    function cleanup() {
        AnimationSpeed.set(shortDuration, longDuration)
        // Park the pointer outside the stage so the next test starts un-hovered.
        window.width = 800
        window.height = 480
        mouseMove(stage, -1, -1)
    }

    function addTasks(names, extra) {
        for (let n of names)
            DockModel.tasksModel.addTask(Object.assign({ display: n, AppId: n.toLowerCase(), IsWindow: true }, extra || {}))
    }

    function items(dock) {
        return T.findAll(dock, T.isDockItem).sort((a, b) => a.index - b.index)
    }

    function settleDeferredCallbacks() {
        let next = settledTurns + 1
        Qt.callLater(function() {
            Qt.callLater(function() { tc.settledTurns = next })
        })
        tryCompare(tc, "settledTurns", next)
    }

    function makeDock(count) {
        let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/main.qml"))
        compare(comp.status, Component.Ready, comp.errorString())
        let dock = createTemporaryObject(comp, stage)
        verify(dock)
        tryVerify(() => items(dock).length === count, 2000, "expected " + count + " dock items")
        for (let it of items(dock))
            tryVerify(() => it._delegateGeometryReady, 2000)
        settleDeferredCallbacks()
        tryVerify(() => DockVisibility.panelRect.width > 0)
        return dock
    }

    function centerOf(item) {
        return item.mapToItem(stage, item.width / 2, item.height / 2)
    }

    function drawnBounds(item, target = stage) {
        let near = item.mapToItem(target, 0, 0)
        let far = item.mapToItem(target, item.width, item.height)
        return { x: near.x, y: near.y, width: far.x - near.x, height: far.y - near.y }
    }

    function primaryNear(rect) {
        return DockView.isVertical ? rect.y : rect.x
    }

    function primaryExtent(rect) {
        return DockView.isVertical ? rect.height : rect.width
    }

    function panelOf(dock) {
        return items(dock)[0].parent.parent
    }

    // Stage point on the row's secondary centre at primary position `pos`.
    function rowPoint(dock, pos) {
        let r = drawnBounds(items(dock)[0])
        return DockView.isVertical
            ? Qt.point(Math.round(r.x + r.width / 2), Math.round(pos))
            : Qt.point(Math.round(pos), Math.round(r.y + r.height / 2))
    }

    function makeGlideDock(edge, style, look = {}) {
        DockView.edge = edge
        DockSettings.iconSize = look.size ?? 32
        DockSettings.iconSpacing = look.spacing ?? (DockView.isVertical ? 2 : 6)
        DockSettings.maxZoomFactor = look.zoom ?? 1.8
        DockSettings.zoomStyle = style
        DockSettings.previewEnabled = false
        DockSettings.previewHoverDelay = 1000
        let names = ["A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O"]
            .slice(0, look.count ?? 8)
        addTasks(names)
        let dock = makeDock(names.length)
        awaitRest(dock)
        return dock
    }
    // Until the icons are in their slots and the panel has its size and place.
    function awaitRest(dock) {
        const panel = panelOf(dock)
        const pitch = DockSettings.iconSize + DockSettings.iconSpacing
        tryVerify(() => {
            return items(dock).every(it => (DockView.isVertical ? it.y : it.x) === it.index * pitch)
                && (DockView.isVertical ? panel.height : panel.width) === panel.restLength
                && panel.x === panel.restX && panel.y === panel.restY
        })
    }

    // Index of the icon seen at primary position `pos`, -1 between icons.
    function frontDrawnIndex(dock, pos) {
        let front = null
        for (const it of items(dock)) {
            const r = drawnBounds(it)
            if (pos < primaryNear(r) || pos > primaryNear(r) + primaryExtent(r)) continue
            if (!front || it.z >= front.z) front = it
        }
        return front ? front.index : -1
    }

    // Moments of a glide: Natural right after a flick and the end of the
    // longest delay, when the icon that comes to rest under the pointer
    // counts, and the start of the longest delay, when the one drawn does.
    function moments() {
        const rows = []
        for (const edge of [1, 2])
            for (const zoom of [1.8, 8])
                for (const [name, preset, settled] of [["natural", 0, true], ["longest-start", 4, false], ["longest-end", 4, true]])
                    rows.push({ tag: name + "-edge" + edge + "-" + zoom + "x", edge: edge, zoom: zoom,
                                preset: preset, settled: settled })
        return rows
    }
    function dockAt(data) {
        if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
        DockSettings.zoomAnimationPreset = data.preset
        DockSettings.zoomFollowDelay = 1000
        DockSettings.zoomInDuration = 0
        const dock = makeGlideDock(data.edge, 0, { zoom: data.zoom })
        for (let i = 0; i < 8; ++i) DockModel.tasksModel.setTaskData(i, "WinIdList", ["w" + i])
        return dock
    }
    // Ends the glide; there is no need to wait for the longest delay.
    function settle(dock) {
        const panel = panelOf(dock)
        const preset = DockSettings.zoomAnimationPreset
        DockSettings.zoomAnimationPreset = 3
        // Exactly 1: tryCompare takes the last step before it for 1 too, and the
        // edge of an icon can be right at the pointer.
        tryVerify(() => panel.zoomAmount === 1)
        tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
        DockSettings.zoomAnimationPreset = preset
        dock.updateHoveredItem()
    }
    // The glide of a dock's panel or of the settings miniature. Its clock can be
    // set: in real time one late frame takes a glide to its end.
    function glideOf(panel) {
        return Array.from(panel.resources).find(o => o.arriving !== undefined)
    }
    // After the pointer has moved: goes to the moment that is tested, the first
    // one at which the glide counts as arriving (PointerGlide::kArrivingTime).
    // In steps, as the time left is not known: a move during a glide starts it
    // anew.
    function awaitMoment(dock, data) {
        if (data.preset === 0 || !data.settled) return
        const panel = panelOf(dock)
        const glide = glideOf(panel)
        for (let i = 0; i < glide.delay && !glide.arriving; i += 5) glide.currentTime += 5
        verify(panel.settledLayout, "the glide does not come to its end")
        dock.updateHoveredItem() // else done in the next pass of the event loop
    }

    // Stage point on the dock's rest row, over slot `i`.
    function slotPoint(dock, i) {
        const it = items(dock)[0]
        const rest = panelOf(dock).mapToItem(stage, 0, 0)
        const along = (DockView.isVertical ? rest.y : rest.x) + it.itemCenterX
            + i * (DockSettings.iconSize + DockSettings.iconSpacing)
        const p = it.parent.mapToItem(stage, it.width / 2, it.height / 2)
        return DockView.isVertical ? Qt.point(p.x, along) : Qt.point(along, p.y)
    }

    function glidingDock(style) {
        DockSettings.zoomAnimationPreset = 4
        DockSettings.zoomFollowDelay = 1000
        const dock = makeGlideDock(1, style)
        const from = centerOf(items(dock)[0])
        mouseMove(stage, from.x, from.y)
        tryCompare(panelOf(dock), "zoomAmount", 1)
        return dock
    }
}
