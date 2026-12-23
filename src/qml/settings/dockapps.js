// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// Where the Trash sits among the apps of a preview (SettingsWindow.previewApps
// or dockApps). `slot` is the TrashSlot setting: the number of pinned launchers
// in front of it, -1 for the end of the dock.

function pinnedCount(apps) {
    return apps.filter(app => app.launcher >= 0).length
}

/// Number of `apps` in front of the Trash.
function trashIndex(apps, slot) {
    return slot < 0 ? apps.length : apps.filter(app => app.launcher >= 0 && app.launcher < slot).length
}

/// `apps` with the Trash at its place.
function withTrash(apps, slot) {
    const items = Array.from(apps)
    items.splice(trashIndex(apps, slot), 0, {
        icon: "user-trash", fallback: "user-trash", name: "", state: "launcher", badge: 0, padding: 1.0,
        isTrash: true
    })
    return items
}
