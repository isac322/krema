// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// Space between the icons beside a divider: its 1 px line and a margin of
// `percent` of the icon size on both sides, as krema::dividerSpace().
function space(iconSize, percent) {
    return 1 + 2 * Math.round(iconSize * percent / 100)
}

// The margins in percent: that in front of the running apps, and that in front
// of what is at the end.
function launchersMargin(settings) {
    return settings.dividerMarginsSeparate ? settings.launchersDividerMargin : settings.dividerMargin
}
function restMargin(settings) {
    return settings.dividerMarginsSeparate ? settings.restDividerMargin : settings.dividerMargin
}

// Measured on the macOS Dock.
function ink(onDark) {
    return onDark ? Qt.rgba(1, 1, 1, 0.29) : Qt.rgba(0, 0, 0, 0.17)
}

// Without a panel the wallpaper behind the line can have any color: a light line
// and a dark one beside it, of which one always stands out.
const bareInk = Qt.rgba(1, 1, 1, 0.6)
const bareEdge = Qt.rgba(0, 0, 0, 0.45)
