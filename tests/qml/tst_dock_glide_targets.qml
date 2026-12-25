// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The pointer during a glide in the real dock root (src/qml/main.qml): which
// icon clicks, drags and speaker badges act on, and where.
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
        name: "DockGlideTargets"
        when: windowShown
        window: root
        stage: stage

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
            for (let n = 0; n < 10; n++) {
                let target = start + (end - start) * ((n * 7) % 10 + 0.5) / 10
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
            verify(trailing > 7, "only " + trailing + " actions while the zoom was trailing")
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
            for (const i of data.wait > 0 ? [4, 0, 6] : [4, 0, 2, 6, 1, 7, 5, 3]) {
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
            verify(trailing > (data.wait > 0 ? 2 : 5), "only " + trailing + " clicks while the zoom was trailing")
        }

        // The dragged icon follows the pointer at the point where it was
        // pressed, and lands in the slot it is over.
        function test_dragDuringGlideStaysUnderThePointer_data() { return moments() }
        function test_dragDuringGlideStaysUnderThePointer(data) {
            const dock = dockAt(data)
            const ghost = T.findFirst(dock, o => o.restCentre !== undefined && o.hiddenItem !== undefined)
            for (const [from, to, slot] of [[0, 5, 2], [7, 2, 5]]) {
                const start = slotPoint(dock, from)
                mouseMove(stage, start.x, start.y)
                settle(dock)
                const p = slotPoint(dock, to)
                mouseMove(stage, p.x, p.y)
                awaitMoment(dock, data)
                const seen = frontDrawnIndex(dock, DockView.isVertical ? p.y : p.x)
                mousePress(stage, p.x, p.y, Qt.LeftButton)
                const pressed = dock._pressedItem
                verify(pressed, "nothing pressed")
                if (data.settled) compare(pressed.index, to)
                else if (seen >= 0) compare(pressed.index, seen)
                const grab = Math.hypot(dock._pressGrab.x, dock._pressGrab.y)
                verify(grab <= DockSettings.iconSize * 0.75, "grabbed " + grab.toFixed(0) + " px from the icon's centre")

                const drop = slotPoint(dock, slot)
                mouseMove(stage, drop.x, drop.y, -1, Qt.LeftButton)
                verify(dock._dragActive)
                verify(Math.hypot(ghost.restCentre.x - drop.x, ghost.restCentre.y - drop.y) <= DockSettings.iconSize * 0.75)
                if (data.settled) compare(dock._dragTargetIndex, slot)
                dock.cancelDrag()
                mouseRelease(stage, drop.x, drop.y, Qt.LeftButton)
                mouseMove(stage, -1, -1)
                tryCompare(panelOf(dock), "zoomAmount", 0)
            }
        }

        // Clicks where a speaker badge is drawn, and where one comes to rest:
        // each mutes only when the icon that counts has its badge there.
        function test_badgeDuringGlide_data() { return moments() }
        function test_badgeDuringGlide(data) {
            const dock = dockAt(data)
            const its = items(dock)
            const badges = its.map((it, i) => {
                DockModel.media.setIndicator(i, 1)
                return T.findFirst(it, o => o.objectName === "audioBadge")
            })
            for (const badge of badges) tryCompare(badge, "opacity", 1)
            const centre = badge => badge.mapToItem(stage, badge.width / 2, badge.height / 2)
            const contains = (badge, p) => {
                const at = badge.mapFromItem(stage, p.x, p.y)
                // Clear of the rim, where a pixel decides.
                return at.x > 1 && at.y > 1 && at.x < badge.width - 1 && at.y < badge.height - 1 ? 1
                    : at.x > -1 && at.y > -1 && at.x < badge.width + 1 && at.y < badge.height + 1 ? NaN : 0
            }
            const what = p => {
                const index = frontDrawnIndex(dock, DockView.isVertical ? p.y : p.x)
                return { index: index, mutes: index < 0 ? NaN : contains(badges[index], p) }
            }
            const goTo = p => mouseMove(stage, p.x, p.y)
            let mutes = 0
            let differs = 0
            for (const [from, to] of data.preset === 4 && data.settled ? [[6, 2], [0, 5]] : [[0, 1], [1, 3], [3, 2], [6, 2], [7, 5]]) {
                const start = slotPoint(dock, from)
                goTo(start)
                settle(dock)
                const drawn = centre(badges[to])
                // The badge moves against the pointer: look for the place where
                // the two meet.
                const slot = slotPoint(dock, to)
                goTo(slot)
                settle(dock)
                const depth = centre(badges[to])
                let rest = null
                for (let i = -20; i <= 20 && !rest; ++i) {
                    const p = DockView.isVertical ? Qt.point(depth.x, Math.round(slot.y) + i) : Qt.point(Math.round(slot.x) + i, depth.y)
                    goTo(p)
                    settle(dock)
                    const at = what(p)
                    if (at.index === to && at.mutes === 1) rest = p
                }
                verify(rest, "fixture: the badge of " + to + " is out of reach")
                for (const place of [drawn, rest]) {
                    const p = Qt.point(Math.round(place.x), Math.round(place.y))
                    goTo(start)
                    settle(dock)
                    goTo(p)
                    awaitMoment(dock, data)
                    if (dock.hoveredIndex < 0) continue // above the icons
                    const now = what(p)
                    DockActions.calls = []
                    DockModel.media.muteToggles = []
                    mouseClick(stage, p.x, p.y, Qt.LeftButton)
                    const muted = DockModel.media.muteToggles.length
                    const opened = DockActions.callsTo("activate").map(c => c.args[0])
                    if (!dock.hoveredItem) continue
                    settle(dock)
                    const then = what(p)
                    const expected = data.settled ? then : now
                    if (expected.index < 0 || isNaN(expected.mutes)) continue
                    if (now.index !== then.index || now.mutes !== then.mutes) ++differs
                    mutes += expected.mutes
                    compare(muted, expected.mutes, "from " + from + " to " + p + ", icon " + expected.index)
                    compare(opened, expected.mutes ? [] : [expected.index])
                }
            }
            verify(mutes > 0, "fixture: no click on a badge")
            verify(differs > 0, "fixture: the glide changed nothing")
        }

        // What is placed at the target stands still while the icon arrives.
        function test_tooltipAndPreviewWayWaitForTheIcon_data() { return moments().filter(row => row.settled) }
        function test_tooltipAndPreviewWayWaitForTheIcon(data) {
            const dock = dockAt(data)
            const panel = panelOf(dock)
            const tooltip = T.findFirst(dock, o => o.objectName === "dockTooltip")
            const start = slotPoint(dock, 1)
            mouseMove(stage, start.x, start.y)
            settle(dock)
            PreviewController.contentX = PreviewController.contentY = 300
            PreviewController.contentWidth = PreviewController.contentHeight = 100
            PreviewController.popupDistance = 400
            PreviewController.parentIndex = 5
            PreviewController.visible = true
            const p = slotPoint(dock, 5)
            mouseMove(stage, p.x, p.y)
            awaitMoment(dock, data)
            verify(Math.abs(panel.zoomCursor - panel.mouseX) > 1, "fixture: arrived already")
            compare(dock.hoveredIndex, 5)
            const place = () => {
                const way = dock._previewCorridor[0]
                return DockView.isVertical ? [tooltip.y, way.y, way.height] : [tooltip.x, way.x, way.width]
            }
            const before = place()
            settle(dock)
            const after = place()
            for (let i = 0; i < 3; ++i) fuzzyCompare(before[i], after[i], 0.5)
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
            for (let i = 0; i < 3; i++) {
                mouseMove(stage, first.x, first.y)
                settle(dock)
                const x = Math.round(first.x) + 100 + i * 16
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
    }
}
