// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Running indicators, badges, attention and accessible state of DockItem,
// driven by task model roles and notification sources.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "TestUtils.js" as T

// TestCase is an invisible Item: visual fixtures live under `stage`, a visible
// sibling, so effective visibility, layout and pointer delivery are real.
Item {
    id: root
    width: 800
    height: 200

    Item {
        id: stage
        anchors.fill: parent
    }

    TestCase {
        id: tc
        name: "DockItemIndicators"
        when: windowShown

        Component {
            id: rowComponent
            DockItemRow {}
        }

        function init() {
            KremaMocks.resetAll()
        }

        // Unity LauncherEntry state is keyed by the task's launcher URL.
        readonly property string launcherUrl: "applications:org.kde.dolphin.desktop"

        function makeItem(roles) {
            DockModel.tasksModel.addTask(Object.assign({ display: "Dolphin", AppId: "org.kde.dolphin", LauncherUrlWithoutIcon: launcherUrl }, roles))
            let row = createTemporaryObject(rowComponent, stage)
            verify(row)
            tryCompare(row, "count", 1)
            return row.itemAt(0)
        }
        function makeSlackItem(roles) {
            return makeItem(Object.assign({
                display: "Slack",
                AppId: "slack",
                LauncherUrlWithoutIcon: "applications:slack.desktop",
                IsWindow: true
            }, roles || {}))
        }

        function discordFamilyApps() {
            return [
                { tag: "discord", appId: "discord", name: "Discord",
                  unreadTitle: "• Discord - #general", mentionTitle: "(3) Discord - #general" },
                { tag: "vesktop", appId: "vesktop", name: "Vesktop",
                  unreadTitle: "• Discord | #general", mentionTitle: "(3) Discord | #general" },
                { tag: "webcord", appId: "webcord", name: "WebCord",
                  unreadTitle: "*WebCord", mentionTitle: "[3] WebCord" },
            ]
        }

        function makeDiscordFamilyItem(app, roles) {
            return makeItem(Object.assign({
                display: app.name,
                AppId: app.appId,
                LauncherUrlWithoutIcon: "applications:" + app.appId + ".desktop",
                IsWindow: true
            }, roles || {}))
        }

        function mattermostApps() {
            return [
                { tag: "mattermost", appId: "mattermost" },
                { tag: "mattermost-desktop", appId: "mattermost-desktop" },
                { tag: "com.mattermost.desktop", appId: "com.mattermost.desktop" },
            ]
        }

        function makeMattermostItem(app) {
            return makeItem({
                display: "Mattermost",
                AppId: app.appId,
                LauncherUrlWithoutIcon: "applications:" + app.appId + ".desktop",
                IsWindow: true
            })
        }
        function telegramApps() {
            return [
                { tag: "org-telegram-desktop", appId: "org.telegram.desktop", name: "Telegram" },
                { tag: "telegram", appId: "telegram", name: "Telegram" },
                { tag: "telegram-desktop", appId: "telegram-desktop", name: "Telegram" },
                { tag: "telegramdesktop", appId: "telegramdesktop", name: "Telegram" },
            ]
        }

        function makeTelegramItem(app, roles, children) {
            let item = makeItem(Object.assign({
                display: app.name,
                AppId: app.appId,
                LauncherUrlWithoutIcon: "applications:" + app.appId + ".desktop",
                IsWindow: true
            }, roles || {}))
            for (let child of (children || []))
                DockModel.tasksModel.addChildTask(0, child)
            return item
        }

        function dockEdges() {
            return [
                { tag: "top", edge: 0 },
                { tag: "bottom", edge: 1 },
                { tag: "left", edge: 2 },
                { tag: "right", edge: 3 },
            ]
        }

        function makeBadgedItem(roles) {
            // Geometry assertions must not sample a notification bounce.
            DockSettings.attentionAnimation = 0
            let item = makeItem(roles || { IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", 5)
            tryCompare(item, "_badgeCount", 5)
            verify(T.iconImage(item), "icon image not found")
            verify(T.badge(item), "badge not found")
            verify(T.badgeLabel(item), "badge label not found")
            return item
        }

        function verifyBadgeCorner(item, onLeft) {
            let icon = T.iconImage(item)
            let badge = T.badge(item)
            let expectedX = () => onLeft ? icon.x - badge.width * 0.2
                                        : icon.x + icon.width - badge.width * 0.8
            tryVerify(() => Math.abs(badge.x - expectedX()) < 0.01
                && Math.abs(badge.y - (icon.y - badge.height * 0.2)) < 0.01,
                T.hangLimit, "badge did not anchor to the expected icon corner")
            fuzzyCompare(badge.x, expectedX(), 0.01)
            fuzzyCompare(badge.y, icon.y - badge.height * 0.2, 0.01)
        }

        // --- Running indicator dots ---

        function test_dotCountFollowsWindowCount_data() {
            return [
                { tag: "launcher", roles: { IsWindow: false }, dots: 0 },
                { tag: "one-window", roles: { IsWindow: true, ChildCount: 0 }, dots: 1 },
                { tag: "two-windows", roles: { IsWindow: true, ChildCount: 2 }, dots: 2 },
                { tag: "three-windows", roles: { IsWindow: true, ChildCount: 3 }, dots: 3 },
                { tag: "capped-at-three", roles: { IsWindow: true, ChildCount: 7 }, dots: 3 },
            ]
        }

        function test_dotCountFollowsWindowCount(data) {
            let item = makeItem(data.roles)
            tryCompare(T.indicatorDots(item), "length", data.dots)
        }

        function test_dotsUpdateWhenModelRolesChange() {
            let item = makeItem({ IsWindow: false })
            compare(T.indicatorDots(item).length, 0)
            DockModel.tasksModel.setTaskData(0, "IsWindow", true)
            tryVerify(() => T.indicatorDots(item).length === 1)
            DockModel.tasksModel.setTaskData(0, "ChildCount", 2)
            tryVerify(() => T.indicatorDots(item).length === 2)
            DockModel.tasksModel.setTaskData(0, "IsWindow", false)
            tryVerify(() => T.indicatorDots(item).length === 0)
        }

        function test_activeWindowHasLargerDot() {
            let item = makeItem({ IsWindow: true, IsActive: false })
            let dot = T.indicatorDots(item)[0]
            compare(dot.width, 3)
            DockModel.tasksModel.setTaskData(0, "IsActive", true)
            tryCompare(T.indicatorDots(item)[0], "width", 4)
        }

        function test_minimizedWindowDimsDot() {
            let item = makeItem({ IsWindow: true })
            tryCompare(T.indicatorDots(item)[0], "opacity", 0.8)
            DockModel.tasksModel.setTaskData(0, "IsMinimized", true)
            tryCompare(T.indicatorDots(item)[0], "opacity", 0.4)
        }

        function test_indicatorDotCenteredInIndicatorSpace_data() {
            let rows = []
            for (let edge of dockEdges()) {
                for (let active of [false, true])
                    rows.push({ tag: edge.tag + (active ? "-active" : "-inactive"),
                                edge: edge.edge, active: active })
            }
            return rows
        }

        function test_indicatorDotCenteredInIndicatorSpace(data) {
            DockView.edge = data.edge
            let item = makeItem({ IsWindow: true, IsActive: data.active })
            tryVerify(() => T.indicatorDots(item).length === 1)
            let dot = T.indicatorDots(item)[0]
            let icon = T.iconImage(item)
            verify(icon)
            compare(dot.width, data.active ? 4 : 3)
            compare(dot.height, data.active ? 4 : 3)
            let p = dot.mapToItem(item, 0, 0)
            let iconClearance, edgeClearance
            switch (data.edge) {
            case 0:
                iconClearance = icon.y - p.y - dot.height
                edgeClearance = p.y
                break
            case 1:
                iconClearance = p.y - icon.y - icon.height
                edgeClearance = item.height - p.y - dot.height
                break
            case 2:
                iconClearance = icon.x - p.x - dot.width
                edgeClearance = p.x
                break
            case 3:
                iconClearance = p.x - icon.x - icon.width
                edgeClearance = item.width - p.x - dot.width
                break
            }
            if (data.active) {
                compare(iconClearance, 2)
                compare(edgeClearance, 2)
            } else {
                verify(iconClearance >= 2 && iconClearance <= 3,
                       "inactive dot clearance from icon: " + iconClearance)
                verify(edgeClearance >= 2 && edgeClearance <= 3,
                       "inactive dot clearance from screen edge: " + edgeClearance)
                compare(iconClearance + edgeClearance, 5)
            }
        }

        // Distance of `dot` from the panel's screen edge side in `frame`.
        function edgeClearance(dot, frame, edge) {
            let p = dot.mapToItem(frame, 0, 0, dot.width, dot.height)
            return edge === 0 ? p.y : edge === 1 ? frame.height - p.y - p.height
                : edge === 2 ? p.x : frame.width - p.x - p.width
        }

        function test_dotsKeepClearOfPanelBorder_data() {
            return test_indicatorDotCenteredInIndicatorSpace_data()
        }
        function test_dotsKeepClearOfPanelBorder(data) {
            DockView.edge = data.edge
            let item = makeItem({ IsWindow: true, IsActive: data.active })
            tryVerify(() => T.indicatorDots(item).length === 1)
            let dot = T.indicatorDots(item)[0]
            let rest = edgeClearance(dot, item, data.edge)
            DockSettings.borderEnabled = true
            for (let width = 1; width <= 6; ++width) {
                DockSettings.borderWidth = width
                // The item ends at the panel's edge.
                compare(edgeClearance(dot, item, data.edge), Math.max(rest, width + 1), "border " + width)
            }
        }

        function test_dotsMakeWayForBadgeInsideBorder_data() {
            let rows = []
            for (let edge of dockEdges()) {
                for (let position of [0, 1, 2]) {
                    for (let mode of [0, 1]) {
                        for (let size of [24, 64]) {
                            rows.push({ tag: edge.tag + "-position-" + position + (mode ? "-dot-" : "-number-") + size,
                                        edge: edge.edge, position: position, mode: mode, size: size })
                        }
                    }
                }
            }
            return rows
        }
        function test_dotsMakeWayForBadgeInsideBorder(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = T.badgeSlots[data.position]
            Decorations.badge.style = T.badgeStyles[data.mode]
            DockSettings.iconSize = data.size
            let item = makeBadgedItem({ IsWindow: true, IsActive: true, ChildCount: 3 })
            tryVerify(() => T.indicatorDots(item).length === 3)
            let dots = T.indicatorDots(item)
            let badge = T.badge(item)
            verify(badge.visible)
            let boxes = () => dots.map(dot => dot.mapToItem(item, 0, 0, dot.width, dot.height))
            let rest = JSON.stringify(boxes())
            DockSettings.borderEnabled = true
            for (let width = 1; width <= 6; ++width) {
                DockSettings.borderWidth = width
                waitForRendering(item, 200)
                let vertical = data.edge > 1
                let now = boxes()
                if (width === 1) compare(JSON.stringify(now), rest, "1 px already clears")
                for (let box of now) {
                    verify(box.x + box.width <= badge.x + 0.001 || box.x >= badge.x + badge.width - 0.001
                           || box.y + box.height <= badge.y + 0.001 || box.y >= badge.y + badge.height - 0.001, "border " + width + ": dot " + box + " under the badge")
                }
                for (let i = 0; i < 3; ++i) {
                    let start = vertical ? now[i].y - T.iconImage(item).y : now[i].x - T.iconImage(item).x
                    verify(start >= -0.001 && start + now[i].width <= data.size + 0.001, "border " + width + ": dot outside the icon's length")
                    if (i > 0) verify((vertical ? now[i].y - now[i - 1].y : now[i].x - now[i - 1].x) >= now[i].width + 1, "border " + width + ": dots run together")
                }
                verify(edgeClearance(dots[0], item, data.edge) >= width + 1)
            }
            DockSettings.borderEnabled = false
            tryVerify(() => JSON.stringify(boxes()) === rest, T.hangLimit, "no change without a border")
            DockSettings.borderEnabled = true
            NotificationTracker.setUnread("org.kde.dolphin", 0)
            tryVerify(() => !badge.visible)
            let icon = T.iconImage(item)
            tryVerify(() => {
                let first = boxes()[0], last = boxes()[2]
                return data.edge > 1 ? first.y - icon.y === icon.y + data.size - last.y - last.height
                                     : first.x - icon.x === icon.x + data.size - last.x - last.width
            }, T.hangLimit, "centred without a badge")
        }

        // The tray's overlay icon sits on the bottom right corner.
        function test_dotsMakeWayForOverlayIconInsideBorder_data() {
            return [{ tag: "bottom", edge: 1 }, { tag: "right", edge: 3 }]
        }
        function test_dotsMakeWayForOverlayIconInsideBorder(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = 24
            DockSettings.borderEnabled = true
            DockSettings.borderWidth = 6
            let item = makeItem({ IsWindow: true, IsActive: true, ChildCount: 3 })
            tryVerify(() => T.indicatorDots(item).length === 3)
            NotificationTracker.setSniMetadata("org.kde.dolphin", { overlayIconName: "mail-unread" })
            let overlay = T.sniBadgeIcon(item)
            tryVerify(() => overlay.visible)
            tryVerify(() => T.indicatorDots(item).every(dot => {
                let box = dot.mapToItem(item, 0, 0, dot.width, dot.height)
                return data.edge === 1 ? box.x + box.width <= overlay.x : box.y + box.height <= overlay.y
            }), T.hangLimit, "a dot lies under the overlay icon")
        }

        function test_borderLiftsDotsOnlyAsFarAsNeeded() {
            // A smaller icon already keeps its dots away from the edge.
            DockSettings.iconSize = 64
            DockSettings.iconScale = 0.8
            let item = makeItem({ IsWindow: true, IsActive: true })
            tryVerify(() => T.indicatorDots(item).length === 1)
            let dot = T.indicatorDots(item)[0]
            let rest = edgeClearance(dot, item, DockView.edge)
            verify(rest >= 7)
            DockSettings.borderEnabled = true
            DockSettings.borderWidth = 6
            compare(edgeClearance(dot, item, DockView.edge), rest)
        }

        function test_miniDockDotsKeepClearOfPanelBorder_data() {
            return dockEdges()
        }
        function test_miniDockDotsKeepClearOfPanelBorder(data) {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let mini = createTemporaryObject(comp, stage, {
                unit: 2, edge: data.edge, floating: false, apps: [{ name: "Konsole", icon: "utilities-terminal", state: "active", badge: 0 }]
            })
            verify(mini)
            let dot = T.indicatorDots(mini)[0]
            verify(dot, "no dot")
            let rest = edgeClearance(dot, mini, data.edge)
            DockSettings.borderEnabled = true
            for (let width = 1; width <= 6; ++width) {
                DockSettings.borderWidth = width
                fuzzyCompare(edgeClearance(dot, mini, data.edge), Math.max(rest, 2 * (width + 1)), 0.01, "border " + width)
            }
        }

        function test_iconPositionStationaryAcrossWindowTransitions_data() {
            return dockEdges()
        }

        function test_iconPositionStationaryAcrossWindowTransitions(data) {
            DockView.edge = data.edge
            let item = makeItem({ IsWindow: false, IsLauncher: true })
            let icon = T.iconImage(item)
            verify(icon)
            let initial = icon.mapToItem(stage, 0, 0)
            for (let isWindow of [true, false]) {
                DockModel.tasksModel.setTaskData(0, "IsWindow", isWindow)
                tryVerify(() => T.indicatorDots(item).length === (isWindow ? 1 : 0))
                let position = icon.mapToItem(stage, 0, 0)
                compare(position.x, initial.x)
                compare(position.y, initial.y)
            }
        }

        // --- Window count (Running indicator: Number) ---

        function windowCount(item) {
            return T.named(item, "windowCount")
        }

        function countText(item) {
            let pill = windowCount(item)
            return pill ? T.findFirst(pill, o => o.objectName === "windowCountLabel").text : ""
        }

        function test_windowCountShowsGroupSize_data() {
            return [
                { tag: "launcher", roles: { IsWindow: false }, text: "" },
                { tag: "startup", roles: { IsWindow: false, IsStartup: true }, text: "" },
                { tag: "one-window", roles: { IsWindow: true, ChildCount: 0 }, text: "1" },
                { tag: "nine", roles: { IsWindow: true, ChildCount: 9 }, text: "9" },
                { tag: "twelve", roles: { IsWindow: true, ChildCount: 12 }, text: "12" },
                { tag: "overflow", roles: { IsWindow: true, ChildCount: 100 }, text: "99+" },
            ]
        }

        function test_windowCountShowsGroupSize(data) {
            Decorations.windows.style = Decoration.Number
            let item = makeItem(data.roles)
            compare(countText(item), data.text)
            compare(T.indicatorDots(item).length, 0)
        }

        function test_windowCountFollowsWindowsAndSetting() {
            let item = makeItem({ IsWindow: true })
            compare(windowCount(item), null)
            Decorations.windows.style = Decoration.Number
            tryVerify(() => countText(item) === "1")
            compare(T.indicatorDots(item).length, 0)
            DockModel.tasksModel.setTaskData(0, "ChildCount", 2)
            tryVerify(() => countText(item) === "2")
            DockModel.tasksModel.setTaskData(0, "ChildCount", 0)
            tryVerify(() => countText(item) === "1")
            DockModel.tasksModel.setTaskData(0, "IsWindow", false)
            tryVerify(() => windowCount(item) === null)
            DockModel.tasksModel.setTaskData(0, "IsWindow", true)
            Decorations.windows.style = Decoration.Dots
            tryVerify(() => windowCount(item) === null)
            tryVerify(() => T.indicatorDots(item).length === 1)
        }

        // Independent of the notification badge: neither hides or changes the
        // other.
        function test_windowCountIndependentOfBadge() {
            Decorations.windows.style = Decoration.Number
            let item = makeBadgedItem({ IsWindow: true, ChildCount: 3 })
            compare(T.badgeLabel(item).text, "5")
            compare(countText(item), "3")
            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            tryVerify(() => !T.badge(item).visible)
            compare(countText(item), "3")
        }

        function test_windowCountStaysInsideItem_data() {
            let rows = []
            for (let edge of dockEdges()) {
                for (let size of [24, 48, 64, 96]) {
                    for (let iconScale of [1.0, 0.7])
                        rows.push({ tag: edge.tag + "-" + size + "-" + iconScale, edge: edge.edge, size: size, iconScale: iconScale })
                }
            }
            return rows
        }

        // The pill must not grow the dock, must stay on the screen-edge side
        // and must keep clear of the progress bar.
        function test_windowCountStaysInsideItem(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = data.size
            DockSettings.iconScale = data.iconScale
            let item = makeItem({ IsWindow: true, ChildCount: 12 })
            let size = Qt.size(item.width, item.height)
            Decorations.windows.style = Decoration.Number
            LauncherEntryTracker.setEntry(launcherUrl, { progress: 50, progressVisible: true })
            tryVerify(() => T.progressBar(item).visible && windowCount(item) !== null)
            compare(Qt.size(item.width, item.height), size)

            let pill = windowCount(item)
            let p = pill.mapToItem(item, 0, 0)
            verify(p.x >= 0 && p.x + pill.width <= item.width, "x " + p.x + " width " + pill.width)
            verify(p.y >= 0 && p.y + pill.height <= item.height, "y " + p.y + " height " + pill.height)

            let near = [p.y, item.height - p.y - pill.height, p.x, item.width - p.x - pill.width][data.edge]
            compare(near, pill.edgeMargin)

            let bar = T.progressBar(item)
            let b = bar.mapToItem(item, 0, 0)
            verify(b.y >= p.y + pill.height || b.y + bar.height <= p.y, "count overlaps the progress bar")
        }

        // Bounds of the drawn digits in `target` coordinates, without the font's
        // line spacing above and below them.
        function digitBounds(pill, target) {
            let label = T.findFirst(pill, o => o.objectName === "windowCountLabel")
            let inset = Math.max(0, (label.height - label.font.pixelSize * 0.72) / 2)
            return label.mapToItem(target, 0, inset, label.width, label.height - 2 * inset)
        }

        function overlap(a, b) {
            return Math.min(Math.min(a.x + a.width, b.x + b.width) - Math.max(a.x, b.x),
                            Math.min(a.y + a.height, b.y + b.height) - Math.max(a.y, b.y))
        }

        function test_windowCountClearOfBadge_data() {
            let rows = []
            for (let edge of dockEdges()) {
                for (let position of [0, 1, 2]) {
                    for (let size of [24, 32, 64]) {
                        for (let iconScale of [1.0, 0.7])
                            rows.push({ tag: edge.tag + "-pos" + position + "-" + size + "-" + iconScale,
                                        edge: edge.edge, position: position, size: size, iconScale: iconScale })
                    }
                }
            }
            return rows
        }

        // Neither the notification badge nor the StatusNotifier overlay icon
        // may cover the digits.
        function test_windowCountClearOfBadge(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = T.badgeSlots[data.position]
            DockSettings.iconSize = data.size
            DockSettings.iconScale = data.iconScale
            DockSettings.iconSpacing = 0
            Decorations.windows.style = Decoration.Number
            let item = makeBadgedItem({ IsWindow: true, ChildCount: 12 })
            let pill = windowCount(item)
            let badge = T.badge(item)
            tryVerify(() => badge.visible)
            let digits = digitBounds(pill, item)
            verify(overlap(digits, badge.mapToItem(item, 0, 0, badge.width, badge.height)) <= 0,
                   "badge covers the digits by " + overlap(digits, badge.mapToItem(item, 0, 0, badge.width, badge.height)))
            let sni = T.sniBadgeIcon(item)
            NotificationTracker.setSniMetadata("org.kde.dolphin", { overlayIconName: "mail-unread" })
            tryVerify(() => sni.visible)
            digits = digitBounds(pill, item)
            verify(overlap(digits, sni.mapToItem(item, 0, 0, sni.width, sni.height)) <= 0,
                   "overlay icon covers the digits")
        }

        function test_windowCountBadgeAndProgressOnSideDocks_data() {
            return test_windowCountClearOfBadge_data().filter(row => row.edge >= 2)
        }

        // The badge pushes the count towards the progress bar.
        function test_windowCountBadgeAndProgressOnSideDocks(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = T.badgeSlots[data.position]
            DockSettings.iconSize = data.size
            DockSettings.iconScale = data.iconScale
            DockSettings.iconSpacing = 0
            Decorations.windows.style = Decoration.Number
            let item = makeBadgedItem({ IsWindow: true, ChildCount: 12 })
            LauncherEntryTracker.setEntry(launcherUrl, { count: 5, countVisible: true, progress: 50, progressVisible: true })
            let pill = windowCount(item)
            let badge = T.badge(item)
            let bar = T.progressBar(item)
            tryVerify(() => badge.visible && bar.visible)
            let bounds = o => o.mapToItem(item, 0, 0, o.width, o.height)
            verify(overlap(bounds(pill), bounds(bar)) <= 0.001, "count covers the progress bar by " + overlap(bounds(pill), bounds(bar)))
            verify(overlap(digitBounds(pill, item), bounds(badge)) <= 0, "badge covers the digits")
            let icon = T.iconImage(item)
            verify(bounds(bar).y + bar.height <= bounds(icon).y + icon.height, "progress bar leaves the icon")
        }

        function test_windowCountFitsInPlacePitch_data() {
            let rows = []
            for (let edge of dockEdges()) {
                // The fixture row is horizontal; the preview covers side docks.
                for (let mini of edge.edge < 2 ? [false, true] : [true])
                    rows.push({ tag: edge.tag + (mini ? "-preview" : "-dock"), edge: edge.edge, mini: mini })
            }
            return rows
        }

        // The digits contrast with the pill from the first frame of a state
        // change; a fading pill would blank them on every focus change.
        function test_windowCountReadableWhileStateChanges() {
            Decorations.windows.style = Decoration.Number
            let item = makeItem({ IsWindow: true, IsActive: true })
            let pill = windowCount(item)
            let label = T.findFirst(pill, o => o.objectName === "windowCountLabel")
            let luma = c => 0.299 * c.r + 0.587 * c.g + 0.114 * c.b
            for (let state of [["IsActive", false], ["IsMinimized", true], ["IsActive", true], ["IsActive", false], ["IsMinimized", false]]) {
                wait(250)
                DockModel.tasksModel.setTaskData(0, state[0], state[1])
                verify(Math.abs(luma(pill.color) - luma(label.color)) > 0.3, state + ": " + pill.color + " on " + label.color)
            }
        }

        // Switching to Number shows the state that built up in Dots mode.
        function test_windowCountAdoptsRunningState() {
            DockView.edge = 0
            DockSettings.iconSize = 24
            let item = makeBadgedItem({ IsWindow: true, ChildCount: 12, IsDemandingAttention: true })
            DockSettings.attentionAnimation = 5
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", false)
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryVerify(() => item._showAttentionAnim && T.badge(item).visible)
            Decorations.windows.style = Decoration.Number
            tryVerify(() => windowCount(item) !== null)
            let pill = windowCount(item)
            compare(countText(item), "12")
            verify(pill.attention)
            verify(Qt.colorEqual(pill.color, Kirigami.Theme.negativeTextColor))
            verify(overlap(digitBounds(pill, item), T.badge(item).mapToItem(item, 0, 0, T.badge(item).width, T.badge(item).height)) <= 0)
        }

        // The count keeps its place in the icon cell while the dock zooms.
        function test_windowCountSteadyWhileZooming() {
            DockView.edge = 0
            DockSettings.iconSize = 24
            Decorations.windows.style = Decoration.Number
            let item = makeBadgedItem({ IsWindow: true, ChildCount: 12 })
            tryVerify(() => T.badge(item).visible)
            let rest = windowCount(item).mapToItem(item, 0, 0).x
            for (let scale of [1.13, 1.37, 2.0]) {
                item.zoomScale = scale
                compare(windowCount(item).mapToItem(item, 0, 0).x, rest)
            }
        }

        // The MiniDock properties MiniDockDecorations reads; MiniDock itself
        // zooms only with the SettingsWindow backend.
        Component {
            id: previewDockComponent
            Item {
                property var look: Decorations
                property int edge: 1
                readonly property bool vertical: edge >= 2
                property real unit: 1
                property real iconSize: 24
                property real iconSpacing: 0
                property real iconScale: 1.0
                property real maxZoomFactor: 2.0
                property int zoomStyle: 1
                property color _dotColor: "white"
                property color _minimizedDotColor: "gray"
                property bool _clearPanel: false
            }
        }

        // In place zoom magnifies items at an unchanged pitch.
        function test_windowCountFitsInPlacePitch(data) {
            DockView.edge = data.edge
            Decorations.windows.style = Decoration.Number
            DockSettings.iconSize = 24
            DockSettings.iconSpacing = 0
            DockSettings.maxZoomFactor = 2.0
            DockSettings.zoomStyle = 1
            let pills = []
            let target = null
            if (data.mini) {
                let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDockDecorations.qml"))
                compare(comp.status, Component.Ready, comp.errorString())
                target = createTemporaryObject(previewDockComponent, stage, { edge: data.edge })
                for (let i = 0; i < 3; ++i) {
                    let slot = createTemporaryObject(comp, target, {
                        miniDock: target, windowState: "inactive", windowCount: 12, zoomScale: 2.0,
                        iconX: target.vertical ? 0 : i * 24 - 12, iconY: target.vertical ? i * 24 - 12 : 0
                    })
                    pills.push(T.findFirst(slot, o => o.objectName === "windowCount"))
                }
            } else {
                for (let i = 0; i < 3; ++i)
                    DockModel.tasksModel.addTask({ display: "App" + i, AppId: "app" + i, IsWindow: true, ChildCount: 12 })
                target = createTemporaryObject(rowComponent, stage)
                tryCompare(target, "count", 3)
                for (let i = 0; i < 3; ++i) {
                    target.itemAt(i).zoomScale = 2.0
                    target.itemAt(i).indicatorPitch = 24 / 2 - 1 // as main.qml in this zoom
                    pills.push(windowCount(target.itemAt(i)))
                }
            }
            compare(pills.length, 3)
            let bounds = pill => pill.mapToItem(target, 0, 0, pill.width, pill.height)
            // A miniature has no more room for it: there it keeps its size.
            if (!data.mini)
                tryVerify(() => bounds(pills[1]).height > pills[1].height, T.hangLimit, "the hovered count is not magnified")
            for (let i = 0; i < 2; ++i)
                tryVerify(() => overlap(bounds(pills[i]), bounds(pills[i + 1])) <= 0, T.hangLimit,
                          "counts " + i + " and " + (i + 1) + " overlap")
        }

        function test_windowCountStatesDiffer() {
            Decorations.windows.style = Decoration.Number
            DockSettings.attentionAnimation = 5
            let item = makeItem({ IsWindow: true, ChildCount: 2 })
            let pill = windowCount(item)
            let inactive = pill.color.toString()
            DockModel.tasksModel.setTaskData(0, "IsActive", true)
            tryVerify(() => Qt.colorEqual(pill.color, Kirigami.Theme.textColor))
            DockModel.tasksModel.setTaskData(0, "IsActive", false)
            DockModel.tasksModel.setTaskData(0, "IsMinimized", true)
            tryVerify(() => Qt.colorEqual(pill.color, Kirigami.Theme.backgroundColor))
            verify(inactive !== pill.color.toString())
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryVerify(() => Qt.colorEqual(pill.color, Kirigami.Theme.negativeTextColor))
        }

        function test_miniDockFollowsRunningIndicator() {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let mini = createTemporaryObject(comp, stage, {
                apps: [{ icon: "utilities-terminal", state: "active", windows: 12 }]
            })
            verify(mini)
            let dots = () => T.findAll(mini, o => o.objectName === "windowDot").length
            let pill = () => T.findFirst(mini, o => o.objectName === "windowCount")
            compare(dots(), 3)
            verify(!pill())
            Decorations.windows.style = Decoration.Number
            tryVerify(() => pill() && pill().visible)
            tryVerify(() => dots() === 0)
            compare(T.findFirst(pill(), o => o.objectName === "windowCountLabel").text, "12")
        }

        function test_miniDockDotsStayInTheirSlot_data() {
            return dockEdges()
        }

        // The Position page on a 4K screen draws 24 px icons 3.6 px large.
        function test_miniDockDotsStayInTheirSlot(data) {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let app = { icon: "utilities-terminal", state: "active", windows: 3 }
            let mini = createTemporaryObject(comp, stage, {
                edge: data.edge, unit: 0.15, iconSize: 24, iconSpacing: 0, apps: [app, app]
            })
            verify(mini)
            let dots = T.findAll(mini, o => o.objectName === "windowDot")
            compare(dots.length, 6)
            let along = dots.map(dot => {
                let r = dot.mapToItem(mini, 0, 0, dot.width, dot.height)
                return mini.vertical ? [r.y, r.y + r.height] : [r.x, r.x + r.width]
            }).sort((a, b) => a[0] - b[0])
            let gaps = along.slice(1).map((range, i) => range[0] - along[i][1])
            verify(gaps.every(gap => gap > 0), "dots merge: " + gaps)
            verify(gaps[2] > gaps[1] && gaps[2] > gaps[3], "the two apps' dots read as one row: " + gaps)
        }

        // --- Badge ---

        function test_legacyConfigDefaults() {
            // The fixture leaves the new keys untouched, as a legacy config does.
            let item = makeBadgedItem()
            verifyBadgeCorner(item, false)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.highlightColor))
            verify(Qt.colorEqual(T.badgeLabel(item).color, Kirigami.Theme.highlightedTextColor))
        }

        function test_badgePositionTopRight_data() {
            return dockEdges()
        }

        function test_badgePositionTopRight(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = Decoration.TopRight
            let item = makeBadgedItem()
            verify(T.badge(item).visible)
            verifyBadgeCorner(item, false)
        }

        function test_badgePositionTopLeft_data() {
            return dockEdges()
        }

        function test_badgePositionTopLeft(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = Decoration.TopLeft
            let item = makeBadgedItem()
            verify(T.badge(item).visible)
            verifyBadgeCorner(item, true)
        }

        function test_badgePositionAuto_data() {
            return dockEdges()
        }

        function test_badgePositionAuto(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = Decoration.Auto
            let item = makeBadgedItem()
            verifyBadgeCorner(item, data.edge === 2)
            let icon = T.iconImage(item)
            if (data.edge === 2)
                verify(T.badge(item).x < icon.x)
            else
                verify(T.badge(item).x > icon.x + icon.width / 2)
        }

        function test_badgePositionDotMode_data() {
            let rows = []
            for (let edge of dockEdges()) {
                for (let position of [0, 1, 2])
                    rows.push({ tag: edge.tag + "-position-" + position,
                                edge: edge.edge, position: position })
            }
            return rows
        }

        function test_badgePositionDotMode(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = T.badgeSlots[data.position]
            Decorations.badge.style = Decoration.Dot
            let item = makeBadgedItem()
            let badge = T.badge(item)
            verify(badge.visible)
            compare(T.badgeLabel(item).visible, false)
            compare(badge.width, Math.round(DockSettings.iconSize * 0.18))
            compare(badge.height, Math.round(DockSettings.iconSize * 0.18))
            verifyBadgeCorner(item, data.position === 1 || (data.position === 2 && data.edge === 2))
        }

        function test_badgeOffModeSuppressesBadge() {
            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            let item = makeBadgedItem()
            for (let edge of dockEdges()) {
                DockView.edge = edge.edge
                for (let position of [0, 1, 2]) {
                    Decorations.badge.slot = T.badgeSlots[position]
                    compare(item._badgeCount, 5)
                    compare(T.badge(item).visible, false)
                    compare(T.badgeLabel(item).visible, false)
                }
            }
        }

        function test_sniMetadataBadgeAndAccessibleDescription() {
            let item = makeItem({ IsWindow: true })
            let icon = T.sniBadgeIcon(item)
            verify(icon)
            verify(!icon.visible)

            NotificationTracker.setSniMetadata("org.kde.dolphin", {
                title: "Dolphin File Manager",
                attentionIconName: "dialog-warning",
                overlayIconName: "mail-unread",
                toolTipTitle: "Dolphin File Manager",
                toolTipSubTitle: "2 transfers active"
            })
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            tryVerify(() => icon.visible)
            compare(icon.source, "dialog-warning")
            verify(item.accessibleDescription.indexOf("Dolphin File Manager") >= 0)
            verify(item.accessibleDescription.indexOf("2 transfers active") >= 0)
            let iconImage = T.iconImage(item)
            let badge = T.badge(item)
            verify(icon.y > iconImage.y + iconImage.height * 0.5)
            verify(badge.y < iconImage.y + iconImage.height * 0.5)

            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            NotificationTracker.setSniAttention("org.kde.dolphin", false)
            tryVerify(() => !icon.visible)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            tryVerify(() => icon.visible)
            compare(icon.source, "dialog-warning")
        }

        function test_badgePositionDynamicSwitching() {
            DockView.edge = 2
            let item = makeBadgedItem()
            let badge = T.badge(item)
            const badgeItem = badge.item
            verifyBadgeCorner(item, false)
            Decorations.badge.slot = Decoration.TopLeft
            verifyBadgeCorner(item, true)
            Decorations.badge.slot = Decoration.Auto
            verifyBadgeCorner(item, true)
            for (let edge of [0, 1, 3, 2]) {
                DockView.edge = edge
                verifyBadgeCorner(item, edge === 2)
                compare(T.badge(item).item, badgeItem, "position changes must preserve the badge object")
            }
            Decorations.badge.slot = Decoration.TopRight
            verifyBadgeCorner(item, false)
        }

        function test_badgeAccentColorMode() {
            let item = makeBadgedItem()
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.highlightColor))
            verify(Qt.colorEqual(T.badgeLabel(item).color, Kirigami.Theme.highlightedTextColor))
            Decorations.badge.backgroundColor = "#ffff00"
            tryVerify(() => Qt.colorEqual(T.badge(item).color, "#ffff00"))
            Decorations.badge.backgroundColor = ""
            tryVerify(() => Qt.colorEqual(T.badge(item).color, Kirigami.Theme.highlightColor))
            verify(Qt.colorEqual(T.badgeLabel(item).color, Kirigami.Theme.highlightedTextColor))
        }

        function test_badgeCustomColorContrast_data() {
            return [
                { tag: "default-red", hex: "#e93a40", expectedTextColor: "#ffffff" },
                { tag: "dark-blue", hex: "#1e3a5f", expectedTextColor: "#ffffff" },
                { tag: "black", hex: "#000000", expectedTextColor: "#ffffff" },
                { tag: "yellow", hex: "#ffff00", expectedTextColor: "#000000" },
                { tag: "white", hex: "#ffffff", expectedTextColor: "#000000" },
                { tag: "light-green", hex: "#a8ffb2", expectedTextColor: "#000000" },
                { tag: "trimmed", hex: "  #1e3a5f  ", expectedTextColor: "#ffffff" },
                { tag: "short-hex", hex: "#fff", expectedTextColor: "#000000" },
            ]
        }

        function test_badgeCustomColorContrast(data) {
            Decorations.badge.backgroundColor = data.hex
            let item = makeBadgedItem()
            verify(Qt.colorEqual(T.badge(item).color, data.hex.trim()))
            verify(Qt.colorEqual(T.badgeLabel(item).color, data.expectedTextColor))
        }

        function test_badgeCustomColorInvalidFallback_data() {
            return [
                { tag: "empty", hex: "" },
                { tag: "invalid-name", hex: "invalid-hex" },
                { tag: "invalid-hex", hex: "#xyz" },
                { tag: "alpha-hex", hex: "#801e3a5f" },
                { tag: "transparent-alpha-hex", hex: "#00ffffff" },
            ]
        }

        function test_badgeCustomColorInvalidFallback(data) {
            Decorations.badge.backgroundColor = data.hex
            let item = makeBadgedItem()
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.highlightColor))
        }

        function test_badgeZOrderAboveIndicatorRowOnLeftDock() {
            DockView.edge = 2
            Decorations.badge.slot = Decoration.TopLeft
            let item = makeBadgedItem({ IsWindow: true, ChildCount: 3 })
            tryVerify(() => T.indicatorDots(item).length === 3)
            let indicatorRow = T.findFirst(item, o => o.flow !== undefined)
            verify(indicatorRow, "indicator row not found")
            verifyBadgeCorner(item, true)
            verify(T.badge(item).visible)
            const loader = o => { while (o.parent.windows === undefined) o = o.parent; return o }
            verify(loader(T.badge(item).item).z > loader(indicatorRow).z)
        }

        function test_badgeRapidColorAndCountChurn() {
            let item = makeBadgedItem()
            let badge = T.badge(item)
            let colors = [
                { hex: "#e93a40", text: "#ffffff" },
                { hex: "#ffffff", text: "#000000" },
                { hex: "#1e3a5f", text: "#ffffff" },
                { hex: "#ffff00", text: "#000000" },
            ]
            for (let n = 0; n < 24; ++n) {
                let color = colors[n % colors.length]
                let count = n % 4 === 0 ? 0 : n * 7
                DockView.edge = n % 4
                Decorations.badge.slot = T.badgeSlots[n % 3]
                Decorations.badge.backgroundColor = color.hex
                NotificationTracker.setUnread("org.kde.dolphin", count)
                tryCompare(item, "_badgeCount", count)
                compare(badge.visible, count > 0)
                if (count === 0) continue
                compare(T.badgeLabel(item).text, count > 99 ? "99+" : count.toString())
                verify(Qt.colorEqual(badge.color, color.hex))
                verify(Qt.colorEqual(T.badgeLabel(item).color, color.text))
                verify(Number.isFinite(badge.x) && Number.isFinite(badge.y)
                    && Number.isFinite(badge.width) && Number.isFinite(badge.height))
                verifyBadgeCorner(item, n % 3 === 1 || (n % 3 === 2 && n % 4 === 2))
            }
        }

        // --- Slack two-tier chat badge contract ---

        function test_slackRestStateHasNoChatBadge() {
            let item = makeSlackItem()
            compare(item._chatUnreadState, 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            verify(!T.badge(item).visible)
        }

        function test_slackUnreadStateUsesLinkColorDot() {
            let item = makeSlackItem()
            NotificationTracker.setSniChat("slack", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._badgeCount, 0)
            verify(T.badge(item).isDot)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))
        }

        function test_slackMentionCountUsesNegativeColorNumericBadge() {
            let item = makeSlackItem()
            NotificationTracker.setSniChat("slack", 2, 3)
            tryCompare(item, "_chatMentionCount", 3)
            compare(item._badgeCount, 3)
            verify(T.badge(item).visible && !T.badge(item).isDot)
            compare(T.badge(item).isDot, false)
            compare(T.badgeLabel(item).text, "3")
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            let expectedText = Kirigami.ColorUtils.brightnessForColor(T.badge(item).color) === Kirigami.ColorUtils.Light
                ? "#000000" : "#ffffff"
            verify(Qt.colorEqual(T.badgeLabel(item).color, expectedText))
        }
        function test_slackChatCountPrecedesNotificationUnreadAndUnityCount() {
            let item = makeSlackItem()
            DockModel.setTaskChat(0, 2, 5)
            NotificationTracker.setUnread("slack", 9)
            compare(item._chatUnreadState, 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)

            NotificationTracker.setSniChat("slack", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._badgeCount, 0)
            verify(T.badge(item).isDot)
            compare(T.badge(item).isDot, true)

            NotificationTracker.setSniChat("slack", 2, 3)
            tryCompare(item, "_badgeCount", 3)
            compare(T.badge(item).isDot, false)
            compare(T.badgeLabel(item).text, "3")

            NotificationTracker.setSniChat("slack", 0, 0)
            tryCompare(item, "_badgeCount", 0)
            verify(!T.badge(item).visible)

            NotificationTracker.setSniChat("slack", 2, 3)
            LauncherEntryTracker.setEntry("applications:slack.desktop", {
                count: 7, countVisible: true
            })
            tryCompare(item, "_badgeCount", 7)
        }

        function test_slackChatAndUnreadBadgesAreGated() {
            let item = makeSlackItem()
            NotificationTracker.setUnread("slack", 4)
            NotificationTracker.setSniChat("slack", 2, 3)
            NotificationTracker.setBadgesEnabledForApp("slack", false)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            NotificationTracker.setBadgesEnabledForApp("slack", true)
            tryCompare(item, "_badgeCount", 3)
        }

        function test_slackChatBadgeDisplayModes() {
            let item = makeSlackItem()
            NotificationTracker.setSniChat("slack", 2, 3)
            Decorations.badge.style = Decoration.Dot
            tryCompare(item, "_badgeCount", 3)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            compare(T.badgeLabel(item).visible, false)

            NotificationTracker.setSniChat("slack", 2, 0)
            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            tryCompare(item, "_chatUnreadState", 2)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)

            NotificationTracker.setSniChat("slack", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            verify(!T.badge(item).visible)
        }

        function test_slackChatAccessibilityUsesZeroCountStateText() {
            let item = makeSlackItem()
            NotificationTracker.setSniChat("slack", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            verify(item.accessibleDescription.indexOf("Unread messages") >= 0)
            NotificationTracker.setSniChat("slack", 2, 0)
            tryCompare(item, "_chatUnreadState", 2)
            verify(item.accessibleDescription.indexOf("Mention notification") >= 0)
        }


        // --- Discord, Vesktop and WebCord chat presentation ---
        // Task fixtures pair real titles with classifier-output roles rather
        // than duplicating production DockModel's title regex in the mock.

        function test_discordFamilyTaskTitleTransitions_data() {
            return discordFamilyApps()
        }

        function test_discordFamilyTaskTitleTransitions(data) {
            let item = makeDiscordFamilyItem(data)
            compare(item._chatUnreadState, 0)
            compare(item._chatMentionCount, 0)
            verify(!T.badge(item).visible)

            DockModel.tasksModel.setTaskData(0, "display", data.unreadTitle)
            DockModel.setTaskChat(0, 1, 0)
            tryCompare(item, "displayName", data.unreadTitle)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._badgeCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            compare(T.badgeLabel(item).visible, false)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))
            verify(item.accessibleDescription.indexOf("Unread messages") >= 0)

            DockModel.tasksModel.setTaskData(0, "display", data.mentionTitle)
            DockModel.setTaskChat(0, 2, 3)
            tryCompare(item, "displayName", data.mentionTitle)
            tryCompare(item, "_chatUnreadState", 2)
            compare(item._chatMentionCount, 3)
            compare(item._badgeCount, 3)
            compare(T.badge(item).isDot, false)
            compare(T.badgeLabel(item).text, "3")
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            verify(item.accessibleDescription.indexOf("3 notifications") >= 0)

            DockModel.tasksModel.setTaskData(0, "display", data.name)
            DockModel.setTaskChat(0, 0, 0)
            tryCompare(item, "displayName", data.name)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            verify(item.accessibleDescription.indexOf("Unread messages") < 0)
            verify(item.accessibleDescription.indexOf("notifications") < 0)
        }

        function test_discordFamilySniTransitions_data() {
            return discordFamilyApps()
        }

        function test_discordFamilySniTransitions(data) {
            let item = makeDiscordFamilyItem(data)
            compare(item._chatUnreadState, 0)
            verify(!T.badge(item).visible)
            NotificationTracker.setSniChat(data.appId, 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))

            // WebCord exposes a red mention state without an exact count.
            // Discord/Vesktop obtain numeric mentions from their window titles.
            if (data.appId === "webcord") {
                NotificationTracker.setSniChat(data.appId, 2, 0)
                tryCompare(item, "_chatUnreadState", 2)
                compare(item._badgeCount, 0)
                compare(T.badge(item).isDot, true)
                verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
                verify(item.accessibleDescription.indexOf("Mention notification") >= 0)
            } else {
                NotificationTracker.setUnread(data.appId, 2)
                tryCompare(item, "_badgeCount", 2)
                compare(T.badge(item).isDot, false)
                compare(T.badgeLabel(item).text, "2")
                verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
                NotificationTracker.setUnread(data.appId, 0)
                tryCompare(item, "_badgeCount", 0)
                compare(T.badge(item).isDot, true)
                verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))

                DockModel.tasksModel.setTaskData(0, "display", data.mentionTitle)
                DockModel.setTaskChat(0, 2, 3)
                tryCompare(item, "_badgeCount", 3)
                compare(item._chatUnreadState, 2)
            }

            NotificationTracker.setSniChat(data.appId, 0, 0)
            DockModel.tasksModel.setTaskData(0, "display", data.name)
            DockModel.setTaskChat(0, 0, 0)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
        }

        function test_discordFamilyGroupedTasksAndSniUseMaximum_data() {
            return discordFamilyApps()
        }

        function test_discordFamilyGroupedTasksAndSniUseMaximum(data) {
            let item = makeDiscordFamilyItem(data, { IsWindow: false, IsGroupParent: true, ChildCount: 3 })
            DockModel.tasksModel.addChildTask(0, {
                display: data.unreadTitle, IsWindow: true, ChatUnreadState: 1, ChatMentionCount: 0
            })
            DockModel.tasksModel.addChildTask(0, {
                display: data.mentionTitle, IsWindow: true, ChatUnreadState: 2, ChatMentionCount: 3
            })
            DockModel.tasksModel.addChildTask(0, {
                display: data.mentionTitle.replace("3", "7"), IsWindow: true,
                ChatUnreadState: 2, ChatMentionCount: 7
            })
            // Group labels are not window titles and cannot inflate the count.
            DockModel.setTaskChat(0, 2, 99)
            NotificationTracker.setSniChat(data.appId, 1, 0)
            tryCompare(item, "_chatUnreadState", 2)
            compare(item._chatMentionCount, 7)
            compare(item._badgeCount, 7)
            compare(T.badgeLabel(item).text, "7")

            DockModel.tasksModel.removeChildTask(0, 2)
            DockModel.setTaskChat(0, 2, 99)
            tryCompare(item, "_chatMentionCount", 3)
            compare(item._badgeCount, 3)
            DockModel.tasksModel.removeChildTask(0, 1)
            DockModel.setTaskChat(0, 2, 99)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            DockModel.tasksModel.removeChildTask(0, 0)
            NotificationTracker.setSniChat(data.appId, 0, 0)
            DockModel.setTaskChat(0, 2, 99)
            tryCompare(item, "_chatUnreadState", 0)
            verify(!T.badge(item).visible)
        }

        function test_discordFamilyUnityCountTakesPrecedence_data() {
            return discordFamilyApps()
        }

        function test_discordFamilyUnityCountTakesPrecedence(data) {
            let item = makeDiscordFamilyItem(data, {
                display: data.mentionTitle, ChatUnreadState: 2, ChatMentionCount: 3
            })
            NotificationTracker.setUnread(data.appId, 9)
            tryCompare(item, "_badgeCount", 3)
            let url = "applications:" + data.appId + ".desktop"
            LauncherEntryTracker.setEntry(url, { count: 7, countVisible: true })
            tryCompare(item, "_badgeCount", 7)
            compare(T.badgeLabel(item).text, "7")
            LauncherEntryTracker.setEntry(url, { count: 0, countVisible: true })
            tryCompare(item, "_badgeCount", 0)
            compare(T.badge(item).isDot, true)
            LauncherEntryTracker.setEntry(url, { countVisible: false })
            tryCompare(item, "_badgeCount", 3)
        }

        function test_discordFamilyBadgeSettingsGateTaskAndSni_data() {
            return discordFamilyApps()
        }

        function test_discordFamilyBadgeSettingsGateTaskAndSni(data) {
            let item = makeDiscordFamilyItem(data, {
                display: data.mentionTitle, ChatUnreadState: 2, ChatMentionCount: 3
            })
            NotificationTracker.setSniChat(data.appId, 1, 0)
            NotificationTracker.setUnread(data.appId, 9)
            tryCompare(item, "_badgeCount", 3)
            NotificationTracker.setBadgesEnabledForApp(data.appId, false)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            NotificationTracker.setBadgesEnabledForApp(data.appId, true)
            tryCompare(item, "_badgeCount", 3)
            NotificationTracker.setBadgesEnabledForApp(data.appId, false)
            LauncherEntryTracker.setEntry("applications:" + data.appId + ".desktop", {
                count: 7, countVisible: true
            })
            tryCompare(item, "_badgeCount", 7)
            verify(T.badge(item).visible)
        }

        function test_webcordZeroCountMentionSurvivesHiddenBadgeMode() {
            let item = makeDiscordFamilyItem(discordFamilyApps()[2])
            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            NotificationTracker.setSniChat("webcord", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            verify(!T.badge(item).visible)
            NotificationTracker.setSniChat("webcord", 2, 0)
            tryCompare(item, "_chatUnreadState", 2)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            compare(T.badgeLabel(item).visible, false)
            verify(item.accessibleDescription.indexOf("Mention notification") >= 0)
        }

        // --- Element Desktop and Ferdium chat presentation ---
        function elementApps() {
            return [
                { tag: "io-element-element", appId: "io.element.element", name: "Element",
                  unreadTitle: "Element *", mentionTitle: "Element [4]", mentionCount: 4 },
                { tag: "im-riot-riot", appId: "im.riot.riot", name: "Element",
                  unreadTitle: "Element [offline] •", mentionTitle: "Element [12]", mentionCount: 12 },
                { tag: "element", appId: "element", name: "Element",
                  unreadTitle: "Element •", mentionTitle: "Element [3]", mentionCount: 3 },
                { tag: "element-desktop", appId: "element-desktop", name: "Element",
                  unreadTitle: "Element *", mentionTitle: "Element [9]", mentionCount: 9 },
            ]
        }

        function ferdiumApps() {
            return [
                { tag: "ferdium", appId: "ferdium", name: "Ferdium" },
                { tag: "org-ferdium-ferdium", appId: "org.ferdium.ferdium", name: "Ferdium" },
            ]
        }

        function test_elementTitleStates_data() {
            return elementApps()
        }

        function test_elementTitleStates(data) {
            let item = makeItem({
                display: data.name, AppId: data.appId,
                LauncherUrlWithoutIcon: "applications:" + data.appId + ".desktop",
                IsWindow: true, ChatUnreadState: 0, ChatMentionCount: 0,
            })
            DockModel.tasksModel.setTaskData(0, "display", data.unreadTitle)
            DockModel.setTaskChat(0, 1, 0)
            tryCompare(item, "displayName", data.unreadTitle)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._chatMentionCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            verify(item.accessibleDescription.indexOf("Unread messages") >= 0)

            DockModel.tasksModel.setTaskData(0, "display", data.mentionTitle)
            DockModel.setTaskChat(0, 2, data.mentionCount)
            tryCompare(item, "_chatUnreadState", 2)
            compare(item._chatMentionCount, data.mentionCount)
            compare(item._badgeCount, data.mentionCount)
            compare(T.badgeLabel(item).text, data.mentionCount.toString())
            verify(item.accessibleDescription.indexOf("notifications") >= 0)
        }

        function test_elementGroupedTitlesUseMaximumMentionCount() {
            let item = makeItem({
                display: "Element", AppId: "io.element.element", IsWindow: false,
                IsGroupParent: true, ChildCount: 3, ChatUnreadState: 1, ChatMentionCount: 0,
            })
            DockModel.tasksModel.addChildTask(0, {
                display: "Element [3]", IsWindow: true, ChatUnreadState: 2, ChatMentionCount: 3
            })
            DockModel.tasksModel.addChildTask(0, {
                display: "Element [11]", IsWindow: true, ChatUnreadState: 2, ChatMentionCount: 11
            })
            DockModel.setTaskChat(0, 1, 1)
            tryCompare(item, "_chatUnreadState", 2)
            tryCompare(item, "_chatMentionCount", 11)
            compare(item._badgeCount, 11)
            DockModel.tasksModel.removeChildTask(0, 1)
            DockModel.setTaskChat(0, 1, 1)
            tryCompare(item, "_chatMentionCount", 3)
        }

        function test_ferdiumSniStates_data() {
            return ferdiumApps()
        }

        function test_ferdiumSniStates(data) {
            let item = makeItem({
                display: data.name, AppId: data.appId,
                LauncherUrlWithoutIcon: "applications:" + data.appId + ".desktop",
                IsWindow: true,
            })
            NotificationTracker.setSniChat(data.appId, 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._chatMentionCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            NotificationTracker.setSniChat(data.appId, 2, 6)
            tryCompare(item, "_chatUnreadState", 2)
            compare(item._chatMentionCount, 6)
            compare(item._badgeCount, 6)
        }

        function test_ferdiumUnityAndSettingsPrecedence_data() {
            return ferdiumApps()
        }

        function test_ferdiumUnityAndSettingsPrecedence(data) {
            let item = makeItem({
                display: data.name, AppId: data.appId,
                LauncherUrlWithoutIcon: "applications:" + data.appId + ".desktop",
                IsWindow: true, ChatUnreadState: 2, ChatMentionCount: 3,
            })
            NotificationTracker.setSniChat(data.appId, 2, 3)
            NotificationTracker.setBadgesEnabledForApp(data.appId, false)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            LauncherEntryTracker.setEntry("applications:" + data.appId + ".desktop", {
                count: 7, countVisible: true
            })
            tryCompare(item, "_badgeCount", 7)
            verify(T.badge(item).visible)
            LauncherEntryTracker.setEntry("applications:" + data.appId + ".desktop", { countVisible: false })
            NotificationTracker.setBadgesEnabledForApp(data.appId, true)
            tryCompare(item, "_badgeCount", 3)
            verify(item.accessibleDescription.indexOf("notifications") >= 0)
        }

        // --- Mattermost SNI chat presentation ---

        function test_mattermostSniTransitions_data() {
            let rows = []
            for (let app of mattermostApps()) {
                for (let count of [0, 3])
                    rows.push({ tag: app.tag + "-mentions-" + count,
                                appId: app.appId, count: count })
            }
            return rows
        }

        function test_mattermostSniTransitions(data) {
            let item = makeMattermostItem(data)
            compare(item._chatUnreadState, 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            compare(item.accessibleDescription, "")

            NotificationTracker.setSniChat(data.appId, 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            compare(T.badgeLabel(item).visible, false)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))
            verify(item.accessibleDescription.indexOf("Unread messages") >= 0)

            NotificationTracker.setSniChat(data.appId, 2, data.count)
            tryCompare(item, "_chatUnreadState", 2)
            compare(item._chatMentionCount, data.count)
            compare(item._badgeCount, data.count)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, data.count === 0)
            compare(T.badgeLabel(item).visible, data.count > 0)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            if (data.count > 0) {
                compare(T.badgeLabel(item).text, data.count.toString())
                let expectedText = Kirigami.ColorUtils.brightnessForColor(T.badge(item).color) === Kirigami.ColorUtils.Light
                    ? "#000000" : "#ffffff"
                verify(Qt.colorEqual(T.badgeLabel(item).color, expectedText))
                verify(item.accessibleDescription.indexOf("3 notifications") >= 0)
            } else {
                verify(item.accessibleDescription.indexOf("Mention notification") >= 0)
            }
            verify(item.accessibleDescription.indexOf("Unread messages") < 0)

            NotificationTracker.setSniChat(data.appId, 0, 0)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            compare(item.accessibleDescription, "")
        }

        function test_mattermostUnityCountTakesPrecedence_data() {
            return mattermostApps()
        }

        function test_mattermostUnityCountTakesPrecedence(data) {
            let item = makeMattermostItem(data)
            NotificationTracker.setUnread(data.appId, 9)
            NotificationTracker.setSniChat(data.appId, 2, 3)
            tryCompare(item, "_badgeCount", 3)
            let url = "applications:" + data.appId + ".desktop"
            LauncherEntryTracker.setEntry(url, { count: 7, countVisible: true })
            tryCompare(item, "_badgeCount", 7)
            compare(T.badgeLabel(item).text, "7")
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            verify(item.accessibleDescription.indexOf("7 notifications") >= 0)

            LauncherEntryTracker.setEntry(url, { count: 0, countVisible: true })
            tryCompare(item, "_badgeCount", 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            compare(T.badgeLabel(item).visible, false)
            verify(item.accessibleDescription.indexOf("Mention notification") >= 0)

            LauncherEntryTracker.setEntry(url, { countVisible: false })
            tryCompare(item, "_badgeCount", 3)
            compare(T.badgeLabel(item).text, "3")
            NotificationTracker.setSniChat(data.appId, 0, 0)
            tryCompare(item, "_badgeCount", 9)
            compare(T.badgeLabel(item).text, "9")
        }

        function test_mattermostBadgeSettingsGateSni_data() {
            let rows = []
            for (let app of mattermostApps()) {
                for (let global of [false, true])
                    rows.push({ tag: app.tag + (global ? "-global" : "-application"),
                                appId: app.appId, global: global })
            }
            return rows
        }

        function test_mattermostBadgeSettingsGateSni(data) {
            let item = makeMattermostItem(data)
            let setEnabled = enabled => {
                if (data.global)
                    NotificationTracker.setBadgesEnabled(enabled)
                else
                    NotificationTracker.setBadgesEnabledForApp(data.appId, enabled)
            }
            NotificationTracker.setSniChat(data.appId, 2, 3)
            NotificationTracker.setUnread(data.appId, 9)
            tryCompare(item, "_badgeCount", 3)
            setEnabled(false)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            compare(item.accessibleDescription, "")
            setEnabled(true)
            tryCompare(item, "_badgeCount", 3)
            setEnabled(false)
            LauncherEntryTracker.setEntry("applications:" + data.appId + ".desktop", {
                count: 7, countVisible: true
            })
            tryCompare(item, "_badgeCount", 7)
            verify(T.badge(item).visible)
        }
        // --- Telegram title fallback and chat badge presentation ---

        function test_telegramTitleFallbackPresentation_data() {
            let rows = []
            const titleCases = [
                { tag: "single", title: "Telegram (3)", state: 1, count: 3,
                  roles: { IsWindow: true } },
                { tag: "en-dash", title: "Chats – (5)", state: 1, count: 5,
                  roles: { IsWindow: true } },
                { tag: "hyphen", title: "Chats - (7)", state: 1, count: 7,
                  roles: { IsWindow: true } },
                { tag: "zero-count", title: "Telegram (0)", state: 0, count: 0,
                  roles: { IsWindow: true } },
                { tag: "suffix-extra", title: "Telegram (3) - muted", state: 0, count: 0,
                  roles: { IsWindow: true } },
                { tag: "group", title: "Telegram", state: 1, count: 6,
                  roles: { IsWindow: false, IsGroupParent: true },
                  children: [{ display: "Telegram (6)", IsWindow: true,
                               ChatUnreadState: 1, ChatMentionCount: 6 }] },
                { tag: "rest", title: "Telegram", state: 0, count: 0,
                  roles: { IsWindow: true } },
            ]
            for (let app of telegramApps()) {
                for (let titleCase of titleCases)
                    rows.push(Object.assign({}, titleCase, { tag: app.tag + "-" + titleCase.tag, app: app }))
            }
            return rows
        }

        function test_telegramTitleFallbackPresentation(data) {
            let item = makeTelegramItem(data.app, data.roles, data.children)
            DockModel.tasksModel.setTaskData(0, "display", data.title)
            DockModel.setTaskChat(0, data.state, data.count)
            tryCompare(item, "displayName", data.title)
            tryCompare(item, "_chatUnreadState", data.state)
            tryCompare(item, "_chatMentionCount", data.count)
            compare(item._badgeCount, data.count)
            if (data.count > 0) {
                verify(T.badge(item).visible)
                compare(T.badge(item).isDot, false)
                compare(T.badgeLabel(item).text, data.count.toString())
                verify(Qt.colorEqual(T.badge(item).color,
                                     data.state === 2 ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.linkColor))
            } else {
                verify(!T.badge(item).visible)
            }
        }

        function test_telegramTitleFallbackPromotesRestToUnread() {
            let item = makeTelegramItem(telegramApps()[0])
            DockModel.tasksModel.setTaskData(0, "display", "Telegram")
            DockModel.setTaskChat(0, 0, 0)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._badgeCount, 0)

            DockModel.tasksModel.setTaskData(0, "display", "Telegram (2)")
            DockModel.setTaskChat(0, 1, 2)
            tryCompare(item, "_chatUnreadState", 1)
            tryCompare(item, "_chatMentionCount", 2)
            compare(item._badgeCount, 2)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))
        }

        function test_telegramSemanticBadgePresentation() {
            let item = makeTelegramItem(telegramApps()[0])

            NotificationTracker.setSniChat("org.telegram.desktop", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            compare(item._badgeCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            compare(T.badgeLabel(item).visible, false)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.linkColor))
            verify(item.accessibleDescription.indexOf("Unread messages") >= 0)

            NotificationTracker.setSniChat("org.telegram.desktop", 2, 0)
            tryCompare(item, "_chatUnreadState", 2)
            compare(item._badgeCount, 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            verify(item.accessibleDescription.indexOf("Mention notification") >= 0)
            verify(item.accessibleDescription.indexOf("Unread messages") < 0)

            DockModel.tasksModel.setTaskData(0, "display", "Telegram (4)")
            DockModel.setTaskChat(0, 1, 4)
            tryCompare(item, "_badgeCount", 4)
            compare(T.badge(item).isDot, false)
            compare(T.badgeLabel(item).text, "4")
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            let expectedText = Kirigami.ColorUtils.brightnessForColor(T.badge(item).color) === Kirigami.ColorUtils.Light
                ? "#000000" : "#ffffff"
            verify(Qt.colorEqual(T.badgeLabel(item).color, expectedText))
            verify(item.accessibleDescription.indexOf("4 notifications") >= 0)
            DockModel.setTaskChat(0, 0, 0)
            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            NotificationTracker.setSniChat("org.telegram.desktop", 1, 0)
            tryCompare(item, "_chatUnreadState", 1)
            verify(!T.badge(item).visible)
            NotificationTracker.setSniChat("org.telegram.desktop", 2, 0)
            tryCompare(item, "_chatUnreadState", 2)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))
            Decorations.badge.style = Decoration.Number
            Decorations.status.style = Decoration.Icon
            NotificationTracker.setSniChat("org.telegram.desktop", 0, 0)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
        }

        function test_telegramBadgeSettingsAndUnityPrecedence_data() {
            let rows = []
            for (let app of telegramApps()) {
                for (let global of [false, true])
                    rows.push({ tag: app.tag + (global ? "-global" : "-application"),
                                app: app, global: global })
            }
            return rows
        }

        function test_telegramBadgeSettingsAndUnityPrecedence(data) {
            let item = makeTelegramItem(data.app)
            let appId = data.app.appId
            let url = "applications:" + appId + ".desktop"
            let setEnabled = enabled => {
                if (data.global)
                    NotificationTracker.setBadgesEnabled(enabled)
                else
                    NotificationTracker.setBadgesEnabledForApp(appId, enabled)
            }

            DockModel.tasksModel.setTaskData(0, "display", "Telegram (3)")
            DockModel.setTaskChat(0, 1, 3)
            NotificationTracker.setSniChat(appId, 2, 0)
            NotificationTracker.setUnread(appId, 9)
            tryCompare(item, "_badgeCount", 3)

            setEnabled(false)
            tryCompare(item, "_chatUnreadState", 0)
            compare(item._chatMentionCount, 0)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            setEnabled(true)
            tryCompare(item, "_badgeCount", 3)

            LauncherEntryTracker.setEntry(url, { count: 7, countVisible: true })
            tryCompare(item, "_badgeCount", 7)
            compare(T.badgeLabel(item).text, "7")
            verify(item.accessibleDescription.indexOf("7 notifications") >= 0)

            LauncherEntryTracker.setEntry(url, { count: 0, countVisible: true })
            tryCompare(item, "_badgeCount", 0)
            verify(T.badge(item).visible)
            compare(T.badge(item).isDot, true)
            verify(Qt.colorEqual(T.badge(item).color, Kirigami.Theme.negativeTextColor))

            LauncherEntryTracker.setEntry(url, { countVisible: false })
            tryCompare(item, "_badgeCount", 3)
            compare(T.badgeLabel(item).text, "3")
            DockModel.setTaskChat(0, 0, 0)
            tryCompare(item, "_badgeCount", 9)
            compare(T.badgeLabel(item).text, "9")
        }


        function test_noBadgeWithoutNotifications() {
            let item = makeItem({ IsWindow: true })
            compare(item._badgeCount, 0)
            verify(T.badge(item), "badge element not found")
            verify(!T.badge(item).visible)
        }

        function test_badgeShowsUnreadCount_data() {
            return [
                { tag: "1", count: 1, text: "1" },
                { tag: "42", count: 42, text: "42" },
                { tag: "99", count: 99, text: "99" },
                { tag: "overflow", count: 150, text: "99+" },
            ]
        }

        function test_badgeShowsUnreadCount(data) {
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", data.count)
            tryCompare(item, "_badgeCount", data.count)
            verify(T.badge(item).visible)
            compare(T.badgeLabel(item).visible, true)
            compare(T.badgeLabel(item).text, data.text)
        }

        function test_badgeOnlyForMatchingAppId() {
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.konsole", 3)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
        }

        function test_badgeDisplayMode_data() {
            return [
                { tag: "number", mode: 0, visible: true, label: true, sizeFactor: 0.38 },
                { tag: "dot", mode: 1, visible: true, label: false, sizeFactor: 0.18 },
                { tag: "off", mode: 2, visible: false, label: false, sizeFactor: 0.18 },
            ]
        }

        function test_badgeDisplayMode(data) {
            Decorations.badge.style = T.badgeStyles[data.mode]
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", 5)
            tryCompare(item, "_badgeCount", 5)
            let badge = T.badge(item)
            compare(badge.visible, data.visible)
            if (data.visible) {
                compare(T.badgeLabel(item).visible, data.label)
                compare(badge.width, Math.round(DockSettings.iconSize * data.sizeFactor))
                compare(badge.height, badge.width)
            }
        }

        function test_badgeScalesWithIconSize() {
            DockSettings.iconSize = 96
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", 2)
            tryCompare(item, "_badgeCount", 2)
            compare(T.badge(item).width, Math.round(96 * 0.38))
        }

        function test_launcherEntryCountTakesPriority() {
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", 3)
            tryCompare(item, "_badgeCount", 3)
            LauncherEntryTracker.setEntry(launcherUrl, { count: 7, countVisible: true })
            tryCompare(item, "_badgeCount", 7)
            compare(T.badgeLabel(item).text, "7")
            LauncherEntryTracker.setEntry(launcherUrl, { countVisible: false })
            tryCompare(item, "_badgeCount", 3)
        }

        function test_launcherEntryIsPerApp() {
            let item = makeItem({ IsWindow: true })
            LauncherEntryTracker.setEntry("applications:org.kde.konsole.desktop", { count: 5, countVisible: true, progress: 40, progressVisible: true })
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
            verify(!T.progressBar(item).visible)
        }

        function test_launcherEntryBadgeStaysVisibleDuringDoNotDisturb() {
            NotificationTracker.dndActive = true
            let item = makeItem({ IsWindow: true })
            LauncherEntryTracker.setEntry(launcherUrl, { count: 2, countVisible: true })
            tryCompare(item, "_badgeCount", 2)
            verify(T.badge(item).visible)
        }

        function test_progressBarFollowsLauncherEntry() {
            let item = makeItem({ IsWindow: true })
            let bar = T.progressBar(item)
            verify(bar, "progress bar not found")
            verify(!bar.visible)
            LauncherEntryTracker.setEntry(launcherUrl, { progress: 50, progressVisible: true })
            tryVerify(() => bar.visible)
            let fill = bar.children[0]
            tryCompare(fill, "width", bar.width * 0.5)
            LauncherEntryTracker.setEntry(launcherUrl, { progressVisible: false })
            tryVerify(() => !bar.visible)
        }

        function test_activatingWindowClearsTrackerBadge() {
            let item = makeItem({ IsWindow: true, IsActive: false })
            NotificationTracker.setUnread("org.kde.dolphin", 4)
            tryCompare(item, "_badgeCount", 4)
            let clearRevision = NotificationTracker.revision
            DockModel.tasksModel.setTaskData(0, "IsActive", true)
            tryCompare(item, "_badgeCount", 0)
            compare(NotificationTracker.revision, clearRevision + 1)
            compare(NotificationTracker.callsTo("clearUnreadNotifications").length, 1)
            compare(NotificationTracker.callsTo("clearUnreadNotifications")[0].args[0], "org.kde.dolphin")
            verify(!T.badge(item).visible)
        }

        function test_clearingWithoutUnreadDoesNotAdvanceTrackerRevision() {
            let item = makeItem({ IsWindow: true })
            let revision = NotificationTracker.revision
            NotificationTracker.clearUnreadNotifications("org.kde.dolphin")
            compare(NotificationTracker.revision, revision)
            compare(item._badgeCount, 0)
            verify(!T.badge(item).visible)
        }

        // --- Attention ---

        // "Dot color" pulses the open windows: hidden, nothing may keep running.
        function test_dotColorNeedsVisibleWindows() {
            DockSettings.attentionAnimation = 5
            DockSettings.attentionAnimationDuration = 0
            Decorations.windows.shown = false
            let item = makeItem({ IsWindow: true })
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryCompare(item, "_showAttentionAnim", true)
            wait(200)
            compare(item._dotBlinkOpacity, 1.0)
            Decorations.windows.shown = true
            tryVerify(() => item._dotBlinkOpacity < 0.9)
            Decorations.windows.shown = false
            wait(50)
            const still = item._dotBlinkOpacity
            wait(200)
            compare(item._dotBlinkOpacity, still)
        }

        function test_demandingAttentionStartsAnimation() {
            DockSettings.attentionAnimation = 1
            let item = makeItem({ IsWindow: true })
            verify(!item._showAttentionAnim)
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryCompare(item, "_showAttentionAnim", true)
        }

        function test_attentionSourcesTrigger_data() {
            return [{ tag: "badge-increase" }, { tag: "sni-needs-attention" }, { tag: "launcher-entry-urgent" }]
        }

        function test_attentionSourcesTrigger(data) {
            DockSettings.attentionAnimation = 3
            let item = makeItem({ IsWindow: true })
            verify(!item._showAttentionAnim)
            if (data.tag === "badge-increase")
                NotificationTracker.setUnread("org.kde.dolphin", 1)
            else if (data.tag === "sni-needs-attention")
                NotificationTracker.setSniAttention("org.kde.dolphin", true)
            else
                LauncherEntryTracker.setEntry(launcherUrl, { urgent: true })
            tryCompare(item, "_showAttentionAnim", true)
        }

        function test_attentionAnimationDisabledBySetting() {
            DockSettings.attentionAnimation = 0
            let item = makeItem({ IsWindow: true })
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryCompare(item, "_isDemandingAttention", true)
            verify(!item._showAttentionAnim)
        }

        function test_doNotDisturbSuppressesAnimationButKeepsBadge() {
            DockSettings.attentionAnimation = 1
            NotificationTracker.dndActive = true
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", 2)
            tryCompare(item, "_badgeCount", 2)
            verify(T.badge(item).visible)
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryCompare(item, "_isDemandingAttention", true)
            verify(!item._showAttentionAnim)
        }

        function test_attentionAnimationStopsAfterDuration() {
            DockSettings.attentionAnimation = 2
            DockSettings.attentionAnimationDuration = 1
            let item = makeItem({ IsWindow: true })
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryCompare(item, "_showAttentionAnim", true)
            // Before the default of 5 s would end it.
            tryCompare(item, "_showAttentionAnim", false, 3000)
        }

        function test_sniAttentionOnlyShowsPersistentDot() {
            Decorations.badge.style = Decoration.Number
            Decorations.status.style = Decoration.Icon
            DockSettings.attentionAnimation = 0
            let item = makeItem({ IsWindow: true })
            let badge = T.badge(item)
            let label = T.badgeLabel(item)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            tryCompare(item, "_badgeCount", 0)
            tryVerify(() => T.badge(item).isDot)
            verify(badge.visible)
            compare(badge.isDot, true)
            compare(label.visible, false)
            verify(item.accessibleDescription.indexOf("Attention requested") >= 0)
            verify(item.accessibleDescription.indexOf("notification") < 0)
        }

        function test_sniAttentionDotSurvivesAnimationTimeout() {
            DockSettings.attentionAnimation = 1
            DockSettings.attentionAnimationDuration = 1
            let item = makeItem({ IsWindow: true })
            let badge = T.badge(item)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            tryCompare(item, "_animationActive", true)
            tryCompare(badge, "visible", true)
            tryCompare(item, "_animationActive", false, T.hangLimit)
            verify(badge.visible)
            compare(badge.isDot, true)
            NotificationTracker.setSniAttention("org.kde.dolphin", false)
            tryVerify(() => !badge.visible)
        }

        function test_numericBadgePrecedenceOverAttentionDot() {
            Decorations.badge.style = Decoration.Number
            Decorations.status.style = Decoration.Icon
            let item = makeItem({ IsWindow: true })
            let badge = T.badge(item)
            let label = T.badgeLabel(item)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            NotificationTracker.setUnread("org.kde.dolphin", 3)
            tryCompare(item, "_badgeCount", 3)
            compare(badge.isDot, false)
            compare(label.visible, true)
            compare(label.text, "3")
            NotificationTracker.setUnread("org.kde.dolphin", 0)
            tryCompare(item, "_badgeCount", 0)
            tryCompare(badge, "isDot", true)
            compare(label.visible, false)
            verify(badge.visible)
        }

        function test_badgeOffKeepsLiveAttentionDot() {
            Decorations.badge.style = Decoration.Urgent
            Decorations.status.style = Decoration.Urgent
            DockSettings.attentionAnimation = 0
            let item = makeItem({ IsWindow: true })
            let badge = T.badge(item)
            let label = T.badgeLabel(item)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            NotificationTracker.setUnread("org.kde.dolphin", 3)
            tryCompare(item, "_badgeCount", 3)
            tryCompare(item, "_isDemandingAttention", true)
            verify(badge.visible)
            compare(badge.isDot, true)
            compare(label.visible, false)
            NotificationTracker.setSniAttention("org.kde.dolphin", false)
            tryVerify(() => !badge.visible)
            NotificationTracker.setUnread("org.kde.dolphin", 0)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            tryCompare(item, "_badgeCount", 0)
            tryCompare(item, "_isDemandingAttention", true)
            verify(badge.visible)
            compare(badge.isDot, true)
            compare(label.visible, false)
        }

        function test_dndKeepsPersistentAttentionDot() {
            DockSettings.attentionAnimation = 1
            NotificationTracker.dndActive = true
            let item = makeItem({ IsWindow: true })
            let badge = T.badge(item)
            NotificationTracker.setSniAttention("org.kde.dolphin", true)
            tryCompare(item, "_isDemandingAttention", true)
            compare(item._animationActive, false)
            verify(!item._showAttentionAnim)
            verify(badge.visible)
            compare(badge.isDot, true)
        }

        // Do Not Disturb ends and the dock is revealed for `apps`.
        function endDnd(apps) {
            NotificationTracker.dndActive = false
            DockVisibility.attentionApps = apps
        }

        function test_attentionPendingAfterDndPlays_data() {
            return [{ tag: "demand" }, { tag: "notification" }]
        }

        // Attention held back by Do Not Disturb plays once the dock is
        // revealed for it.
        function test_attentionPendingAfterDndPlays(data) {
            DockSettings.attentionAnimation = 1
            NotificationTracker.dndActive = true
            let item = makeItem({ IsWindow: true })
            if (data.tag === "demand") {
                NotificationTracker.setSniAttention("org.kde.dolphin", true)
                tryCompare(item, "_isDemandingAttention", true)
            } else {
                NotificationTracker.setUnread("org.kde.dolphin", 1)
                tryCompare(item, "_badgeCount", 1)
            }
            verify(!item._showAttentionAnim)
            endDnd(["org.kde.dolphin"])
            tryCompare(item, "_showAttentionAnim", true)
        }

        function test_attentionNotPendingAfterDndStaysQuiet_data() {
            return [{ tag: "other-app-reveals", apps: ["org.kde.konsole"] }, { tag: "nothing-reveals", apps: [] }]
        }

        // The badge appeared during Do Not Disturb but is not news, e.g.
        // unread messages read from an app that started meanwhile.
        function test_attentionNotPendingAfterDndStaysQuiet(data) {
            DockSettings.attentionAnimation = 1
            NotificationTracker.dndActive = true
            let item = makeItem({ IsWindow: true })
            NotificationTracker.setUnread("org.kde.dolphin", 3)
            tryCompare(item, "_badgeCount", 3)
            endDnd(data.apps)
            DockVisibility.attentionApps = ["org.kde.konsole"]
            wait(50)
            verify(!item._showAttentionAnim, data.tag)
        }

        function test_urgentAndWindowAttentionShowPersistentDot() {
            let item = makeItem({ IsWindow: true })
            let badge = T.badge(item)
            let label = T.badgeLabel(item)
            for (let mode of [0, 2]) {
                Decorations.badge.style = T.badgeStyles[mode]
                DockSettings.attentionAnimation = 0
                DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
                tryCompare(item, "_isDemandingAttention", true)
                verify(badge.visible)
                compare(badge.isDot, true)
                compare(label.visible, false)
                DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", false)
                tryVerify(() => !badge.visible)
                LauncherEntryTracker.setEntry(launcherUrl, { urgent: true })
                tryCompare(item, "_isDemandingAttention", true)
                verify(badge.visible)
                compare(badge.isDot, true)
                compare(label.visible, false)
                LauncherEntryTracker.setEntry(launcherUrl, { urgent: false })
                tryVerify(() => !badge.visible)
            }
        }

        function test_blinkAnimationRestoresIconOpacity() {
            DockSettings.attentionAnimation = 6
            DockSettings.attentionAnimationDuration = 1
            let item = makeItem({ IsWindow: true, IsActive: true })
            let icon = T.iconImage(item)
            DockModel.tasksModel.setTaskData(0, "IsDemandingAttention", true)
            tryVerify(() => item._blinkOpacity < 1.0, T.hangLimit, "blink never dimmed the icon")
            tryCompare(item, "_showAttentionAnim", false, T.hangLimit)
            compare(item._blinkOpacity, 1.0)
            tryCompare(icon, "opacity", 1.0)
        }

        // --- Accessibility summary ---

        function test_accessibleDescription_data() {
            return [
                { tag: "none", roles: { IsWindow: true }, unread: 0, expect: "" },
                { tag: "pinned-active", roles: { IsWindow: true, IsLauncher: true, IsActive: true }, unread: 0, expect: "Pinned, Active" },
                { tag: "minimized", roles: { IsWindow: true, IsMinimized: true }, unread: 0, expect: "Minimized" },
                { tag: "windows", roles: { IsWindow: true, ChildCount: 3 }, unread: 0, expect: "3 windows" },
                { tag: "notifications", roles: { IsWindow: true }, unread: 4, expect: "4 notifications" },
                { tag: "attention", roles: { IsWindow: true, IsDemandingAttention: true }, unread: 0, expect: "Attention requested" },
            ]
        }

        function test_accessibleDescriptionIncludesShownCount() {
            Decorations.windows.style = Decoration.Number
            let item = makeItem({ IsWindow: true })
            compare(item.accessibleDescription, "1 window")
            DockModel.tasksModel.setTaskData(0, "ChildCount", 12)
            tryCompare(item, "accessibleDescription", "12 windows")
            DockModel.tasksModel.setTaskData(0, "IsWindow", false)
            DockModel.tasksModel.setTaskData(0, "ChildCount", 0)
            tryCompare(item, "accessibleDescription", "")
        }

        function test_accessibleDescription(data) {
            let item = makeItem(data.roles)
            if (data.unread > 0) NotificationTracker.setUnread("org.kde.dolphin", data.unread)
            tryCompare(item, "accessibleDescription", data.expect)
            compare(item.displayName, "Dolphin")
        }

        function test_speakerBadgeTakesTheFreeCorner_data() {
            return [{ tag: "badge-right", position: 0 }, { tag: "badge-left", position: 1 }]
        }

        function test_speakerBadgeTakesTheFreeCorner(data) {
            Decorations.badge.slot = T.badgeSlots[data.position]
            const item = makeItem({ IsWindow: true })
            const speaker = T.named(item, "audioBadge")
            const badge = T.badge(item)
            DockModel.media.setIndicator(0, 2)
            tryCompare(speaker, "opacity", 1)
            verify(speaker.x + speaker.width <= badge.x || badge.x + badge.width <= speaker.x)
            verify(item.accessibleDescription.includes("Audio muted"))

            // Lingers across a track change, then goes.
            DockModel.media.setIndicator(0, 0)
            wait(100)
            compare(speaker.opacity, 1)
            DockModel.media.setIndicator(0, 1)
            compare(speaker.opacity, 1)
            Decorations.audio.shown = false
            tryCompare(speaker, "visible", false, T.hangLimit)
        }

        function test_speakerBadgeAccessiblePressMutesItsWindows() {
            const item = makeItem({ IsWindow: true, WinIdList: ["w-1"] })
            const speaker = T.named(item, "audioBadge")
            DockModel.media.setIndicator(0, 1)
            tryCompare(speaker, "opacity", 1)
            speaker.item.Accessible.pressAction()
            compare(DockModel.media.muteToggles, ["w-1"])
        }

        function test_miniDockAppMenuButton() {
        let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/MiniDock.qml"))
        compare(comp.status, Component.Ready, comp.errorString())
        let mini = createTemporaryObject(comp, stage, { apps: [{ icon: "a" }, { icon: "b" }] })
        verify(mini)
        let icons = () => {
            let names = []
            for (let i = 0; i < mini.count; ++i) names.push(mini.iconItemAt(i).parent.modelData.icon)
            return names.join()
        }
        compare(icons(), "a,b")
        let length = mini.restLengthReal
        mini.appMenuPosition = 0
        compare(icons(), "applications-all,a,b")
        verify(mini.restLengthReal >= length)
        mini.appMenuPosition = 1
        compare(icons(), "a,b,applications-all")
    }

        function test_speakerBadgeOwnsItsAreaWhileItLingers() {
            const item = makeItem({ IsWindow: true })
            const speaker = T.named(item, "audioBadge")
            DockModel.media.setIndicator(0, 2)
            tryCompare(speaker, "opacity", 1)
            DockModel.media.setIndicator(0, 0)
            wait(100)
            verify(speaker.visible)
            verify(item.badgeAt(speaker.mapToItem(item, speaker.width / 2, speaker.height / 2)))
            tryCompare(speaker, "visible", false, T.hangLimit)
            verify(!item.badgeAt(speaker.mapToItem(item, speaker.width / 2, speaker.height / 2)))
        }
    }
}
