// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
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
};

/// Zoomed layout of a row of dock items along the dock's primary axis.
struct DockZoomLayout {
    std::vector<double> scales; ///< Per-item visual zoom factor, each >= 1
    std::vector<double> offsets; ///< Per-item translation of the icon centre from its rest centre
    double leadingGrowth = 0.0; ///< Background extension before its rest leading edge (>= 0)
    double trailingGrowth = 0.0; ///< Background extension after its rest trailing edge (>= 0)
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
/// iconSize, M) (Gaussian, sigma = sigmaFactor * iconSize).
///
/// InPlace: nothing moves, except at the bounds (see below); growth stays 0.
///
/// Parabolic: the zoomed icons are laid out edge to edge with the unscaled
/// gap, so the row grows by G = sum(iconSize * (z_i - 1)). That sum samples the
/// bump once per icon; it ripples as the cursor moves, and shakes the background
/// edges, when the bump is narrow or strong. Away from the default spread, or
/// past double size, G therefore blends into the integral of the bump over the
/// item slots, and the positional widths are scaled to add up to it. The blend
/// is continuous because the zoom animation passes through every factor.
///
/// That growth is split between the two ends in proportion to how much of the
/// Gaussian bump lies over the row on each side of the cursor:
///   a = erf(max(0, cursor - rowStart) / sigma), b = erf(max(0, rowEnd - cursor) / sigma)
///   leadingGrowth = G * a / (a + b), trailingGrowth = G - leadingGrowth
/// where [rowStart, rowEnd) spans every item's slot (icon plus half a gap on
/// each side), including the fixed boundary gap. Away from the ends a = b = 1,
/// so each end grows by exactly G/2 and, because G is constant there, both
/// background edges and every far icon stay still while the cursor moves.
///
/// Toward an end the growth shifts smoothly to that end. Pinning the icon under
/// the cursor to the cursor (Plank, Apple's patent) makes the whole row shake
/// back and forth once per icon.
///
/// When G exceeds the slack between the background's rest edges and the bounds,
/// the positional growth is reduced to fit (each item's positional width becomes
/// iconSize + (iconSize * z_i - iconSize) * slack / G) while the visual scales
/// stay full, so neighbours overlap slightly instead of the zoom disappearing.
/// Each end's growth is clamped to its own slack. Up to double size at the
/// default spread the other end takes over what does not fit; past that, by the
/// blend above, both ends grow less instead. The fixed boundary gap is
/// never scaled or compressed.
///
/// Positional widths may be narrower than the icons, for lack of room or
/// because of the blend:
/// - The gap at the boundary is widened so that the icons beside it do
///   not cover the separator, as far as the bounds leave room.
/// - With a wide spacing the background still covers the icons at its ends.
///
/// A magnified icon at the end of a row that nearly fills [minEdge, maxEdge]
/// is shifted inwards (in both styles) where the bounds would cut it off; the
/// icons keep their order. A row that does not fit at rest is left alone.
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
/// @param sigmaFactor Gaussian spread as a multiple of @p iconSize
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
                                                    double maxEdge,
                                                    double sigmaFactor = kDefaultZoomSigmaFactor)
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

    const bool hasBoundary = boundary >= 0 && boundary < count && boundaryGap > 0.0;
    const auto restCentre = [restStart, pitch, iconSize, boundary, boundaryGap, hasBoundary](std::size_t i) {
        const double extra = hasBoundary && static_cast<int>(i) >= boundary ? boundaryGap : 0.0;
        return restStart + static_cast<double>(i) * pitch + extra + iconSize * 0.5;
    };

    for (std::size_t i = 0; i < n; ++i) {
        layout.scales[i] = parabolicZoomFactor(restCentre(i) - cursor, iconSize, maxZoomFactor, sigmaFactor);
    }

    // An overfull row already rests past the bounds: moving its zoomed icons
    // inwards would bring hidden icons in front of the visible ones.
    const bool rowFits = restCentre(0) - iconSize * 0.5 >= minEdge && restCentre(n - 1) + iconSize * 0.5 <= maxEdge;
    const auto keepIconsInBounds = [&] {
        if (!rowFits) {
            return;
        }
        const auto half = [&](std::size_t i) {
            return iconSize * layout.scales[i] * 0.5;
        };
        // Several icons may be held at one bound: this distance keeps their
        // centres, and with them the hit test, in order.
        const double room = maxEdge - minEdge - half(0) - half(n - 1);
        const double step = n > 1 ? std::clamp(room / static_cast<double>(n - 1), 0.0, pitch * 0.5) : 0.0;
        double limit = -std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < n; ++i) {
            const double rest = restCentre(i);
            const double centre = std::max({limit, minEdge + half(i), std::min(rest + layout.offsets[i], maxEdge - half(i))});
            layout.offsets[i] = centre - rest;
            limit = centre + step;
        }
        limit = maxEdge - half(n - 1);
        for (std::size_t i = n; i-- > 0;) {
            const double rest = restCentre(i);
            const double centre = std::min({limit, rest + layout.offsets[i], maxEdge - half(i)});
            layout.offsets[i] = centre - rest;
            limit = centre - step;
        }
    };
    if (style == ZoomStyle::InPlace) {
        keepIconsInBounds();
        return layout;
    }

    double sampledGrowth = 0.0;
    for (double scale : layout.scales) {
        sampledGrowth += iconSize * (scale - 1.0);
    }

    const double sigma = iconSize * sigmaFactor;
    const double rowStart = restStart - spacing * 0.5;
    const double rowEnd = rowStart + static_cast<double>(n) * pitch + (hasBoundary ? boundaryGap : 0.0);
    const double before = std::erf(std::max(0.0, cursor - rowStart) / sigma);
    const double after = std::erf(std::max(0.0, rowEnd - cursor) / sigma);
    const double leadingShare = before + after > 0.0 ? before / (before + after) : 0.5;

    // 0 keeps the sampled sum, 1 takes the integral.
    const double smoothing = std::max(std::clamp(maxZoomFactor - 2.0, 0.0, 1.0), std::clamp(std::abs(sigmaFactor - kDefaultZoomSigmaFactor) * 10.0, 0.0, 1.0));
    double growth = sampledGrowth;
    if (smoothing > 0.0) {
        const auto bumpOver = [cursor, sigma](double from, double to) {
            return std::erf((to - cursor) / sigma) - std::erf((from - cursor) / sigma);
        };
        double covered = bumpOver(rowStart, rowEnd);
        if (hasBoundary) {
            const double gapStart = rowStart + boundary * pitch;
            covered -= bumpOver(gapStart, gapStart + boundaryGap);
        }
        const double integral = std::max(0.0, iconSize * (maxZoomFactor - 1.0) * sigma / (2.0 * std::numbers::inv_sqrtpi * pitch) * covered);
        growth += (integral - sampledGrowth) * smoothing;
    }

    // Slack between the background's rest edges and the surface bounds.
    const double roomL = std::max(0.0, restBackgroundStart - minEdge);
    const double roomR = std::max(0.0, maxEdge - restBackgroundEnd);
    double fitted = std::min(growth, roomL + roomR);
    // Not std::clamp(): when both rooms are full, fitted - roomR can round to
    // just above roomL, and clamp is undefined for crossed bounds.
    double leading = std::min(std::max(fitted * leadingShare, fitted - roomR), roomL);
    if (smoothing > 0.0 && fitted > 0.0) {
        // Growth that one end has no room for and the other end takes over
        // pushes the magnified icon off the cursor. Give it up instead.
        const double balanced = std::min({growth, roomL / std::max(leadingShare, 1e-9), roomR / std::max(1.0 - leadingShare, 1e-9)});
        fitted = std::lerp(fitted, balanced, smoothing);
        leading = std::lerp(leading, balanced * leadingShare, smoothing);
    }
    double positionalShare = sampledGrowth > 0.0 ? fitted / sampledGrowth : 0.0;
    double boundaryClearance = 0.0;
    if (hasBoundary && boundary > 0 && sampledGrowth > 0.0) {
        // Widths narrower than the icons make neighbours overlap. Beside the
        // boundary that would cover the separator in its gap, so whatever the
        // spacing cannot absorb is reserved there first, out of the growth the
        // bounds allow, and the widths share the rest.
        const auto first = static_cast<std::size_t>(boundary);
        const double overhang = iconSize * (layout.scales[first - 1] + layout.scales[first] - 2.0) * 0.5;
        if ((1.0 - positionalShare) * overhang > spacing) {
            positionalShare = std::max(0.0, (fitted + spacing - overhang) / (sampledGrowth - overhang));
            boundaryClearance = fitted - positionalShare * sampledGrowth;
        }
    }

    double edge = restStart - leading;
    for (std::size_t i = 0; i < n; ++i) {
        if (hasBoundary && static_cast<int>(i) == boundary) {
            edge += boundaryGap + boundaryClearance;
        }
        const double width = iconSize + iconSize * (layout.scales[i] - 1.0) * positionalShare;
        layout.offsets[i] = edge + width * 0.5 - restCentre(i);
        edge += width + spacing;
    }
    keepIconsInBounds();
    // With a wide spacing the widths can be much narrower than the icons: the
    // background still covers the ones at its ends.
    const double firstStart = restCentre(0) + layout.offsets.front() - iconSize * layout.scales.front() * 0.5;
    const double lastEnd = restCentre(n - 1) + layout.offsets.back() + iconSize * layout.scales.back() * 0.5;
    layout.leadingGrowth = std::max(leading, std::min(restBackgroundStart - firstStart, roomL));
    layout.trailingGrowth = std::max(fitted - leading, std::min(lastEnd - restBackgroundEnd, roomR));
    return layout;
}

} // namespace krema
