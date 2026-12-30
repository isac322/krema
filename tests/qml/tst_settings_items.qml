// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtTest
import com.bhyoo.krema 1.0
import "TestUtils.js" as T

// The Dock Items page: the dock on its stage, and the cards below.
Item {
    id: root
    width: 900
    height: 760

    // Where every part of the dock is on the panel, in icon sizes, and where
    // the panel is on the stage: in each frame.
    FrameAnimation {
        id: frames

        property var page: null
        property var parts: []
        property var panel: null
        property var seen: []
        readonly property Item stage: page?.stageItem ?? null

        function sample() {
            const origin = panel.mapToItem(stage, 0, 0)
            const size = T.findFirst(stage, o => o.dockItem !== undefined).width
            seen.push({ height: stage.height, width: stage.width, y: origin.y, x: origin.x, extent: panel.width, depth: panel.height,
                        parts: parts.map(part => {
                            const p = part.mapToItem(stage, part.width / 2, part.height / 2)
                            return Qt.point((p.x - origin.x) / size, (p.y - origin.y) / size)
                        }) })
        }
        onTriggered: sample()
    }

    // Whatever stands past an end of the panel, in each frame.
    FrameAnimation {
        id: ends

        property var stage: null
        property var panel: null
        property int seen: 0
        property var lengths: []
        property var strays: []

        onTriggered: {
            ++seen
            lengths.push(panel.width)
            const left = panel.mapToItem(stage, 0, 0).x
            if (stage._overflow <= 0 && (left < stage._side - 0.01 || left + panel.width > stage.width - stage._side + 0.01))
                strays.push("panel " + left.toFixed(1) + ".." + (left + panel.width).toFixed(1) + " in frame " + seen + ", stage " + stage.width)
            const check = (what, from, to) => {
                if (from < left - 0.01 || to > left + panel.width + 0.01)
                    strays.push(what + " " + from.toFixed(1) + ".." + to.toFixed(1) + " in frame " + seen + ", panel " + left.toFixed(1) + ".." + (left + panel.width).toFixed(1))
            }
            for (const o of T.findAll(stage, o => o.visible && (o.dockItem !== undefined || o.divided !== undefined || o.centerX !== undefined))) {
                const x = o.mapToItem(stage, 0, 0).x
                if (o.dockItem !== undefined) check(o.dockItem.key, x, x + o.width)
                else check(o.settingName ?? o.modelData, x + o.width / 2, x + o.width / 2)
            }
        }
    }

    TestCase {
        name: "SettingsItems"
        when: windowShown

        property var page: null
        property var stage: null
        readonly property var pins: ["dolphin", "konsole", "kate", "firefox", "systemsettings"]

        function init() {
            KremaMocks.resetAll()
            DockSettings.backgroundPlayers = false
            SettingsWindow.trashAvailable = true
            const component = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/ItemsPage.qml"))
            compare(component.status, Component.Ready, component.errorString())
            page = createTemporaryObject(component, root, { width: 900, height: 760 })
            verify(page)
            tryVerify(() => page.stageItem !== null)
            stage = page.stageItem
            // The first frames still lay the page out.
            tryVerify(() => stage._glides && waitForRendering(page, 200) === false)
        }

        function urls(names) { return names.map(name => "applications:" + name + ".desktop") }
        function item(name) {
            return T.findFirst(stage, o => o.dockItem !== undefined && (o.dockItem.name === name || o.dockItem.kind === name))
        }
        function control(name) {
            return T.findFirst(page, o => o.settingName === name && o.visible)
        }
        function space(name) {
            return T.findFirst(stage, o => o.divided !== undefined && o.modelData === name)
        }
        function card(text) {
            return T.findFirst(page, o => o.text === text && o.chosen !== undefined)
        }
        function centre(object) { return object.mapToItem(root, object.width / 2, object.height / 2) }
        // In steps, as a hand does.
        function drag(from, to, release = true) {
            mouseMove(root, from.x, from.y)
            mousePress(root, from.x, from.y)
            for (let i = 1; i <= 8; ++i)
                mouseMove(root, from.x + (to.x - from.x) * i / 8, from.y + (to.y - from.y) * i / 8, -1, Qt.LeftButton)
            if (release) mouseRelease(root, to.x, to.y)
        }
        // Until nothing of the dock on the stage glides any more.
        function awaitStill() {
            tryVerify(() => stage._progress === 1 && stage._lag === 0, T.hangLimit)
        }

        // Makes a change and shows a frame at each of the @p stops of its glide,
        // which would else pass at whatever moments the frames come.
        function glideTo(change, stops) {
            change()
            const glide = Array.from(stage.content).find(o => o.property === "_progress")
            verify(glide.running, "nothing glides")
            glide.pause()
            for (const progress of stops) {
                stage._progress = progress
                const seen = ends.seen
                tryVerify(() => ends.seen > seen, T.hangLimit)
            }
            if (stops[stops.length - 1] === 1) stage._settle()
        }

        function order() {
            return T.findAll(stage, o => o.dockItem !== undefined).sort((a, b) => a.x - b.x).map(o => o.dockItem.name || o.dockItem.kind)
        }

        function test_dockMovesAsOne_data() {
            const rows = []
            for (const crowded of [false, true]) {
                const where = crowded ? ", crowded" : ""
                rows.push({ tag: "wheel" + where, crowded: crowded, change: () => mouseWheel(page, 450, 700, 0, -120) },
                          { tag: "touchpad" + where, crowded: crowded, change: flick => { flick.contentY += 7 } },
                          { tag: "scroll bar" + where, crowded: crowded, change: flick => { flick.contentY = flick.contentY > 0 ? 0 : 150 } },
                          { tag: "keyboard" + where, crowded: crowded, change: () => keyClick(Qt.Key_Tab) },
                          { tag: "window height" + where, crowded: crowded, change: () => { page.height -= 25 } },
                          { tag: "window width" + where, crowded: crowded, change: () => { page.width -= 17 } })
            }
            return rows
        }

        // Scrolling makes the stage smaller, as does the window. The dock is one
        // thing: its parts keep their places on the panel in every frame.
        function test_dockMovesAsOne(data) {
            Object.assign(DockSettings, { showTrash: true, appMenuEnabled: true, showRecentApps: true, backgroundPlayers: true,
                                          separateLaunchers: true, separateRest: true })
            if (data.crowded)
                DockSettings.pinnedLaunchers = Array.from({ length: 16 }, (_, i) => "applications:app" + i + ".desktop")
            awaitStill()
            const flick = T.findFirst(page, o => o.contentY !== undefined && o.contentHeight > o.height)
            verify(flick)
            const panel = T.findFirst(stage, o => o.isDark !== undefined)
            const isPart = o => o.visible && (o.dockItem !== undefined || o.place !== undefined || o.centerX !== undefined)
            Object.assign(frames, { page: page, panel: panel, parts: T.findAll(stage, isPart), seen: [] })
            verify(frames.parts.length > 15, frames.parts.length + " parts")
            if (data.tag.startsWith("keyboard")) card("App menu").forceActiveFocus(Qt.TabFocusReason)
            frames.sample()
            const first = frames.seen[0]
            frames.start()
            const awaitFrames = count => {
                const seen = frames.seen.length + count
                tryVerify(() => frames.seen.length >= seen, T.hangLimit)
            }
            for (let i = 0; i < 8; ++i) {
                data.change(flick)
                awaitFrames(3)
            }
            tryVerify(() => !flick.moving, T.hangLimit)
            awaitStill()
            awaitFrames(1)
            frames.stop()

            verify(frames.seen.some(frame => frame.height !== first.height || frame.width !== first.width), "the stage kept its size")
            const middle = new Map() // of the panel, by stage height
            for (const [n, frame] of frames.seen.entries()) {
                for (const [i, p] of frame.parts.entries()) {
                    // Handles and labels keep their distance from the panel when a
                    // narrower window makes the icons smaller, in whole pixels.
                    const isScaled = frames.parts[i].dockItem !== undefined || !data.tag.startsWith("window width")
                    const off = Math.max(Math.abs(p.x - first.parts[i].x), isScaled ? Math.abs(p.y - first.parts[i].y) : 0)
                    verify(off < (isScaled ? 0.02 : 0.06), "frame " + n + ": part " + i + " " + (frames.parts[i].dockItem?.key ?? frames.parts[i]) + " is off by " + off + " icons")
                }
                fuzzyCompare(frame.x + frame.extent / 2, frame.width / 2, 1, "centred in frame " + n)
                // The place comes in whole pixels.
                if (!middle.has(frame.height)) middle.set(frame.height, frame.y + frame.depth / 2)
                fuzzyCompare(frame.y + frame.depth / 2, middle.get(frame.height), 1, "one place for each height, frame " + n)
            }
        }

        function test_partsStayBetweenTheEnds_data() {
            const rows = []
            const many = Array.from({ length: 19 }, (_, i) => "applications:app" + i + ".desktop")
            const change = values => () => Object.assign(DockSettings, values)
            for (const crowded of [false, true]) {
                const apps = crowded ? many : urls(pins)
                for (const [tag, there, back] of [
                    ["recent apps", { recentAppsCount: 10 }, { recentAppsCount: 1 }],
                    ["app menu card", { appMenuEnabled: false }, { appMenuEnabled: true }],
                    ["recent apps card", { showRecentApps: false }, { showRecentApps: true }],
                    ["Trash card", { showTrash: false }, { showTrash: true }],
                    ["players card", { backgroundPlayers: false }, { backgroundPlayers: true }],
                    ["pin and undo", { pinnedLaunchers: apps.concat(["applications:new.desktop"]) }, { pinnedLaunchers: apps }],
                    ["remove and undo", { pinnedLaunchers: apps.slice(1) }, { pinnedLaunchers: apps }],
                    ["dividers", { separateLaunchers: false, separateRest: false }, { separateLaunchers: true, separateRest: true }],
                    ["margin", { dividerMargin: 90 }, { dividerMargin: 0 }],
                    ["Trash moves", { trashSlot: 0 }, { trashSlot: -1 }],
                    ["everything goes", { pinnedLaunchers: apps.slice(0, 1), showTrash: false, appMenuEnabled: false, showRecentApps: false },
                                        { pinnedLaunchers: apps, showTrash: true, appMenuEnabled: true, showRecentApps: true }]
                ]) rows.push({ tag: tag + (crowded ? ", crowded" : ""), apps: apps, there: change(there), back: change(back) })
            }
            // As long before as after, with icons of another size.
            rows.push({ tag: "full stage", apps: many.slice(0, 8), there: change({ recentAppsCount: 10 }), back: change({ recentAppsCount: 1 }), room: 600,
                        values: { iconSize: 50, iconSpacing: 5, showTrash: false, appMenuEnabled: false, backgroundPlayers: false,
                                  separateLaunchers: false, separateRest: false } })
            return rows
        }

        // Items come and go, and the icons get smaller when they no longer fit:
        // in no frame is a part past an end of the panel.
        function test_partsStayBetweenTheEnds(data) {
            Object.assign(DockSettings, { showTrash: true, appMenuEnabled: true, showRecentApps: true, recentAppsCount: 1, backgroundPlayers: true,
                                          separateLaunchers: true, separateRest: true, pinnedLaunchers: data.apps }, data.values)
            if (data.room) {
                // The margins of the page depend on its width.
                tryVerify(() => {
                    page.width -= stage._room - data.room
                    return stage._room === data.room
                })
            }
            awaitStill()
            Object.assign(ends, { stage: stage, panel: T.findFirst(stage, o => o.isDark !== undefined), seen: 0, strays: [], lengths: [] })
            ends.start()
            glideTo(data.there, [0.1, 0.3, 0.5, 0.7, 0.9, 1])
            glideTo(data.back, [0.1, 0.3, 0.5]) // turns back halfway
            glideTo(data.there, [0.1, 0.3, 0.5])
            glideTo(data.back, [0.1, 0.3, 0.5, 0.7, 0.9, 1])
            ends.stop()
            verify(new Set(ends.lengths).size > 3 || data.tag.startsWith("Trash moves"), "nothing glided: " + ends.lengths)
            compare(ends.strays, [])
        }

        // Without a margin the icons beside a divider touch it.
        function test_dividerWithoutMarginCanBeClicked_data() {
            return [{ tag: "large icons", count: 5 }, { tag: "small icons", count: 30 }]
        }
        function test_dividerWithoutMarginCanBeClicked(data) {
            Object.assign(DockSettings, { separateLaunchers: true, dividerMargin: 0,
                                          pinnedLaunchers: Array.from({ length: data.count }, (_, i) => "applications:app" + i + ".desktop") })
            awaitStill()
            const divider = space("launchers")
            const size = stage.layout.size
            verify(divider.width >= 6 && divider.width < size / 2, "takes " + divider.width + " of icons of " + size)
            mouseClick(divider)
            compare(DockSettings.separateLaunchers, false)
            verify(stage._focusedItem === null)
            // Most of the icon beside it is still the icon's.
            DockSettings.separateLaunchers = true
            awaitStill()
            const last = T.findAll(stage, o => o.dockItem?.kind === "pinned").sort((a, b) => b.x - a.x)[0]
            mouseClick(last)
            compare(stage._focusedItem, last)
        }

        // The bar of the focused item takes their place, but not their stop.
        function test_tabReachesTheMarginHandles() {
            Object.assign(DockSettings, { showTrash: true, separateLaunchers: true, separateRest: true, dividerMarginsSeparate: true })
            awaitStill()
            const handles = ["Space around the divider after pinned apps", "Space around the divider before the end"].map(control)
            verify(handles[0] && handles[1])
            item("Kate").forceActiveFocus(Qt.TabFocusReason)
            compare(handles.map(handle => handle.opacity), [0, 0])
            for (const handle of handles) {
                keyClick(Qt.Key_Tab)
                verify(handle.activeFocus, "Tab went to " + root.Window.activeFocusItem)
                compare(handle.opacity, 1)
            }
            keyClick(Qt.Key_Backtab)
            verify(handles[0].activeFocus)
        }

        // The icons still glide to a smaller size when one is picked up: from
        // then on they stand where it can be dropped.
        function test_dragDuringAGlide() {
            DockSettings.showRecentApps = true
            DockSettings.recentAppsCount = 1
            awaitStill()
            const large = stage.layout.size
            const from = centre(item("Konsole"))
            DockSettings.recentAppsCount = 10
            verify(stage.layout.size < large && stage.drawn.size > stage.layout.size, "no glide")
            mousePress(root, from.x, from.y)
            mouseMove(root, from.x + 15, from.y, -1, Qt.LeftButton)
            verify(stage.dragged)
            compare(stage.drawn.size, stage.layout.size)

            // Dropped on Firefox, it gets the place where Firefox is.
            const place = Object.keys(stage.layout.x).indexOf("pinned:applications:firefox.desktop")
            const x = stage._side + stage.layout.x["pinned:applications:firefox.desktop"] + stage.layout.size / 2
            const target = stage.mapToItem(root, x, 0).x
            mouseMove(root, target, from.y, -1, Qt.LeftButton)
            mouseRelease(root, target, from.y)
            compare(DockSettings.pinnedLaunchers.indexOf("applications:konsole.desktop"), place)
        }

        function test_dragReordersPinnedApps() {
            const konsole = centre(item("Konsole"))
            const firefox = centre(item("Firefox"))
            drag(firefox, Qt.point(konsole.x - 5, konsole.y), false)
            compare(DockSettings.pinnedLaunchers, urls(pins), "written before the release")
            mouseRelease(root, konsole.x - 5, konsole.y)
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "firefox", "konsole", "kate", "systemsettings"]))
            tryVerify(() => order().indexOf("Firefox") === 1)
        }

        function test_dragOffTheDockRemoves() {
            const kate = centre(item("Kate"))
            drag(kate, Qt.point(kate.x, kate.y - 90), false)
            verify(stage.dragOutside)
            mouseRelease(root, kate.x, kate.y - 90)
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "konsole", "firefox", "systemsettings"]))

            DockSettings.showTrash = true
            tryVerify(() => item("Trash") !== null)
            awaitStill()
            const trash = centre(item("Trash"))
            drag(trash, Qt.point(trash.x, trash.y - 90))
            compare(DockSettings.showTrash, false)
        }

        // Past an end it takes a whole icon, as in the dock: an item can be
        // dropped there.
        function test_dragOffSidewaysRemoves() {
            const last = centre(item("Gwenview"))
            const kate = centre(item("Kate"))
            drag(kate, Qt.point(last.x + stage.layout.size, last.y), false)
            verify(!stage.dragOutside)
            mouseMove(root, last.x + stage.layout.size * 3, last.y, -1, Qt.LeftButton)
            verify(stage.dragOutside)
            mouseRelease(root, last.x + stage.layout.size * 3, last.y)
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "konsole", "firefox", "systemsettings"]))
        }

        function test_trashPulledPastTheStartStays() {
            DockSettings.showTrash = true
            tryVerify(() => item("Trash") !== null)
            awaitStill()
            const first = centre(item("Dolphin"))
            drag(centre(item("Trash")), Qt.point(first.x - stage.layout.size * 3, first.y))
            compare([DockSettings.showTrash, DockSettings.trashSlot], [true, 0])
        }

        // A config can have them; removing one must leave the other.
        function test_sameAppTwice() {
            DockSettings.pinnedLaunchers = urls(["dolphin", "kate", "dolphin"])
            DockSettings.trashSlot = 1
            tryVerify(() => T.findAll(stage, o => o.dockItem?.name === "Dolphin").length === 2)
            stage.step(stage.zones.pinned[2], -1)
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "dolphin", "kate"]))
            compare(DockSettings.trashSlot, 1)
            stage.remove(stage.zones.pinned.find(entry => entry.name === "Dolphin"))
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "kate"]))
        }

        // More apps than the stage has room for: all can be reached.
        function test_crowdedStageScrolls() {
            DockSettings.pinnedLaunchers = Array.from({ length: 120 }, (_, i) => "applications:app" + i + ".desktop")
            tryVerify(() => item("applications:app119.desktop") !== null)
            const shown = name => {
                const at = item(name).mapToItem(stage, item(name).width / 2, 0).x
                return at > 0 && at < stage.width
            }
            const button = text => T.findFirst(stage, o => o.text === text && o.clicked !== undefined && o.visible)
            tryVerify(() => shown("applications:app0.desktop"))
            tryVerify(() => !shown("applications:app119.desktop"))
            verify(!button("Scroll left"))
            for (let i = 0; i < 20 && button("Scroll right"); ++i) button("Scroll right").clicked()
            tryVerify(() => shown("applications:app119.desktop"))
            tryVerify(() => !shown("applications:app0.desktop"))

            // Also for a handle that the keys move away.
            DockSettings.recentAppsCount = 1
            DockSettings.showRecentApps = true
            const handle = control("Recent apps to keep")
            handle.forceActiveFocus(Qt.TabFocusReason)
            for (const [key, count] of [[Qt.Key_End, 10], [Qt.Key_Home, 1]]) {
                keyClick(key)
                compare(DockSettings.recentAppsCount, count)
                tryVerify(() => handle.centerX > 0 && handle.centerX < stage.width, T.hangLimit, "at " + count)
            }

            item("applications:app60.desktop").forceActiveFocus(Qt.TabFocusReason)
            tryVerify(() => shown("applications:app60.desktop"))
        }

        function test_escapeCancelsADrag() {
            const kate = centre(item("Kate"))
            drag(kate, Qt.point(kate.x, kate.y - 90), false)
            keyClick(Qt.Key_Escape)
            compare(stage.dragged, null)
            mouseRelease(root, kate.x, kate.y - 90)
            compare(DockSettings.pinnedLaunchers, urls(pins))
        }

        function test_trashGoesAmongPinnedAppsAndBack() {
            DockSettings.showTrash = true
            tryVerify(() => item("Trash") !== null)
            awaitStill()
            const kate = centre(item("Kate"))
            drag(centre(item("Trash")), kate)
            compare(DockSettings.trashSlot, 2)
            awaitStill()
            const end = centre(item("Gwenview"))
            drag(centre(item("Trash")), Qt.point(end.x + 60, end.y))
            compare(DockSettings.trashSlot, -1)
        }

        // Shown or not, the Trash keeps behind the same apps.
        function test_trashSlotFollowsPins_data() {
            return [{ tag: "shown", shown: true }, { tag: "hidden", shown: false }]
        }
        function test_trashSlotFollowsPins(data) {
            DockSettings.showTrash = data.shown
            DockSettings.trashSlot = 2
            stage.remove(item("Dolphin").dockItem)
            compare(DockSettings.trashSlot, 1)
            compare(DockSettings.pinnedLaunchers, urls(["konsole", "kate", "firefox", "systemsettings"]))
        }

        function test_menuSnapsToTheEnds() {
            DockSettings.appMenuEnabled = true
            tryVerify(() => item("App menu") !== null)
            awaitStill()
            compare(order()[0], "App menu")
            const end = centre(item("Gwenview"))
            drag(centre(item("App menu")), Qt.point(end.x + 20, end.y))
            compare(DockSettings.appMenuPosition, 1)
            tryVerify(() => order().indexOf("App menu") === order().length - 1)
        }

        // Nothing needs a drag.
        function test_keysAndButtonsMoveAndRemove() {
            const konsole = item("Konsole")
            mouseClick(konsole)
            verify(konsole.activeFocus)
            keyClick(Qt.Key_Right, Qt.ControlModifier)
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "kate", "konsole", "firefox", "systemsettings"]))
            const button = text => T.findFirst(stage, o => o.text === text && o.clicked !== undefined && o.visible)
            tryVerify(() => button("Move left") !== null)
            button("Move left").clicked()
            compare(DockSettings.pinnedLaunchers, urls(pins))
            keyClick(Qt.Key_Right)
            verify(item("Kate").activeFocus)
            keyClick(Qt.Key_Delete)
            compare(DockSettings.pinnedLaunchers, urls(["dolphin", "konsole", "firefox", "systemsettings"]))
        }

        function test_clickBetweenZonesTogglesTheDivider() {
            compare(space("rest").visible, false) // nothing at the end
            DockSettings.showTrash = true
            tryVerify(() => space("rest").visible)
            for (const [name, key] of [["launchers", "separateLaunchers"], ["rest", "separateRest"]]) {
                awaitStill()
                const between = space(name)
                verify(!between.Accessible.checked)
                mouseClick(between)
                compare(DockSettings[key], true)
                verify(between.Accessible.checked)
                between.forceActiveFocus(Qt.TabFocusReason)
                keyClick(Qt.Key_Space)
                compare(DockSettings[key], false)
            }
            // With the Trash among the apps nothing is at the end.
            DockSettings.trashSlot = 0
            verify(!space("rest").visible)
        }

        // The end of the space stays under the pointer.
        function test_pullingTheSpaceSetsTheMargin_data() {
            return [
                { tag: "one, by its handle", rest: false, handle: true },
                { tag: "one, by its space", rest: false, handle: false },
                { tag: "both, by the handle", rest: true, handle: true },
                { tag: "both, by the space", rest: true, handle: false },
            ]
        }
        function test_pullingTheSpaceSetsTheMargin(data) {
            DockSettings.showTrash = data.rest
            DockSettings.separateRest = data.rest
            DockSettings.separateLaunchers = true
            awaitStill()
            const size = stage.layout.size
            const from = data.handle ? centre(control("Space around dividers"))
                : space("launchers").mapToItem(root, space("launchers").width / 2 + 8, 20)
            drag(from, Qt.point(from.x + 15, from.y))
            fuzzyCompare(DockSettings.dividerMargin, 27 + 15 / size * 100, 2)
            verify(DockSettings.separateLaunchers, "the pull counted as a click")
        }

        function test_separateMarginsAreKept() {
            Object.assign(DockSettings, { separateLaunchers: true, separateRest: true, showTrash: true, dividerMargin: 40 })
            const row = T.findFirst(page, o => o.text === "Set each divider separately" && o.toggled !== undefined)
            row.toggled(true)
            compare([DockSettings.launchersDividerMargin, DockSettings.restDividerMargin], [40, 40])
            control("Space around the divider before the end").moved(60)
            compare([DockSettings.dividerMargin, DockSettings.launchersDividerMargin, DockSettings.restDividerMargin], [40, 40, 60])
            row.toggled(false)
            verify(control("Space around dividers"))
            row.toggled(true)
            compare(DockSettings.restDividerMargin, 60)
        }

        // The default is a choice like any other.
        function test_separateMarginsOfTheDefaultAreKept() {
            Object.assign(DockSettings, { separateLaunchers: true, separateRest: true, showTrash: true, dividerMargin: 40 })
            const row = T.findFirst(page, o => o.text === "Set each divider separately" && o.toggled !== undefined)
            row.toggled(true)
            DockSettings.launchersDividerMargin = 27
            DockSettings.restDividerMargin = 27
            row.toggled(false)
            row.toggled(true)
            compare([DockSettings.launchersDividerMargin, DockSettings.restDividerMargin], [27, 27])
        }

        function test_cardsTurnItemsOnAndOff_data() {
            return [
                { tag: "App menu", key: "appMenuEnabled" },
                { tag: "Recent apps", key: "showRecentApps", item: "recent" },
                { tag: "Players", key: "backgroundPlayers", item: "player" },
                { tag: "Minimized windows", key: "showMinimizedWindows", item: "window" },
                { tag: "Trash", key: "showTrash" },
            ]
        }
        function test_cardsTurnItemsOnAndOff(data) {
            const shown = () => item(data.item ?? data.tag) !== null
            verify(!shown())
            card(data.tag).activate()
            compare(DockSettings[data.key], true)
            tryVerify(shown)
            verify(card(data.tag).checked)
            stage.remove(item(data.item ?? data.tag).dockItem)
            compare(DockSettings[data.key], false)
            verify(!card(data.tag).checked)
        }

        // --- Folders ---

        // As MultiDockManager does with the real settings.
        Connections {
            target: DockSettings
            function onDockFoldersChanged() { DockModel.stacks.fill(DockSettings.dockFolders) }
        }

        function test_foldersAreArrangedOnTheStage() {
            DockSettings.showTrash = true
            DockSettings.dockFolders = ["file:///a", "file:///b view=list", "file:///c.txt file"]
            tryVerify(() => order().slice(-4).join() === "a,b,c.txt,Trash")
            awaitStill()

            // Among each other, never past the Trash or among the apps.
            drag(centre(item("a")), Qt.point(centre(item("Trash")).x, centre(item("a")).y))
            compare(DockSettings.dockFolders, ["file:///b view=list", "file:///c.txt file", "file:///a"])
            awaitStill()
            drag(centre(item("a")), Qt.point(centre(item("dolphin") ?? item("pinned")).x, centre(item("a")).y))
            compare(DockSettings.dockFolders, ["file:///a", "file:///b view=list", "file:///c.txt file"])
            awaitStill()
            // The Trash stays behind them.
            drag(centre(item("Trash")), Qt.point(centre(item("b")).x, centre(item("b")).y))
            compare(DockSettings.trashSlot, -1)
            awaitStill()

            item("c.txt").forceActiveFocus()
            keyClick(Qt.Key_Left, Qt.ControlModifier)
            compare(DockSettings.dockFolders, ["file:///a", "file:///c.txt file", "file:///b view=list"])
            keyClick(Qt.Key_Delete)
            compare(DockSettings.dockFolders, ["file:///a", "file:///b view=list"])
            awaitStill()
            const off = centre(item("a"))
            drag(off, Qt.point(off.x, off.y - 120))
            compare(DockSettings.dockFolders, ["file:///b view=list"])
            compare(DockSettings.pinnedLaunchers, urls(pins))
        }

        // The options follow the folder, not its place.
        function test_viewIsThatOfTheChosenFolder() {
            verify(!card("List").visible)
            DockSettings.dockFolders = ["file:///a", "file:///b view=list", "file:///c.txt file"]
            tryVerify(() => card("Automatic").visible && card("Automatic").checked, 1000, "the first folder")
            item("b").forceActiveFocus()
            tryVerify(() => card("List").checked)
            item("c.txt").forceActiveFocus()
            verify(card("List").checked, "a file has no view")
            DockSettings.dockFolders = ["file:///b view=list", "file:///a"]
            tryVerify(() => card("List").checked)
            card("Grid").activate()
            compare(DockSettings.dockFolders, ["file:///b view=grid", "file:///a"])
            tryVerify(() => card("Grid").checked)
            DockSettings.dockFolders = []
            tryVerify(() => !card("Grid").visible)
        }

        function test_pickedFolderIsAddedAndChosen() {
            DockSettings.dockFolders = ["file:///a"]
            SettingsWindow.pickedForDock("file:///b", true)
            compare(DockSettings.dockFolders, ["file:///a", "file:///b"])
            compare(stage.folder.name, "b")
            SettingsWindow.pickedForDock("file:///b", true)
            compare(DockSettings.dockFolders.length, 2)
            SettingsWindow.pickedForDock("file:///c.txt", false)
            compare(DockSettings.dockFolders[2], "file:///c.txt file")
            compare(stage.folder.name, "b")

            SettingsWindow.trashAvailable = false
            verify(!card("Add a folder…").available)
}

        // Minimized windows stand in front of the Trash wherever that is put.
        function test_minimizedWindowsAreInFrontOfTheTrash() {
            Object.assign(DockSettings, { showTrash: true, appMenuEnabled: true, appMenuPosition: 1, showMinimizedWindows: true, separateRest: true })
            awaitStill()
            compare(stage.zones.end.map(o => o.kind), ["window", "trash", "menu"])
            const trash = stage.zones.end[1]
            verify(!stage.canStep(trash, 1))
            stage.step(trash, -1)
            verify(DockSettings.trashSlot >= 0)
            compare(stage.zones.end.map(o => o.kind), ["window", "menu"])
            stage.step(stage.zones.pinned.find(o => o.kind === "trash"), 1)
            compare(DockSettings.trashSlot, -1)
            compare(stage.zones.end.map(o => o.kind), ["window", "trash", "menu"])
        }

        function test_foldersAreInFrontOfMinimizedWindows() {
            Object.assign(DockSettings, { showTrash: true, appMenuEnabled: true, appMenuPosition: 1, showMinimizedWindows: true })
            DockSettings.dockFolders = ["file:///a", "file:///b"]
            awaitStill()
            const kinds = () => stage.zones.end.map(o => o.kind)
            compare(kinds(), ["stack", "stack", "window", "trash", "menu"])
            // No further than the last folder.
            const b = stage.zones.end[1]
            verify(!stage.canStep(b, 1))
            stage.step(b, -1)
            compare(DockSettings.dockFolders, ["file:///b", "file:///a"])
            // Trash comes back behind both.
            stage.step(stage.zones.end.find(o => o.kind === "trash"), -1)
            verify(DockSettings.trashSlot >= 0)
            compare(kinds(), ["stack", "stack", "window", "menu"])
            stage.step(stage.zones.pinned.find(o => o.kind === "trash"), 1)
            compare(kinds(), ["stack", "stack", "window", "trash", "menu"])
            // Each goes by itself.
            card("Minimized windows").activate()
            compare(kinds(), ["stack", "stack", "trash", "menu"])
            compare(DockSettings.dockFolders, ["file:///b", "file:///a"])
        }

        function test_pickerPinsAnApp() {
            DockSettings.pinnedLaunchers = ["applications:org.kde.dolphin.desktop"]
            card("Pin an app…").activate()
            const entries = () => T.findAll(root.Window.window.contentItem, o => o.clicked !== undefined && o.modelData?.launcher !== undefined && o.visible)
            tryVerify(() => entries().length > 0)
            verify(!entries().some(entry => entry.text === "Dolphin")) // pinned already
            entries().find(entry => entry.text === "Konsole").clicked()
            compare(DockSettings.pinnedLaunchers, ["applications:org.kde.dolphin.desktop", "applications:org.kde.konsole.desktop"])
        }

        // Pinned in the dock while the list was open, or for some activities only.
        function test_noAppIsPinnedTwice() {
            const konsole = "applications:org.kde.konsole.desktop"
            for (const pinned of [konsole, "[some-activity]\n" + konsole]) {
                DockSettings.pinnedLaunchers = [pinned]
                page.pin(konsole)
                compare(DockSettings.pinnedLaunchers, [pinned])
            }
        }

        function test_trashIsNotOfferedInAFlatpak() {
            DockSettings.showTrash = true
            verify(card("Trash").checked)
            SettingsWindow.trashAvailable = false
            verify(!card("Trash").available && !card("Trash").checked)
            verify(card("Trash").unavailableReason.includes("Flatpak"))
            tryVerify(() => item("Trash") === null)
        }

        function test_recentAppsArePicturedAndExcluded() {
            const excluded = T.findFirst(page, o => o.settingName === "Apps not to keep")
            const recent = () => T.findAll(stage, o => o.dockItem?.kind === "recent").length
            verify(!control("Recent apps to keep") && !excluded.visible)
            compare(recent(), 0)
            DockSettings.showRecentApps = true
            const handle = control("Recent apps to keep")
            verify(handle && excluded.visible)
            tryVerify(() => recent() === 3)
            const x = handle.centerX
            handle.moved(5)
            compare(DockSettings.recentAppsCount, 5)
            compare(recent(), 5)
            tryVerify(() => handle.centerX > x)
            control("Number of recent apps").moved(2)
            compare(recent(), 2)

            // Also when the usual examples are all pinned.
            DockSettings.pinnedLaunchers = urls(["dolphin", "konsole", "kate", "firefox", "systemsettings", "gwenview", "okular", "kcalc", "elisa", "ark", "kwrite"])
            DockSettings.recentAppsCount = 10
            tryVerify(() => recent() === 10)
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
    }
}
