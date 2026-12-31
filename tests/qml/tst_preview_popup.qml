// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The real PreviewPopup.qml + PreviewThumbnail.qml: thumbnail model built
// from the task tree, incremental updates, activation/close, geometry.
// PipeWire/ScreencastingRequest are inert mocks (no live frames).
import QtQuick
import QtQuick.Window
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "../../src/qml" as Krema
import "TestUtils.js" as T

// TestCase is an invisible Item: visual fixtures live under `stage`, a visible
// sibling, so effective visibility, layout and pointer delivery are real.
Item {
    id: root
    width: 900
    height: 400

    Item {
        id: stage
        anchors.fill: parent
    }

    TestCase {
        id: tc
        name: "PreviewPopup"
        when: windowShown

        Component {
            id: popupComponent
            Krema.PreviewPopup {}
        }

        function init() {
            KremaMocks.resetAll()
            // Row 0: single-window app. Row 1: grouped app with three windows.
            DockModel.tasksModel.addTask({ display: "Kate", IsWindow: true, IsActive: true, WinIdList: ["kate-1"] })
            DockModel.tasksModel.addTask({ display: "Konsole", IsWindow: true, WinIdList: ["k-1", "k-2", "k-3"] })
            DockModel.tasksModel.addChildTask(1, { display: "Konsole 1", IsActive: true, WinIdList: ["k-1"] })
            DockModel.tasksModel.addChildTask(1, { display: "Konsole 2", WinIdList: ["k-2"] })
            DockModel.tasksModel.addChildTask(1, { display: "Konsole 3", IsMinimized: true, WinIdList: ["k-3"] })
            // Row 2: launcher without windows.
            DockModel.tasksModel.addTask({ display: "Okular", IsWindow: false })
        }


        function cleanup() { mouseMove(stage, -1, -1) }

        function makePopup() {
            let popup = createTemporaryObject(popupComponent, stage)
            verify(popup)
            return popup
        }

        function show(index, name) {
            PreviewController.appName = name
            PreviewController.parentIndex = index
            PreviewController.visible = true
        }

        // Thumbnail delegates in model order.
        function thumbs(popup) {
            return T.findAll(popup, o => o.retryScreencast !== undefined && o.childIndex !== undefined)
                    .sort((a, b) => a.childIndex - b.childIndex)
        }

        // Waits for `n` thumbnails, each after the one before in reading order.
        function waitThumbs(popup, n) {
            tryVerify(() => {
                let ts = thumbs(popup)
                if (ts.length !== n) return false
                for (let i = 1; i < ts.length; i++)
                    if (ts[i].y < ts[i - 1].y || (ts[i].y === ts[i - 1].y && ts[i].x <= ts[i - 1].x)) return false
                return true
            }, T.hangLimit, "expected " + n + " laid-out thumbnails, have " + thumbs(popup).length)
            // A single delegate has no sibling x-order check to wait for layout.
            verify(waitForPolish(stage.Window.window))
            // The popup slides out of the dock.
            tryVerify(() => popup.presence === 1)
            return thumbs(popup)
        }

        function container(popup) {
            return T.directChildren(popup, c => c.radius !== undefined)[0]
        }

        function test_hiddenUntilControllerShows() {
            let popup = makePopup()
            verify(!container(popup).visible)
            compare(thumbs(popup).length, 0)
            show(1, "Konsole")
            tryVerify(() => container(popup).visible)
            PreviewController.visible = false
            tryVerify(() => !container(popup).visible)
        }

        function test_singleWindowUsesParentRow() {
            let popup = makePopup()
            show(0, "Kate")
            waitThumbs(popup, 1)
            let t = thumbs(popup)[0]
            compare(t.title, "Kate")
            compare(t.isActive, true)
            compare(t.childIndex, -1)
            compare(t.winId, "kate-1")
            compare(t.parentIndex, 0)
        }

        function test_groupedWindowsOneThumbnailEach() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            let ts = thumbs(popup)
            compare(ts.map(t => t.title), ["Konsole 1", "Konsole 2", "Konsole 3"])
            compare(ts.map(t => t.childIndex), [0, 1, 2])
            compare(ts.map(t => t.winId), ["k-1", "k-2", "k-3"])
            compare(ts.map(t => t.isActive), [true, false, false])
            compare(ts.map(t => t.isMinimized), [false, false, true])
        }

        // A web page chooses the title of its window.
        function test_markupIsShownAsText() {
            const title = "<img src='http://example.org/x.png'>\n<b>Bold</b>"
            DockModel.tasksModel.setTaskData(0, "display", title)
            const popup = makePopup()
            show(0, title)
            waitThumbs(popup, 1)
            const labels = T.findAll(popup, o => o.text === title && o.textFormat !== undefined)
            compare(labels.length, 1)
            for (const label of labels) {
                compare(label.textFormat, Text.PlainText)
                compare(label.lineCount, 1)
            }
        }

        function streams(popup) {
            return T.findAll(popup, o => o.allowDmaBuf !== undefined)
        }

        function capturing(popup) {
            return thumbs(popup).filter(t => t.capturedId.length > 0).map(t => t.childIndex)
        }

        function openMany(count) {
            const ids = []
            const row = DockModel.tasksModel.addTask({ display: "Many", IsWindow: true })
            for (let i = 0; i < count; ++i) {
                ids.push("m-" + i)
                DockModel.tasksModel.addChildTask(row, { display: "Window " + i, IsMinimized: true, WinIdList: ["m-" + i] })
            }
            DockModel.tasksModel.setTaskData(row, "WinIdList", ids)
            const popup = makePopup()
            show(row, "Many")
            waitThumbs(popup, count)
            return popup
        }

        function test_streamsAreCappedAndEveryVisibleWindowGetsAFrame() {
            DockSettings.previewThumbnailSize = 120 // six fit the stage
            const popup = openMany(6)
            const shown = new Set()
            for (let i = 0; i < 60 && shown.size < 6; ++i) {
                const now = capturing(popup)
                verify(now.length <= 4, "streams: " + now)
                for (const child of now) {
                    shown.add(child)
                    streams(popup)[child].setReady(true)
                }
                wait(20)
            }
            compare(shown.size, 6)
            compare(capturing(popup).length, 4)

            // The window under the pointer is live.
            const target = thumbs(popup)[4]
            mouseMove(target, target.width / 2, target.height / 2)
            tryVerify(() => capturing(popup).includes(4))
            verify(capturing(popup).length <= 4)
            mouseMove(stage, 1, 1)
        }

        function test_streamsNeverOverlapWhileHandedOn() {
            DockSettings.previewThumbnailSize = 120
            const popup = openMany(6)
            const all = thumbs(popup)
            let most = 0
            for (const t of all) {
                t.keepsFrame = true // hold the stream until the frame is copied
                t.capturingChanged.connect(() => { most = Math.max(most, all.filter(o => o.capturing).length) })
            }
            const shown = new Set()
            tryVerify(() => {
                for (const child of capturing(popup)) {
                    shown.add(child)
                    streams(popup)[child].setReady(true)
                }
                return shown.size === 6
            })
            compare(most, 4)
        }

        // A closed popup captures nothing and keeps no image.
        function test_closingFreesEveryImage() {
            DockSettings.previewThumbnailSize = 120
            const popup = openMany(6)
            const all = thumbs(popup)
            all.forEach(t => { t.keepsFrame = true })
            const stills = () => T.findAll(popup, o => o.sourceItem !== undefined && o.scheduleUpdate !== undefined).length
            const shown = new Set()
            tryVerify(() => {
                for (const child of capturing(popup)) {
                    shown.add(child)
                    streams(popup)[child].setReady(true)
                }
                return shown.size === 6 && stills() > 0
            })
            PreviewController.visible = false
            tryVerify(() => stills() === 0)
            wait(1200) // longer than a window may hold a stream in vain
            compare(stills(), 0)
            verify(all.every(t => !t.live && !t.capturing && !t.visited))
        }

        // The image of a window goes with the window.
        function test_closedWindowFreesItsImage() {
            const popup = makePopup()
            show(0, "Kate")
            const thumb = waitThumbs(popup, 1)[0]
            thumb.keepsFrame = true
            tryVerify(() => thumb.capturing)
            streams(popup)[0].setReady(true)
            thumb.live = false
            const still = () => T.findFirst(popup, o => o.sourceItem !== undefined && o.scheduleUpdate !== undefined)
            tryVerify(() => still() !== null)
            DockModel.tasksModel.setTaskData(0, "WinIdList", ["kate-2"])
            tryVerify(() => still() === null)
        }

        // Many windows are a list of titles, which captures nothing.
        function test_manyWindowsAreAList() {
            PreviewController.maxContentDepth = 200
            const popup = openMany(12)
            verify(PreviewController.listed)
            const lines = thumbs(popup)
            compare(new Set(lines.map(t => t.x)).size, 1)
            wait(100)
            compare(capturing(popup).length, 0)
            verify(container(popup).height <= 200, "height " + container(popup).height)

            // The keyboard brings the last window into view.
            PreviewController.previewKeyboardActive = true
            PreviewController.focusedThumbnailIndex = 11
            const box = container(popup)
            const bottom = lines[11].mapToItem(box, 0, lines[11].height).y
            verify(bottom <= box.height, "last line ends at " + bottom + " of " + box.height)
        }

        function test_closeButtonBesideScrollBar() {
            PreviewController.maxContentDepth = 200
            const popup = openMany(20)
            const bar = T.findFirst(popup, o => o.visualSize !== undefined && o.orientation === Qt.Vertical)
            verify(bar && bar.visible)
            const line = thumbs(popup)[1]
            const close = T.findFirst(line, o => o.icon !== undefined && o.icon.name === "window-close")
            verify(close)
            const left = close.mapToItem(bar, 0, 0).x
            verify(left + close.width <= 0 || left >= bar.width, "scroll bar overlaps the close button")
            mouseMove(line, line.width / 2, line.height / 2)
            tryVerify(() => close.enabled)
            const spot = line.mapToItem(popup, line.closeSpot())
            mouseMove(popup, spot.x, spot.y)
            mouseClick(popup, spot.x, spot.y)
            compare(DockModel.tasksModel.closeRequests, 1)
            compare(DockModel.tasksModel.lastRequestChild, 1)
            compare(DockModel.tasksModel.activateRequests, 0)
        }

        // Both looks at once: the choice applies to an open popup.
        function test_floatingWindowsHaveNoPanel() {
            const popup = makePopup()
            show(1, "Konsole")
            const cards = waitThumbs(popup, 3)
            const card = cards[0]
            tryVerify(() => PreviewController.panelRect.width > 0)
            verify(card.height > card.thumbnailHeight + 20, "no line with the title")
            DockSettings.previewStyle = 1
            compare(card.height, card.thumbnailHeight)
            compare(PreviewController.panelRect.width, 0)
            verify(thumbs(popup)[0] === card, "delegate and its stream were recreated")
            compare(PreviewController.contentHeight, card.height)
        }

        function test_rowShiftKeepsTheSameThumbnails() {
            // The controller finds its task at row 0 after the removal.
            const popup = makePopup()
            show(1, "Konsole")
            const before = waitThumbs(popup, 3)[0]
            PreviewController.followedIndex = 0
            // A task in front of the previewed one quits; the controller follows its task.
            DockModel.tasksModel.removeTask(0)
            const after = waitThumbs(popup, 3)
            verify(after[0] === before, "delegate and its stream were recreated")
            compare(after.map(t => t.winId), ["k-1", "k-2", "k-3"])
        }

        function test_rawIconStandsInUntilTheFirstFrame() {
            DockModel.tasksModel.setTaskData(0, "IconName", "raw:0123")
            let popup = makePopup()
            show(0, "Kate")
            let thumb = waitThumbs(popup, 1)[0]
            // The mocked stream never gets ready.
            let image = T.findFirst(thumb, o => o.status !== undefined && String(o.source).startsWith("image://icon/raw:0123"))
            verify(image, "raw artwork missing")
            verify(image.visible)
        }

        function test_launcherWithoutWindowsHasNoThumbnails() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            show(2, "Okular")
            tryVerify(() => thumbs(popup).length === 0)
        }

        // The windows that stay keep their live pictures, also while the
        // group's own list of windows still names the closed one.
        function test_closedWindowTakesOnlyItsOwnThumbnail() {
            const popup = makePopup()
            show(1, "Konsole")
            const before = waitThumbs(popup, 3)
            const widths = []
            PreviewController.contentWidthChanged.connect(() => widths.push(PreviewController.contentWidth))
            DockModel.tasksModel.removeChildTask(1, 0)
            const after = waitThumbs(popup, 2)
            verify(after[0] === before[1] && after[1] === before[2], "delegates and their streams were recreated")
            compare(after.map(t => t.winId), ["k-2", "k-3"])
            compare(after.map(t => t.childIndex), [0, 1])
            compare(widths.length, 1, "the popup went through " + widths)
            DockModel.tasksModel.setTaskData(1, "WinIdList", ["k-2", "k-3"])
            compare(waitThumbs(popup, 2), after)
        }

        // The card of a closed window stays where it was until it has left, and
        // takes no clicks meanwhile.
        function test_closedWindowLeavesInItsPlace_data() {
            return [{ tag: "make room", motion: 0 }, { tag: "fade", motion: 1 }, { tag: "none", motion: 2 }]
        }

        function test_closedWindowLeavesInItsPlace(data) {
            DockSettings.previewWindowMotion = data.motion
            DockSettings.previewMotionSpeed = 5
            const popup = makePopup()
            show(1, "Konsole")
            const before = waitThumbs(popup, 3)
            const closing = before[0]
            const place = closing.mapToItem(popup, 0, 0).x
            DockModel.tasksModel.removeChildTask(1, 0)
            compare(PreviewController.contentWidth < 3 * 240, true)
            if (data.motion === 2) {
                compare(thumbs(popup).length, 2)
                return
            }
            verify(closing.leaving)
            verify(!closing.enabled)
            tryVerify(() => closing.share < 0.9)
            // Scaled around its middle.
            const moved = closing.mapToItem(popup, closing.width / 2, 0).x - closing.width / 2 - place
            verify(Math.abs(moved) < 2, "moved by " + moved)
            compare(thumbs(popup).filter(t => !t.leaving).map(t => t.winId), ["k-2", "k-3"])
            DockSettings.previewMotionSpeed = 100
            tryVerify(() => thumbs(popup).length === 2)
        }

        // Only a new window in an open popup arrives; the first ones are there.
        function test_newWindowArrives() {
            DockSettings.previewMotionSpeed = 5
            const popup = makePopup()
            show(1, "Konsole")
            tryVerify(() => thumbs(popup).length === 3)
            verify(thumbs(popup).every(t => t.share === 1))
            tryVerify(() => popup.presence > 0.2)
            DockModel.tasksModel.addChildTask(1, { display: "Konsole 4", WinIdList: ["k-4"] })
            DockModel.tasksModel.setTaskData(1, "WinIdList", ["k-1", "k-2", "k-3", "k-4"])
            tryVerify(() => thumbs(popup).length === 4)
            const shares = thumbs(popup).map(t => t.share)
            compare(shares.slice(0, 3), [1, 1, 1])
            verify(shares[3] < 1)
            DockSettings.previewMotionSpeed = 100
        }

        function test_keyboardMeansTheWindowItMarks() {
            // KWin has not told the first window's id yet.
            const row = DockModel.tasksModel.addTask({ display: "App", IsWindow: true, WinIdList: ["b", "c"] })
            DockModel.tasksModel.addChildTask(row, { display: "a" })
            DockModel.tasksModel.addChildTask(row, { display: "b", WinIdList: ["b"] })
            DockModel.tasksModel.addChildTask(row, { display: "c", WinIdList: ["c"] })
            const popup = makePopup()
            show(row, "App")
            waitThumbs(popup, 2)
            const marked = () => thumbs(popup).filter(t => t.isKeyboardFocused).map(t => t.title)
            PreviewController.startPreviewKeyboardNav()
            compare(marked(), ["b"])
            PreviewController.focusedThumbnailIndex = 1
            compare(marked(), ["c"])
            PreviewController.thumbnailChosen(1)
            compare(popup.chosen, "c")
        }

        function test_windowsLeaveTogether() {
            const popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            DockModel.tasksModel.removeChildTask(1, 0)
            DockModel.tasksModel.removeChildTask(1, 0)
            tryVerify(() => T.findAll(popup, o => o.retryScreencast !== undefined).length === 1)
        }

        // Changed while the popup exists, as with the slider in the settings.
        function test_speedChangesTheMotion() {
            const popup = makePopup()
            const opening = speed => {
                DockSettings.previewMotionSpeed = speed
                const start = Date.now()
                show(1, "Konsole")
                tryVerify(() => popup.presence === 1)
                const took = Date.now() - start
                PreviewController.visible = false
                PreviewController.parentIndex = -1
                tryVerify(() => popup.presence === 0)
                return took
            }
            const unit = Kirigami.Units.shortDuration / 100
            verify(unit > 0)
            verify(opening(25) >= 0.9 * 640 * unit) // four times 160 ms
            const slow = popup.pace
            opening(200)
            fuzzyCompare(slow / popup.pace, 8, 0.001)
        }

        function test_withoutMotionEverythingIsThereAtOnce() {
            DockSettings.previewOpenMotion = 3
            DockSettings.previewSwitchMotion = 2
            const popup = makePopup()
            show(1, "Konsole")
            compare(popup.presence, 1)
            const wide = container(popup).width
            verify(wide > 0)
            show(0, "Kate")
            compare(container(popup).width, PreviewController.contentWidth)
            verify(container(popup).width < wide)
            PreviewController.visible = false
            compare(popup.presence, 0)
        }

        function test_chosenWindowComesForward() {
            DockSettings.previewMotionSpeed = 5
            DockSettings.previewOpenMotion = 3
            const popup = makePopup()
            show(1, "Konsole")
            const cards = waitThumbs(popup, 3)
            mouseClick(cards[1], 20, cards[1].height - 20)
            tryVerify(() => popup.presence < 0.9)
            verify(cards[1].scale > 1)
            verify(cards[1].opacity > cards[0].opacity)
            compare(cards[0].scale, 1)
            // The next popup opens as always.
            show(0, "Kate")
            compare(popup.chosen, "")
            compare(popup.presence, 1)
        }

        // Whichever window goes, a click at the same spot closes the next one
        // or, where the dock is in the way of a wider one, does nothing.
        function test_nextCloseButtonComesToThePointer_data() {
            const rows = []
            for (const look of [0, 1])
                for (const edge of [0, 1, 2, 3])
                    for (const place of [0, 1, 2])
                        rows.push({ tag: `look ${look} edge ${edge} window ${place}`, look: look, edge: edge, place: place })
            return rows
        }
        function test_nextCloseButtonComesToThePointer(data) {
            DockSettings.previewStyle = data.look
            DockSettings.previewWindowMotion = 2
            DockView.edge = data.edge
            const sizes = [Qt.rect(0, 0, 1600, 900), Qt.rect(0, 0, 500, 900), Qt.rect(0, 0, 900, 900)]
            const row = DockModel.tasksModel.addTask({ display: "App", IsWindow: true, WinIdList: ["a-0", "a-1", "a-2"] })
            sizes.forEach((size, i) => DockModel.tasksModel.addChildTask(row, { display: "App", WinIdList: ["a-" + i], Geometry: size }))
            const popup = makePopup()
            if (DockView.isVertical) PreviewController.contentY = 60
            else PreviewController.contentX = 60
            show(row, "App")
            const closing = waitThumbs(popup, 3)[data.place]
            const spot = closing.mapToItem(popup, closing.closeSpot())
            mouseMove(popup, spot.x, spot.y)
            tryCompare(PreviewController, "previewHovered", true)
            mouseClick(popup, spot.x, spot.y)
            compare(DockModel.tasksModel.closeRequests, 1)
            DockModel.tasksModel.removeChildTask(row, data.place)
            const next = waitThumbs(popup, 2)[Math.min(data.place, 1)]
            const now = next.mapToItem(popup, next.closeSpot())
            fuzzyCompare(now.y, spot.y, 1)
            const blocked = data.edge === 2 ? now.x > spot.x + 1 : data.edge === 3 && now.x < spot.x - 1
            if (blocked) compare(PreviewController.lift, 0)
            else fuzzyCompare(now.x, spot.x, 1)
            tryCompare(next, "wanted", true)
            failOnWarning(/Binding loop/)
            mouseClick(popup, spot.x, spot.y)
            if (!blocked) compare(DockModel.tasksModel.closeRequests, 2)
            compare(DockModel.tasksModel.activateRequests, 0)
            // It is a click like any other once the pointer has moved.
            mouseMove(popup, now.x - 60, now.y + 60)
            mouseClick(popup, now.x - 60, now.y + 60)
            compare(DockModel.tasksModel.activateRequests, 1)
        }

        function test_incrementalUpdatePreservesDelegates() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            let first = thumbs(popup)[0]
            DockModel.tasksModel.addChildTask(1, { display: "Konsole 4", WinIdList: ["k-4"] })
            DockModel.tasksModel.setTaskData(1, "WinIdList", ["k-1", "k-2", "k-3", "k-4"])
            waitThumbs(popup, 4)
            // Existing delegates (and their PipeWire streams) survive the update.
            verify(thumbs(popup)[0] === first, "first thumbnail delegate was recreated")
            compare(thumbs(popup)[3].title, "Konsole 4")
        }

        function test_switchingAppRebuildsThumbnails() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            show(0, "Kate")
            waitThumbs(popup, 1)
            compare(thumbs(popup)[0].title, "Kate")
        }

        function test_removedParentHidesPreview() {
            let popup = makePopup()
            show(2, "Okular")
            DockModel.tasksModel.removeTask(2)
            tryVerify(() => PreviewController.callsTo("hidePreview").length === 1)
        }

        function test_clickThumbnailActivatesThatWindow_data() {
            return [
                { tag: "grouped-child", parent: 1, thumb: 1, count: 3, row: 1, child: 1 },
                { tag: "single-window", parent: 0, thumb: 0, count: 1, row: 0, child: -1 },
            ]
        }

        function test_clickThumbnailActivatesThatWindow(data) {
            let popup = makePopup()
            show(data.parent, "App")
            waitThumbs(popup, data.count)
            let t = thumbs(popup)[data.thumb]
            // Lower-left area of the thumbnail (away from the close button).
            mouseClick(t, t.width * 0.25, t.thumbnailHeight * 0.75)
            tryCompare(DockModel.tasksModel, "activateRequests", 1)
            compare(DockModel.tasksModel.lastRequestRow, data.row)
            compare(DockModel.tasksModel.lastRequestChild, data.child)
            compare(PreviewController.callsTo("hidePreview").length, 1)
            compare(DockModel.tasksModel.closeRequests, 0)
        }

        function test_closeButtonClosesThatWindow() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            let t = thumbs(popup)[2]
            let close = T.findFirst(t, o => o.icon !== undefined && o.icon.name === "window-close")
            verify(close, "close button not found")
            // Hidden, it is not there for a tap.
            verify(!close.enabled)
            mouseMove(t, t.width / 2, t.height / 2)
            tryVerify(() => close.enabled)
            mouseClick(close)
            tryCompare(DockModel.tasksModel, "closeRequests", 1)
            compare(DockModel.tasksModel.lastRequestRow, 1)
            compare(DockModel.tasksModel.lastRequestChild, 2)
            compare(DockModel.tasksModel.activateRequests, 0)
        }

        function test_thumbnailSizeFollowsSetting() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            let t = thumbs(popup)[0]
            compare(t.thumbnailWidth, 240)
            compare(t.thumbnailHeight, 150)
            let before = container(popup).width
            DockSettings.previewThumbnailSize = 300
            compare(t.thumbnailWidth, 300)
            compare(t.thumbnailHeight, 187)
            tryVerify(() => container(popup).width > before)
            // The popup reports its size for the input region.
            tryVerify(() => PreviewController.contentWidth === container(popup).width)
            tryVerify(() => PreviewController.contentHeight === container(popup).height)
        }

        function test_keyboardFocusRingFollowsController() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            PreviewController.focusedThumbnailIndex = 1
            PreviewController.previewKeyboardActive = true
            compare(thumbs(popup).map(t => t.isKeyboardFocused), [false, true, false])
            PreviewController.previewKeyboardActive = false
            compare(thumbs(popup).map(t => t.isKeyboardFocused), [false, false, false])
        }

        function test_popupPlacementPerEdge_data() {
            return [
                { tag: "top", edge: 0 },
                { tag: "bottom", edge: 1 },
                { tag: "left", edge: 2 },
                { tag: "right", edge: 3 },
            ]
        }

        function test_popupPlacementPerEdge(data) {
            DockView.edge = data.edge
            PreviewController.contentX = 123
            PreviewController.contentY = 45
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            let c = container(popup)
            switch (data.edge) {
            // Beside the dock there is room for the shadow.
            case 0: compare(c.y, 20); compare(c.x, 123); break
            case 1: tryVerify(() => c.y === popup.height - 20 - c.height); compare(c.x, 123); break
            case 2: compare(c.x, 20); compare(c.y, 45); break
            case 3: tryVerify(() => c.x === popup.width - 20 - c.width); compare(c.y, 45); break
            }
        }

        function test_hoverKeepsPreviewAndCancelsKeyboardNav() {
            let popup = makePopup()
            show(1, "Konsole")
            waitThumbs(popup, 3)
            PreviewController.previewKeyboardActive = true
            let c = container(popup)
            mouseMove(popup, c.x + c.width / 2, c.y + c.height / 2)
            tryCompare(PreviewController, "previewHovered", true)
            tryCompare(PreviewController, "previewKeyboardActive", false)
            mouseMove(stage, -1, -1)
        }

        // Whatever room a strongly zoomed dock leaves, the popup fits into it.
        function test_popupFitsTheRoomBesideTheDock_data() {
            return [
                { tag: "bottom, plenty", edge: 1, length: 1008, depth: 500, index: 1, windows: 3, full: true },
                { tag: "bottom, single", edge: 1, length: 1008, depth: 170, index: 0, windows: 1 },
                { tag: "bottom, group", edge: 1, length: 1008, depth: 170, index: 1, windows: 3 },
                { tag: "top, narrow", edge: 0, length: 500, depth: 400, index: 1, windows: 3 },
                { tag: "left, group", edge: 2, length: 584, depth: 300, index: 1, windows: 3 },
                { tag: "right, tight", edge: 3, length: 584, depth: 160, index: 1, windows: 3 },
            ]
        }

        function test_popupFitsTheRoomBesideTheDock(data) {
            const vertical = data.edge >= 2
            DockView.edge = data.edge
            PreviewController.maxContentLength = data.length
            PreviewController.maxContentDepth = data.depth
            let popup = makePopup()
            show(data.index, "App")
            tryVerify(() => thumbs(popup).length === data.windows)
            verify(waitForPolish(stage.Window.window))
            const box = container(popup)
            verify(box.width <= (vertical ? data.depth : data.length), "width " + box.width)
            verify(box.height <= (vertical ? data.length : data.depth), "height " + box.height)
            for (const t of thumbs(popup)) {
                verify(PreviewController.listed || t.thumbnailWidth >= 40, "thumbnail " + t.thumbnailWidth)
                if (data.full) compare(t.thumbnailWidth, DockSettings.previewThumbnailSize)
            }
        }

        function test_pinnedLastWindowCloseHidesPopupAndEndsKeyboardNav() {
            let popup = makePopup()
            show(0, "Dolphin")
            waitThumbs(popup, 1)
            PreviewController.previewKeyboardActive = true
            DockModel.tasksModel.setTaskData(0, "IsWindow", false)
            DockModel.tasksModel.setTaskData(0, "WinIdList", [])
            tryCompare(PreviewController, "visible", false)
            compare(PreviewController.previewKeyboardActive, false)
            tryVerify(() => !container(popup).visible)
        }

        function test_pendingWinIdListDoesNotPrematurelyCloseWindowPreview() {
            let popup = makePopup()
            show(0, "Dolphin")
            waitThumbs(popup, 1)
            DockModel.tasksModel.setTaskData(0, "WinIdList", [])
            wait(20)
            compare(PreviewController.visible, true)
            DockModel.tasksModel.setTaskData(0, "WinIdList", ["dolphin-1"])
            waitThumbs(popup, 1)
            compare(PreviewController.visible, true)
            compare(container(popup).visible, true)
        }
    }
}
