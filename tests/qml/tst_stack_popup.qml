// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The real StackPopup.qml on the production folder model: which view is shown,
// its size, keyboard, pointer and what it says when there is nothing to show.
import QtQuick
import QtQuick.Window
import QtTest
import com.bhyoo.krema 1.0
import "../../src/qml" as Krema
import "TestUtils.js" as T

Item {
    id: root
    width: 800
    height: 600

    Item {
        id: stage
        anchors.fill: parent
    }

    TestCase {
        id: tc
        name: "StackPopup"
        when: windowShown

        property var popup: null

        Component {
            id: popupComponent
            Krema.StackPopup { anchors.fill: parent }
        }

        function init() {
            KremaMocks.resetAll()
            mouseMove(stage, 1, 1) // where no popup opens
            popup = createTemporaryObject(popupComponent, stage)
            verify(popup)
            DockStack.popup = popup
        }

        function names(count) {
            return Array.from({ length: count }, (_, i) => "file " + String(i + 1).padStart(4, "0"))
        }
        function open(names, view) {
            DockStack.showFolder(names, view)
            tryCompare(popup, "reveal", 1)
            tryVerify(() => DockStack.popupRect.width === popup.preferredWidth
                && DockStack.popupRect.height === Math.min(600, popup.preferredHeight))
            popup.forceActiveFocus()
        }
        function entries() {
            return T.findAll(popup, o => o.picture !== undefined && o.row !== undefined && o.popup === popup && o.visible)
        }

        function test_view_data() {
            // view, files, edge -> fan?
            return [
                { tag: "automatic, few", view: 0, count: 4, edge: 1, fan: true },
                { tag: "automatic, few, top", view: 0, count: 4, edge: 0, fan: true },
                { tag: "automatic, many", view: 0, count: 40, edge: 1, fan: false },
                { tag: "fan, many", view: 1, count: 40, edge: 1, fan: true },
                { tag: "fan at the left", view: 1, count: 4, edge: 2, fan: false },
                { tag: "fan at the right", view: 1, count: 4, edge: 3, fan: false },
                { tag: "grid", view: 2, count: 4, edge: 1, fan: false },
                { tag: "list", view: 3, count: 4, edge: 1, fan: false },
            ]
        }
        function test_view(data) {
            DockView.edge = data.edge
            open(names(data.count), data.view)
            compare(popup.asFan, data.fan)
            compare(popup.asList, data.view === 3)
            verify(popup.preferredHeight <= 600, "fits on the screen: " + popup.preferredHeight)
            // Only the names and icons of a fan take input.
            verify(popup.inputRect.width <= popup.popupRect.width)
            if (!data.fan) compare(popup.inputRect, popup.popupRect)
        }

        function test_everyColumnOfTheGridFits() {
            for (const count of [2, 7, 12, 60]) {
                open(names(count), 2)
                const view = findChild(popup, "stackGrid")
                tryVerify(() => view.count === count)
                const columns = Math.floor(view.width / view.cellWidth)
                const grid = view.contentHeight / view.cellHeight
                compare(grid, Math.ceil(count / columns))
                DockStack.close()
                tryCompare(popup, "reveal", 0)
            }
        }

        function test_aLargeFolderCreatesOnlyWhatIsSeen() {
            open(names(2000), 2)
            const view = findChild(popup, "stackGrid")
            tryCompare(view, "count", 2000)
            tryVerify(() => entries().length > 5)
            verify(entries().length < 100, entries().length + " delegates")
        }

        // The files can be known before the popup has its place and size.
        function test_filesBeforeThePlaceCreateNoMore() {
            DockStack.room = Qt.size(0, 0)
            const view = findChild(popup, "stackGrid")
            let most = 0
            const count = () => most = Math.max(most, view.height)
            view.heightChanged.connect(count)
            DockStack.showFolder(names(3000), 2)
            tryVerify(() => view.count === 3000)
            wait(100)
            DockStack.room = Qt.size(800, 600)
            tryVerify(() => view.width > 100 && entries().length > 5)
            verify(most <= 600, "a view of " + most + " px creates all entries")
        }

        // A name over the row of another file would open the wrong one.
        function test_everyEntryShowsItsOwnRow() {
            for (const names of [["d", "e", "f/", "g"], ["a", "b", "c", "d", "e/", "f"], ["back"]]) {
                open(names, 2)
                tryVerify(() => entries().length === names.length)
                const view = findChild(popup, "stackGrid")
                const columns = Math.floor(view.width / view.cellWidth)
                for (const entry of entries()) {
                    const cell = entry.parent
                    compare(cell.x, entry.row % columns * view.cellWidth)
                    compare(cell.y, Math.floor(entry.row / columns) * view.cellHeight)
                    compare(cell.display, popup.contents.entry(entry.row).display)
                    compare(cell.isDir, popup.contents.entry(entry.row).isDir)
                }
                DockStack.close()
                tryCompare(popup, "reveal", 0)
            }
        }

        function test_keyboard() {
            open(names(20), 2)
            compare(popup.current, -1)
            keyClick(Qt.Key_Right)
            compare(popup.current, 0)
            keyClick(Qt.Key_Right)
            compare(popup.current, 1)
            keyClick(Qt.Key_End)
            compare(popup.current, 19)
            keyClick(Qt.Key_Home)
            keyClick(Qt.Key_Return)
            compare(DockStack.callsTo("activate").pop().args[0], popup.contents.token(0))
            keyClick(Qt.Key_Escape)
            verify(!DockStack.open)
        }

        function test_fanKeysFollowItsDirection_data() {
            return [{ tag: "bottom", edge: 1, away: Qt.Key_Up }, { tag: "top", edge: 0, away: Qt.Key_Down }]
        }
        function test_fanKeysFollowItsDirection(data) {
            DockView.edge = data.edge
            open(names(3), 1)
            for (const row of [0, 1, 2, 3, 3]) {
                keyClick(data.away)
                compare(popup.current, row)
            }
            // Its last place leads to the file manager.
            keyClick(Qt.Key_Return)
            compare(DockStack.callsTo("openInFileManager").length, 1)
        }

        // A file that arrives gets the row of the way to the file manager.
        function test_fileManagerStaysSelected() {
            open(["b", "c"], 1)
            keyClick(Qt.Key_End)
            verify(popup.managerSelected)
            DockStack.contents.addFile("d")
            tryVerify(() => popup.contents.count === 3)
            verify(popup.managerSelected)
            compare(popup.current, 3)
            keyClick(Qt.Key_Return)
            compare(DockStack.callsTo("openInFileManager").length, 1)
            compare(DockStack.callsTo("activate").length, 0)
            // And a file that is moved to that row is still a file.
            keyClick(Qt.Key_Down)
            const token = popup.contents.token(2)
            DockStack.contents.addFile("a")
            tryVerify(() => popup.contents.count === 4)
            verify(!popup.managerSelected)
            keyClick(Qt.Key_Return)
            compare(DockStack.callsTo("activate").pop().args[0], token)
        }

        function test_typingSelectsByName() {
            open(["alpha", "beta", "bravo", "charlie"], 3)
            keyClick("b")
            compare(popup.current, 1)
            keyClick("b")
            compare(popup.current, 2)
            popup._typed = ""
            keyClick("c")
            compare(popup.current, 3)
        }

        function test_subfolderAndBack() {
            open(["inner/", "file"], 1)
            verify(popup.asFan)
            keyClick(Qt.Key_Up)
            keyClick(Qt.Key_Return)
            tryCompare(popup.contents, "depth", 1)
            tryVerify(() => !popup.contents.loading)
            verify(!popup.asFan, "a subfolder is shown in a panel with a way back")
            keyClick(Qt.Key_Backspace)
            tryCompare(popup.contents, "depth", 0)
            tryVerify(() => popup.current === 0 && popup.asFan)
        }

        function test_nothingToShow() {
            open([], 1)
            const message = () => T.findFirst(popup, o => o.explanation !== undefined && o.text !== undefined && o.visible)
            verify(!popup.asFan)
            tryVerify(() => message()?.text === "This folder is empty")
            DockStack.contents.openMissing()
            tryVerify(() => popup.contents.problem.length > 0 && message()?.text === popup.contents.problem)
        }

        // A download can arrive between press and release, or before the drag
        // starts: never another file than the one that was pressed.
        function test_thePressedFileIsMeant_data() {
            return [{ tag: "fan", view: 1 }, { tag: "grid", view: 2 }, { tag: "list", view: 3 }]
        }
        function test_thePressedFileIsMeant(data) {
            for (const drag of [false, true]) {
                DockStack.calls = []
                open(names(12), data.view) // more than a fan shows: its places stay
                tryVerify(() => entries().some(e => e.row === 0))
                const entry = entries().find(e => e.row === 0)
                const token = popup.contents.token(0)
                const at = entry.picture.mapToItem(stage, 10, 10)
                mousePress(stage, at.x, at.y)
                DockStack.contents.addFile("a")
                tryVerify(() => popup.contents.count === 13)
                compare(popup.contents.rowOf(token), 1)
                if (drag) {
                    for (let i = 1; i < 6; ++i) mouseMove(stage, at.x + i * 8, at.y)
                    tryVerify(() => DockStack.callsTo("dragOut").length === 1)
                }
                mouseRelease(stage, at.x + (drag ? 40 : 0), at.y)
                for (const call of DockStack.calls.filter(c => c.name === "dragOut" || c.name === "activate"))
                    compare(call.args[0], token)
                if (data.view === 1 && !drag) compare(DockStack.callsTo("activate").length, 1)
                DockStack.close()
                DockStack.hidden()
                tryCompare(popup, "reveal", 0)
            }
        }

        function test_selectionStaysWithItsFile() {
            open(["b", "c"], 2)
            keyClick(Qt.Key_Right)
            compare(popup.current, 0)
            DockStack.contents.addFile("a")
            tryVerify(() => popup.contents.count === 3)
            compare(popup.current, 1)
            keyClick(Qt.Key_Return)
            compare(DockStack.callsTo("activate").pop().args[0], popup.contents.token(1))
        }

        function test_openedAgainRightAfterADrag() {
            open(["a"], 2)
            tryVerify(() => entries().length === 1)
            popup.dragOut(popup.contents.token(0), entries()[0].picture, Qt.point(5, 5))
            tryVerify(() => !popup.shown)
            DockStack.close() // and no hidden(): it is opened before that
            open(["b"], 2)
            verify(popup.shown)
        }

        function test_clickDragAndHover() {
            open(names(4), 2)
            tryVerify(() => entries().length === 4)
            const second = entries().find(e => e.row === 1)
            const p = second.mapToItem(stage, second.width / 2, second.height / 2)
            mouseMove(stage, p.x - 5, p.y)
            mouseMove(stage, p.x, p.y)
            compare(popup.current, 1)
            mouseClick(stage, p.x, p.y)
            compare(DockStack.callsTo("activate").pop().args[0], popup.contents.token(1))
            DockStack.calls = []
            const icon = second.picture.mapToItem(stage, 10, 10)
            mousePress(stage, icon.x, icon.y)
            for (let i = 1; i < 6; ++i) mouseMove(stage, icon.x + i * 8, icon.y)
            tryVerify(() => DockStack.callsTo("dragOut").length === 1)
            compare(DockStack.callsTo("dragOut")[0].args[0], popup.contents.token(1))
            mouseRelease(stage, icon.x + 60, icon.y)
            compare(DockStack.callsTo("activate").length, 0, "a drag is no click")
        }
    }
}
