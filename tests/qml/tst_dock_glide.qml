// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The pointer glide of the Natural preset and of a Custom follow delay in the
// real dock root (src/qml/main.qml)
// and in the settings miniature: motion, and that the pointer acts on the
// icons as drawn.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "TestUtils.js" as T

Item {
    id: root
    width: 800
    height: 480

    Item {
        id: stage
        anchors.fill: parent
    }

    TestCase {
        id: tc
        name: "DockGlide"
        when: windowShown

        property int settledTurns: 0

        function init() {
            KremaMocks.resetAll()
            // Keep hover timers short so condition waits finish quickly.
            DockSettings.previewHoverDelay = 50
        }

        function cleanup() {
            // Park the pointer outside the stage so the next test starts un-hovered.
            root.width = 800
            root.height = 480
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

        // --- The zoom glides after the pointer ---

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
            wait(Kirigami.Units.longDuration + 50)
            return dock
        }

        function test_glideOnlyWhileZoomed_data() {
            return [
                { tag: "natural", preset: 0, glides: true },
                { tag: "quick", preset: 1, glides: false },
                { tag: "relaxed", preset: 2, glides: false },
                { tag: "instant", preset: 3, glides: false },
                { tag: "custom, no delay", preset: 4, delay: 0, glides: false },
                { tag: "custom, 70 ms", preset: 4, delay: 70, glides: true },
                { tag: "custom, longest", preset: 4, delay: 1000, glides: true },
            ]
        }

        function test_glideOnlyWhileZoomed(data) {
            if (Kirigami.Units.shortDuration === 0)
                skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomAnimationPreset = data.preset
            DockSettings.zoomFollowDelay = data.delay ?? 70
            let dock = makeGlideDock(1, 0)
            let panel = panelOf(dock)
            let its = items(dock)

            // Fresh entry: at the pointer in the same turn.
            let from = centerOf(its[1])
            mouseMove(stage, from.x, from.y)
            compare(panel.zoomCursor, panel.mouseX)
            tryCompare(panel, "zoomAmount", 1)

            let spy = createTemporaryObject(cursorSpyComponent, tc, { target: panel })
            let start = panel.zoomCursor
            mouseMove(stage, Math.round(from.x) + 150, from.y)
            fuzzyCompare(panel.mouseX - start, 150, 1)
            if (!data.glides) {
                compare(panel.zoomCursor, panel.mouseX)
                return
            }
            compare(panel.zoomCursor, start)
            let steps = []
            let record = () => steps.push(panel.zoomCursor)
            panel.zoomCursorChanged.connect(record)
            tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
            panel.zoomCursorChanged.disconnect(record)
            verify(steps.length >= 2, "jumped in " + steps.length + " step(s)")
            for (let i = 0; i < steps.length; i++) {
                verify(steps[i] >= (i > 0 ? steps[i - 1] : start) - 1e-6
                    && steps[i] <= panel.mouseX + 1e-6, "not a one-way glide: " + steps)
            }
            // Settled: no animation keeps running.
            wait(100)
            spy.clear()
            wait(150)
            compare(spy.count, 0)
        }

        function test_glideSkippedByDragEnd() {
            let dock = makeGlideDock(1, 0)
            let panel = panelOf(dock)
            let its = items(dock)
            let from = centerOf(its[1])
            let to = centerOf(its[6])

            // The zoom returns at the drop point, not where the drag started.
            mouseMove(stage, from.x, from.y)
            tryCompare(panel, "zoomAmount", 1)
            mousePress(stage, from.x, from.y, Qt.LeftButton)
            mouseMove(stage, from.x + 15, from.y, -1, Qt.LeftButton)
            verify(dock._dragActive)
            mouseMove(stage, to.x, to.y, -1, Qt.LeftButton)
            mouseRelease(stage, to.x, to.y, Qt.LeftButton)
            verify(!dock._dragActive)
            compare(panel.zoomCursor, panel.mouseX)
            fuzzyCompare(panel.zoomCursor, its[6].itemCenterX, 1)
        }

        // Leaving and coming back while the wave is still under way must end
        // on the pointer, wherever it re-entered.
        function test_glideReentryDuringCatchUp() {
            let dock = makeGlideDock(1, 0)
            let panel = panelOf(dock)
            let its = items(dock)
            let points = [1, 6, 3].map(i => centerOf(its[i]))
            mouseMove(stage, points[0].x, points[0].y)
            tryCompare(panel, "zoomAmount", 1)
            mouseMove(stage, points[1].x, points[1].y)
            wait(20)
            mouseMove(stage, stage.width / 2, 2)
            compare(dock.hoveredIndex, -1)
            wait(20)
            mouseMove(stage, points[2].x, points[2].y)
            tryVerify(() => Math.abs(panel.zoomCursor - its[3].itemCenterX) < 1, 1000)
            tryCompare(dock, "hoveredIndex", 3)
            mouseMove(stage, stage.width / 2, 2)
            tryCompare(panel, "zoomAmount", 0)
            for (let it of its) {
                compare(it.currentScale, 1)
                compare(it.currentOffset, 0)
            }
        }

        // Coming back over another icon before the zoom has collapsed is a new
        // entry: the zoom is at the pointer from the first frame on.
        function test_reentryDuringCollapseStartsAtPointer() {
            let dock = makeGlideDock(1, 0)
            let panel = panelOf(dock)
            let its = items(dock)
            let from = centerOf(its[1])
            let to = centerOf(its[6])
            mouseMove(stage, from.x, from.y)
            tryCompare(panel, "zoomAmount", 1)
            mouseMove(stage, stage.width / 2, 2)
            tryVerify(() => panel.zoomAmount < 0.95)
            verify(panel.zoomAmount > 0, "collapsed before the re-entry")
            mouseMove(stage, to.x, to.y)
            compare(panel.zoomCursor, panel.mouseX)
            for (let i = 0; i < 4; i++) {
                wait(10)
                compare(panel.zoomCursor, panel.mouseX)
            }
            // Staying on the dock, it glides again.
            tryCompare(panel, "zoomAmount", 1)
            mouseMove(stage, from.x, from.y)
            verify(panel.zoomCursor > panel.mouseX + 1, "no glide after the re-entry")
        }

        // A pointer that turns back during the catch-up, to just before the
        // zoom, onto it or past it: the zoom never moves away from the pointer
        // or past it.
        function test_turningBackKeepsTheGlideOnItsWay_data() {
            const rows = []
            for (const delay of [70, 1000])
                for (const ahead of [150, 20, 1, -1, -20, -150])
                    rows.push({ tag: delay + " ms, " + ahead + " px ahead", delay: delay, ahead: ahead })
            return rows
        }
        function test_turningBackKeepsTheGlideOnItsWay(data) {
            if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
            root.width = 1100
            DockSettings.zoomAnimationPreset = 4
            DockSettings.zoomFollowDelay = data.delay
            const dock = makeGlideDock(1, 0, { size: 48, count: 15 })
            const panel = panelOf(dock)
            const from = centerOf(items(dock)[3])
            mouseMove(stage, from.x, from.y)
            tryCompare(panel, "zoomAmount", 1)
            let last = panel.zoomCursor
            let worst = 0
            const record = () => {
                const step = panel.zoomCursor - last
                const way = panel.mouseX - last
                worst = Math.max(worst, way >= 0 ? -step : step, Math.abs(step) - Math.abs(way))
                last = panel.zoomCursor
            }
            panel.zoomCursorChanged.connect(record)
            mouseMove(stage, from.x + 400, from.y)
            tryVerify(() => panel.zoomCursor > panel.mouseX - 220, 3000)
            const before = panel.zoomCursor
            mouseMove(stage, from.x + 400 - (panel.mouseX - before) + data.ahead, from.y)
            tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
            panel.zoomCursorChanged.disconnect(record)
            verify(worst < 1, "the zoom went " + worst.toFixed(1) + " px the wrong way or too far")
        }

        // A pointer that leaves during the catch-up leaves no jump and no
        // running glide behind; one that comes back at the same place finds
        // the zoom there.
        function test_leaveDuringCatchUp() {
            if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomAnimationPreset = 4
            DockSettings.zoomFollowDelay = 1000
            let dock = makeGlideDock(1, 0)
            let panel = panelOf(dock)
            let its = items(dock)
            let from = centerOf(its[1])
            let to = centerOf(its[6])
            const leave = () => {
                mouseMove(stage, from.x, from.y)
                tryCompare(panel, "zoomAmount", 1)
                tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
                mouseMove(stage, to.x, to.y)
                wait(100)
                const drawn = panel.zoomCursor
                verify(drawn < panel.mouseX - 50, "no glide under way")
                mouseMove(stage, to.x, 2)
                compare(dock.hoveredIndex, -1)
                verify(panel.zoomCursor - drawn < 20, "the zoom jumped as the pointer left")
            }

            leave()
            tryCompare(panel, "zoomAmount", 0)
            const spy = createTemporaryObject(cursorSpyComponent, tc, { target: panel })
            wait(100)
            compare(spy.count, 0, "glides on in a dock at rest")
            for (const it of its) {
                compare(it.currentScale, 1)
                compare(it.currentOffset, 0)
            }

            leave()
            verify(panel.zoomAmount > 0, "collapsed before the re-entry")
            mouseMove(stage, to.x, to.y)
            for (let i = 0; i < 4; i++) {
                compare(panel.zoomCursor, panel.mouseX)
                wait(10)
            }
            // Staying on the dock, it glides again.
            tryCompare(panel, "zoomAmount", 1)
            mouseMove(stage, from.x, from.y)
            verify(panel.zoomCursor > panel.mouseX + 1, "no glide after the re-entry")
        }

        function test_miniDockLeaveDuringCatchUp() {
            if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomAnimationPreset = 4
            DockSettings.zoomFollowDelay = 1000
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            let mini = createTemporaryObject(comp, stage)
            verify(mini)
            let y = mini.y + mini.height / 2
            let at = i => mini.x + mini.restStart + i * mini.pitch + mini.iconPx / 2
            mouseMove(stage, at(0), y)
            tryCompare(mini, "zoomAmount", 1)
            mouseMove(stage, at(4), y)
            wait(50)
            mouseMove(stage, -1, -1)
            verify(mini.cursorSlot < 3, "the zoom jumped as the pointer left")
            mouseMove(stage, at(4), y)
            fuzzyCompare(mini.cursorSlot, 4, 0.05)
        }

        // Panel resize during the catch-up: the zoom ends on the pointer.
        function test_glideSurvivesPanelResize() {
            let dock = makeGlideDock(1, 0)
            let panel = panelOf(dock)
            let its = items(dock)
            let from = centerOf(its[1])
            let to = centerOf(its[5])
            mouseMove(stage, from.x, from.y)
            tryCompare(panel, "zoomAmount", 1)
            mouseMove(stage, to.x, to.y)
            wait(20)
            DockModel.tasksModel.removeTask(0)
            tryVerify(() => items(dock).length === 7)
            wait(Kirigami.Units.longDuration + 200)
            fuzzyCompare(panel.x + panel.zoomCursor, to.x, 1)
            const drawn = drawnBounds(items(dock)[dock.hoveredIndex])
            verify(Math.abs(drawn.x + drawn.width / 2 - to.x) <= (drawn.width + DockSettings.iconSpacing) / 2 + 1)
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

        function test_actsOnTheIconSeenDuringTheGlide_data() {
            let rows = []
            for (let edge of [0, 1, 2, 3])
                for (let style of [0, 1])
                    for (let zoom of [1.8, 8])
                        rows.push({ tag: "edge" + edge + (style === 0 ? "-parabolic-" : "-inplace-") + zoom + "x",
                                    edge: edge, style: style, look: { zoom: zoom } })
            for (let style of [0, 1]) {
                let tag = style === 0 ? "parabolic" : "inplace"
                // No room to grow: the magnified icons overlap.
                rows.push({ tag: "crowded-" + tag, edge: 1, style: style,
                            look: { size: 48, spacing: 2, zoom: 2.0, count: 15 } })
            }
            return rows
        }
        // Clicks of every button and the wheel, while the pointer moves and
        // right after it stops, act on the icon drawn under the pointer.
        function test_actsOnTheIconSeenDuringTheGlide(data) {
            if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomAnimationPreset = 4
            DockSettings.zoomFollowDelay = 1000
            let dock = makeGlideDock(data.edge, data.style, data.look)
            let panel = panelOf(dock)
            let its = items(dock)
            let start = primaryNear(drawnBounds(its[0])) + 4
            let last = drawnBounds(its[its.length - 1])
            let end = primaryNear(last) + primaryExtent(last) - 4
            // Depth from the row at rest, not from an item that is zoomed.
            let depth = rowPoint(dock, start)
            let at = pos => DockView.isVertical ? Qt.point(depth.x, Math.round(pos)) : Qt.point(Math.round(pos), depth.y)
            let trailing = 0
            let act = (p, kind) => {
                DockActions.calls = []
                DockContextMenu.calls = []
                dock.trackPointer(p.x, p.y)
                const seen = frontDrawnIndex(dock, DockView.isVertical ? p.y : p.x)
                if (Math.abs(panel.zoomCursor - panel.mouseX) > 1) trailing++
                if (kind === 3) mouseWheel(stage, p.x, p.y, 0, -120)
                else mouseClick(stage, p.x, p.y, [Qt.LeftButton, Qt.RightButton, Qt.MiddleButton][kind])
                if (seen < 0) return
                const calls = kind === 1 ? DockContextMenu.calls : DockActions.calls
                compare(calls.length, 1, "at " + p)
                compare(calls[0].args[0], seen, calls[0].name + " at " + p + ", zoom at " + panel.zoomCursor + " of " + panel.mouseX)
            }
            let entry = at(start)
            mouseMove(stage, entry.x, entry.y)
            tryCompare(panel, "zoomAmount", 1)
            let pos = start
            for (let n = 0; n < 16; n++) {
                let target = start + (end - start) * ((n * 7) % 16 + 0.5) / 16
                let step = [12, 40, 90][n % 3] * (target > pos ? 1 : -1)
                for (let k = 1; Math.abs(target - pos) > Math.abs(step); k++) {
                    pos += step
                    let p = at(pos)
                    mouseMove(stage, p.x, p.y)
                    if (k % 3 === 0) act(p, (n + k) % 4)
                    wait(4)
                }
                pos = target
                let point = at(pos)
                mouseMove(stage, point.x, point.y)
                wait([0, 0, 15, 40][n % 4])
                act(point, n % 4)
            }
            verify(trailing > 12, "only " + trailing + " actions while the zoom was trailing")
        }

        // With the short glide of Natural, and in the last moments of a long one,
        // a click opens the icon that comes to rest under the pointer, as with
        // Quick, whichever icon passes there meanwhile.
        function test_actsOnTheIconThatComesToRest_data() {
            const rows = []
            for (const edge of [0, 1, 2, 3])
                for (const style of [0, 1])
                    rows.push({ tag: "natural-edge" + edge + "-style" + style, edge: edge, style: style, preset: 0, wait: 0 })
            rows.push({ tag: "end of the longest delay", edge: 1, style: 0, preset: 4, wait: 850 })
            return rows
        }
        function test_actsOnTheIconThatComesToRest(data) {
            if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomAnimationPreset = data.preset
            DockSettings.zoomFollowDelay = 1000
            const dock = makeGlideDock(data.edge, data.style)
            const panel = panelOf(dock)
            const its = items(dock)
            const depth = rowPoint(dock, 0)
            const start = primaryNear(drawnBounds(its[0]))
            const pitch = DockSettings.iconSize + DockSettings.iconSpacing
            const at = i => DockView.isVertical ? Qt.point(depth.x, Math.round(start + i * pitch + 16))
                : Qt.point(Math.round(start + i * pitch + 16), depth.y)
            mouseMove(stage, at(0).x, at(0).y)
            tryCompare(panel, "zoomAmount", 1)
            let trailing = 0
            for (const i of [4, 0, 2, 6, 1, 7, 5, 3]) {
                mouseMove(stage, at(i).x, at(i).y)
                wait(data.wait)
                if (Math.abs(panel.zoomCursor - panel.mouseX) > 1) trailing++
                DockActions.calls = []
                mousePress(stage, at(i).x, at(i).y, Qt.LeftButton)
                dock._pressedItem = null // no menu
                tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
                mouseRelease(stage, at(i).x, at(i).y, Qt.LeftButton)
                compare(DockActions.calls.map(c => c.args[0]), [i])
            }
            verify(trailing > 5, "only " + trailing + " clicks while the zoom was trailing")
        }

        // The app of a pressed speaker badge quits before the release.
        function test_releaseOnTheBadgeOfAClosedApp() {
            failOnWarning(/TypeError/)
            const dock = glidingDock(1)
            const item = items(dock)[3]
            const badge = T.findFirst(item, o => o.objectName === "audioBadge")
            DockModel.media.setIndicator(3, 1)
            tryCompare(badge, "opacity", 1)
            const p = badge.mapToItem(stage, badge.width / 2, badge.height / 2)
            mouseMove(stage, p.x, p.y)
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            verify(dock._pressed?.badge && dock._aimed, "fixture: pressed the badge during the glide")
            DockModel.tasksModel.removeTask(3)
            mouseRelease(stage, p.x, p.y, Qt.LeftButton)
            compare(DockModel.media.muteToggles.length, 0)
            compare(DockActions.calls.length, 0)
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

        // The zoom arrives between the press and the release, and brings
        // another icon under the pointer: the click is one on the pressed icon.
        function test_clickActsOnThePressedIcon_data() {
            return [{ tag: "left", button: Qt.LeftButton }, { tag: "right", button: Qt.RightButton },
                    { tag: "middle", button: Qt.MiddleButton }]
        }
        function test_clickActsOnThePressedIcon(data) {
            if (Kirigami.Units.shortDuration === 0) skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomInDuration = 0
            const dock = glidingDock(0)
            const panel = panelOf(dock)
            const first = centerOf(items(dock)[0])
            let passing = 0
            for (let i = 0; i < 6; i++) {
                mouseMove(stage, first.x, first.y)
                tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
                const x = Math.round(first.x) + 100 + i * 8
                DockActions.calls = []
                DockContextMenu.calls = []
                mouseMove(stage, x, first.y)
                const seen = frontDrawnIndex(dock, x)
                if (seen < 0) continue
                mousePress(stage, x, first.y, data.button)
                // The hold for the menu would end a left press.
                dock._pressedItem = null
                tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, 3000)
                if (frontDrawnIndex(dock, x) !== seen) passing++
                mouseRelease(stage, x, first.y, data.button)
                const calls = data.button === Qt.RightButton ? DockContextMenu.calls : DockActions.calls
                compare(calls.map(c => c.args[0]), [seen], "x " + x)
            }
            verify(passing > 0, "no other icon arrived under the pointer")
        }

        // Between two icons a right-click opens the dock's own menu.
        function test_rightClickBetweenIconsDuringTheGlide() {
            const dock = glidingDock(1)
            DockSettings.iconSpacing = 64
            wait(Kirigami.Units.longDuration + 100)
            const last = centerOf(items(dock)[6])
            mouseMove(stage, last.x + 48, last.y)
            mouseClick(stage, last.x + 48, last.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForDock").length, 1)
        }

        // Pressed during the glide and pulled: the pressed icon is dragged.
        function test_dragDuringGlideTakesThePressedIcon() {
            const dock = glidingDock(0)
            const first = centerOf(items(dock)[0])
            let x = Math.round(first.x) + 120
            mouseMove(stage, x, first.y)
            while (frontDrawnIndex(dock, x) < 0) mouseMove(stage, ++x, first.y)
            const seen = frontDrawnIndex(dock, x)
            mousePress(stage, x, first.y, Qt.LeftButton)
            wait(100)
            mouseMove(stage, x + 50, first.y, -1, Qt.LeftButton)
            compare(dock._dragSourceIndex, seen)
            mouseRelease(stage, x + 50, first.y, Qt.LeftButton)
        }

        // A popup opened during the glide is anchored where the icon settles.
        function test_previewDuringGlideAnchorsAtSettledIcon() {
            let dock = makeGlideDock(1, 0)
            let its = items(dock)
            let panel = panelOf(dock)
            let from = centerOf(its[1])
            let to = centerOf(its[4])
            mouseMove(stage, from.x, from.y)
            tryCompare(panel, "zoomAmount", 1)
            DockSettings.groupedWindowClickAction = 1
            DockModel.tasksModel.setTaskData(4, "IsGroupParent", true)
            DockModel.tasksModel.setTaskData(5, "IsGroupParent", true)
            DockModel.tasksModel.setTaskData(3, "IsGroupParent", true)
            mouseMove(stage, to.x, to.y)
            mouseClick(stage, to.x, to.y, Qt.LeftButton)
            let args = PreviewController.callsTo("showPreview")[0].args
            tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6)
            let item = its[args[0]]
            fuzzyCompare(args[1] + args[2] / 2, item.mapToGlobal(item.width / 2, 0).x, 1e-3)
        }

        // The settings miniature moves like the dock.
        function test_miniDockGlidesWithNatural_data() {
            return [
                { tag: "natural", preset: 0 },
                { tag: "quick", preset: 1 },
            ]
        }

        function test_miniDockGlidesWithNatural(data) {
            if (Kirigami.Units.shortDuration === 0)
                skip("Plasma Instant animation speed: nothing glides")
            DockSettings.zoomAnimationPreset = data.preset
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let mini = createTemporaryObject(comp, stage)
            verify(mini)
            let y = mini.y + mini.height / 2
            let at = i => mini.x + mini.restStart + i * mini.pitch + mini.iconPx / 2
            let cursorAt = i => i * mini.pitch + mini.iconPx / 2
            mouseMove(stage, at(0), y)
            fuzzyCompare(mini.cursor, cursorAt(0), 1)
            tryCompare(mini, "zoomAmount", 1)
            let before = mini.cursor
            mouseMove(stage, at(4), y)
            if (data.preset === 0) {
                compare(mini.cursor, before)
                tryVerify(() => mini.cursor > before + 1 && mini.cursor < cursorAt(4) - 1)
            } else {
                fuzzyCompare(mini.cursor, cursorAt(4), 1)
            }
            tryVerify(() => Math.abs(mini.cursor - cursorAt(4)) <= 1)
        }

        // A stage that poses with one icon magnified: the zoom leaves the pose
        // for the pointer and returns when the stage or a leaving pointer asks.
        function test_miniDockReturnsToItsPose() {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let mini = createTemporaryObject(comp, stage, { hoveredIndex: 2, posesZoomed: true })
            verify(mini)
            let y = mini.y + mini.height / 2
            let at = i => mini.x + mini.restStart + i * mini.pitch + mini.iconPx / 2
            let reached = slot => () => Math.abs(mini.cursorSlot - slot) < 0.05
            tryCompare(mini, "zoomAmount", 1)
            compare(mini.cursorSlot, 2)
            mouseMove(stage, at(4), y)
            tryVerify(reached(4))
            // A handle taken while the pointer is still over the icons.
            mini.followsPointer = false
            tryCompare(mini, "cursorSlot", 2)
            mouseMove(stage, at(0), y)
            compare(mini.cursorSlot, 2)
            mini.followsPointer = true
            tryVerify(reached(0))
            // The ends that only the zoomed pose reaches belong to the dock.
            mouseMove(stage, mini.x - 6, y)
            wait(Kirigami.Units.longDuration + 100)
            verify(reached(0)(), "slot " + mini.cursorSlot)
            mouseMove(stage, -1, -1)
            tryCompare(mini, "cursorSlot", 2)
            compare(mini.zoomAmount, 1)
        }

        // The miniature follows the same rule for an entry.
        function test_miniDockReentryStartsAtPointer() {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            let mini = createTemporaryObject(comp, stage)
            verify(mini)
            let y = mini.y + mini.height / 2
            let at = i => mini.x + mini.restStart + i * mini.pitch + mini.iconPx / 2
            mouseMove(stage, at(0), y)
            tryCompare(mini, "zoomAmount", 1)
            mouseMove(stage, -1, -1)
            tryVerify(() => mini.zoomAmount < 0.95)
            verify(mini.zoomAmount > 0, "collapsed before the re-entry")
            mouseMove(stage, at(4), y)
            fuzzyCompare(mini.cursorSlot, 4, 0.05)
        }

        // A pose released without a pointer collapses where it was.
        function test_miniDockReleasedPoseStaysInPlace() {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            let mini = createTemporaryObject(comp, stage, { hoveredIndex: 3 })
            verify(mini)
            tryCompare(mini, "zoomAmount", 1)
            mini.hoveredIndex = -1
            while (mini.zoomAmount > 0) {
                compare(mini.cursorSlot, 3)
                wait(10)
            }
            // The next pose starts from rest on its own icon.
            mini.hoveredIndex = 1
            compare(mini.cursorSlot, 1)
            tryCompare(mini, "zoomAmount", 1)
            // Moved while zoomed, it travels.
            mini.hoveredIndex = 4
            verify(mini.cursorSlot < 4, "jumped to the next icon")
            tryCompare(mini, "cursorSlot", 4)
        }

        // Window Previews: the popup and its pose go away under a pointer on
        // the end of the zoomed panel; the pointer must stay on the dock.
        function test_miniDockKeepsPointerWhenPoseEnds() {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            let mini = createTemporaryObject(comp, stage, { hoveredIndex: 2, posesZoomed: true })
            verify(mini)
            tryCompare(mini, "zoomAmount", 1)
            mouseMove(stage, mini.x - 6, mini.y + mini.height / 2)
            compare(mini.hovered, true)
            mini.hoveredIndex = -1
            wait(Kirigami.Units.longDuration + 100)
            compare(mini.hovered, true)
            fuzzyCompare(mini.cursorSlot, 0, 0.05)
        }

        Component {
            id: cursorSpyComponent
            SignalSpy { signalName: "zoomCursorChanged" }
        }
    }
}
