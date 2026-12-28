// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtTest
import com.bhyoo.krema 1.0
import "TestUtils.js" as T

// The Behavior page's stage acting out an app that calls or a window that is
// minimized.
Item {
    id: root
    width: 900
    height: 700

    TestCase {
        name: "SettingsBehavior"
        when: windowShown

        property var page: null
        property var scenes: null
        property var timeline: null

        function init() {
            KremaMocks.resetAll()
            DockSettings.visibilityMode = 1
            DockSettings.revealOnAttention = true
            const component = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/BehaviorPage.qml"))
            compare(component.status, Component.Ready, component.errorString())
            page = createTemporaryObject(component, root, { width: 900, height: 700 })
            verify(page)
            tryVerify(() => page.stageItem !== null)
            scenes = page.stageItem.scenes
            timeline = T.findFirst(page, o => o.settingName === "Reveal duration" && o.play !== undefined)
            verify(timeline, "Reveal duration timeline not found")
            // The first frames still lay the page out.
            let zone = -1
            tryVerify(() => {
                const settled = scenes.dockZone === zone
                zone = scenes.dockZone
                return settled && waitForRendering(page, 200) === false
            })
        }

        function test_trashIsNotOfferedInAFlatpak() {
            DockSettings.showTrash = true
            const row = T.findFirst(page, o => o.text === "Show Trash in the dock" && o.toggled !== undefined)
            verify(row)
            verify(row.enabled && row.checked)
            verify(page.trashShown)
            SettingsWindow.trashAvailable = false
            verify(!row.enabled && !row.checked)
            verify(!page.trashShown)
            verify(row.description.indexOf("Flatpak") >= 0)
            SettingsWindow.trashAvailable = true
        }

        function test_closedAppsArePicturedAndExcluded() {
            const handle = T.findFirst(page, o => o.settingName === "Number of closed apps" && o.pixelsPerUnit !== undefined)
            const excluded = T.findFirst(page, o => o.settingName === "Apps not to keep")
            const stageApps = () => T.findFirst(page.stageItem, o => o.ownApps !== undefined).ownApps.length
            verify(handle && excluded)
            verify(!handle.visible && !excluded.visible)
            const apps = stageApps()
            DockSettings.showRecentApps = true
            verify(handle.visible && excluded.visible)
            compare(stageApps(), apps + 3)
            const x = handle.centerX
            handle.moved(5)
            compare(DockSettings.recentAppsCount, 5)
            compare(stageApps(), apps + 5)
            tryVerify(() => handle.centerX > x)

            const picker = T.findFirst(excluded, o => o.text === "Add App…")
            verify(picker)
            DockSettings.recentAppsExcluded = ["applications:org.kde.kate.desktop"]
            const chip = T.findFirst(excluded, o => o.Accessible.name === "Keep Kate again")
            verify(chip)
            chip.clicked()
            compare(DockSettings.recentAppsExcluded.length, 0)
        }

        function test_appNamesAreNoMarkup() {
            DockSettings.showRecentApps = true
            const excluded = T.findFirst(page, o => o.settingName === "Apps not to keep")
            const app = SettingsWindow.markupApp
            const button = T.findFirst(excluded, o => o.text === "Add App…")
            button.clicked()
            const labels = () => T.findAll(root.Window.window.contentItem, o => o.text === app.name && o.textFormat !== undefined)
            tryVerify(() => labels().length > 0)
            for (const label of labels()) compare(label.textFormat, Text.PlainText)
            button.clicked()

            DockSettings.recentAppsExcluded = ["applications:" + app.icon + ".desktop"]
            const chip = T.findFirst(excluded, o => o.Accessible.name === "Keep " + app.name + " again")
            verify(chip)
            const texts = T.findAll(chip, o => o.textFormat !== undefined && o.text.includes("<"))
            compare(texts.map(text => text.textFormat), [Text.PlainText])
            verify(!chip.QQC2.ToolTip.text.includes("<"))
        }

        // The ghost pointer's way to the app is measured for one stage size.
        function test_resizeEndsTheCallScene_data() {
            return [
                { tag: "narrower", width: 720, height: 700 },
                { tag: "lower", width: 900, height: 480 },
            ]
        }
        function test_resizeEndsTheCallScene(data) {
            DockSettings.attentionRevealDuration = 0
            timeline.play()
            tryCompare(scenes, "ghosting", true, 8000)
            compare(scenes.acting, "call")

            page.width = data.width
            page.height = data.height
            // At once: left alone, the scene ends by itself a few seconds later.
            tryCompare(scenes, "acting", "", 500)
            compare(scenes.ghosting, false)
            compare(scenes.callingIndex, -1)
            compare(timeline.playing, false)
        }

        function minimizeSwitch() {
            const row = T.findFirst(page, o => o.text === "Show the dock when a window is minimized" && o.toggled !== undefined)
            verify(row)
            return row
        }

        function test_minimizeRevealIsActedOut_data() {
            return [
                { tag: "auto hide", mode: 1, activeOnly: false },
                { tag: "dodge", mode: 2, activeOnly: false },
                { tag: "dodge active", mode: 2, activeOnly: true },
            ]
        }
        function test_minimizeRevealIsActedOut(data) {
            DockSettings.visibilityMode = data.mode
            DockSettings.dodgeActiveOnly = data.activeOnly
            const row = minimizeSwitch()
            row.toggled(true)
            compare(DockSettings.revealOnMinimize, true)
            compare(scenes.acting, "minimizeReveal")
            compare(scenes.dockShown, false)
            const win = T.findFirst(scenes, o => o.away !== undefined && o.awayPoint !== undefined && o.z === 1)
            verify(win, "main window not found")
            // Taken as they happen: a busy machine can skip over a short step.
            const steps = []
            const record = () => steps.push({
                shown: scenes.dockShown, acting: scenes.acting, away: win.away,
                pointer: Qt.point(scenes.ghostX, scenes.ghostY),
                button: Qt.point(win.x + win.width - win.minimizeInset, win.y + win.titleHeight / 2),
            })
            scenes.dockShownChanged.connect(record)
            tryCompare(scenes, "acting", "", 15000)
            scenes.dockShownChanged.disconnect(record)

            // The dock comes out as the pointer clicks the window's own button.
            verify(steps.length >= 2, `${steps.length} steps`)
            const [out, back] = steps
            verify(out.shown)
            verify(Math.abs(out.pointer.x - out.button.x) <= 2 && Math.abs(out.pointer.y - out.button.y) <= 2,
                   `pointer at ${out.pointer}, button at ${out.button}`)
            // It hides once the window is in it, before the scene ends.
            verify(!back.shown)
            compare(back.away, 1)
            compare(back.acting, "minimizeReveal")
            tryCompare(win, "away", 0, 2000)
        }

        function test_switchingOffEndsTheMinimizeScene_data() {
            return [
                { tag: "switch", off: row => row.toggled(false) },
                // Undo and Restore Defaults change the setting, not the switch.
                { tag: "setting", off: () => DockSettings.revealOnMinimize = false },
            ]
        }
        function test_switchingOffEndsTheMinimizeScene(data) {
            const row = minimizeSwitch()
            row.toggled(true)
            compare(scenes.acting, "minimizeReveal")
            tryCompare(scenes, "dockShown", true, 5000)
            data.off(row)
            compare(DockSettings.revealOnMinimize, false)
            compare(scenes.acting, "")
            compare(scenes.ghosting, false)
        }
    }
}
