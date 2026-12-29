// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtTest
import com.bhyoo.krema 1.0
import krema.test
import "TestUtils.js" as T

// The Right-Click Menu page, with the real MenuLayout.
Item {
    id: root
    width: 900
    height: 792 // of the window, by default

    SignalSpy { id: changes; target: MenuLayout; signalName: "changed" }

    // Where every part of the picture is from the lower end of the menu, and
    // how much of the group in question shows: in each frame.
    FrameAnimation {
        id: frames
        property Item stage: null
        property Item menu: null
        property var parts: []
        property var seen: []
        function sample() {
            const end = menu.mapToItem(stage, 0, menu.height)
            seen.push({ height: stage.height, parts: parts.map(part => {
                const p = part.mapToItem(stage, 0, 0)
                return Qt.point(p.x - end.x, p.y - end.y)
            }) })
        }
        onTriggered: sample()
    }

    TestCase {
        name: "SettingsMenu"
        when: windowShown

        property var page: null
        property var stage: null

        function init() {
            KremaMocks.resetAll()
            const component = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MenuPage.qml"))
            compare(component.status, Component.Ready, component.errorString())
            page = createTemporaryObject(component, root, { width: 900, height: 792 })
            verify(page)
            tryVerify(() => page.stageItem !== null)
            stage = page.stageItem
            tryVerify(() => stage._glides && waitForRendering(page, 200) === false)
            mouseMove(root, 1, 1)
            changes.clear()
        }

        function ids() { return MenuLayout.groups.filter(group => group.enabled).map(group => group.id) }
        function group(id) { return MenuLayout.groups.find(group => group.id === id) }
        function entry(id) { return MenuLayout.groups.map(group => group.entries.find(entry => entry.id === id)).find(entry => entry !== undefined) }
        function block(id) { return T.findFirst(stage, o => o.groupId === id) }
        function card(text) { return T.findFirst(page, o => o.text === text && o.chosen !== undefined) }
        function row(id) { return T.findFirst(page, o => o.entry !== undefined && o.key === id) }
        function button(text) { return T.findFirst(root.Window.contentItem, o => o.text === text && o.clicked !== undefined && o.visible) }
        function flick() { return T.findFirst(page, o => o.contentY !== undefined && o.contentHeight > o.height) }
        function centre(item) { return item.mapToItem(root, item.width / 2, item.height / 2) }
        // In steps, as a hand does.
        function drag(from, to, release = true) {
            mouseMove(root, from.x, from.y)
            mousePress(root, from.x, from.y)
            for (let i = 1; i <= 8; ++i) mouseMove(root, from.x + (to.x - from.x) * i / 8, from.y + (to.y - from.y) * i / 8, -1, Qt.LeftButton)
            if (release) mouseRelease(root, to.x, to.y)
        }
        function select(id) {
            mouseClick(root, centre(block(id)).x, centre(block(id)).y)
            compare(stage.selected, id)
            wait(300)
        }
        function shows(id) {
            const item = block(id)
            const top = item.mapToItem(stage, 0, 0).y
            return top >= -0.5 && top + item.height <= stage.height + 0.5
        }

        function test_easiestChoiceComesFirst() {
            const top = title => T.findFirst(page, o => o.title === title && o.flat !== undefined).mapToItem(page, 0, 0).y
            verify(top("Start from") < top("Show in the menu"))
            select("window")
            verify(top(group("window").title) < top("Start from"), "the entries are next to the click")
        }

        function test_pictureHasEveryGroupInOrder() {
            const shown = ids().filter(id => id !== "own") // has no entries yet
            compare(shown.map(id => block(id)?.groupId), shown)
            for (let i = 1; i < shown.length; ++i) verify(block(shown[i]).y >= block(shown[i - 1]).y + block(shown[i - 1]).height, shown[i])
        }

        function test_dragMovesAGroupInOneStep() {
            const from = centre(block("krema"))
            drag(from, Qt.point(from.x + 10, centre(block("sound")).y), false)
            compare(changes.count, 0, "nothing is written before the release")
            verify(stage.held !== null)
            mouseRelease(root, from.x + 10, centre(block("sound")).y)
            compare(changes.count, 1)
            compare(ids().indexOf("krema"), ids().indexOf("sound") - 1)
        }

        function test_dragOutRemovesAndTheCardBringsBack() {
            const before = ids()
            const from = centre(block("sound"))
            drag(from, Qt.point(from.x + 260, from.y - 10))
            compare(changes.count, 1)
            verify(!group("sound").enabled)
            tryVerify(() => !block("sound"))
            const soundCard = card("Sound")
            verify(!soundCard.checked, "the card stays, switched off")
            soundCard.activate()
            compare(ids(), before)
            compare(changes.count, 2)
        }

        function test_escapeEndsADrag() {
            const from = centre(block("krema"))
            drag(from, Qt.point(from.x + 260, from.y - 150), false)
            verify(stage.dragOutside)
            keyClick(Qt.Key_Escape)
            compare(stage.held, null)
            mouseRelease(root, from.x + 260, from.y - 150)
            compare(changes.count, 0)
        }

        function test_keyboard() {
            select("sound")
            keyClick(Qt.Key_Down)
            compare(stage.selected, "window", "the selection goes along")
            keyClick(Qt.Key_Up, Qt.AltModifier)
            compare(changes.count, 1)
            compare(ids().indexOf("window"), ids().indexOf("sound") - 1)
            verify(block("window").activeFocus)
            keyClick(Qt.Key_Space)
            compare(stage.selected, "")
            keyClick(Qt.Key_Delete)
            verify(!group("window").enabled)
            compare(changes.count, 2)
        }

        // Scrolling the page makes the stage smaller. The menu, its rows, its
        // submenu and the icons under it are one thing, in every frame.
        function test_pictureMovesAsOne_data() {
            return [
                { tag: "nothing selected", id: "" }, { tag: "first", id: "windows" },
                { tag: "with the submenu", id: "more" }, { tag: "last", id: "close" }
            ]
        }
        function test_pictureMovesAsOne(data) {
            if (data.id) select(data.id)
            const rows = T.findAll(stage, o => o.wantedWidth !== undefined && o.row !== undefined && o.visible)
            const icons = T.findAll(stage, o => o.isExample !== undefined || o.subject !== undefined && o.visible)
            compare(icons.length, data.id ? 6 : 5) // with the note of the selected group
            Object.assign(frames, { stage: stage, menu: block("close").parent, parts: rows.concat(icons), seen: [] })
            frames.sample()
            frames.start()
            for (let i = 0; i < 14; ++i) { flick().contentY += 23; wait(20) }
            wait(300)
            frames.stop()
            const first = frames.seen[0]
            verify(frames.seen[frames.seen.length - 1].height < first.height, "the stage got smaller")
            for (const [n, frame] of frames.seen.entries()) {
                for (const [i, p] of frame.parts.entries()) {
                    fuzzyCompare(p.x, first.parts[i].x, 0.01, "x of part " + i + " in frame " + n)
                    fuzzyCompare(p.y, first.parts[i].y, 0.01, "y of part " + i + " in frame " + n)
                }
            }
        }

        function test_smallStageShowsTheGroupInQuestion_data() {
            return MenuLayout.groups.filter(group => group.id !== "own").map(group => ({ tag: group.id, title: group.title }))
        }
        function test_smallStageShowsTheGroupInQuestion(data) {
            select(data.tag)
            flick().contentY = 400
            tryVerify(() => shows(data.tag), 1000, "selected")
            stage.select("")
            wait(300)

            const target = card(data.title)
            flick().contentY += centre(target).y - 600
            wait(50)
            mouseMove(root, centre(target).x, centre(target).y)
            tryCompare(stage, "pointed", data.tag)
            tryVerify(() => shows(data.tag), 1000, "its card is hovered")
            wait(300)
            const y = stage._offset
            target.activate()
            wait(300)
            fuzzyCompare(stage._offset, y, stage._rowSize * 3, "stays there when it is switched off")
            target.activate()
            tryVerify(() => shows(data.tag), 1000, "switched on again")
        }

        function test_entryLeavesMoreInOneStep() {
            select("more")
            flick().contentY = 250
            wait(100)
            const from = row("maximize").mapToItem(root, 60, row("maximize").height / 2)
            // Over the list that is empty so far.
            drag(from, Qt.point(from.x, from.y - row("maximize").height * 4.2), false)
            compare(changes.count, 0)
            mouseRelease(root, from.x, from.y - row("maximize").height * 4.2)
            compare(changes.count, 1)
            compare(group("more").entries.find(entry => entry.id === "maximize").place, "menu")
            verify(MenuLayout.picture([], stage.app).some(row => row.entry === "maximize"))

            row("maximize").focusSwitch()
            keyClick(Qt.Key_Down, Qt.AltModifier)
            compare(group("more").entries.find(entry => entry.id === "maximize").place, "more", "past the end is the other list")
            compare(changes.count, 2)
        }

        function test_groupComesBackCompleteAfterItsLastEntry() {
            select("recent")
            for (const id of group("recent").entries.map(entry => entry.id)) {
                row(id).focusSwitch()
                keyClick(Qt.Key_Space)
            }
            verify(!group("recent").enabled)
            compare(changes.count, 2)
            tryCompare(stage, "selected", "")
            card("Recent Files").activate()
            compare(group("recent").entries.map(entry => entry.enabled), [true, true])
        }

        // Its other entries are for recently closed apps, which the app in the
        // picture is not.
        function test_groupWithoutAnEntryForThisAppCanBeSelected() {
            select("dock")
            row("pin").focusSwitch()
            keyClick(Qt.Key_Space)
            stage.select("")
            verify(group("dock").enabled)
            tryVerify(() => block("dock")?.height > 0)
            wait(300)
            select("dock")
            row("pin").focusSwitch()
            keyClick(Qt.Key_Space)
            verify(entry("pin").enabled)
        }

        function test_dragOfAGroupEnds_data() {
            return [{ tag: "focus lost", change: () => flick().forceActiveFocus(), changes: 0 },
                    { tag: "menu changed", change: () => MenuLayout.moveGroup("close", 0), changes: 1 }]
        }
        function test_dragOfAGroupEnds(data) {
            const from = centre(block("krema"))
            const to = Qt.point(from.x + 10, centre(block("sound")).y)
            drag(from, to, false)
            verify(stage.held !== null)
            data.change()
            const after = ids()
            tryVerify(() => stage.held === null)
            mouseMove(root, to.x, to.y - 20, -1, Qt.LeftButton)
            compare(stage.held, null, "the drag does not begin again")
            mouseRelease(root, to.x, to.y - 20)
            compare(changes.count, data.changes)
            compare(ids(), after)
        }

        function test_dragOfAnEntryEnds_data() {
            return [{ tag: "focus lost", change: () => flick().forceActiveFocus(), changes: 0 },
                    { tag: "menu changed", change: () => MenuLayout.moveEntry("activities", 0, ""), changes: 1 }]
        }
        function test_dragOfAnEntryEnds(data) {
            select("window")
            const item = row("new-window")
            const list = item.parent
            const from = item.mapToItem(root, 60, item.height / 2)
            const to = Qt.point(from.x, from.y + item.height * 2)
            drag(from, to, false)
            compare(list.held?.id, "new-window")
            data.change()
            const after = group("window").entries.map(entry => entry.id)
            tryVerify(() => list.held === null)
            mouseRelease(root, to.x, to.y)
            compare(changes.count, data.changes)
            compare(group("window").entries.map(entry => entry.id), after)
        }

        function test_mirrored() {
            page.LayoutMirroring.childrenInherit = true
            page.LayoutMirroring.enabled = true
            select("window")
            const item = row("new-window")
            const toggle = T.findFirst(item, o => o.toggled !== undefined && o.checked !== undefined && o.visible)
            verify(centre(toggle).x < centre(item).x)
            mouseClick(root, centre(toggle).x, centre(toggle).y)
            compare(changes.count, 1)
            verify(!entry("new-window").enabled)
            const from = item.mapToItem(root, item.width - 60, item.height / 2)
            drag(from, Qt.point(from.x, from.y + item.height * 2))
            compare(changes.count, 2)
            compare(group("window").entries.map(entry => entry.id).indexOf("new-window"), 2)
        }

        function test_entriesWithASubmenuHaveAnArrow() {
            const opens = T.findAll(stage, o => o._opensMenu === true && o.visible).map(o => o.row.entry || o.row.group)
            compare(opens, ["move-to-desktop", "activities", "more"])
        }

        function test_presetsLeaveOwnEntriesAlone_data() {
            return MenuLayout.presets.map(preset => ({ tag: preset.id, title: preset.title }))
        }
        function test_presetsLeaveOwnEntriesAlone(data) {
            const first = MenuLayout.addOwn({ name: "One", icon: "kate", command: "true" })
            const second = MenuLayout.addOwn({ name: "Two", icon: "kate", command: "true" })
            MenuLayout.setEnabled(second, false)
            MenuLayout.moveGroup("close", 0)
            changes.clear()
            card(data.title).activate()
            compare(changes.count, 1)
            verify(card(data.title).checked)
            compare(group("own").entries.map(entry => [entry.id, entry.enabled]), [[first, true], [second, false]])
            verify(block("own").height > 0, "still in the menu")
        }

        function test_ownEntryWithACommand() {
            card("Add an entry...").activate()
            const dialogField = name => T.findFirst(root.Window.contentItem, o => o.placeholderText !== undefined && o.Accessible.name === name && o.visible)
            tryVerify(() => button("Add") !== null)
            card("Run a command") // in the dialog, not on the page
            T.findFirst(root.Window.contentItem, o => o.text === "Run a command" && o.chosen !== undefined).activate()
            const command = dialogField("Command")
            command.text = "tool --name 'x"
            verify(!button("Add").enabled)
            dialogField("Name").text = "Tool"
            verify(!button("Add").enabled, "an open quote cannot be saved")
            command.text = "tool --pid "
            command.cursorPosition = command.text.length
            button("Process ID").clicked()
            compare(command.text, "tool --pid " + MenuLayout.processToken)
            button("Add").clicked()
            compare(changes.count, 1)
            const own = group("own").entries[0].own
            compare([own.name, own.command, own.launcher], ["Tool", "tool --pid {pid}", ""])
            tryVerify(() => block("own")?.height > 0)
        }
    }
}
