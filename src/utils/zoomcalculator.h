// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace krema
{

/// Default Gaussian spread of the zoom curve, as a multiple of the icon size.
inline constexpr double kDefaultZoomSigmaFactor = 1.2;

/// Compute the parabolic zoom factor of one icon using a Gaussian curve:
/// 1 + (maxZoomFactor - 1) * exp(-(distance / sigma)^2), sigma = iconSize * sigmaFactor.
/// @param distance Distance from mouse to icon center (pixels)
/// @param iconSize Base icon size (pixels)
/// @param maxZoomFactor Maximum zoom multiplier (e.g. 1.6)
/// @param sigmaFactor Gaussian spread as a multiple of @p iconSize
/// @return Zoom factor in range [1.0, maxZoomFactor]
[[nodiscard]] inline double parabolicZoomFactor(double distance, double iconSize, double maxZoomFactor, double sigmaFactor = kDefaultZoomSigmaFactor)
{
    const double sigma = iconSize * sigmaFactor;
    if (maxZoomFactor <= 1.0 || sigma <= 0.0) {
        return 1.0;
    }
    return 1.0 + (maxZoomFactor - 1.0) * std::exp(-(distance * distance) / (sigma * sigma));
}

/// How magnified dock icons make room.
enum class ZoomStyle : int {
    /// macOS-style: icons magnify along the Gaussian curve and push their
    /// neighbours aside; the background grows by the total extra width.
    Parabolic = 0,
    /// Icons scale in place with the Gaussian curve; nothing moves.
    InPlace = 1,
    /// As Parabolic, along the macOS Dock's measured curve (macZoomFactor).
    MacOS = 2,
};

/// Reach of the macOS Dock's magnification on each side of the pointer, in
/// tile pitches (icon plus spacing). Measured on macOS 26 from the Dock's
/// accessibility frames: 2.9 to 3.1 pitches at tile sizes 40 to 128,
/// independent of the magnified size.
inline constexpr double kMacZoomRadiusFactor = 3.0;

/// The macOS Dock's magnification curve (measured):
/// 1 + (maxZoomFactor - 1) * cos(pi/2 * distance / radius) within the radius,
/// radius = pitch * kMacZoomRadiusFactor; 1 beyond it.
[[nodiscard]] inline double macZoomFactor(double distance, double pitch, double maxZoomFactor)
{
    const double radius = pitch * kMacZoomRadiusFactor;
    const double d = std::abs(distance);
    if (maxZoomFactor <= 1.0 || radius <= 0.0 || d >= radius) {
        return 1.0;
    }
    return 1.0 + (maxZoomFactor - 1.0) * std::cos(std::numbers::pi / 2.0 * d / radius);
}

/// Zoomed layout of a row of dock items along the dock's primary axis.
struct DockZoomLayout {
    std::vector<double> scales; ///< Per-item visual zoom factor, each >= 1
    std::vector<double> offsets; ///< Per-item translation of the icon centre from its rest centre
    double leadingGrowth = 0.0; ///< Background extension before its rest leading edge (>= 0)
    double trailingGrowth = 0.0; ///< Background extension after its rest trailing edge (>= 0)
};

/// A fixed, unscaled gap inserted on the primary axis before item @p index
/// (a section divider). Gaps are never scaled or compressed by zoom.
struct ZoomGap {
    int index = -1; ///< First item after the gap
    double size = 0.0; ///< Extra primary-axis extent of the gap
};

/// Compute the zoom layout of @p count equally sized dock items for one cursor
/// position.
///
/// All coordinates share one rest frame on the primary axis: item i rests at
/// [restStart + i * pitch + boundaryGap (when i >= boundary), restStart + i * pitch
/// + boundaryGap (when i >= boundary) + iconSize] with pitch = iconSize + spacing,
/// and its rest centre is the corresponding slot centre. The cursor is expressed
/// in that same rest frame. restBackgroundStart/restBackgroundEnd are the
/// background's rest edges and [minEdge, maxEdge] the surface bounds the
/// background must not cross (pass -Infinity/Infinity for no bound).
///
/// The optional-looking boundary is deliberately required: pass -1 and 0 when
/// no pinned/running boundary is present. When boundary >= 0, boundaryGap is a
/// fixed, unscaled increment inserted before item boundary and included in the
/// row extent.
///
/// Both styles scale item i by z_i = parabolicZoomFactor(c_i - cursor,
/// iconSize, M) (Gaussian, sigma = 1.2 * iconSize).
///
/// InPlace: offsets and growth stay 0 and the bounds are ignored.
///
/// Parabolic: the zoomed icons are laid out edge to edge with the unscaled
/// gap, so the row grows by G = sum(iconSize * (z_i - 1)). That growth is
/// split between the two ends in proportion to how much of the Gaussian bump
/// lies over the row on each side of the cursor:
///   a = erf(max(0, cursor - rowStart) / sigma), b = erf(max(0, rowEnd - cursor) / sigma)
///   leadingGrowth = G * a / (a + b), trailingGrowth = G - leadingGrowth
/// where [rowStart, rowEnd) spans every item's slot (icon plus half a gap on
/// each side), including the fixed boundary gap. Away from the ends a = b = 1,
/// so each end grows by exactly G/2 and, because the sampled Gaussian sum G is
/// constant there, both background edges and every far icon stay still while
/// the cursor moves.
///
/// Toward an end the growth shifts smoothly to that end. Pinning the icon under
/// the cursor to the cursor (Plank, Apple's patent) makes the whole row shake
/// back and forth once per icon.
///
/// When G exceeds the slack between the background's rest edges and the bounds,
/// the positional growth is reduced to fit (each item's positional width becomes
/// iconSize + (iconSize * z_i - iconSize) * slack / G) while the visual scales
/// stay full, so neighbours overlap slightly instead of the zoom disappearing.
/// Each end's growth is clamped to its own slack. The fixed boundary gap is
/// never scaled or compressed.
///
/// @param count Number of items
/// @param restStart Leading edge of item 0 at rest
/// @param iconSize Base icon size
/// @param spacing Gap between adjacent icons
/// @param boundary Index of first item in the second zone, or -1 when absent
/// @param boundaryGap Fixed extra gap inserted before @p boundary
/// @param restBackgroundStart Background's rest leading edge
/// @param restBackgroundEnd Background's rest trailing edge
/// @param maxZoomFactor Zoom factor at the cursor (M)
/// @param style Room-making strategy
/// @param active false yields the rest layout (pointer not over the dock)
/// @param cursor Cursor position in the rest frame
/// @param minEdge Lowest allowed leading edge of the grown background
/// @param maxEdge Highest allowed trailing edge of the grown background
[[nodiscard]] inline DockZoomLayout computeDockZoom(int count,
                                                    double restStart,
                                                    double iconSize,
                                                    double spacing,
                                                    const std::vector<ZoomGap> &gaps,
                                                    double restBackgroundStart,
                                                    double restBackgroundEnd,
                                                    double maxZoomFactor,
                                                    ZoomStyle style,
                                                    bool active,
                                                    double cursor,
                                                    double minEdge,
                                                    double maxEdge)
{
    DockZoomLayout layout;
    if (count <= 0) {
        return layout;
    }

    const auto n = static_cast<std::size_t>(count);
    layout.scales.assign(n, 1.0);
    layout.offsets.assign(n, 0.0);

    const double pitch = iconSize + spacing;
    if (!active || maxZoomFactor <= 1.0 || pitch <= 0.0) {
        return layout;
    }

    // Only gaps that fall strictly inside the row take effect. gapAt[i] is the
    // fixed gap directly before item i, gapBefore[i] the running total.
    std::vector<double> gapAt(n, 0.0);
    double totalGap = 0.0;
    for (const ZoomGap &gap : gaps) {
        if (gap.index >= 0 && gap.index < count && gap.size > 0.0) {
            gapAt[static_cast<std::size_t>(gap.index)] += gap.size;
            totalGap += gap.size;
        }
    }
    std::vector<double> gapBefore(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        gapBefore[i] = (i > 0 ? gapBefore[i - 1] : 0.0) + gapAt[i];
    }
    const auto restCentre = [restStart, pitch, iconSize, &gapBefore](std::size_t i) {
        return restStart + static_cast<double>(i) * pitch + gapBefore[i] + iconSize * 0.5;
    };

    // Magnification ignores the fixed gaps (separators), as in the macOS
    // Dock: the bump keeps its size while sweeping across a section divider
    // instead of shrinking because icons past the gap seem farther away.
    // A cursor inside a gap stays at the gap's edge.
    double cursorWithoutGaps = cursor;
    for (std::size_t i = 0; i < n; ++i) {
        if (gapAt[i] > 0.0) {
            const double gapStart = restStart + static_cast<double>(i) * pitch - spacing * 0.5 + gapBefore[i] - gapAt[i];
            cursorWithoutGaps -= std::clamp(cursor - gapStart, 0.0, gapAt[i]);
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        const double centreWithoutGaps = restStart + static_cast<double>(i) * pitch + iconSize * 0.5;
        const double distance = centreWithoutGaps - cursorWithoutGaps;
        layout.scales[i] = style == ZoomStyle::MacOS ? macZoomFactor(distance, pitch, maxZoomFactor) : parabolicZoomFactor(distance, iconSize, maxZoomFactor);
    }
    if (style == ZoomStyle::InPlace) {
        return layout;
    }

    double growth = 0.0;
    for (double scale : layout.scales) {
        growth += iconSize * (scale - 1.0);
    }

    // Spread of the bump, for sharing the growth between the two ends.
    const double sigma = style == ZoomStyle::MacOS ? pitch * kMacZoomRadiusFactor / 2.4 : iconSize * kDefaultZoomSigmaFactor;
    const double rowStart = restStart - spacing * 0.5;
    const double rowEnd = rowStart + static_cast<double>(n) * pitch + totalGap;
    const double before = std::erf(std::max(0.0, cursor - rowStart) / sigma);
    const double after = std::erf(std::max(0.0, rowEnd - cursor) / sigma);
    const double leadingShare = before + after > 0.0 ? before / (before + after) : 0.5;

    // The macOS curve reaches only a few icons, so the sum of their sampled
    // growth wobbles by a few percent as the pointer moves between icons,
    // and a centred dock would twitch. Lay out its continuous equivalent
    // instead (the area under the curve over the row): the magnified Dock
    // keeps its width while sweeping, as in macOS.
    double layoutGrowth = growth;
    if (style == ZoomStyle::MacOS && growth > 0.0) {
        const double radius = pitch * kMacZoomRadiusFactor;
        const double rowStartWithoutGaps = restStart - spacing * 0.5;
        const double rowEndWithoutGaps = rowStartWithoutGaps + static_cast<double>(n) * pitch;
        const double from = std::max(rowStartWithoutGaps, cursorWithoutGaps - radius);
        const double to = std::min(rowEndWithoutGaps, cursorWithoutGaps + radius);
        if (to > from) {
            const double k = std::numbers::pi / 2.0 / radius;
            const double area = (std::sin(k * (to - cursorWithoutGaps)) - std::sin(k * (from - cursorWithoutGaps))) / k;
            layoutGrowth = (maxZoomFactor - 1.0) * iconSize * area / pitch;
        }
    }

    // Slack between the background's rest edges and the surface bounds.
    const double roomL = std::max(0.0, restBackgroundStart - minEdge);
    const double roomR = std::max(0.0, maxEdge - restBackgroundEnd);
    const double fitted = std::min(layoutGrowth, roomL + roomR);
    const double leading = std::clamp(fitted * leadingShare, fitted - roomR, roomL);
    const double positionalShare = growth > 0.0 ? fitted / growth : 0.0;

    double edge = restStart - leading;
    for (std::size_t i = 0; i < n; ++i) {
        edge += gapAt[i];
        const double width = iconSize + iconSize * (layout.scales[i] - 1.0) * positionalShare;
        layout.offsets[i] = edge + width * 0.5 - restCentre(i);
        edge += width + spacing;
    }
    layout.leadingGrowth = leading;
    layout.trailingGrowth = fitted - leading;
    return layout;
}

/// Single-separator form kept for existing callers: @p boundary is the
/// first item in the second zone (or -1) and @p boundaryGap its fixed gap.
[[nodiscard]] inline DockZoomLayout computeDockZoom(int count,
                                                    double restStart,
                                                    double iconSize,
                                                    double spacing,
                                                    int boundary,
                                                    double boundaryGap,
                                                    double restBackgroundStart,
                                                    double restBackgroundEnd,
                                                    double maxZoomFactor,
                                                    ZoomStyle style,
                                                    bool active,
                                                    double cursor,
                                                    double minEdge,
                                                    double maxEdge)
{
    std::vector<ZoomGap> gaps;
    if (boundary >= 0) {
        gaps.push_back({boundary, boundaryGap});
    }
    return computeDockZoom(count,
                           restStart,
                           iconSize,
                           spacing,
                           gaps,
                           restBackgroundStart,
                           restBackgroundEnd,
                           maxZoomFactor,
                           style,
                           active,
                           cursor,
                           minEdge,
                           maxEdge);
}

} // namespace krema
