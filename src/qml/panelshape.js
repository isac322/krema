// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
.pragma library

// The largest radius to choose for Liquid Glass.
const maxGlassRadius = 28

// Radius of the continuous corners of Liquid Glass in logical pixels. Without a
// chosen one (negative) that of the Dock of macOS 27, which has four, one for
// each range of sizes.
function glassRadius(chosen, thickness) {
    if (chosen >= 0) {
        return chosen
    }
    return thickness < 44 ? 12 : thickness < 60 ? 15 : thickness < 80 ? 22 : maxGlassRadius
}

// Corner radius of the panel in logical pixels, for Liquid Glass (style 4) that
// of continuous corners.
function panelRadius(settings, style, thickness) {
    return style === 4 ? glassRadius(settings.glassCornerRadius, thickness) : settings.cornerRadius
}

// The circle closest to a continuous corner, for what can only draw circles.
function circleRadius(radius) {
    return 0.89 * radius
}

// panelRadius() for a picture of the panel that can only draw circles.
function pictureRadius(settings, thickness) {
    const radius = panelRadius(settings, settings.backgroundStyle, thickness)
    return settings.backgroundStyle === 4 ? circleRadius(radius) : radius
}
