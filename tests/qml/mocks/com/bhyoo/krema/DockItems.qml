// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Mock of DockItems (task rows followed by trailing-section rows). Fixtures
// populate DockModel.tasksModel, which is this same model. A fixture that
// needs trailing-section rows appends them last (with ItemKind/SectionIcon
// roles) and sets sectionCount to their number.
pragma Singleton
import QtQuick
import krema.test

MockTasksModel {
    property int recentCount: 0
    property int sectionCount: 0
    signal countsChanged()
    signal itemPushedOut(int row, string iconName)
    readonly property int taskCount: count - recentCount - sectionCount
    function isTaskRow(row) { return row >= 0 && row < taskCount }
    function taskRow(row) { return isTaskRow(row) ? row : -1 }
    function dockRowForTask(row) { return isTaskRow(row) ? row : -1 }
    function isRecentRow(row) { return row >= taskCount && row < taskCount + recentCount }
    function recentRow(row) { return isRecentRow(row) ? row - taskCount : -1 }
    function isSectionRow(row) { return row >= taskCount + recentCount && row < count }
    function sectionRow(row) { return isSectionRow(row) ? row - taskCount - recentCount : -1 }
}
