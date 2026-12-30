// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockModel. Per-index lookups read roles from tasksModel so a test
// only has to populate one place: DockModel.tasksModel.addTask({ ... }).
// Mock-only roles: IconName, IsOnCurrentDesktop; IsLauncher backs isPinned().
pragma Singleton
import QtQuick
import krema.test

QtObject {
    id: root
    readonly property MockTasksModel tasksModel: MockTasksModel {}
    // Item rows equal task rows unless a test shows Trash with showTrash().
    // An item of another source is a task row with the role ExtraKind here;
    // a background player one with IsBackground.
    readonly property QtObject items: trashIndex >= 0 ? _itemsWithTrash : tasksModel
    property int trashIndex: -1
    // Items behind all apps: Trash, unless it was put among them.
    property int restCount: 0
    readonly property QtObject trash: QtObject {
        property bool empty: true
        property int heldModifiers: 0
        property var trashed: []
        function trashUrls(urls) { trashed = trashed.concat(urls) }
    }
    readonly property TestStacks stacks: TestStacks {}
    function setFilesDragged(dragged) {}
    readonly property ListModel _itemsWithTrash: ListModel {}
    // Rebuilds the item rows from the current tasks, with Trash at @p index.
    function showTrash(index) {
        _itemsWithTrash.clear()
        const count = tasksModel.rowCount()
        for (let i = 0; i <= count; ++i) {
            if (i === index)
                _itemsWithTrash.append({ display: "Trash", IsTrash: true, ExtraKind: "", IsFolder: false })
            if (i < count)
                _itemsWithTrash.append({ display: String(tasksModel.get(i, "display")), IsTrash: false,
                                         ExtraKind: String(tasksModel.get(i, "ExtraKind")),
                                         IsFolder: !!tasksModel.get(i, "IsFolder") })
        }
        trashIndex = index
        restCount = index === count ? 1 : 0
    }
    function taskRow(i) { return i === trashIndex ? -1 : trashIndex >= 0 && i > trashIndex ? i - 1 : i }
    function taskModelIndex(i) { return tasksModel.index(taskRow(i), 0) }
    // Balance of holdRows() calls; onSettle stands for a waiting repair.
    property int rowHolds: 0
    property var onSettle: null
    function holdRows(hold) { rowHolds += hold ? 1 : -1 }
    function settleRows() { if (rowHolds === 0 && onSettle) onSettle() }

    property int currentDesktop: 1
    // 0=ShowAll, 1=DimOtherDesktops, 2=CurrentOnly
    property int virtualDesktopMode: 0
    // Bumped when task chat state/count changes so DockItem bindings refresh.
    property int chatStateRevision: 0
    // Fixtures supply prepartitioned task rows and their pinned boundary;
    // production DockModel's sorting is exercised by the model/native suites.
    property int pinnedTaskCount: 0
    property var delegateGeometryRequests: []

    // Mock of AppMedia. Items are named by their first window, else by launcher.
    readonly property QtObject media: QtObject {
        property int revision: 0
        property var indicators: ({}) // 0=none, 1=playing, 2=muted
        property var withMedia: []
        property var muteToggles: []
        function _key(windows, launcher) { return String(windows.length > 0 ? windows[0] : launcher) }
        function audioIndicator(windows, launcher) { return indicators[_key(windows, launcher)] ?? 0 }
        function hasMedia(windows, launcher) { return withMedia.includes(_key(windows, launcher)) }
        function toggleMute(windows, launcher) { muteToggles = muteToggles.concat([_key(windows, launcher)]) }
        function setIndicator(row, value) {
            indicators[_key(root.windowIds(row), root.launcherUrl(row))] = value
            revision++
        }
    }

    // Mock of MinimizedWindows; its items are task rows with ExtraKind "window".
    property int nextTileIndex: -1
    property var tileGeometryRequests: []
    readonly property QtObject minimizedWindows: QtObject {
        property bool enabled: false
        property string captureWindow: ""
        property int captureSerial: 0
        property QtObject captureDock: null
        property int pictureSize: 0
        property var docks: []
        signal targetsOutdated()
        function setDock(dock, capacity, pixels, flight, holds) { docks = docks.concat([{ capacity, pixels, flight, holds }]) }
        function removeDock(dock) {}
        function skipPicture(capture) {}
        function frame(icon, aspect) {
            const side = icon.width * 0.96
            const w = side * Math.min(1, aspect || 1.6), h = side / Math.max(1, aspect || 1.6)
            return Qt.rect(icon.x + (icon.width - w) / 2, icon.y + (icon.height - h) / 2, w, h)
        }
        function cornerRadius(length) { return length * 0.05 }
    }
    function publishTileGeometry(i, target, icon) {
        // A copy: a rect passed on is a reference to its property.
        tileGeometryRequests = tileGeometryRequests.concat([{ index: i, icon: Qt.rect(icon.x, icon.y, icon.width, icon.height) }])
    }

    function _role(i, name) { return tasksModel.get(taskRow(i), name) }
    function isPinned(i) { return !!_role(i, "IsLauncher") }
    function isFolder(i) { return !!_role(i, "IsFolder") }
    function isRemovable(i) { return isPinned(i) || ["recent", "stack"].includes(_role(i, "ExtraKind")) }
    function appId(i) { return _role(i, "AppId") || "" }
    function iconName(i) { return _role(i, "IconName") || "" }
    function launcherUrl(i) { return _role(i, "LauncherUrl") || "" }
    function isOnCurrentDesktop(i) { let v = _role(i, "IsOnCurrentDesktop"); return v === undefined ? true : !!v }
    function windowIds(i) { return _role(i, "WinIdList") || [] }
    function itemId(i) {
        if (i === trashIndex) return "trash"
        const kind = _role(i, "ExtraKind")
        return kind ? kind + ":" + (launcherUrl(i) || _role(i, "display")) : ""
    }
    function findItem(windows, launcher, id) {
        const named = Array.from({ length: items.rowCount() }, (_, i) => i).find(i => id && itemId(i) === id)
        if (named !== undefined) return named
        const known = windows.map(String)
        const rows = Array.from({ length: items.rowCount() }, (_, i) => i)
        const same = rows.find(i => windowIds(i).some(id => known.includes(String(id))))
        if (same !== undefined) return same
        const url = String(launcher ?? "")
        const ofApp = url === "" ? [] : rows.filter(i => String(launcherUrl(i)) === url)
        return ofApp.find(i => windowIds(i).length === 0) ?? (known.length === 0 ? ofApp[0] : undefined) ?? -1
    }
    function childCount(i) {
        const index = taskModelIndex(i)
        return index.valid ? tasksModel.rowCount(index) : 0 // not of the root
    }
    function isDesktopFile(url) { return url.toString().endsWith(".desktop") }
    // Presentation fixtures provide title-classifier output as roles, including
    // independent maxima across grouped children.
    function _taskChatMaximum(i, role) {
        let maximum = _role(i, "IsWindow") ? Number(_role(i, role) || 0) : 0
        for (let child = 0; child < childCount(i); ++child)
            maximum = Math.max(maximum, Number(tasksModel.get(taskRow(i), role, child) || 0))
        return maximum
    }
    function taskChatUnreadState(i) { return _taskChatMaximum(i, "ChatUnreadState") }
    function taskChatMentionCount(i) { return _taskChatMaximum(i, "ChatMentionCount") }
    function setTaskChatUnreadState(i, state) {
        tasksModel.setTaskData(i, "ChatUnreadState", state)
        chatStateRevision++
    }
    function setTaskChatMentionCount(i, count) {
        tasksModel.setTaskData(i, "ChatMentionCount", count)
        chatStateRevision++
    }
    function setTaskChat(i, state, count) {
        tasksModel.setTaskData(i, "ChatUnreadState", state)
        tasksModel.setTaskData(i, "ChatMentionCount", count)
        chatStateRevision++
    }

    function publishDelegateGeometry(i, delegate) {
        delegateGeometryRequests = delegateGeometryRequests.concat([{
            index: i,
            isWindow: !!_role(i, "IsWindow"),
            isGroupParent: !!_role(i, "IsGroupParent"),
            childCount: _role(i, "ChildCount") || 0,
            geometry: {
                x: delegate.x,
                y: delegate.y,
                width: delegate.width,
                height: delegate.height,
            },
        }])
    }

    function resetDelegateGeometryRequests() {
        delegateGeometryRequests = []
    }

    function reset() {
        trashIndex = -1
        restCount = 0
        nextTileIndex = -1
        tileGeometryRequests = []
        minimizedWindows.enabled = false
        minimizedWindows.docks = []
        rowHolds = 0
        onSettle = null
        trash.empty = true
        stacks.fill([])
        stacks.calls = []
        trash.heldModifiers = 0
        trash.trashed = []
        tasksModel.reset()
        currentDesktop = 1
        virtualDesktopMode = 0
        chatStateRevision = 0
        media.indicators = ({})
        media.withMedia = []
        media.muteToggles = []
        media.revision++
        pinnedTaskCount = 0
        resetDelegateGeometryRequests()
    }
}
