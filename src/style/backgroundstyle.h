// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QColor>
#include <QRegion>
#include <QWindow>

namespace krema
{

enum class BackgroundStyleType : int {
    PanelInherit = 0,
    Transparent = 1,
    Tinted = 2, // UseSystemColor → Header color; otherwise user tint
    Acrylic = 3,
    LiquidGlass = 4, // like Acrylic drawn by KWin or Krema, else a toned blur
};

/// Values of CornerShape and GlassCornerShape (see krema.kcfg).
enum class CornerShape : int {
    Round = 0, ///< part of a circle
    Smooth = 1, ///< the continuous corners of macOS (corner.glsl)
};

/// Apply compositor effects (blur, contrast) to @p window for the given style.
/// Removes any previous effects first.
/// @param region The region to apply blur/contrast to. Empty = whole window (avoid!).
void applyBackgroundToWindow(QWindow *window, BackgroundStyleType type, const QRegion &region = QRegion());

/// Remove all compositor effects (blur, contrast) from @p window.
void removeBackgroundFromWindow(QWindow *window);

/// BorderColorSource values (see krema.kcfg).
enum class BorderColorSource : int {
    SystemHeader = 0,
    Accent = 1,
    Custom = 2,
};

/// Compositor effect region of a panel without a border and with round corners.
QRegion computePanelRegion(const QRect &panel, int cornerRadius);

/// Compositor effect region of the @p fill inside a panel border, of a Liquid Glass
/// panel or of one with smooth corners, in logical pixels. Rounded inward
/// everywhere: nothing under the border or outside the panel is included.
QRegion computeInnerRegion(const QRectF &fill, qreal cornerRadius, CornerShape shape);

/// Compute the color of the panel border. It does not depend on the background
/// style or its opacity.
/// @param customColorHex Custom source color (hex RGB or ARGB). The Header color is used when it is invalid.
QColor computeBorderColor(BorderColorSource source, const QString &customColorHex);

/// Compute the background color for a QML Rectangle.
/// @param tintColorHex Tinted style user color (hex, e.g. "#1e3a5f")
/// @param opacity Base opacity (0.0–1.0)
/// @param useAccentColor If true, use the Selection (accent) color instead of the style's own: Acrylic has a tint, the others the Header color
/// @param useSystemColor If true (Tinted), use system Header color instead of tintColorHex
QColor computeBackgroundColor(BackgroundStyleType type, const QString &tintColorHex, qreal opacity, bool useAccentColor = false, bool useSystemColor = false);

/// Whether the panel is drawn from what is behind it (see MaterialManager).
bool styleReadsBackdrop(BackgroundStyleType type);

/// How much of its opacity Acrylic also gives to the hue and saturation of the
/// tint. As on Windows 11: 0.15 of 0.96 in a dark color scheme, nothing in a light
/// one, and all of it for the accent color.
qreal acrylicColorRatio(bool useAccentColor);

/// Whether the given style uses KWin's blur behind.
/// @param materialDrawn Liquid Glass and Acrylic are drawn, by KWin or by Krema, with a blur of their own
bool styleUsesBlur(BackgroundStyleType type, bool materialDrawn = false);

/// Whether the given style is available on this system.
bool isStyleAvailable(BackgroundStyleType type);

} // namespace krema
