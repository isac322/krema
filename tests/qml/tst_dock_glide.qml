// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The pointer glide of the Natural preset and of a Custom follow delay in the
// real dock root (src/qml/main.qml) and in the settings miniature: how it moves.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import krema.test
import "TestUtils.js" as T

Item {
    id: root
    width: 800
    height: 480

    Item {
        id: stage
        anchors.fill: parent
    }

    DockGlideCase {
        id: tc
        name: "DockGlide"
        when: windowShown
        window: root
        stage: stage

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
            for (let i = 0; i < 1000 && panel.zoomCursor !== panel.mouseX; i += 10) glideOf(panel).currentTime += 10
            compare(panel.zoomCursor, panel.mouseX)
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
            tryVerify(() => Math.abs(panel.zoomCursor - its[3].itemCenterX) < 1, T.hangLimit)
            tryCompare(dock, "hoveredIndex", 3)
            mouseMove(stage, stage.width / 2, 2)
            tryVerify(() => panel.zoomAmount === 0)
            for (let it of its) {
                compare(it.currentScale, 1)
                compare(it.currentOffset, 0)
            }
        }

        // Coming back over another icon before the zoom has collapsed is a new
        // entry: the zoom is at the pointer from the first frame on.
        function test_reentryDuringCollapseStartsAtPointer() {
            // Slow enough that no late frame ends the collapse.
            Object.assign(DockSettings, { zoomAnimationPreset: 4, zoomOutDuration: 10000, zoomOutEasing: 2 })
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
            tryVerify(() => panel.zoomCursor > panel.mouseX - 220, T.hangLimit)
            const before = panel.zoomCursor
            mouseMove(stage, from.x + 400 - (panel.mouseX - before) + data.ahead, from.y)
            tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, T.hangLimit)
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
                tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6, T.hangLimit)
                mouseMove(stage, to.x, to.y)
                glideOf(panel).currentTime += 100
                const drawn = panel.zoomCursor
                verify(drawn < panel.mouseX - 50, "no glide under way")
                mouseMove(stage, to.x, 2)
                compare(dock.hoveredIndex, -1)
                verify(panel.zoomCursor - drawn < 20, "the zoom jumped as the pointer left")
            }

            leave()
            // Exactly 0: tryCompare takes the last step before it for 0 too, and
            // the zoom is placed once more in the step that ends the collapse.
            tryVerify(() => panel.zoomAmount === 0)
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
            glideOf(mini).currentTime += 50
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
            glideOf(panel).currentTime += 20
            verify(panel.zoomCursor < panel.mouseX - 20, "fixture: no glide under way")
            DockModel.tasksModel.removeTask(0)
            tryVerify(() => items(dock).length === 7)
            awaitRest(dock)
            // Once the layout has settled, the dock looks where the pointer is.
            tryVerify(() => Math.abs(panel.x + panel.zoomCursor - to.x) <= 1)
            const drawn = drawnBounds(items(dock)[dock.hoveredIndex])
            verify(Math.abs(drawn.x + drawn.width / 2 - to.x) <= (drawn.width + DockSettings.iconSpacing) / 2 + 1)
        }

        // Turning the glide off, by preset or by Plasma's animation speed, ends
        // one under way at the pointer.
        function test_turningTheGlideOffEndsIt_data() {
            const rows = []
            for (const edge of [1, 2])
                for (const zoom of [1.8, 8])
                    for (const off of ["preset", "speed"])
                        rows.push({ tag: off + "-edge" + edge + "-" + zoom + "x", edge: edge, zoom: zoom, preset: 4, off: off })
            return rows
        }
        function test_turningTheGlideOffEndsIt(data) {
            const dock = dockAt(data)
            const panel = panelOf(dock)
            mouseMove(stage, slotPoint(dock, 0).x, slotPoint(dock, 0).y)
            settle(dock)
            mouseMove(stage, slotPoint(dock, 5).x, slotPoint(dock, 5).y)
            glideOf(panel).currentTime += 50
            verify(panel.zoomCursor < panel.mouseX - 20, "fixture: no glide under way")
            if (data.off === "preset") DockSettings.zoomAnimationPreset = 3
            else AnimationSpeed.set(0, 0)
            compare(panel.zoomCursor, panel.mouseX)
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
                glideOf(mini).currentTime += 35
                verify(mini.cursor > before + 1 && mini.cursor < cursorAt(4) - 1, "at " + mini.cursor)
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
            // Slow enough that no late frame ends the collapse.
            Object.assign(DockSettings, { zoomAnimationPreset: 4, zoomOutDuration: 10000, zoomOutEasing: 2 })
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
            tryVerify(() => Math.abs(mini.cursorSlot) <= 0.05)
            compare(mini.hovered, true)
        }

        // The dock ends where it is drawn, also in a small picture of it.
        function test_miniDockEndsWhereItsPoseEnds() {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            let mini = createTemporaryObject(comp, stage, { hoveredIndex: 2, posesZoomed: true, unit: 0.5, maxZoomFactor: 3 })
            verify(mini)
            tryCompare(mini, "zoomAmount", 1)
            const end = mini.x + mini.panelItem.x
            verify(end < mini.x - 10, "the pose does not reach past the resting panel")
            const y = mini.y + mini.height / 2
            mouseMove(stage, end + 2, y)
            compare(mini.hovered, true)
            mouseMove(stage, end - 4, y)
            compare(mini.hovered, false)
        }

        Component {
            id: cursorSpyComponent
            SignalSpy { signalName: "zoomCursorChanged" }
        }
    }
}
