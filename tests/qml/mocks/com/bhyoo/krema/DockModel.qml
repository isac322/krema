// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockModel. Per-index lookups read roles from tasksModel so a test
// only has to populate one place: DockModel.tasksModel.addTask({ ... }).
// Mock-only roles: IconName, IsOnCurrentDesktop; IsLauncher backs isPinned().
pragma Singleton
import QtQuick
import krema.test

QtObject {
    readonly property MockTasksModel tasksModel: MockTasksModel {}
    // Item rows equal task rows unless a test shows Trash with showTrash().
    readonly property QtObject items: trashIndex >= 0 ? _itemsWithTrash : tasksModel
    property int trashIndex: -1
    readonly property QtObject trash: QtObject {
        property bool empty: true
        property int heldModifiers: 0
        property var trashed: []
        function trashUrls(urls) { trashed = trashed.concat(urls) }
    }
    readonly property ListModel _itemsWithTrash: ListModel {}
    // Rebuilds the item rows from the current tasks, with Trash at @p index.
    function showTrash(index) {
        _itemsWithTrash.clear()
        const count = tasksModel.rowCount()
        for (let i = 0; i <= count; ++i) {
            if (i === index)
                _itemsWithTrash.append({ display: "Trash", IsTrash: true })
            if (i < count)
                _itemsWithTrash.append({ display: String(tasksModel.get(i, "display")), IsTrash: false })
        }
        trashIndex = index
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

    function _role(i, name) { return tasksModel.get(taskRow(i), name) }
    function isPinned(i) { return !!_role(i, "IsLauncher") }
    function appId(i) { return _role(i, "AppId") || "" }
    function iconName(i) { return _role(i, "IconName") || "" }
    function launcherUrl(i) { return _role(i, "LauncherUrl") || "" }
    function isOnCurrentDesktop(i) { let v = _role(i, "IsOnCurrentDesktop"); return v === undefined ? true : !!v }
    function childCount(i) { return tasksModel.rowCount(taskModelIndex(i)) }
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
        rowHolds = 0
        onSettle = null
        trash.empty = true
        trash.heldModifiers = 0
        trash.trashed = []
        tasksModel.reset()
        currentDesktop = 1
        virtualDesktopMode = 0
        chatStateRevision = 0
        pinnedTaskCount = 0
        resetDelegateGeometryRequests()
    }
}
