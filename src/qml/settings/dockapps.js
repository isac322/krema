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

/// `count` closed apps for the picture of a dock with `apps`.
function recents(apps, count) {
    const closed = [
        ["org.kde.gwenview", "image-x-generic"], ["okular", "x-office-document"], ["org.kde.kcalc", "accessories-calculator"],
        ["org.kde.elisa", "audio-x-generic"], ["org.kde.ark", "package-x-generic"], ["org.kde.kwrite", "accessories-text-editor"],
        ["org.kde.spectacle", "spectacle"], ["org.kde.discover", "system-software-install"], ["org.kde.konsole", "utilities-terminal"],
        ["systemsettings", "preferences-system"], ["org.kde.dolphin", "system-file-manager"], ["org.kde.kate", "accessories-text-editor"],
        ["firefox", "internet-web-browser"], ["org.kde.kfind", "system-search"], ["org.kde.plasma-systemmonitor", "utilities-system-monitor"],
        ["help-browser", "help-browser"], ["org.kde.kinfocenter", "hwinfo"], ["kdeconnect", "smartphone"]
    ].filter(icon => !apps.some(app => app.icon === icon[0])).slice(0, count).map(([icon, fallback]) => ({
        icon: icon, fallback: fallback, name: "", state: "launcher", badge: 0, padding: 1.0, launcher: -1
    }))
    // Most of them are among `apps`: the picture still has to show how many stay.
    while (closed.length < count)
        closed.push({ icon: "application-x-executable", fallback: "application-x-executable", name: "", state: "launcher", badge: 0, padding: 1.0, launcher: -1 })
    return closed
}
