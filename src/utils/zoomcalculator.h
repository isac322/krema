// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <ranges>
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
/// A divider between two zones: the space in front of item @p first beyond the
/// spacing, or less than it when negative. No divider when @p first is -1.
struct ZoneGap {
    int first = -1;
    double extra = 0.0;
};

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
/// row extent. @p endGap is the same for a second divider.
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
/// - The icons beside a divider keep the space between them that they have at
///   rest, so its margins never change. What their slots lack for that opens
///   away from the cursor, out of the same room; the other icons overlap more.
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
                                                    double sigmaFactor = kDefaultZoomSigmaFactor,
                                                    ZoneGap endGap = {})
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

    const std::array<ZoneGap, 2> gaps{ZoneGap{boundary, boundaryGap}, endGap};
    const auto isDivided = [count](const ZoneGap &gap) {
        return gap.first >= 0 && gap.first < count;
    };
    const auto restCentre = [&](std::size_t i) {
        double centre = restStart + static_cast<double>(i) * pitch + iconSize * 0.5;
        for (const ZoneGap &gap : gaps) {
            if (isDivided(gap) && static_cast<int>(i) >= gap.first) {
                centre += gap.extra;
            }
        }
        return centre;
    };
    // Whether a divider with an icon on both sides is in front of item i.
    const auto isJoined = [&](std::size_t i) {
        return i > 0 && i < n
            && std::ranges::any_of(
                   gaps,
                   [i](const ZoneGap &gap) {
                       return gap.first == static_cast<int>(i);
                   });
    };
    for (std::size_t i = 0; i < n; ++i) {
        layout.scales[i] = parabolicZoomFactor(restCentre(i) - cursor, iconSize, maxZoomFactor, sigmaFactor);
    }

    // An overfull row already rests past the bounds: moving its zoomed icons
    // inwards would bring hidden icons in front of the visible ones.
    const bool rowFits = restCentre(0) - iconSize * 0.5 >= minEdge && restCentre(n - 1) + iconSize * 0.5 <= maxEdge;
    // What the two icons around the divider in front of item i need beyond
    // their distance at rest.
    const auto joinedGrowth = [&](std::size_t i) {
        return iconSize * (layout.scales[i - 1] + layout.scales[i] - 2.0) * 0.5;
    };
    const auto keepIconsInBounds = [&] {
        if (!rowFits) {
            return;
        }
        const auto half = [&](std::size_t i) {
            return iconSize * layout.scales[i] * 0.5;
        };
        // Several icons may be held at one bound: this distance keeps their
        // centres, and with them the hit test, in order. Neighbours of a divider
        // keep theirs.
        const auto joinedDistance = [&](std::size_t i) {
            return restCentre(i) + layout.offsets[i] - restCentre(i - 1) - layout.offsets[i - 1];
        };
        const bool keepsMargins = style == ZoomStyle::Parabolic;
        const double room = std::max(0.0, maxEdge - minEdge - half(0) - half(n - 1));
        double joinedRoom = 0.0;
        std::size_t loose = n - 1;
        for (std::size_t i = 1; keepsMargins && i < n; ++i) {
            if (isJoined(i)) {
                joinedRoom += joinedDistance(i);
                --loose;
            }
        }
        std::vector<double> distances(n);
        for (std::size_t i = 1; i < n; ++i) {
            distances[i] = joinedDistance(i);
        }
        const double joinedShare = joinedRoom > room ? room / joinedRoom : 1.0;
        const double step = loose > 0 ? std::clamp((room - joinedRoom) / static_cast<double>(loose), 0.0, pitch * 0.5) : 0.0;
        const auto distanceBefore = [&](std::size_t i) { // from the icon in front of it
            return keepsMargins && isJoined(i) ? distances[i] * joinedShare : step;
        };
        double previous = -std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < n; ++i) {
            const double rest = restCentre(i);
            const double limit = i > 0 ? previous + distanceBefore(i) : previous;
            previous = std::max({limit, minEdge + half(i), std::min(rest + layout.offsets[i], maxEdge - half(i))});
            layout.offsets[i] = previous - rest;
        }
        double limit = maxEdge - half(n - 1);
        for (std::size_t i = n; i-- > 0;) {
            const double rest = restCentre(i);
            const double centre = std::min({limit, rest + layout.offsets[i], maxEdge - half(i)});
            layout.offsets[i] = centre - rest;
            if (i > 0) {
                limit = centre - distanceBefore(i);
            }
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
    double rowEnd = rowStart + static_cast<double>(n) * pitch;
    for (const ZoneGap &gap : gaps) {
        rowEnd += isDivided(gap) ? gap.extra : 0.0;
    }
    // 0 keeps the sampled sum, 1 takes the integral.
    const double smoothing = std::max(std::clamp(maxZoomFactor - 2.0, 0.0, 1.0), std::clamp(std::abs(sigmaFactor - kDefaultZoomSigmaFactor) * 10.0, 0.0, 1.0));
    const auto bumpOver = [cursor, sigma](double from, double to) {
        return std::erf((to - cursor) / sigma) - std::erf((from - cursor) / sigma);
    };
    // The part of the bump over the dividers, where no icon grows.
    double emptyL = 0.0;
    double emptyR = 0.0;
    for (const ZoneGap &gap : gaps) {
        if (isDivided(gap)) {
            const double gapEnd = restCentre(static_cast<std::size_t>(gap.first)) - pitch * 0.5;
            const double gapStart = gapEnd - gap.extra;
            emptyL += bumpOver(std::min(gapStart, cursor), std::min(gapEnd, cursor));
            emptyR += bumpOver(std::max(gapStart, cursor), std::max(gapEnd, cursor));
        }
    }
    double growth = sampledGrowth;
    if (smoothing > 0.0) {
        const double covered = bumpOver(rowStart, rowEnd) - emptyL - emptyR;
        const double integral = std::max(0.0, iconSize * (maxZoomFactor - 1.0) * sigma / (2.0 * std::numbers::inv_sqrtpi * pitch) * covered);
        growth += (integral - sampledGrowth) * smoothing;
    }
    const double shareL = std::max(0.0, std::erf(std::max(0.0, cursor - rowStart) / sigma) - emptyL);
    const double shareR = std::max(0.0, std::erf(std::max(0.0, rowEnd - cursor) / sigma) - emptyR);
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
    double leadingShare = 1.0;
    double trailingShare = 1.0;
    const auto fitted = [&](double push) {
        return push * (push < 0.0 ? leadingShare : trailingShare);
    };
    std::vector<double> starts(n + 1, -before); // unfitted push of each slot's start
    for (std::size_t i = 0; i < n; ++i) {
        starts[i + 1] = starts[i] + itemGrowth(i);
    }
    const auto slotOffset = [&](std::size_t i) {
        return (fitted(starts[i]) + fitted(starts[i + 1])) * 0.5;
    };
    // What the slots beside a divider lack, or have too much, to keep its
    // margins. It opens away from the cursor; while the cursor is between the
    // two icons, both make way. Shares and openings depend on each other: a
    // smaller share needs wider openings, which leave less to share.
    struct Opening {
        double leading = 0.0;
        double trailing = 0.0;
    };
    std::array<Opening, 2> openings;
    double openedL = 0.0;
    double openedR = 0.0;
    for (int pass = 0; pass < 256; ++pass) {
        openedL = 0.0;
        openedR = 0.0;
        for (std::size_t k = 0; k < gaps.size(); ++k) {
            const auto first = static_cast<std::size_t>(gaps[k].first);
            if (gaps[k].first <= 0 || !isDivided(gaps[k])) {
                continue;
            }
            const double lack = joinedGrowth(first) - (slotOffset(first) - slotOffset(first - 1));
            const double across = std::clamp((cursor - restCentre(first - 1)) / (restCentre(first) - restCentre(first - 1)), 0.0, 1.0);
            openings[k] = {across * lack, (1.0 - across) * lack};
            openedL += openings[k].leading;
            openedR += openings[k].trailing;
        }
        // Openings alone can need more than one end has: the other gives way.
        const double freeL = roomL - openedL - std::max(0.0, openedR - roomR);
        const double freeR = roomR - openedR - std::max(0.0, openedL - roomL);
        const double leading = before > 0.0 ? std::clamp(freeL / before, 0.0, 1.0) : 1.0;
        const double trailing = after > 0.0 ? std::clamp(freeR / after, 0.0, 1.0) : 1.0;
        const bool isSettled = std::abs(leading - leadingShare) + std::abs(trailing - trailingShare) < 1e-12;
        leadingShare = leading;
        trailingShare = trailing;
        if (isSettled) {
            break;
        }
    }

    // The growth that lies before the cursor is only close to that of the slots
    // before it, so their ends pass the cursor a pixel or two off. The spacing
    // hides that; without it the magnified icons make up for the rest.
    // The margins only shrink when both together have too little.
    if (const double opened = openedL + openedR; opened > roomL + roomR) {
        const double share = (roomL + roomR) / opened;
        for (Opening &opening : openings) {
            opening.leading *= share;
            opening.trailing *= share;
        }
        openedL *= share;
        openedR *= share;
    }
    const double shift = std::max(0.0, openedL - roomL) - std::max(0.0, openedR - roomR);
    const double usedL = before * leadingShare + openedL - shift;
    const double usedR = after * trailingShare + openedR + shift;

    double astray = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double start = fitted(starts[i]);
        const double end = fitted(starts[i + 1]);
        layout.offsets[i] = (start + end) * 0.5 + shift;
        for (std::size_t k = 0; k < gaps.size(); ++k) {
            layout.offsets[i] += static_cast<int>(i) < gaps[k].first ? -openings[k].leading : openings[k].trailing;
        }
        const double across = std::clamp((cursor - restCentre(i)) / pitch + 0.5, 0.0, 1.0);
        if (across > 0.0) {
            // Only near the ends of the slot can it miss the icon. Beside a
            // divider the openings take care of that.
            astray = isJoined(across < 0.5 ? i : i + 1) ? 0.0 : std::lerp(start, end, across) * std::pow(2.0 * across - 1.0, 8);
        }
    }
    // The icons beside a divider move as one from here on.
    const auto firstJoined = [&](std::size_t i) {
        while (isJoined(i)) {
            --i;
        }
        return i;
    };
    const auto lastJoined = [&](std::size_t i) {
        while (isJoined(i + 1)) {
            ++i;
        }
        return i;
    };
    const auto moveBy = [&](std::size_t i, double distance) {
        for (std::size_t j = firstJoined(i), last = lastJoined(i); j <= last; ++j) {
            layout.offsets[j] += distance;
        }
    };
    const double hidden = spacing * 0.5;
    astray -= std::clamp(astray, -hidden, hidden);
    if (astray != 0.0) {
        const double between = parabolicZoomFactor(pitch * 0.5, iconSize, maxZoomFactor, sigmaFactor) - 1.0;
        for (std::size_t i = 0; i < n; ++i) {
            const auto joined = std::ranges::subrange(layout.scales.begin() + static_cast<std::ptrdiff_t>(firstJoined(i)),
                                                      layout.scales.begin() + static_cast<std::ptrdiff_t>(lastJoined(i)) + 1);
            const double scale = std::ranges::max(joined);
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
        if (fromStart < 0.0 || toEnd < 0.0 || (isJoined(i + 1))) {
            continue;
        }
        const double halves = iconSize * (layout.scales[i] + layout.scales[i + 1]) * 0.5;
        const double excess = std::max(0.0, fromStart + toEnd - layout.offsets[i] + layout.offsets[i + 1] - halves - spacing);
        const double part = std::min(1.0, std::min(fromStart, toEnd) / (iconSize * 0.5));
        moveBy(i, excess * 0.5 * part);
        moveBy(i + 1, -excess * 0.5 * part);
    }
    // The icon that the cursor rests on stays within half the spacing, and under
    // the cursor if the neighbor would be. The farther the cursor is from its
    // place, the looser the hold.
    const auto missOf = [&](std::size_t i) {
        return std::abs(cursor - restCentre(i) - layout.offsets[i]) - iconSize * layout.scales[i] * 0.5;
    };
    const auto missing = [&](std::size_t i) { // what brings it back
        const double toCursor = cursor - restCentre(i);
        const std::size_t next = toCursor < 0.0 ? i - 1 : i + 1; // past the end: none
        const double beside = std::max(0.0, std::abs(toCursor) - iconSize * 0.5);
        double nextMiss = next < n ? hidden : 0.0;
        if (next < n) {
            for (std::size_t j = firstJoined(next), last = lastJoined(next); j <= last; ++j) {
                nextMiss = j == i ? nextMiss : std::clamp(missOf(j), 0.0, nextMiss);
            }
        }
        double miss = nextMiss + 1.5 * maxZoomFactor * beside;
        // An icon behind a divider does not take the cursor from the one in front.
        for (std::size_t j = firstJoined(i), last = lastJoined(i); j <= last; ++j) {
            if (j != i && (toCursor < 0.0 ? j > i : j < i)) {
                miss = std::min(miss, std::max(0.0, missOf(j)));
            }
        }
        const double reach = iconSize * layout.scales[i] * 0.5 + miss;
        return std::clamp(layout.offsets[i], toCursor - reach, toCursor + reach) - layout.offsets[i];
    };
    for (std::size_t i = 0; i < n; ++i) {
        moveBy(i, missing(i));
    }
    keepIconsInBounds();
    // At a bound that comes before a margin.
    for (std::size_t i = 0; i < n; ++i) {
        layout.offsets[i] += missing(i);
    }

    // With a wide spacing the slots can be much narrower than the icons: the
    // background still covers the ones at its ends.
    const double firstStart = restCentre(0) + layout.offsets.front() - iconSize * layout.scales.front() * 0.5;
    const double lastEnd = restCentre(n - 1) + layout.offsets.back() + iconSize * layout.scales.back() * 0.5;
    layout.leadingGrowth = std::max({0.0, std::min(usedL, roomL), std::min(restBackgroundStart - firstStart, roomL)});
    layout.trailingGrowth = std::max({0.0, std::min(usedR, roomR), std::min(lastEnd - restBackgroundEnd, roomR)});
    return layout;
}

} // namespace krema
