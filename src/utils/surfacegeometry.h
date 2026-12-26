// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <algorithm>
#include <cmath>
#include <numeric>

namespace krema
{

/// Extra height above the panel needed for zoomed icons.
inline int zoomOverflowHeight(int iconSize, double maxZoomFactor)
{
    return static_cast<int>(std::ceil(iconSize * (maxZoomFactor - 1.0)));
}

/// Ground-space shadow overflow along the dock's secondary axis.
inline int shadowOverflowHeight(int panelExtent, int lightOffset, int lightZ, int elevation, double lightRadius)
{
    const double denominator = std::max(lightZ - elevation, 1);
    const double projection = static_cast<double>(elevation) / denominator;
    const double panelOverhang = (std::max(panelExtent, 0) / 2.0 + std::abs(lightOffset)) * projection;
    const double softness = 3.0 * std::max(lightRadius, 0.5) * lightZ / denominator;
    return static_cast<int>(std::ceil(panelOverhang + softness + 10.0));
}

/// An icon's own soft shadow, in icon sizes: how far it spreads, and how far
/// down it falls.
inline constexpr double iconShadowSpread = 0.1875;
inline constexpr double iconShadowDrop = 0.0625;
/// Room for it on every side of the icon (IconShadow.qml).
inline constexpr double iconShadowMargin = iconShadowSpread + iconShadowDrop;

/// How far the shadow of a fully magnified icon reaches past the icon, away
/// from the screen edge. @p inwardDown is 1 for a dock at the top, whose icons
/// grow the way the shadow falls, -1 at the bottom and 0 at the sides.
inline int iconShadowOverflow(int iconSize, double maxZoomFactor, int inwardDown)
{
    return static_cast<int>(std::ceil(iconSize * std::max(1.0, maxZoomFactor) * (iconShadowSpread + inwardDown * iconShadowDrop) - 1e-9));
}

/// @p extent, rounded up to whole device pixels at @p displayScale.
inline int wholeDevicePixels(int extent, double displayScale)
{
    // Wayland scales are multiples of 1/120.
    constexpr int unit = 120;
    const int step = unit / std::gcd(unit, static_cast<int>(std::lround(displayScale * unit)));
    return (extent + step - 1) / step * step;
}

/// How far a magnified DockItem reaches past its rest cell, away from the
/// screen edge: the icon and the fixed indicator cell under it, which mirrors
/// DockItem's `4 + Kirigami.Units.smallSpacing` (8 px on supported themes) and
/// grows to double its size at most (DockItem.maxIndicatorScale).
inline double zoomedCellGrowth(int iconSize, double maxZoomFactor)
{
    constexpr double indicatorSpace = 8.0;
    constexpr double maxIndicatorScale = 2.0;
    const double scale = std::max(1.0, maxZoomFactor);
    return iconSize * (scale - 1.0) + indicatorSpace * (std::min(scale, maxIndicatorScale) - 1.0);
}

/// Room the tooltip needs past the panel besides its own reserve. Up to double
/// size it lies over the end of the magnified icon; past that it stands clear
/// of the icon (tooltipItem.gap in main.qml).
inline int tooltipClearance(int iconSize, int padding, double maxZoomFactor)
{
    return maxZoomFactor > 2.0 ? std::max(0, static_cast<int>(std::ceil(zoomedCellGrowth(iconSize, maxZoomFactor))) - padding) : 0;
}

/// The zoom, up to @p maxZoomFactor, at which a magnified icon and the label
/// past it still fit on the screen: @p screenDepth is measured from the dock's
/// edge, @p screenLength along it. Zooms up to double size are kept as set.
inline double fittingZoomFactor(double maxZoomFactor, int iconSize, int padding, int tooltipReserve, int floatingPadding, int screenDepth, int screenLength)
{
    if (maxZoomFactor <= 2.0 || iconSize <= 0) {
        return maxZoomFactor;
    }
    const double indicatorGrowth = zoomedCellGrowth(iconSize, 2.0) - iconSize;
    const double depth = screenDepth - floatingPadding - padding - indicatorGrowth - tooltipReserve;
    return std::clamp(std::min<double>(depth, screenLength) / iconSize, 2.0, maxZoomFactor);
}

/// Extra reserve needed while a zoomed icon performs its largest bounce.
///
/// DockItem scales its complete icon cell (the icon plus the fixed indicator
/// cell) around the screen-edge side, then applies the child bounce translate.
/// Both the transformed cell extent and the largest attention bounce therefore
/// have to be included in the outward reserve.
inline int animationOverflowHeight(int iconSize, int padding, double maxZoomFactor)
{
    constexpr double maxBounceDistance = 14.0;
    const double scale = std::max(1.0, maxZoomFactor);
    const double transformedCellGrowth = zoomedCellGrowth(iconSize, maxZoomFactor);
    const double transformedBounce = maxBounceDistance * scale;
    const double reserve = transformedCellGrowth + transformedBounce - padding;
    // Avoid promoting an exactly integral geometric result because of the
    // last-bit error in the floating-point multiplication above.
    return std::max(0, static_cast<int>(std::ceil(reserve - 1e-9)));
}

/// Total surface height including dock, inward animation / tooltip / shadow reserve,
/// and the configured floating gap at the anchored screen-side boundary.
/// @p iconShadowOverflow adds to the icon's own reach, a bounce included. What
/// that makes the surface grow is whole device pixels at @p displayScale:
/// another fraction of one would shift and blur the icons.
inline int surfaceHeight(int iconSize,
                         int padding,
                         double maxZoomFactor,
                         int tooltipReserve,
                         int floatingPadding,
                         int shadowOverflow = 0,
                         int iconShadowOverflow = 0,
                         double displayScale = 1.0)
{
    const int dockHeight = iconSize + padding * 2;
    const int overflow = animationOverflowHeight(iconSize, padding, maxZoomFactor);

    const int withoutIconShadow = std::max({overflow, tooltipReserve + tooltipClearance(iconSize, padding, maxZoomFactor), shadowOverflow});
    const int topOverflow = withoutIconShadow + wholeDevicePixels(std::max(0, overflow + iconShadowOverflow - withoutIconShadow), displayScale);
    // The anchored boundary is also the layer-surface boundary: KWin can clip
    // pixels outside it even when it lies inside the output (for example, when
    // ReserveScreenSpace is false and a same-edge panel establishes a zone-0
    // boundary). Keep the requested screen-side gap authoritative; shadow
    // pixels that extend past that boundary when the gap is smaller than the
    // outward shadow are accepted as clipped rather than moving the dock or
    // changing the gap.
    const int bottomOverflow = floatingPadding;

    return dockHeight + topOverflow + bottomOverflow;
}

/// Height of the visible panel bar (icon + padding + floating gap).
inline int panelBarHeight(int iconSize, int padding, int floatingPadding)
{
    return iconSize + padding * 2 + floatingPadding;
}

/// Screen-space reservation needed for the visible panel bar after panel inset.
inline int screenReserveDepth(int iconSize, int padding, int floatingPadding, int reservedInset)
{
    return iconSize + padding * 2 + floatingPadding - reservedInset;
}

} // namespace krema
