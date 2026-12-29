// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
.pragma library

// The largest radius to choose: the ends of a panel this thick are half circles.
// The thickest one needs 56 (krema.kcfg).
function maxRadius(thickness) {
    return Math.ceil(thickness / 2)
}

// Corner radius of Liquid Glass in logical pixels. Without a chosen one (negative)
// that of the Dock of macOS 27, which has four, one for each range of sizes.
function glassRadius(chosen, thickness) {
    if (chosen >= 0) {
        return chosen
    }
    return thickness < 44 ? 12 : thickness < 60 ? 15 : thickness < 80 ? 22 : 28
}

// Corner radius of the panel in logical pixels. Liquid Glass (style 4) has one of
// its own.
function panelRadius(settings, style, thickness) {
    const radius = style === 4 ? glassRadius(settings.glassCornerRadius, thickness) : settings.cornerRadius
    return Math.min(radius, maxRadius(thickness))
}

// Space between the last icon and the end of the panel. That is the `padding` around
// the icons, but more where the ends are so round that they would cut the corners of
// a square icon: from 29 px on.
function endPadding(radius, padding) {
    return radius <= padding ? padding
        : Math.max(padding, Math.round(radius - Math.sqrt(padding * (2 * radius - padding))))
}

// Whether the corners are continuous, as on macOS, instead of parts of a circle.
// This is a setting of its own for Liquid Glass too.
function smoothCorners(settings, style) {
    return (style === 4 ? settings.glassCornerShape : settings.cornerShape) === 1
}

// The circle closest to a smooth corner, for what can only draw circles.
function circleRadius(radius) {
    return 0.89 * radius
}

// panelRadius() for a picture of the panel that can only draw circles.
function pictureRadius(settings, thickness) {
    const radius = panelRadius(settings, settings.backgroundStyle, thickness)
    return smoothCorners(settings, settings.backgroundStyle) ? circleRadius(radius) : radius
}
