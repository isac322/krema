// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
.pragma library

// Corner radius of the panel in logical pixels. Liquid Glass (style 4) brings
// its own, the radius of continuous corners. The Dock of macOS 27 has four, one
// for each range of sizes.
function panelRadius(style, userRadius, thickness) {
    if (style !== 4) {
        return userRadius
    }
    return thickness < 44 ? 12 : thickness < 60 ? 15 : thickness < 80 ? 22 : 28
}

// The circle closest to a continuous corner, for what can only draw circles.
function circleRadius(radius) {
    return 0.89 * radius
}

// panelRadius() for a picture of the panel that can only draw circles.
function pictureRadius(style, userRadius, thickness) {
    const radius = panelRadius(style, userRadius, thickness)
    return style === 4 ? circleRadius(radius) : radius
}
