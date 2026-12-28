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
/// Where the background has no room for all of it, each end grows as far as its
/// own slack goes: the slots before the cursor and those after it are narrowed
/// separately, measured from the cursor. The visual scales stay full, so
/// neighbours overlap slightly instead of the zoom disappearing, and the icon
/// the cursor is on at rest stays under it. The fixed boundary gap is never
/// scaled or compressed.
///
/// Slots may be narrower than the icons, for lack of room or because of the
/// blend:
/// - The gap at the boundary is widened so that the icons beside it do
///   not cover the separator, as far as the bounds leave room. It opens away
///   from the cursor.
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
    // A preview passes negative lengths for a moment while it is laid out.
    if (!active || maxZoomFactor <= 1.0 || iconSize <= 0.0 || spacing < 0.0) {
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

    // --- Room for the magnified icons ---
    double sampledGrowth = 0.0;
    for (double scale : layout.scales) {
        sampledGrowth += iconSize * (scale - 1.0);
    }

    const double sigma = iconSize * sigmaFactor;
    const double rowStart = restStart - spacing * 0.5;
    const double rowEnd = rowStart + static_cast<double>(n) * pitch + (hasBoundary ? boundaryGap : 0.0);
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
    const double shareL = std::erf(std::max(0.0, cursor - rowStart) / sigma);
    const double shareR = std::erf(std::max(0.0, rowEnd - cursor) / sigma);
    // Growth before and after the cursor, and that of one item.
    const double before = shareL + shareR > 0.0 ? growth * shareL / (shareL + shareR) : growth * 0.5;
    const double after = growth - before;
    const double positionalShare = sampledGrowth > 0.0 ? growth / sampledGrowth : 0.0;
    const auto itemGrowth = [&](std::size_t i) {
        return iconSize * (layout.scales[i] - 1.0) * positionalShare;
    };

    // --- Fitting it to the bounds ---
    // How far the ends of the slots are pushed is measured from the cursor,
    // which stays where it is; each side of it is fitted to its own room.
    const double roomL = std::max(0.0, restBackgroundStart - minEdge);
    const double roomR = std::max(0.0, maxEdge - restBackgroundEnd);
    double clearance = 0.0; // extra gap at the boundary
    double leadingPart = 0.0; // the part of it that opens before the boundary
    const auto leadingShare = [&] {
        return before > 0.0 ? std::clamp((roomL - leadingPart * clearance) / before, 0.0, 1.0) : 1.0;
    };
    const auto trailingShare = [&] {
        return after > 0.0 ? std::clamp((roomR - (1.0 - leadingPart) * clearance) / after, 0.0, 1.0) : 1.0;
    };
    const auto fitted = [&](double push) {
        return push * (push < 0.0 ? leadingShare() : trailingShare());
    };
    if (hasBoundary && boundary > 0) {
        // What the slots beside the boundary lack to keep their icons off the
        // separator is opened there first, out of the same room. It opens away
        // from the cursor: all of it on the other side of the separator. While
        // the cursor is on it, each side opens as far as its icon is wider than
        // its slot, so either still reaches the cursor.
        const auto first = static_cast<std::size_t>(boundary);
        const double growthL = layout.scales[first - 1] - 1.0;
        const double growthR = layout.scales[first] - 1.0;
        const double overhang = iconSize * (growthL + growthR) * 0.5 - spacing;
        double pushL = -before;
        for (std::size_t i = 0; i + 1 < first; ++i) {
            pushL += itemGrowth(i);
        }
        const double pushR = pushL + itemGrowth(first - 1) + itemGrowth(first);
        const double across = std::clamp((cursor - restCentre(first - 1)) / (restCentre(first) - restCentre(first - 1)), 0.0, 1.0);
        const auto lacks = [&] {
            return overhang - (fitted(pushR) - fitted(pushL)) * 0.5 > clearance + 1e-10;
        };
        // The gap and its split depend on each other; this settles fast.
        for (int pass = 0; pass < 3; ++pass) {
            const double wideL = growthL * (1.0 - leadingShare());
            const double wideR = growthR * (1.0 - trailingShare());
            const double atBoundary = wideL + wideR > 0.0 ? wideL / (wideL + wideR) : 0.5;
            leadingPart = across < 0.5 ? 2.0 * across * atBoundary : std::lerp(atBoundary, 1.0, 2.0 * across - 1.0);
            clearance = 0.0;
            if (!lacks()) {
                break;
            }
            double enough = overhang;
            if (leadingPart > 0.0) {
                enough = std::min(enough, roomL / leadingPart);
            }
            if (leadingPart < 1.0) {
                enough = std::min(enough, roomR / (1.0 - leadingPart));
            }
            clearance = enough;
            if (!lacks()) {
                // A wider gap leaves the slots less room, but always less than
                // it adds: halving finds the narrowest one.
                double narrow = 0.0;
                for (int step = 0; step < 40; ++step) {
                    clearance = (narrow + enough) * 0.5;
                    (lacks() ? narrow : enough) = clearance;
                }
                clearance = enough;
            }
        }
    }

    const double openedL = leadingPart * clearance;
    const double openedR = clearance - openedL;
    double push = -before;
    double start = fitted(push);
    // The growth that lies before the cursor is only close to that of the slots
    // before it, so their ends pass the cursor a pixel or two off. The spacing
    // hides that; without it the magnified icons make up for the rest.
    double astray = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        push += itemGrowth(i);
        const double end = fitted(push);
        layout.offsets[i] = (start + end) * 0.5 + (static_cast<int>(i) < boundary ? -openedL : openedR);
        const double across = std::clamp((cursor - restCentre(i)) / pitch + 0.5, 0.0, 1.0);
        if (across > 0.0) {
            // Only near the ends of the slot can it miss the icon.
            astray = std::lerp(start, end, across) * std::pow(2.0 * across - 1.0, 8);
        }
        start = end;
    }
    const double hidden = spacing * 0.5;
    astray -= std::clamp(astray, -hidden, hidden);
    if (astray != 0.0) {
        const double between = parabolicZoomFactor(pitch * 0.5, iconSize, maxZoomFactor, sigmaFactor) - 1.0;
        for (std::size_t i = 0; i < n; ++i) {
            // The icons beside the separator move as one.
            const bool beside = hasBoundary && boundary > 0 && (static_cast<int>(i) == boundary || static_cast<int>(i) == boundary - 1);
            const double scale = beside ? std::max(layout.scales[boundary - 1], layout.scales[boundary]) : layout.scales[i];
            layout.offsets[i] -= astray * std::min(1.0, (scale - 1.0) / between);
        }
    }
    // The slots can be wider than their icons, which would leave the cursor
    // beside the icon it rests on, on its neighbor, or in a gap out of reach of
    // both.
    // The two icons around the cursor close in until the gap between them is
    // the spacing: half of it reaches the cursor from one of them. This eases
    // in from the middle of the icons. The separator keeps its room.
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const double fromStart = cursor - restCentre(i);
        const double toEnd = restCentre(i + 1) - cursor;
        if (fromStart < 0.0 || toEnd < 0.0 || (hasBoundary && static_cast<int>(i) + 1 == boundary)) {
            continue;
        }
        const double halves = iconSize * (layout.scales[i] + layout.scales[i + 1]) * 0.5;
        const double excess = std::max(0.0, fromStart + toEnd - layout.offsets[i] + layout.offsets[i + 1] - halves - spacing);
        const double part = std::min(1.0, std::min(fromStart, toEnd) / (iconSize * 0.5));
        layout.offsets[i] += excess * 0.5 * part;
        layout.offsets[i + 1] -= excess * 0.5 * part;
    }
    // The icon that the cursor rests on stays within half the spacing, and under
    // the cursor if the neighbor would be. The farther the cursor is from its
    // place, the looser the hold.
    const auto missOf = [&](std::size_t i) {
        return std::abs(cursor - restCentre(i) - layout.offsets[i]) - iconSize * layout.scales[i] * 0.5;
    };
    for (std::size_t i = 0; i < n; ++i) {
        const double toCursor = cursor - restCentre(i);
        const std::size_t next = toCursor < 0.0 ? i - 1 : i + 1; // past the end: none
        const double beside = std::max(0.0, std::abs(toCursor) - iconSize * 0.5);
        const double miss = (next < n ? std::clamp(missOf(next), 0.0, hidden) : 0.0) + 1.5 * maxZoomFactor * beside;
        const double reach = iconSize * layout.scales[i] * 0.5 + miss;
        layout.offsets[i] = std::clamp(layout.offsets[i], toCursor - reach, toCursor + reach);
    }
    keepIconsInBounds();
    // With a wide spacing the slots can be much narrower than the icons: the
    // background still covers the ones at its ends.
    const double firstStart = restCentre(0) + layout.offsets.front() - iconSize * layout.scales.front() * 0.5;
    const double lastEnd = restCentre(n - 1) + layout.offsets.back() + iconSize * layout.scales.back() * 0.5;
    layout.leadingGrowth = std::max(before * leadingShare() + openedL, std::min(restBackgroundStart - firstStart, roomL));
    layout.trailingGrowth = std::max(after * trailingShare() + openedR, std::min(lastEnd - restBackgroundEnd, roomR));
    return layout;
}

} // namespace krema
