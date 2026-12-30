// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Test-only helper: resets every mock singleton. Call from TestCase.init().
pragma Singleton
import QtQuick
import krema.test

QtObject {
    function resetAll() {
        DockSettings.reset()
        MenuStore.reset()
        Decorations.reset()
        DockView.reset()
        DockVisibility.reset()
        DockActions.reset()
        DockContextMenu.reset()
        AppMenu.reset()
        DockStack.reset()
        PreviewController.reset()
        NotificationTracker.reset()
        LauncherEntryTracker.reset()
        DockModel.reset()
    }
}
