// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "zoomcurve.h"

#include <QList>

#include <algorithm>
#include <cmath>
#include <numbers>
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
    // A panel that lies flat casts none.
    if (elevation <= 0) {
        return 0;
    }
    const double denominator = std::max(lightZ - elevation, 1);
    const double projection = static_cast<double>(elevation) / denominator;
    const double panelOverhang = (std::max(panelExtent, 0) / 2.0 + std::abs(lightOffset)) * projection;
    const double softness = 3.0 * std::max(lightRadius, 0.5) * lightZ / denominator;
    return static_cast<int>(std::ceil(panelOverhang + softness + 10.0));
}

/// How much larger than itself the shadow of something @p height above a surface
/// is there, and how much farther from the foot of the lamp, which hangs
/// @p lampHeight above that surface.
inline double shadowEnlargement(double lampHeight, double height)
{
    return lampHeight / std::max(lampHeight - height, 1.0);
}

/// How far the shadow of an icon falls past the panel, away from the screen
/// edge: @p iconReach is how far the icon itself gets there, @p lightOffset how
/// far the lamp stands on that side of the panel's centre (negative: behind it).
/// Matches IconShadowItem.
inline int iconShadowOverflowHeight(int panelExtent, int iconReach, int lightOffset, int lightZ, int panelElevation, int iconElevation, double lightRadius)
{
    if (iconElevation <= 0) {
        return 0;
    }
    const double enlargement = shadowEnlargement(lightZ, panelElevation + iconElevation);
    const double iconEnd = panelExtent / 2.0 + iconReach;
    const double shadowEnd = lightOffset + (iconEnd - lightOffset + 3.0 * std::max(lightRadius, 0.5)) * enlargement;
    return std::max(0, static_cast<int>(std::ceil(shadowEnd - panelExtent / 2.0)));
}

/// @p extent rounded up to whole device pixels at @p displayScale. A surface
/// that grows by a fraction of one shifts its content off the pixel grid.
inline int wholeDevicePixels(int extent, double displayScale)
{
    // Wayland counts scales in steps of 1/120.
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

/// Space between the icons beside a divider: its 1 px line and a margin of
/// @p percent of the icon size on both sides, in whole pixels.
inline int dividerSpace(int iconSize, int percent)
{
    return 1 + 2 * static_cast<int>(std::lround(iconSize * percent / 100.0));
}

/// Free at both ends of the edge beside a row that is fitted to it.
inline constexpr int fittedRowMargin = 44;
/// Where the icons of a row that is too long stop to shrink.
inline constexpr int smallestFittedIcon = 16;

/// The icon size, up to @p iconSize, at which a row of @p slots icons and its
/// panel leave 44 px free at both ends of an edge of @p screenLength, as the
/// macOS Dock does, so that zoomed icons can still push their neighbours aside.
/// A row that would come closer shrinks too, although it would fit: on 1920 px,
/// 36 icons of 48 px with 4 px between them get 46 px. Below 16 px it stops.
/// @p dividers are the margins of the dividers in the row (see dividerSpace()),
/// each of which takes the place of a spacing. @p padding is the space between
/// the row and each end of the panel.
inline int fittingIconSize(int iconSize, int slots, int spacing, const QList<int> &dividers, int padding, int screenLength)
{
    if (slots <= 0 || screenLength <= 0) {
        return iconSize;
    }
    const int room = screenLength - 2 * (fittedRowMargin + padding) - (slots - 1 - static_cast<int>(dividers.size())) * spacing;
    int size = std::min(iconSize, std::max(smallestFittedIcon, room / slots));
    const auto length = [&] {
        int sum = slots * size;
        for (const int percent : dividers) {
            sum += dividerSpace(size, percent);
        }
        return sum;
    };
    while (size > smallestFittedIcon && length() > room) {
        --size;
    }
    return size;
}

/// How many icons of @p iconSize a row with these @p dividers has room for.
inline int fittingSlots(int iconSize, int spacing, const QList<int> &dividers, int padding, int screenLength)
{
    int room = screenLength - 2 * (fittedRowMargin + padding) + spacing;
    for (const int percent : dividers) {
        room -= dividerSpace(iconSize, percent) - spacing;
    }
    return std::max(0, room / std::max(1, iconSize + spacing));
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
inline int surfaceHeight(int iconSize, int padding, double maxZoomFactor, int tooltipReserve, int floatingPadding, int shadowOverflow = 0)
{
    const int dockHeight = iconSize + padding * 2;
    const int overflow = animationOverflowHeight(iconSize, padding, maxZoomFactor);

    const int topOverflow = std::max({overflow, tooltipReserve + tooltipClearance(iconSize, padding, maxZoomFactor), shadowOverflow});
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

/// At least as much as parabolic zoom can add to either end of the panel: the
/// curve summed over the icons is below its integral plus its peak.
inline int maxZoomGrowth(int iconSize, double maxZoomFactor, double spread, const ZoomCurve &curve = ZoomCurve())
{
    return static_cast<int>(std::ceil(iconSize * std::max(maxZoomFactor - 1.0, 0.0) * (2.0 * std::numbers::sqrt2 * curve.sideArea() * spread + 1.0)));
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
