// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// Colours picked in any ColorPopover, latest first, as color strings. A
// library has one instance per QML engine, and SettingsWindow keeps its
// engine, so the list outlives the window but not Krema.
const maximumCount = 6
let colors = []

function remember(color) {
    colors = [color].concat(colors.filter(other => other !== color)).slice(0, maximumCount)
}
