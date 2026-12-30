// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
// Player and volume controls of the real PreviewPopup.qml, driven by a mocked
// media session (PreviewController.media).

import QtQuick
import QtTest

import com.bhyoo.krema 1.0
import "../../src/qml" as Krema
import "TestUtils.js" as T

Item {
    id: root
    width: 900
    height: 600

    Item {
        id: stage
        anchors.fill: parent
    }

    TestCase {
        id: tc
        name: "MediaControls"
        when: windowShown

        readonly property var media: PreviewController.media

        Component {
            id: popupComponent
            Krema.PreviewPopup {}
        }

        function init() {
            KremaMocks.resetAll()
            DockModel.tasksModel.addTask({ display: "Elisa", IsWindow: true, WinIdList: ["w-1"] })
        }

        function openPopup() {
            const popup = createTemporaryObject(popupComponent, stage)
            verify(popup)
            PreviewController.appName = "Elisa"
            PreviewController.parentIndex = 0
            PreviewController.visible = true
            verify(waitForPolish(stage.Window.window))
            // It slides out of the dock.
            tryVerify(() => popup.presence === (popup.wanted ? 1 : 0))
            return popup
        }

        function named(popup, name) {
            const item = T.findFirst(popup, o => o.objectName === name)
            verify(item, name)
            return item
        }

        function play(properties) {
            Object.assign(media, { hasPlayer: true, hasAudio: true, title: "Song", artist: "Band",
                playing: true, length: 200, position: 50 }, properties || {})
        }

        // Opens the volume slider like a user: by resting on the speaker button.
        function openVolume(popup) {
            const button = named(popup, "muteButton")
            for (let i = 0; i < 3; ++i) {
                mouseMove(button, button.width / 2 + i, button.height / 2)
                wait(10)
            }
            const popover = named(popup, "volumePopover")
            tryCompare(popover, "opacity", 1)
            return named(popup, "volumeSlider")
        }

        function calls(name) { return PreviewController.callsTo("media." + name) }

        function test_absentWithoutMedia() {
            const popup = openPopup()
            compare(T.findFirst(popup, o => o.objectName === "playPauseButton"), null)
            const plain = PreviewController.contentHeight
            play()
            tryVerify(() => PreviewController.contentHeight > plain, T.hangLimit, "the input region follows the controls")
            DockSettings.previewMediaControls = false
            tryCompare(PreviewController, "contentHeight", plain)
        }

        // PreviewController rests a popup longer than the screen on its far
        // end; on a side dock it runs over the other one.
        function test_controlsStayOnTheScreen_data() {
            return [{ tag: "bottom", edge: 1 }, { tag: "left", edge: 2 }, { tag: "right", edge: 3 }]
        }

        function test_controlsStayOnTheScreen(data) {
            DockView.edge = data.edge
            DockSettings.previewThumbnailSize = 320
            const ids = []
            for (let i = 0; i < 4; ++i) {
                ids.push("m-" + i)
                DockModel.tasksModel.addChildTask(0, { display: "Window " + i, WinIdList: ["m-" + i] })
            }
            DockModel.tasksModel.setTaskData(0, "WinIdList", ids)
            const popup = openPopup()
            play()
            tryVerify(() => PreviewController.contentWidth > 4 * 320)
            PreviewController.contentX = stage.width - 8 - PreviewController.contentWidth
            for (const name of ["muteButton", "seekSlider", "playPauseButton"]) {
                const item = named(popup, name)
                tryVerify(() => {
                    const x = item.mapToItem(stage, 0, 0).x
                    return x >= 0 && x + item.width <= stage.width && item.width > 0
                }, T.hangLimit, name + " is out of reach")
            }
            const mute = named(popup, "muteButton")
            mouseClick(mute)
            compare(calls("toggleMute").length, 1)
        }

        function test_buttonsControlThePlayer_data() {
            return [
                { tag: "previous", button: "previousButton", call: "previous", args: [] },
                { tag: "back", button: "seekBackwardButton", call: "seekBy", args: [-10] },
                { tag: "play", button: "playPauseButton", call: "playPause", args: [] },
                { tag: "forward", button: "seekForwardButton", call: "seekBy", args: [10] },
                { tag: "next", button: "nextButton", call: "next", args: [] },
                { tag: "mute", button: "muteButton", call: "toggleMute", args: [] }
            ]
        }

        function test_buttonsControlThePlayer(data) {
            play()
            const popup = openPopup()
            mouseClick(named(popup, data.button))
            compare(calls(data.call).length, 1)
            compare(calls(data.call)[0].args, data.args)
        }

        function test_unsupportedActionsAreNotOffered() {
            play({ canSeek: false, canGoPrevious: false })
            const popup = openPopup()
            verify(named(popup, "seekSlider").visible) // progress, not a control
            verify(!named(popup, "seekSlider").enabled)
            verify(!named(popup, "seekBackwardButton").visible)
            verify(!named(popup, "previousButton").enabled)
            verify(named(popup, "nextButton").enabled)
            media.canGoNext = false
            verify(!named(popup, "nextButton").visible)
        }

        function test_liveStreamHasAnInactivePosition() {
            play({ length: 0, position: 30 })
            const popup = openPopup()
            const slider = named(popup, "seekSlider")
            verify(slider.visible)
            verify(!slider.enabled)
            compare(slider.value, 0)
            mouseClick(slider)
            compare(calls("seekTo").length, 0)
            verify(named(popup, "playPauseButton").visible)
        }

        function test_metadataDoesNotResizeThePopup_data() {
            return [{ tag: "track", start: {} },
                    { tag: "nothing known yet", start: { title: "", artist: "", length: 0, positionKnown: false } }]
        }

        function test_metadataDoesNotResizeThePopup(row) {
            play(row.start)
            const popup = openPopup()
            wait(50)
            const height = PreviewController.contentHeight
            verify(height > 0)
            const width = PreviewController.contentWidth
            for (const change of [{ artist: "" }, { title: "" }, { artist: "Artist", title: "밤편지 ༄༅ 🎵 ﷽" }, { positionKnown: false },
                                  { length: 0 }, { length: 100, positionKnown: true }, { length: 36000 }, { playerCount: 2 }]) {
                Object.assign(media, change)
                wait(50)
                compare(PreviewController.contentHeight, height, JSON.stringify(change))
                compare(PreviewController.contentWidth, width, JSON.stringify(change))
            }
        }

        function test_seeksOnceWhenTheSliderIsReleased() {
            play({ playing: false })
            const popup = openPopup()
            const slider = named(popup, "seekSlider")
            compare(slider.value, 50)
            mousePress(slider, slider.width / 4, slider.height / 2)
            mouseMove(slider, slider.width / 2, slider.height / 2)
            mouseMove(slider, slider.width * 0.75, slider.height / 2)
            verify(PreviewController.previewHovered, "a held slider keeps the popup")
            media.position = 60 // playback goes on underneath
            compare(calls("seekTo").length, 0)
            const target = slider.value
            verify(target > 120)
            mouseRelease(slider, slider.width * 0.75, slider.height / 2)
            compare(calls("seekTo").length, 1)
            compare(calls("seekTo")[0].args[0], target)
            // The slider follows the player again.
            media.position = 10
            tryCompare(slider, "value", 10)
        }

        function test_releaseAfterATrackChangeSeeksNothingElse() {
            play({ playing: false, track: 7 })
            const popup = openPopup()
            const slider = named(popup, "seekSlider")
            mousePress(slider, slider.width / 4, slider.height / 2)
            mouseMove(slider, slider.width / 2, slider.height / 2)
            mouseMove(slider, slider.width * 0.75, slider.height / 2)
            media.track = 8
            mouseRelease(slider, slider.width * 0.75, slider.height / 2)
            // MediaSession drops a seek for a track that is gone.
            for (const call of calls("seekTo"))
                compare(call.args[1], 7)
        }

        function test_amplifiedVolumeIsNotCutByTheWheel() {
            play({ volume: 130 })
            const popup = openPopup()
            const button = named(popup, "muteButton")
            mouseWheel(button, button.width / 2, button.height / 2, 0, 120)
            compare(media.volume, 130)
            mouseWheel(button, button.width / 2, button.height / 2, 0, -120)
            compare(media.volume, 125)
        }

        function test_positionClockRunsOnlyWhilePlaying() {
            play()
            openPopup()
            tryVerify(() => calls("refreshPosition").length > 0, T.hangLimit)
            media.playing = false
            const paused = calls("refreshPosition").length
            wait(700)
            compare(calls("refreshPosition").length, paused)
            media.playing = true
            PreviewController.visible = false
            const hidden = calls("refreshPosition").length
            wait(700)
            compare(calls("refreshPosition").length, hidden)
        }

        function test_buttonsStayPutWhenTheStreamCloses() {
            play()
            const popup = openPopup()
            const button = named(popup, "playPauseButton")
            const before = button.mapToItem(stage, 0, 0).y
            Object.assign(media, { playing: false, hasAudio: false })
            wait(50)
            compare(button.mapToItem(stage, 0, 0).y, before)
            const speaker = named(popup, "muteButton")
            verify(speaker.visible && !speaker.enabled)
        }

        function test_readOnlyVolumeIsNotOffered() {
            play({ volumeWritable: false })
            const popup = openPopup()
            const button = named(popup, "muteButton")
            mouseMove(button, button.width / 2, button.height / 2)
            mouseMove(button, button.width / 2 + 1, button.height / 2)
            mouseWheel(button, button.width / 2, button.height / 2, 0, -120)
            wait(100)
            compare(named(popup, "volumePopover").opacity, 0)
            compare(calls("adjustVolume").length, 0)
            mouseClick(button)
            compare(calls("toggleMute").length, 1)
        }

        function test_volumeSliderOpensWithoutMovingAnything_data() {
            return [{ tag: "narrow", size: 120 }, { tag: "wide", size: 320 }]
        }

        function test_volumeSliderOpensWithoutMovingAnything(data) {
            DockSettings.previewThumbnailSize = data.size
            play()
            const popup = openPopup()
            const names = ["previousButton", "seekBackwardButton", "playPauseButton", "seekForwardButton",
                "nextButton", "muteButton", "seekSlider"]
            const places = () => names.map(name => {
                const at = named(popup, name).mapToItem(stage, 0, 0)
                return [name, at.x, at.y].join(" ")
            })
            const before = places()
            const height = PreviewController.contentHeight
            const slider = openVolume(popup)
            compare(places(), before)
            compare(PreviewController.contentHeight, height)
            // Speaker and buttons do not overlap, and the slider stays in the popup.
            const next = named(popup, "nextButton")
            const speaker = named(popup, "muteButton")
            verify(next.mapToItem(stage, next.width, 0).x <= speaker.mapToItem(stage, 0, 0).x)
            verify(named(popup, "volumePopover").mapToItem(stage, 0, 0).y
                >= stage.height - PreviewController.contentHeight)

            mouseClick(slider, slider.width / 2, slider.height / 2)
            verify(calls("setVolume").length > 0)
            fuzzyCompare(media.volume, 50, 2)
            compare(calls("seekTo").length, 0)

            const other = named(popup, "playPauseButton")
            mouseMove(other, other.width / 2, other.height / 2)
            tryCompare(named(popup, "volumePopover"), "opacity", 0)
        }

        // The slider is only transparent while closed.
        function test_closedVolumeSliderTakesNoInput() {
            play({ playing: false })
            const popup = openPopup()
            const seek = named(popup, "seekSlider")
            const volume = named(popup, "volumeSlider")
            const x = volume.mapToItem(seek, volume.width / 2, 0).x
            mouseClick(seek, Math.min(x, seek.width - 2), seek.height / 2)
            compare(calls("setVolume").length, 0)
            compare(calls("seekTo").length, 1)
            // Assistive technology can use it all the same.
            verify(volume.visible && volume.enabled)
            compare(volume.Accessible.name, "Volume of the application")
        }

        function test_draggingTheVolumeKeepsThePopup() {
            play()
            const popup = openPopup()
            const slider = openVolume(popup)
            mousePress(slider, slider.width / 2, slider.height / 2)
            mouseMove(stage, 5, 5)
            wait(400)
            verify(PreviewController.previewHovered)
            compare(named(popup, "volumePopover").opacity, 1)
            compare(media.volume, 100)
            mouseRelease(stage, 5, 5)
            tryCompare(named(popup, "volumePopover"), "opacity", 0)
        }

        // The top of the open slider lies above the controls, next to the windows.
        // Qt may take the controls for a closed box after the first pointer move.
        function test_fullVolumeCanBeDraggedDown_data() {
            return [{ tag: "one window", windows: 1 }, { tag: "three windows", windows: 3 }]
        }

        function test_fullVolumeCanBeDraggedDown(data) {
            if (data.windows > 1) {
                const ids = []
                for (let i = 0; i < data.windows; ++i) {
                    ids.push("m-" + i)
                    DockModel.tasksModel.addChildTask(0, { display: "Window " + i, WinIdList: ["m-" + i] })
                }
                DockModel.tasksModel.setTaskData(0, "WinIdList", ids)
            }
            const popup = openPopup()
            mouseMove(stage, stage.width / 2, stage.height - 20)
            play({ volume: 100 })
            const slider = openVolume(popup)
            const x = slider.width / 2
            const y = slider.handle.y + slider.handle.height / 2
            mouseMove(slider, x, y)
            mousePress(slider, x, y)
            verify(slider.pressed, "the handle is held")
            for (let i = 1; i <= 8; ++i)
                mouseMove(slider, x, y + i * 4)
            mouseRelease(slider, x, y + 32)
            verify(media.volume < 80, "volume " + media.volume)

            // Its label and margins keep the press from the window below.
            const popover = named(popup, "volumePopover")
            mouseClick(popover, 2, 2)
            compare(DockModel.tasksModel.activateRequests, 0)
            // Beside it, the window gets the press.
            const thumb = T.findAll(popup, o => o.retryScreencast !== undefined && o.childIndex !== undefined).pop()
            mouseClick(thumb, thumb.width / 4, thumb.thumbnailHeight - 4)
            compare(DockModel.tasksModel.activateRequests, 1)
        }

        function test_sliderStaysOpenUnderAPointerRestingAfterADrag() {
            play()
            const popup = openPopup()
            const slider = openVolume(popup)
            mousePress(slider, slider.width / 2, slider.height / 2)
            for (let i = 1; i <= 5; ++i)
                mouseMove(slider, slider.width / 2, slider.height / 2 - i * 3)
            mouseRelease(slider, slider.width / 2, slider.height / 2 - 15)
            wait(600)
            compare(named(popup, "volumePopover").opacity, 1)
        }

        function test_wheelChangesVolume() {
            play()
            const popup = openPopup()
            const button = named(popup, "muteButton")
            mouseWheel(button, button.width / 2, button.height / 2, 0, -120)
            compare(media.volume, 95)
            // Touchpads send many small steps.
            for (let i = 0; i < 12; ++i)
                mouseWheel(button, button.width / 2, button.height / 2, 0, -10)
            fuzzyCompare(media.volume, 90, 1)
            const slider = openVolume(popup)
            mouseWheel(slider, slider.width / 2, slider.height / 2, 0, -120)
            fuzzyCompare(media.volume, 85, 1)
        }

        function test_keyboardShowsTheVolume() {
            play()
            const popup = openPopup()
            media.volume = 80
            wait(100)
            compare(named(popup, "volumePopover").opacity, 0)
            PreviewController.previewKeyboardActive = true
            media.volume = 75
            tryCompare(named(popup, "volumePopover"), "opacity", 1)
            tryCompare(named(popup, "volumePopover"), "opacity", 0, T.hangLimit)
        }

        // Without transport buttons the volume has the row for itself.
        function test_soundWithoutPlayer() {
            Object.assign(media, { hasAudio: true, volume: 40 })
            const popup = openPopup()
            const slider = named(popup, "rowVolumeSlider")
            verify(slider.visible && !named(popup, "playPauseButton").visible)
            mouseClick(slider, slider.width / 2, slider.height / 2)
            fuzzyCompare(media.volume, 50, 2)
            mouseClick(named(popup, "rowMuteButton"))
            compare(calls("toggleMute").length, 1)
        }

        // The pressed player quits and another one takes its place.
        function test_clickBelongsToThePressedPlayer() {
            play()
            const popup = openPopup()
            for (const name of ["playPauseButton", "nextButton", "seekForwardButton"]) {
                const button = named(popup, name)
                media.player = 1
                mousePress(button)
                media.player = 2
                mouseRelease(button)
            }
            compare(PreviewController.calls.filter(c => /playPause|next|seekBy/.test(c.name)).length, 0)
            mouseClick(named(popup, "nextButton"))
            compare(calls("next").length, 1)
        }

        // Players choose these texts.
        function test_markupIsShownAsText() {
            const evil = "<img src='http://example.org/x.png'><b>Bold</b>"
            play({ title: evil, artist: evil })
            const popup = openPopup()
            for (const name of ["mediaTitle", "mediaArtist"]) {
                compare(named(popup, name).text, evil)
                compare(named(popup, name).textFormat, Text.PlainText)
            }
        }

        function test_popupOfAnApplicationWithoutWindows() {
            DockModel.tasksModel.reset()
            DockModel.tasksModel.addTask({ display: "Elisa", IsWindow: false, LauncherUrl: "applications:elisa.desktop" })
            play()
            const popup = openPopup()
            verify(named(popup, "playPauseButton").visible)
            verify(PreviewController.contentHeight > 0)
            compare(PreviewController.callsTo("hidePreview").length, 0)
            // The player quits: nothing is left to show.
            Object.assign(media, { hasPlayer: false, hasAudio: false })
            tryVerify(() => PreviewController.callsTo("hidePreview").length === 1)
        }

        // A background player has no row in the task model.
        function test_popupOfABackgroundPlayerShowsNoOtherWindow() {
            DockModel.tasksModel.reset()
            DockModel.tasksModel.addTask({ display: "Kate", IsWindow: true, WinIdList: ["kate"] })
            play()
            const popup = openPopup()
            tryVerify(() => popup.hasWindowContent)
            PreviewController.parentIndex = 1
            tryVerify(() => !popup.hasWindowContent)
            compare(popup.parentWinIds.length, 0)
            verify(named(popup, "playPauseButton").visible)
        }

        function test_playerSwitcherOnlyForSeveralPlayers() {
            play()
            const popup = openPopup()
            verify(!named(popup, "playerSwitcher").visible)
            media.playerCount = 2
            tryCompare(named(popup, "playerSwitcher"), "visible", true)
            wait(50)
            mouseClick(named(popup, "nextPlayerButton"))
            compare(calls("cyclePlayer")[0].args, [1])
        }
    }
}
