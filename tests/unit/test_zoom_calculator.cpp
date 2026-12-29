// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "utils/zoomcalculator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;

/// Zoom factor of an icon on the default curve.
static double bellZoom(double distance, double iconSize, double maxZoomFactor, double spread = krema::kDefaultZoomSpread)
{
    const krema::ZoomCurve bell;
    return 1.0 + std::max(0.0, maxZoomFactor - 1.0) * bell.height(distance / bell.widthFor(spread, iconSize, 0.0));
}

TEST_CASE("Parabolic zoom factor", "[zoom]")
{
    SECTION("Distance 0 gives maximum zoom")
    {
        double f = bellZoom(0.0, 48.0, 1.6);
        REQUIRE_THAT(f, WithinAbs(1.6, 0.001));
    }

    SECTION("Large distance gives zoom near 1.0")
    {
        double f = bellZoom(500.0, 48.0, 1.6);
        REQUIRE_THAT(f, WithinAbs(1.0, 0.01));
    }

    SECTION("maxZoomFactor 1.0 always returns 1.0")
    {
        double f = bellZoom(0.0, 48.0, 1.0);
        REQUIRE_THAT(f, WithinAbs(1.0, 0.001));
    }

    SECTION("maxZoomFactor below 1.0 returns 1.0")
    {
        double f = bellZoom(0.0, 48.0, 0.5);
        REQUIRE_THAT(f, WithinAbs(1.0, 0.001));
    }

    SECTION("Zoom decreases with distance")
    {
        double f10 = bellZoom(10.0, 48.0, 1.6);
        double f30 = bellZoom(30.0, 48.0, 1.6);
        double f60 = bellZoom(60.0, 48.0, 1.6);
        REQUIRE(f10 > f30);
        REQUIRE(f30 > f60);
    }

    SECTION("Symmetry: positive and negative distance give same result")
    {
        double fPos = bellZoom(25.0, 48.0, 1.6);
        double fNeg = bellZoom(-25.0, 48.0, 1.6);
        REQUIRE_THAT(fPos, WithinAbs(fNeg, 0.0001));
    }

    SECTION("Different icon sizes scale the curve")
    {
        // Larger icon → wider Gaussian → less falloff at same distance
        double fSmall = bellZoom(30.0, 32.0, 1.6);
        double fLarge = bellZoom(30.0, 64.0, 1.6);
        REQUIRE(fLarge > fSmall);
    }

    SECTION("Curve at one sigma matches the dock's exp(-(d/sigma)^2) Gaussian")
    {
        // sigma = 48 * 1.2 = 57.6 → factor at d = sigma is 1 + 0.6 / e
        double f = bellZoom(57.6, 48.0, 1.6);
        REQUIRE_THAT(f, WithinAbs(1.0 + 0.6 * std::exp(-1.0), 1e-9));
    }

    SECTION("Wider sigma factor spreads the zoom to farther icons")
    {
        double fTight = bellZoom(52.0, 48.0, 1.6, 0.8);
        double fWide = bellZoom(52.0, 48.0, 1.6, 1.8);
        REQUIRE(fWide > fTight);
    }
}

namespace
{

// Test row: 12 icons of 48px with 4px spacing resting at [10, restEnd),
// background 8px wider on each side.
constexpr int kCount = 12;
constexpr double kRestStart = 10.0;
constexpr double kIconSize = 48.0;
constexpr double kSpacing = 4.0;
constexpr double kPitch = kIconSize + kSpacing;
constexpr double kRestEnd = kRestStart + kCount * kPitch - kSpacing;
constexpr double kBackgroundMargin = 8.0;
constexpr double kBgStart = kRestStart - kBackgroundMargin;
constexpr double kBgEnd = kRestEnd + kBackgroundMargin;
constexpr double kRowCentre = (kBgStart + kBgEnd) / 2.0; // background is symmetric about the row
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kZoomLevels[] = {1.4, 1.6, 2.0};
constexpr krema::ZoomStyle kStyles[] = {krema::ZoomStyle::Parabolic, krema::ZoomStyle::InPlace};

krema::DockZoomLayout
zoomAt(double cursor, double maxZoom, krema::ZoomStyle style = krema::ZoomStyle::Parabolic, bool active = true, double minEdge = -kInf, double maxEdge = kInf)
{
    return krema::computeDockZoom(kCount, kRestStart, kIconSize, kSpacing, -1, 0.0, kBgStart, kBgEnd, maxZoom, style, active, cursor, minEdge, maxEdge);
}

double restCentre(int i)
{
    return kRestStart + i * kPitch + kIconSize / 2.0;
}

double zoomedCentre(const krema::DockZoomLayout &layout, int i)
{
    return restCentre(i) + layout.offsets[static_cast<std::size_t>(i)];
}

double zoomedWidth(const krema::DockZoomLayout &layout, int i)
{
    return kIconSize * layout.scales[static_cast<std::size_t>(i)];
}

double zoomedLeading(const krema::DockZoomLayout &layout, int i)
{
    return zoomedCentre(layout, i) - zoomedWidth(layout, i) / 2.0;
}

double zoomedTrailing(const krema::DockZoomLayout &layout, int i)
{
    return zoomedCentre(layout, i) + zoomedWidth(layout, i) / 2.0;
}

double totalGrowth(const krema::DockZoomLayout &layout)
{
    double growth = 0.0;
    for (double scale : layout.scales) {
        growth += kIconSize * (scale - 1.0);
    }
    return growth;
}

// Cursor positions in 0.25px steps over [first, last].
std::vector<double> positions(double first, double last)
{
    std::vector<double> xs;
    for (double x = first; x <= last + 1e-9; x += 0.25) {
        xs.push_back(x);
    }
    return xs;
}

// From two pitches before the background to two pitches after it.
std::vector<double> sweepPositions()
{
    return positions(kBgStart - 2.0 * kPitch, kBgEnd + 2.0 * kPitch);
}

// Direction reversals of a sampled value, ignoring wiggles up to @p tolerance:
// a reversal counts once the value has moved back by more than the tolerance
// from its latest extreme.
int reversals(const std::vector<double> &values, double tolerance)
{
    int count = 0;
    int direction = 0; // 0 = not moved beyond the tolerance yet
    double high = values.front();
    double low = values.front();
    for (double v : values) {
        high = std::max(high, v);
        low = std::min(low, v);
        if (direction == 0) {
            if (high - v > tolerance) {
                direction = -1;
                low = v;
            } else if (v - low > tolerance) {
                direction = 1;
                high = v;
            }
        } else if (direction > 0 && high - v > tolerance) {
            ++count;
            direction = -1;
            low = v;
        } else if (direction < 0 && v - low > tolerance) {
            ++count;
            direction = 1;
            high = v;
        }
    }
    return count;
}

void requireRestLayout(const krema::DockZoomLayout &layout)
{
    REQUIRE(layout.scales.size() == static_cast<std::size_t>(kCount));
    REQUIRE(layout.offsets.size() == static_cast<std::size_t>(kCount));
    for (std::size_t i = 0; i < static_cast<std::size_t>(kCount); ++i) {
        REQUIRE(layout.scales[i] == 1.0);
        REQUIRE(layout.offsets[i] == 0.0);
    }
    REQUIRE(layout.leadingGrowth == 0.0);
    REQUIRE(layout.trailingGrowth == 0.0);
}

} // namespace

TEST_CASE("Dock zoom rest state", "[zoom][layout]")
{
    SECTION("Inactive layout is the rest layout for every style")
    {
        for (krema::ZoomStyle style : kStyles) {
            for (double cursor : {-200.0, kBgStart, restCentre(3), restCentre(3) + 13.0, kBgEnd + 500.0}) {
                requireRestLayout(zoomAt(cursor, 1.6, style, /*active=*/false));
            }
        }
    }

    SECTION("maxZoomFactor at or below 1 keeps every item at rest")
    {
        for (krema::ZoomStyle style : kStyles) {
            for (double maxZoom : {1.0, 0.5}) {
                requireRestLayout(zoomAt(restCentre(3), maxZoom, style));
            }
        }
    }

    SECTION("Empty row yields no items")
    {
        for (int count : {0, -3}) {
            const auto layout = krema::computeDockZoom(count,
                                                       kRestStart,
                                                       kIconSize,
                                                       kSpacing,
                                                       -1,
                                                       0.0,
                                                       kBgStart,
                                                       kBgEnd,
                                                       1.6,
                                                       krema::ZoomStyle::Parabolic,
                                                       true,
                                                       restCentre(0),
                                                       -kInf,
                                                       kInf);
            REQUIRE(layout.scales.empty());
            REQUIRE(layout.offsets.empty());
            REQUIRE(layout.leadingGrowth == 0.0);
            REQUIRE(layout.trailingGrowth == 0.0);
        }
    }
}

TEST_CASE("Separated parabolic zoom keeps its fixed boundary gap and bounded motion", "[zoom][layout][separator]")
{
    constexpr int count = 6;
    constexpr int boundary = 3;
    constexpr double extra = kSpacing + 1.0;
    constexpr double restEnd = kRestStart + count * kPitch - kSpacing + extra;
    constexpr double backgroundEnd = restEnd + kBackgroundMargin;
    constexpr double rowCentre = (kBgStart + backgroundEnd) / 2.0;
    const auto centre = [](int i) {
        return kRestStart + i * kPitch + kIconSize / 2.0 + (i >= boundary ? extra : 0.0);
    };
    const auto calculate = [](double cursor, double minEdge, double maxEdge, bool active, krema::ZoomStyle style) {
        return krema::
            computeDockZoom(count, kRestStart, kIconSize, kSpacing, boundary, extra, kBgStart, backgroundEnd, 1.6, style, active, cursor, minEdge, maxEdge);
    };

    SECTION("Rest and InPlace preserve actual rest centres without translations")
    {
        for (const auto style : kStyles) {
            const auto rest = calculate(centre(boundary), -kInf, kInf, false, style);
            REQUIRE(rest.leadingGrowth == 0.0);
            REQUIRE(rest.trailingGrowth == 0.0);
            for (int i = 0; i < count; ++i) {
                REQUIRE(rest.scales[static_cast<std::size_t>(i)] == 1.0);
                REQUIRE(rest.offsets[static_cast<std::size_t>(i)] == 0.0);
            }
        }
        const auto inPlace = calculate(centre(boundary), kBgStart, backgroundEnd, true, krema::ZoomStyle::InPlace);
        for (int i = 0; i < count; ++i) {
            REQUIRE(inPlace.offsets[static_cast<std::size_t>(i)] == 0.0);
            REQUIRE_THAT(inPlace.scales[static_cast<std::size_t>(i)], WithinAbs(bellZoom(centre(i) - centre(boundary), kIconSize, 1.6), 1e-12));
        }
    }

    SECTION("Full positional room leaves normal gaps and a twice-spaced stroke slot")
    {
        for (double cursor : {centre(boundary - 1), rowCentre, centre(boundary)}) {
            const auto layout = calculate(cursor, -kInf, kInf, true, krema::ZoomStyle::Parabolic);
            const auto mirrored = calculate(2.0 * rowCentre - cursor, -kInf, kInf, true, krema::ZoomStyle::Parabolic);
            REQUIRE_THAT(layout.leadingGrowth, WithinAbs(mirrored.trailingGrowth, 1e-9));
            for (int i = 1; i < count; ++i) {
                const auto previous = static_cast<std::size_t>(i - 1);
                const auto current = static_cast<std::size_t>(i);
                const double trailing = centre(i - 1) + layout.offsets[previous] + kIconSize * layout.scales[previous] / 2.0;
                const double leading = centre(i) + layout.offsets[current] - kIconSize * layout.scales[current] / 2.0;
                REQUIRE_THAT(leading - trailing, WithinAbs(kSpacing + (i == boundary ? extra : 0.0), 1e-9));
            }
        }
    }

    SECTION("Tight surface bounds preserve full scales and continuous contained positional slots")
    {
        constexpr double roomL = 10.0;
        constexpr double roomR = 15.0;
        const auto cursors = positions(centre(boundary - 2), centre(boundary + 1));
        auto previous = calculate(cursors.front(), kBgStart - roomL, backgroundEnd + roomR, true, krema::ZoomStyle::Parabolic);
        for (double cursor : cursors) {
            const auto free = calculate(cursor, -kInf, kInf, true, krema::ZoomStyle::Parabolic);
            const auto layout = calculate(cursor, kBgStart - roomL, backgroundEnd + roomR, true, krema::ZoomStyle::Parabolic);
            REQUIRE(layout.scales == free.scales);
            REQUIRE(layout.leadingGrowth <= roomL + 1e-9);
            REQUIRE(layout.trailingGrowth <= roomR + 1e-9);
            // Slots are at least as wide as a resting icon.
            REQUIRE(centre(0) + layout.offsets.front() - kIconSize / 2.0 >= kRestStart - roomL - 1e-9);
            REQUIRE(centre(count - 1) + layout.offsets.back() + kIconSize / 2.0 <= restEnd + roomR + 1e-9);
            // Whatever the bounds leave goes to the separator's gap first.
            const double before = centre(boundary - 1) + layout.offsets[boundary - 1] + kIconSize / 2.0;
            const double after = centre(boundary) + layout.offsets[boundary] - kIconSize / 2.0;
            REQUIRE(after - before >= kSpacing + extra - 1e-9);
            for (int i = 0; i < count; ++i) {
                const auto index = static_cast<std::size_t>(i);
                REQUIRE(std::abs(layout.offsets[index] - previous.offsets[index]) < 0.5);
                REQUIRE(std::abs(layout.scales[index] - previous.scales[index]) < 0.02);
            }
            previous = layout;
        }
    }
}

TEST_CASE("The margins of dividers never change while the dock zooms", "[zoom][layout][separator]")
{
    struct Row {
        int count;
        krema::ZoneGap launchers, rest;
    };
    // 27% of 64 px, a margin of its own, none at all, and a zone of one icon.
    const Row row =
        GENERATE(Row{12, {5, 29.0}, {}}, Row{12, {}, {11, 29.0}}, Row{12, {5, 29.0}, {11, 123.0}}, Row{12, {5, -5.0}, {6, 29.0}}, Row{3, {1, 29.0}, {2, 29.0}});
    const double room = GENERATE(44.0, 100.0, 1000.0); // shrink-to-fit leaves at least 44 px
    const double zoom = GENERATE(1.2, 1.8, 2.2, 3.0);
    const double spread = GENERATE(0.8, 1.2, 2.0);
    constexpr double icon = 64.0;
    constexpr double spacing = 6.0;
    const auto gapsBefore = [&](int i) {
        return (row.launchers.first > 0 && i >= row.launchers.first ? row.launchers.extra : 0.0)
            + (row.rest.first > 0 && i >= row.rest.first ? row.rest.extra : 0.0);
    };
    const auto centre = [&](int i) {
        return i * (icon + spacing) + gapsBefore(i) + icon / 2;
    };
    const double end = centre(row.count - 1) + icon / 2;
    const auto at = [&](double cursor) {
        return krema::computeDockZoom(row.count,
                                      0.0,
                                      icon,
                                      spacing,
                                      row.launchers.first,
                                      row.launchers.extra,
                                      -8.0,
                                      end + 8.0,
                                      zoom,
                                      krema::ZoomStyle::Parabolic,
                                      true,
                                      cursor,
                                      -8.0 - room,
                                      end + 8.0 + room,
                                      spread,
                                      row.rest);
    };
    INFO("room " << room << " zoom " << zoom << " spread " << spread << " rows " << row.count << " at " << row.launchers.first << ", " << row.rest.first);
    // What the icons beside the dividers need has to fit at all.
    const bool fits = room > 500.0 || (row.count > 3 && zoom < (room > 50.0 ? 2.5 : 2.0));
    auto previous = at(0.0);
    for (double cursor = 0.0; cursor <= end; cursor += 0.5) {
        const auto layout = at(cursor);
        for (int i = 0; i < row.count; ++i) {
            const auto k = static_cast<std::size_t>(i);
            INFO("cursor " << cursor << " icon " << i);
            REQUIRE(std::abs(layout.offsets[k] - previous.offsets[k]) < 0.75 * zoom);
            const bool under = std::abs(cursor - centre(i)) <= icon / 2;
            if (under) {
                REQUIRE(std::abs(cursor - centre(i) - layout.offsets[k]) <= icon * layout.scales[k] / 2 + spacing / 2);
            }
            if (fits && i > 0 && (i == row.launchers.first || i == row.rest.first)) {
                const double left = centre(i - 1) + layout.offsets[k - 1] + icon * layout.scales[k - 1] / 2;
                const double right = centre(i) + layout.offsets[k] - icon * layout.scales[k] / 2;
                REQUIRE_THAT(right - left, WithinAbs(centre(i) - centre(i - 1) - icon, 1e-6));
            }
        }
        REQUIRE(layout.leadingGrowth >= -1e-9);
        REQUIRE(layout.leadingGrowth <= room + 1e-9);
        REQUIRE(layout.trailingGrowth <= room + 1e-9);
        previous = layout;
    }
}

TEST_CASE("Absent separator zones retain the ordinary zoom layout", "[zoom][layout][separator]")
{
    for (const auto style : kStyles) {
        for (int boundary : {-1, kCount}) {
            for (double cursor : {restCentre(0), kRowCentre, restCentre(kCount - 1)}) {
                const auto ordinary = zoomAt(cursor, 1.6, style);
                const auto absent = krema::
                    computeDockZoom(kCount, kRestStart, kIconSize, kSpacing, boundary, kSpacing + 1.0, kBgStart, kBgEnd, 1.6, style, true, cursor, -kInf, kInf);
                REQUIRE(absent.scales == ordinary.scales);
                REQUIRE(absent.offsets == ordinary.offsets);
                REQUIRE(absent.leadingGrowth == ordinary.leadingGrowth);
                REQUIRE(absent.trailingGrowth == ordinary.trailingGrowth);
            }
        }
    }
}

TEST_CASE("Parabolic zoom scales along the Gaussian curve", "[zoom][layout]")
{
    for (double maxZoom : kZoomLevels) {
        for (double cursor : sweepPositions()) {
            const auto layout = zoomAt(cursor, maxZoom);
            for (int i = 0; i < kCount; ++i) {
                const double expected = bellZoom(restCentre(i) - cursor, kIconSize, maxZoom);
                REQUIRE_THAT(layout.scales[static_cast<std::size_t>(i)], WithinAbs(expected, 1e-12));
            }
        }
    }
}

TEST_CASE("Parabolic zoom keeps the dock still while the cursor crosses its middle", "[zoom][layout]")
{
    // The defect this replaces: pinning the icon under the cursor to the
    // cursor made both background edges and every icon slide back and forth
    // once per icon while the pointer moved along the dock.
    for (double maxZoom : kZoomLevels) {
        const auto reference = zoomAt(kRowCentre, maxZoom);
        for (double cursor : positions(restCentre(3), restCentre(kCount - 4))) {
            const auto layout = zoomAt(cursor, maxZoom);
            REQUIRE_THAT(layout.leadingGrowth, WithinAbs(reference.leadingGrowth, 0.01));
            REQUIRE_THAT(layout.trailingGrowth, WithinAbs(reference.trailingGrowth, 0.01));
            // The outermost icons are beyond the bump: they must not track the cursor.
            REQUIRE_THAT(zoomedCentre(layout, 0), WithinAbs(zoomedCentre(reference, 0), 0.05));
            REQUIRE_THAT(zoomedCentre(layout, kCount - 1), WithinAbs(zoomedCentre(reference, kCount - 1), 0.05));
        }
        // The growth is shared evenly while the bump lies fully over the row.
        REQUIRE_THAT(reference.leadingGrowth, WithinAbs(reference.trailingGrowth, 1e-6));
        REQUIRE(reference.leadingGrowth > 0.0);
    }
}

TEST_CASE("Parabolic zoom moves each background edge back at most once per sweep", "[zoom][layout]")
{
    // Each edge grows as the bump arrives and shrinks as it leaves; it must
    // never oscillate while the cursor moves in one direction.
    for (double maxZoom : kZoomLevels) {
        std::vector<double> leadingEdge;
        std::vector<double> trailingEdge;
        for (double cursor : sweepPositions()) {
            const auto layout = zoomAt(cursor, maxZoom);
            leadingEdge.push_back(kBgStart - layout.leadingGrowth);
            trailingEdge.push_back(kBgEnd + layout.trailingGrowth);
        }
        REQUIRE(reversals(leadingEdge, 0.01) <= 1);
        REQUIRE(reversals(trailingEdge, 0.01) <= 1);
    }
}

TEST_CASE("Parabolic zoom pushes neighbours aside with the unscaled gap", "[zoom][layout]")
{
    for (double maxZoom : kZoomLevels) {
        for (double cursor : sweepPositions()) {
            const auto layout = zoomAt(cursor, maxZoom);
            for (int i = 0; i + 1 < kCount; ++i) {
                REQUIRE_THAT(zoomedLeading(layout, i + 1) - zoomedTrailing(layout, i), WithinAbs(kSpacing, 1e-9));
            }
            // The background grows by exactly the row's growth and still
            // wraps the zoomed row with its rest margin.
            REQUIRE_THAT(layout.leadingGrowth + layout.trailingGrowth, WithinAbs(totalGrowth(layout), 1e-9));
            REQUIRE_THAT(zoomedLeading(layout, 0), WithinAbs(kRestStart - layout.leadingGrowth, 1e-9));
            REQUIRE_THAT(zoomedTrailing(layout, kCount - 1), WithinAbs(kRestEnd + layout.trailingGrowth, 1e-9));
            REQUIRE(layout.leadingGrowth >= 0.0);
            REQUIRE(layout.trailingGrowth >= 0.0);
        }
    }
}

TEST_CASE("Parabolic zoom keeps the hovered icon under the cursor", "[zoom][layout]")
{
    for (double maxZoom : kZoomLevels) {
        // On an icon centre the icon does not move.
        for (int i = 3; i < kCount - 3; ++i) {
            const auto layout = zoomAt(restCentre(i), maxZoom);
            REQUIRE_THAT(layout.offsets[static_cast<std::size_t>(i)], WithinAbs(0.0, 0.01));
            REQUIRE_THAT(layout.scales[static_cast<std::size_t>(i)], WithinAbs(maxZoom, 1e-12));
        }
        // Anywhere over an icon's rest slot the cursor stays over that zoomed
        // icon's slot (up to a sub-pixel drift right at the slot boundary).
        for (double cursor : positions(restCentre(2), restCentre(kCount - 3))) {
            const int slot = static_cast<int>(std::floor((cursor - (kRestStart - kSpacing / 2.0)) / kPitch));
            const auto layout = zoomAt(cursor, maxZoom);
            REQUIRE(std::abs(cursor - zoomedCentre(layout, slot)) <= zoomedWidth(layout, slot) / 2.0 + kSpacing / 2.0 + 0.1);
        }
    }
}

TEST_CASE("Parabolic zoom mirrors about the row centre", "[zoom][layout]")
{
    for (double maxZoom : kZoomLevels) {
        for (double cursor : sweepPositions()) {
            const auto forward = zoomAt(cursor, maxZoom);
            const auto mirrored = zoomAt(2.0 * kRowCentre - cursor, maxZoom);
            for (int i = 0; i < kCount; ++i) {
                const auto j = static_cast<std::size_t>(kCount - 1 - i);
                const auto k = static_cast<std::size_t>(i);
                REQUIRE_THAT(forward.scales[k], WithinAbs(mirrored.scales[j], 1e-9));
                REQUIRE_THAT(forward.offsets[k], WithinAbs(-mirrored.offsets[j], 1e-9));
            }
            REQUIRE_THAT(forward.leadingGrowth, WithinAbs(mirrored.trailingGrowth, 1e-9));
            REQUIRE_THAT(forward.trailingGrowth, WithinAbs(mirrored.leadingGrowth, 1e-9));
        }
    }
}

TEST_CASE("Dock zoom layout changes continuously as the cursor sweeps", "[zoom][layout]")
{
    for (krema::ZoomStyle style : kStyles) {
        for (double maxZoom : kZoomLevels) {
            const auto cursors = sweepPositions();
            auto previous = zoomAt(cursors.front(), maxZoom, style);
            for (std::size_t k = 1; k < cursors.size(); ++k) {
                const auto current = zoomAt(cursors[k], maxZoom, style);
                for (std::size_t i = 0; i < static_cast<std::size_t>(kCount); ++i) {
                    // A 0.25px cursor step must never make an icon jump.
                    REQUIRE(std::abs(current.offsets[i] - previous.offsets[i]) < 0.5);
                    REQUIRE(std::abs(current.scales[i] - previous.scales[i]) < 0.02);
                }
                REQUIRE(std::abs(current.leadingGrowth - previous.leadingGrowth) < 0.5);
                REQUIRE(std::abs(current.trailingGrowth - previous.trailingGrowth) < 0.5);
                previous = current;
            }
        }
    }
}

TEST_CASE("Parabolic zoom growth is capped by the surface bounds", "[zoom][layout]")
{
    SECTION("Ample room leaves the layout unchanged")
    {
        for (double cursor : sweepPositions()) {
            const auto free = zoomAt(cursor, 1.6);
            const auto bounded = zoomAt(cursor, 1.6, krema::ZoomStyle::Parabolic, true, kBgStart - 1000.0, kBgEnd + 1000.0);
            REQUIRE(bounded.scales == free.scales);
            REQUIRE(bounded.offsets == free.offsets);
            REQUIRE(bounded.leadingGrowth == free.leadingGrowth);
            REQUIRE(bounded.trailingGrowth == free.trailingGrowth);
        }
    }

    SECTION("Tight room keeps the growth inside the bounds and the full zoom")
    {
        constexpr double roomL = 10.0;
        constexpr double roomR = 15.0;
        for (double maxZoom : kZoomLevels) {
            for (double cursor : sweepPositions()) {
                const auto free = zoomAt(cursor, maxZoom);
                const auto layout = zoomAt(cursor, maxZoom, krema::ZoomStyle::Parabolic, true, kBgStart - roomL, kBgEnd + roomR);
                REQUIRE(layout.leadingGrowth <= roomL + 1e-9);
                REQUIRE(layout.trailingGrowth <= roomR + 1e-9);
                REQUIRE(layout.scales == free.scales);
                // The row's positional extent stays inside the grown background.
                REQUIRE(zoomedCentre(layout, 0) - kIconSize / 2.0 >= kRestStart - roomL - 1e-9);
                REQUIRE(zoomedCentre(layout, kCount - 1) + kIconSize / 2.0 <= kRestEnd + roomR + 1e-9);
            }
        }
    }

    SECTION("One blocked side keeps its icons and leaves the other side alone")
    {
        const auto free = zoomAt(kRowCentre, 1.6);
        const auto layout = zoomAt(kRowCentre, 1.6, krema::ZoomStyle::Parabolic, true, kBgStart, kInf);
        REQUIRE(layout.leadingGrowth == 0.0);
        REQUIRE_THAT(layout.offsets.front(), WithinAbs(0.0, 1e-9));
        REQUIRE_THAT(layout.trailingGrowth, WithinAbs(free.trailingGrowth, 1e-9));
        REQUIRE_THAT(layout.offsets.back(), WithinAbs(free.offsets.back(), 1e-9));
    }

    SECTION("No room at all zooms in place")
    {
        const auto layout = zoomAt(kRowCentre, 1.6, krema::ZoomStyle::Parabolic, true, kBgStart, kBgEnd);
        const auto inPlace = zoomAt(kRowCentre, 1.6, krema::ZoomStyle::InPlace);
        REQUIRE(layout.scales == inPlace.scales);
        for (double offset : layout.offsets) {
            REQUIRE_THAT(offset, WithinAbs(0.0, 1e-9));
        }
        REQUIRE(layout.leadingGrowth == 0.0);
        REQUIRE(layout.trailingGrowth == 0.0);
    }
}

// Rooms whose sum rounds up used to give std::clamp() crossed bounds, which
// aborts on distributions that build with libstdc++ assertions.
TEST_CASE("The dock zoom layout is defined at the limits of its input", "[zoom][layout]")
{
    constexpr double icon = 48.0;
    constexpr double spacing = 4.0;
    constexpr double padding = 8.0;
    constexpr double start = 100.3;
    for (int count : {1, 2, 11}) {
        const double end = start + count * (icon + spacing) - spacing;
        for (double zoom : {1.0, 1.8, 2.0, 8.0}) {
            for (double spread : {0.6, 1.2, 2.4}) {
                for (auto style : {krema::ZoomStyle::Parabolic, krema::ZoomStyle::InPlace}) {
                    for (double left : {0.0, 0.1, 0.7, 10.3, 400.0}) { // 0 to 10.3: less than the icon grows
                        for (double right : {0.0, 0.2, 0.6, 33.1, 400.0}) {
                            CAPTURE(count, zoom, spread, static_cast<int>(style), left, right);
                            const double backgroundStart = start - padding;
                            const double backgroundEnd = end + padding;
                            bool finite = true;
                            bool bounded = true;
                            for (double cursor = start - 10.0; cursor <= end + 10.0; cursor += 6.7) {
                                const auto layout = krema::computeDockZoom(count,
                                                                           start,
                                                                           icon,
                                                                           spacing,
                                                                           -1,
                                                                           0.0,
                                                                           backgroundStart,
                                                                           backgroundEnd,
                                                                           zoom,
                                                                           style,
                                                                           true,
                                                                           cursor,
                                                                           backgroundStart - left,
                                                                           backgroundEnd + right,
                                                                           spread);
                                for (std::size_t i = 0; i < layout.offsets.size(); ++i) {
                                    finite = finite && std::isfinite(layout.offsets[i]) && std::isfinite(layout.scales[i]);
                                }
                                bounded = bounded && layout.leadingGrowth >= 0.0 && layout.leadingGrowth <= left + 1e-9 && layout.trailingGrowth >= -1e-9
                                    && layout.trailingGrowth <= right + 1e-9;
                            }
                            CHECK(finite);
                            CHECK(bounded);
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("In-place dock zoom scales without moving anything", "[zoom][layout]")
{
    for (double maxZoom : kZoomLevels) {
        for (double cursor : sweepPositions()) {
            const auto layout = zoomAt(cursor, maxZoom, krema::ZoomStyle::InPlace);
            const auto bounded = zoomAt(cursor, maxZoom, krema::ZoomStyle::InPlace, true, kBgStart, kBgEnd);
            for (int i = 0; i < kCount; ++i) {
                const double expected = bellZoom(restCentre(i) - cursor, kIconSize, maxZoom);
                REQUIRE_THAT(layout.scales[static_cast<std::size_t>(i)], WithinAbs(expected, 1e-12));
                REQUIRE(layout.offsets[static_cast<std::size_t>(i)] == 0.0);
            }
            REQUIRE(layout.leadingGrowth == 0.0);
            REQUIRE(layout.trailingGrowth == 0.0);
            REQUIRE(bounded.scales == layout.scales);
        }
    }
}

namespace
{
// The ends of the ZoomSpreadFactor range, its default and two in between.
constexpr double kSpreads[] = {0.6, 0.8, krema::kDefaultZoomSpread, 1.6, 2.4};

// A row centred on a screen, laid out the way main.qml does.
struct ScreenRow {
    int count;
    double iconSize;
    double spacing;
    double screen;
    int boundary = -1;
    double boundaryGap = 0.0;

    [[nodiscard]] double pitch() const
    {
        return iconSize + spacing;
    }
    [[nodiscard]] double restStart() const
    {
        return (screen - (count * pitch() - spacing + boundaryGap)) / 2.0;
    }
    [[nodiscard]] double centre(int i) const
    {
        return restStart() + i * pitch() + iconSize / 2.0 + (boundary >= 0 && i >= boundary ? boundaryGap : 0.0);
    }
    [[nodiscard]] krema::DockZoomLayout layout(double cursor, double maxZoom, double spread, krema::ZoomStyle style) const
    {
        return krema::computeDockZoom(count,
                                      restStart(),
                                      iconSize,
                                      spacing,
                                      boundary,
                                      boundaryGap,
                                      restStart() - kBackgroundMargin,
                                      screen - restStart() + kBackgroundMargin,
                                      maxZoom,
                                      style,
                                      true,
                                      cursor,
                                      0.0,
                                      screen,
                                      spread);
    }
};
} // namespace

TEST_CASE("The zoom spread sets how far the magnification reaches", "[zoom][layout][spread]")
{
    const ScreenRow row{12, 48.0, 4.0, 1600.0};
    for (krema::ZoomStyle style : kStyles) {
        const auto narrow = row.layout(row.centre(5), 2.0, 0.8, style);
        const auto normal = row.layout(row.centre(5), 2.0, krema::kDefaultZoomSpread, style);
        const auto wide = row.layout(row.centre(5), 2.0, 1.6, style);
        // Same peak, increasing reach.
        for (const auto &layout : {narrow, normal, wide}) {
            REQUIRE_THAT(layout.scales[5], WithinAbs(2.0, 1e-12));
        }
        for (std::size_t i : {3U, 4U, 6U, 7U}) {
            REQUIRE(narrow.scales[i] < normal.scales[i]);
            REQUIRE(normal.scales[i] < wide.scales[i]);
        }
        if (style == krema::ZoomStyle::Parabolic) {
            REQUIRE(narrow.leadingGrowth < normal.leadingGrowth);
            REQUIRE(normal.leadingGrowth < wide.leadingGrowth);
        }
    }
}

TEST_CASE("The default zoom spread keeps the released layout", "[zoom][layout][spread]")
{
    // Values of v0.15.0 with room on both sides.
    struct Released {
        double cursor;
        double scale0;
        double offset0;
        double offset5;
        double leading;
        double trailing;
    };
    const Released released[] = {
        {34.0, 2.000000000000, 1.039288618901, 48.159811302099, 22.960711381099, 48.159811336100},
        {170.0, 1.003792060732, -47.026397304175, 46.883375588468, 47.117406761732, 47.120688753251},
        {321.5, 1.000000000015, -47.119493607101, -20.604188714554, 47.119493607464, 47.119493607464},
        {640.0, 1.000000000000, -39.198876820743, -39.198876820743, 39.198876820743, 0.000000000000},
    };
    for (const Released &r : released) {
        const auto layout = krema::computeDockZoom(kCount,
                                                   kRestStart,
                                                   kIconSize,
                                                   kSpacing,
                                                   -1,
                                                   0.0,
                                                   kBgStart,
                                                   kBgEnd,
                                                   2.0,
                                                   krema::ZoomStyle::Parabolic,
                                                   true,
                                                   r.cursor,
                                                   -kInf,
                                                   kInf,
                                                   krema::kDefaultZoomSpread);
        REQUIRE_THAT(layout.scales[0], WithinAbs(r.scale0, 1e-9));
        REQUIRE_THAT(layout.offsets[0], WithinAbs(r.offset0, 1e-9));
        REQUIRE_THAT(layout.offsets[5], WithinAbs(r.offset5, 1e-9));
        REQUIRE_THAT(layout.leadingGrowth, WithinAbs(r.leading, 1e-9));
        REQUIRE_THAT(layout.trailingGrowth, WithinAbs(r.trailing, 1e-9));
    }
}

TEST_CASE("Up to double size the default spread adds up to exactly the icons' growth", "[zoom][layout][spread]")
{
    for (double iconSize : {24.0, 64.0, 96.0}) {
        for (double spacing : {0.0, 6.0, 64.0}) {
            for (double zoom : {1.2, 1.6, 2.0}) {
                const ScreenRow row{9, iconSize, spacing, 10000.0};
                for (double cursor : positions(row.centre(0), row.centre(8))) {
                    const auto layout = row.layout(cursor, zoom, krema::kDefaultZoomSpread, krema::ZoomStyle::Parabolic);
                    double growth = 0.0;
                    for (std::size_t i = 0; i < layout.scales.size(); ++i) {
                        growth += iconSize * (layout.scales[i] - 1.0);
                        if (i > 0) {
                            const int k = static_cast<int>(i);
                            const double gap = row.centre(k) + layout.offsets[i] - iconSize * layout.scales[i] / 2.0
                                - (row.centre(k - 1) + layout.offsets[i - 1] + iconSize * layout.scales[i - 1] / 2.0);
                            // Touching icons make up for a pointer they would miss.
                            REQUIRE_THAT(gap, WithinAbs(spacing, spacing > 0.0 ? 1e-9 : 1.5));
                        }
                    }
                    REQUIRE_THAT(layout.leadingGrowth + layout.trailingGrowth, WithinAbs(growth, 1e-9));
                }
            }
        }
    }
}

TEST_CASE("The layout does not jump while the zoom passes double size", "[zoom][layout][spread]")
{
    const ScreenRow row{9, 24.0, 64.0, 10000.0};
    auto previous = row.layout(row.centre(4), 1.0, krema::kDefaultZoomSpread, krema::ZoomStyle::Parabolic);
    for (int step = 1; step <= 300; ++step) {
        const auto layout = row.layout(row.centre(4), 1.0 + step * 0.01, krema::kDefaultZoomSpread, krema::ZoomStyle::Parabolic);
        for (std::size_t i = 0; i < layout.offsets.size(); ++i) {
            REQUIRE(std::abs(layout.offsets[i] - previous.offsets[i]) < 0.4);
        }
        previous = layout;
    }
}

TEST_CASE("Every zoom spread keeps the background still under a moving pointer", "[zoom][layout][spread]")
{
    for (double spread : kSpreads) {
        for (double spacing : {0.0, 4.0, 6.0}) {
            const ScreenRow row{24, 64.0, spacing, 3840.0};
            const auto reference = row.layout(row.centre(12), 2.0, spread, krema::ZoomStyle::Parabolic);
            for (double cursor : positions(row.centre(8), row.centre(15))) {
                const auto layout = row.layout(cursor, 2.0, spread, krema::ZoomStyle::Parabolic);
                REQUIRE_THAT(layout.leadingGrowth, WithinAbs(reference.leadingGrowth, 0.02));
                REQUIRE_THAT(layout.trailingGrowth, WithinAbs(reference.trailingGrowth, 0.02));
                REQUIRE_THAT(layout.offsets.front(), WithinAbs(reference.offsets.front(), 0.02));
                REQUIRE_THAT(layout.offsets.back(), WithinAbs(reference.offsets.back(), 0.02));
            }
        }
    }
}

TEST_CASE("Every zoom spread sweeps smoothly with even gaps", "[zoom][layout][spread]")
{
    for (double spread : kSpreads) {
        for (int boundary : {-1, 5}) {
            const ScreenRow row{12, 64.0, 6.0, 3840.0, boundary, boundary >= 0 ? 7.0 : 0.0};
            const auto cursors = positions(row.centre(0) - row.pitch(), row.centre(11) + row.pitch());
            auto previous = row.layout(cursors.front(), 2.0, spread, krema::ZoomStyle::Parabolic);
            for (double cursor : cursors) {
                const auto layout = row.layout(cursor, 2.0, spread, krema::ZoomStyle::Parabolic);
                REQUIRE(layout.leadingGrowth >= 0.0);
                REQUIRE(layout.trailingGrowth >= 0.0);
                REQUIRE(std::abs(layout.leadingGrowth - previous.leadingGrowth) < 0.6);
                REQUIRE(std::abs(layout.trailingGrowth - previous.trailingGrowth) < 0.6);
                for (int i = 0; i < row.count; ++i) {
                    const auto k = static_cast<std::size_t>(i);
                    REQUIRE(std::abs(layout.offsets[k] - previous.offsets[k]) < 0.6);
                    if (i > 0) {
                        const double leading = row.centre(i) + layout.offsets[k] - 32.0 * layout.scales[k];
                        const double trailing = row.centre(i - 1) + layout.offsets[k - 1] + 32.0 * layout.scales[k - 1];
                        const double gap = 6.0 + (i == boundary ? 7.0 : 0.0);
                        REQUIRE_THAT(leading - trailing, WithinAbs(gap, spread < 0.8 ? 8.0 : 3.0));
                    }
                }
                previous = layout;
            }
        }
    }
}

TEST_CASE("The zoom never cuts icons off at the screen edge", "[zoom][layout][spread]")
{
    // Rows that leave 5 to 60 px beside the background, the tightest first.
    const ScreenRow rows[] = {{22, 64.0, 6.0, 1560.0}, {22, 64.0, 6.0, 1600.0}, {30, 48.0, 4.0, 1600.0}, {15, 96.0, 6.0, 1600.0}, {21, 64.0, 6.0, 1600.0}};
    for (double zoom : {2.0, 4.0, 8.0}) {
        for (double spread : kSpreads) {
            for (krema::ZoomStyle style : kStyles) {
                for (const ScreenRow &row : rows) {
                    auto previous = row.layout(0.0, zoom, spread, style);
                    for (double cursor : positions(0.0, row.screen)) {
                        const auto layout = row.layout(cursor, zoom, spread, style);
                        REQUIRE(row.restStart() - kBackgroundMargin - layout.leadingGrowth >= -1e-9);
                        REQUIRE(row.screen - row.restStart() + kBackgroundMargin + layout.trailingGrowth <= row.screen + 1e-9);
                        for (int i = 0; i < row.count; ++i) {
                            const auto k = static_cast<std::size_t>(i);
                            const double centre = row.centre(i) + layout.offsets[k];
                            const double half = row.iconSize * layout.scales[k] / 2.0;
                            REQUIRE(centre - half >= -1e-9);
                            REQUIRE(centre + half <= row.screen + 1e-9);
                            REQUIRE(std::abs(layout.offsets[k] - previous.offsets[k]) < 0.6 * (zoom - 1.0));
                            // The hit test picks the closest centre: they stay in order.
                            REQUIRE((i == 0 || style == krema::ZoomStyle::InPlace || centre > row.centre(i - 1) + layout.offsets[k - 1]));
                        }
                        previous = layout;
                    }
                }
            }
        }
    }
}

TEST_CASE("At the highest zoom the most magnified icon is under the cursor", "[zoom][layout][spread]")
{
    // Sparse and full rows on full-HD, WQHD and upright screens. The hit test
    // takes the icon that rests closest to the cursor and reaches it.
    const ScreenRow rows[] = {{10, 24.0, 4.0, 1920.0}, {67, 24.0, 4.0, 1920.0}, {27, 64.0, 4.0, 1920.0}, {25, 96.0, 4.0, 2560.0}, {10, 96.0, 4.0, 1080.0}};
    for (double spread : kSpreads) {
        for (krema::ZoomStyle style : kStyles) {
            for (const ScreenRow &row : rows) {
                for (int i = 0; i < row.count; ++i) {
                    int hits = 0;
                    const auto cursors = positions(row.centre(i) - row.pitch() / 2.0, row.centre(i) + row.pitch() / 2.0);
                    for (double cursor : cursors) {
                        const auto layout = row.layout(cursor, 8.0, spread, style);
                        const auto k = static_cast<std::size_t>(i);
                        const double half = (row.iconSize * layout.scales[k] + row.spacing) / 2.0;
                        hits += std::abs(row.centre(i) + layout.offsets[k] - cursor) <= half ? 1 : 0;
                    }
                    INFO("icon " << i << " of " << row.count << " size " << row.iconSize << " spread " << spread);
                    REQUIRE(hits >= 0.9 * static_cast<double>(cursors.size()));
                }
            }
        }
    }
}

TEST_CASE("Icons resting past the screen edge are not pulled back by the zoom", "[zoom][layout][spread]")
{
    // An overfull row: icon 0 rests entirely off screen.
    const ScreenRow row{30, 64.0, 6.0, 1600.0};
    const auto layout = row.layout(800.0, 2.0, 1.6, krema::ZoomStyle::Parabolic);
    REQUIRE(row.centre(0) + 32.0 < 0.0);
    REQUIRE_THAT(layout.offsets.front(), WithinAbs(0.0, 0.01));
    REQUIRE_THAT(layout.offsets.back(), WithinAbs(0.0, 0.01));
}

TEST_CASE("Every zoom spread keeps the pinned separator clear", "[zoom][layout][spread][separator]")
{
    struct Zones {
        int count;
        int boundary;
    };
    for (double spread : kSpreads) {
        for (const Zones zones : {Zones{2, 1}, Zones{6, 3}, Zones{12, 1}, Zones{12, 11}}) {
            for (double iconSize : {24.0, 64.0, 96.0}) {
                for (double spacing : {0.0, 1.0, 4.0, 64.0}) {
                    // main.qml: one more spacing plus the 1 px line.
                    const double boundaryGap = spacing + 1.0;
                    const ScreenRow row{zones.count, iconSize, spacing, 6000.0, zones.boundary, boundaryGap};
                    const auto last = static_cast<std::size_t>(zones.boundary - 1);
                    const auto first = static_cast<std::size_t>(zones.boundary);
                    const auto cursors = positions(row.centre(0) - row.pitch(), row.centre(zones.count - 1) + row.pitch());
                    auto previous = row.layout(cursors.front(), 2.0, spread, krema::ZoomStyle::Parabolic);
                    for (double cursor : cursors) {
                        const auto layout = row.layout(cursor, 2.0, spread, krema::ZoomStyle::Parabolic);
                        const double before = row.centre(zones.boundary - 1) + layout.offsets[last] + iconSize * layout.scales[last] / 2.0;
                        const double after = row.centre(zones.boundary) + layout.offsets[first] - iconSize * layout.scales[first] / 2.0;
                        INFO("cursor " << cursor << " icon " << iconSize << " spacing " << spacing << " count " << zones.count);
                        REQUIRE(after - before >= boundaryGap - 1e-9);
                        // Reserving the clearance must not push the end icons out of the background.
                        REQUIRE(row.centre(0) + layout.offsets.front() - iconSize * layout.scales.front() / 2.0
                                >= row.restStart() - kBackgroundMargin - layout.leadingGrowth - 1e-9);
                        REQUIRE(row.centre(zones.count - 1) + layout.offsets.back() + iconSize * layout.scales.back() / 2.0
                                <= row.screen - row.restStart() + kBackgroundMargin + layout.trailingGrowth + 1e-9);
                        for (std::size_t i = 0; i < layout.offsets.size(); ++i) {
                            REQUIRE(std::abs(layout.offsets[i] - previous.offsets[i]) < 0.8);
                        }
                        previous = layout;
                    }
                }
            }
        }
    }
}

TEST_CASE("Overfull rows zoom without edge correction", "[zoom][layout][spread]")
{
    // 22 x 64 px on 1280 px: icon 0 rests off screen, icon 1 at the edge.
    const ScreenRow row{22, 64.0, 0.0, 1280.0};
    for (double spread : kSpreads) {
        for (krema::ZoomStyle style : kStyles) {
            for (double cursor : positions(0.0, row.screen)) {
                const auto layout = row.layout(cursor, 2.0, spread, style);
                REQUIRE(layout.offsets.front() <= 1.0);
                REQUIRE(layout.offsets.back() >= -1.0);
            }
        }
    }
}

TEST_CASE("Crowded rows give the pinned separator the room that is left", "[zoom][layout][spread][separator]")
{
    const auto clearance = [](const ScreenRow &row, const krema::DockZoomLayout &layout) {
        const auto first = static_cast<std::size_t>(row.boundary);
        return row.centre(row.boundary) + layout.offsets[first] - row.iconSize * layout.scales[first] / 2.0
            - (row.centre(row.boundary - 1) + layout.offsets[first - 1] + row.iconSize * layout.scales[first - 1] / 2.0);
    };

    const ScreenRow rows[] = {{18, 64.0, 0.0, 1280.0, 9, 1.0}, {17, 64.0, 4.0, 1280.0, 8, 5.0}, {12, 96.0, 0.0, 1280.0, 6, 1.0}};
    for (double spread : kSpreads) {
        for (const ScreenRow &row : rows) {
            auto previous = row.layout(row.restStart(), 2.0, spread, krema::ZoomStyle::Parabolic);
            for (double cursor : positions(row.restStart(), row.screen - row.restStart())) {
                const auto layout = row.layout(cursor, 2.0, spread, krema::ZoomStyle::Parabolic);
                INFO("cursor " << cursor << " count " << row.count << " icon " << row.iconSize);
                // Next to the separator, keeping the icon under the pointer
                // comes first.
                if (std::abs(cursor - (row.centre(row.boundary - 1) + row.centre(row.boundary)) / 2.0) > 2.0 * row.pitch()) {
                    REQUIRE(clearance(row, layout) >= row.boundaryGap - 1e-9);
                }
                for (std::size_t i = 0; i < layout.offsets.size(); ++i) {
                    // An icon whose edge the cursor is on follows it.
                    REQUIRE(std::abs(layout.offsets[i] - previous.offsets[i]) < 0.45);
                }
                previous = layout;
            }
        }
    }
}

TEST_CASE("The pointer stays on the icon it is on at rest", "[zoom][layout][spread][separator]")
{
    // 17 pinned apps and a running one on a full-HD screen: the gap the
    // separator needs must not push the last pinned one away.
    const ScreenRow reported{18, 96.0, 4.0, 1920.0, 17, 5.0};
    const double cursor = reported.centre(16) + 46.0;
    const auto at = reported.layout(cursor, 1.8, krema::kDefaultZoomSpread, krema::ZoomStyle::Parabolic);
    REQUIRE(std::abs(reported.centre(16) + at.offsets[16] - cursor) <= 96.0 * at.scales[16] / 2.0);

    // Six touching icons at the narrowest spread: their slots are wider than
    // they are. The last pixel of the third one.
    const ScreenRow wide{6, 96.0, 0.0, 1920.0};
    const auto narrow = wide.layout(959.0, 8.0, 0.6, krema::ZoomStyle::Parabolic);
    REQUIRE(std::abs(wide.centre(2) + narrow.offsets[2] - 959.0) <= 96.0 * narrow.scales[2] / 2.0 + 1e-6);
}

TEST_CASE("The pointer selects the icon it is on at rest, and one of two beside a gap", "[zoom][layout][spread][separator]")
{
    // The icon that _targetIn() in main.qml selects; -1: none. Nothing is
    // hovered before, so "Icons overlap" holds on to no other icon.
    const auto selected = [](const ScreenRow &row, const krema::DockZoomLayout &layout, double cursor, krema::ZoomStyle style) {
        const bool inPlace = style == krema::ZoomStyle::InPlace;
        int best = -1;
        bool bestDrawn = false;
        double bestDistance = kInf;
        for (int i = 0; i < row.count; ++i) {
            const auto k = static_cast<std::size_t>(i);
            const double half = row.iconSize * layout.scales[k] / 2.0;
            const bool drawn = std::abs(cursor - row.centre(i) - layout.offsets[k]) <= half + 1e-6;
            const double distance = std::abs(cursor - row.centre(i)) / (inPlace ? half : 1.0);
            if (std::abs(cursor - row.centre(i) - layout.offsets[k]) > half + (inPlace ? 0.0 : row.spacing / 2.0) + 1e-6 || drawn < bestDrawn
                || (drawn == bestDrawn && distance >= bestDistance)) {
                continue;
            }
            best = i;
            bestDrawn = drawn;
            bestDistance = distance;
        }
        return best;
    };

    for (double screen : {1080.0, 1920.0}) {
        for (double iconSize : {48.0, 96.0, 128.0}) {
            for (double spacing : {0.0, 1.0, 2.0, 4.0, 8.0}) {
                const int most = static_cast<int>((screen - 2.0 * kBackgroundMargin - 1.0) / (iconSize + spacing));
                for (int count : {2, 6, most - 1, most}) {
                    for (int boundary : {-1, 1, count / 2, count - 1}) {
                        const ScreenRow row{count, iconSize, spacing, screen, boundary, boundary < 0 ? 0.0 : spacing + 1.0};
                        if (row.restStart() < kBackgroundMargin) {
                            continue;
                        }
                        for (double spread : kSpreads) {
                            for (double zoom : {1.0, 1.2, 2.0, 3.0, 6.0, 8.0}) {
                                for (krema::ZoomStyle style : kStyles) {
                                    const auto check = [&](double cursor, int first, int last) {
                                        const int found = selected(row, row.layout(cursor, zoom, spread, style), cursor, style);
                                        if (found != first && found != last) {
                                            FAIL("icon " << found << " instead of " << first << " or " << last << " of " << count << " at " << cursor
                                                         << " boundary " << boundary << " size " << iconSize << " spacing " << spacing << " screen " << screen
                                                         << " zoom " << zoom << " spread " << spread << " style " << static_cast<int>(style));
                                        }
                                    };
                                    for (int i = 0; i < count; ++i) {
                                        // The first and the last pixel of the icon at rest.
                                        check(row.centre(i) - (iconSize - 1.0) / 2.0, i, i);
                                        check(row.centre(i) + (iconSize - 1.0) / 2.0, i, i);
                                        // The gap to the next one, but not the separator. "Icons
                                        // overlap" leaves a wide gap to the dock.
                                        if (i + 1 == count || i + 1 == boundary || style == krema::ZoomStyle::InPlace) {
                                            continue;
                                        }
                                        for (double beside = 0.5; beside < spacing; beside += 1.0) {
                                            check(row.centre(i) + iconSize / 2.0 + beside, i, i + 1);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

TEST_CASE("Lengths of a preview that is not laid out yet leave the row at rest", "[zoom][layout]")
{
    for (const auto &[iconSize, spacing] : {std::pair{-20.0, 30.0}, std::pair{30.0, -20.0}, std::pair{0.0, 4.0}}) {
        const auto layout = krema::computeDockZoom(3, 0.0, iconSize, spacing, -1, 0.0, 0.0, 90.0, 2.0, krema::ZoomStyle::Parabolic, true, 10.0, -kInf, kInf);
        REQUIRE(layout.scales == std::vector<double>(3, 1.0));
    }
}

namespace
{

using Curve = krema::ZoomCurve;

/// Every shape, and Custom curves with their points in the corners.
const std::vector<Curve> &curves()
{
    static const std::vector<Curve> all = [] {
        std::vector<Curve> result{Curve(Curve::Shape::Bell), Curve(Curve::Shape::Dome), Curve(Curve::Shape::Straight)};
        for (const double x1 : {0.0, 0.5, 1.0}) {
            for (const double x2 : {0.0, 0.5, 1.0}) {
                for (const auto &[y1, y2] : {std::pair{0.0, 0.0}, std::pair{0.5, 0.5}, std::pair{1.0, 0.0}, std::pair{1.0, 1.0}}) {
                    result.emplace_back(Curve::Points{x1, y1, x2, y2});
                }
            }
        }
        return result;
    }();
    return all;
}

} // namespace

TEST_CASE("Every zoom curve falls from full zoom at the pointer", "[zoom][curve]")
{
    for (const Curve &curve : curves()) {
        const auto &p = curve.points();
        CAPTURE(static_cast<int>(curve.shape()), p.x1, p.y1, p.x2, p.y2);
        REQUIRE_THAT(curve.height(0.0), WithinAbs(1.0, 1e-9));
        REQUIRE(curve.height(6.0) < 1e-9);
        double area = 0.0;
        for (int i = 0; i < 3000; ++i) {
            const double from = i * 0.002;
            const double to = from + 0.002;
            REQUIRE(curve.height(to) <= curve.height(from) + 1e-12);
            REQUIRE(curve.areaShare(to) >= curve.areaShare(from) - 1e-12);
            REQUIRE_THAT(curve.height(-to), WithinAbs(curve.height(to), 1e-12));
            REQUIRE_THAT(curve.areaShare(-to), WithinAbs(-curve.areaShare(to), 1e-12));
            area += curve.height((from + to) * 0.5) * 0.002;
            REQUIRE_THAT(curve.areaShare(to) * curve.sideArea(), WithinAbs(area, 2e-3));
        }
    }
}

TEST_CASE("Every zoom curve reaches equally far at one spread", "[zoom][curve]")
{
    for (const Curve &curve : curves()) {
        REQUIRE(curve.height(2.0) < 0.02);
    }
    // At 1.5 a Dome reaches 3 icons to each side, whatever the spacing.
    const Curve dome(Curve::Shape::Dome);
    const double width = dome.widthFor(1.5, 48.0, 20.0);
    REQUIRE(dome.height(2.99 * 68.0 / width) > 0.0);
    REQUIRE(dome.height(3.0 * 68.0 / width) == 0.0);
    // The shapes differ in the size of the neighbours.
    const auto neighbour = [](Curve::Shape shape) {
        const Curve curve(shape);
        return curve.height(52.0 / curve.widthFor(1.2, 48.0, 4.0));
    };
    REQUIRE(neighbour(Curve::Shape::Dome) > neighbour(Curve::Shape::Straight) + 0.1);
    REQUIRE(neighbour(Curve::Shape::Straight) > neighbour(Curve::Shape::Bell) + 0.1);
}

// Against the curve itself, also where it is all but upright.
TEST_CASE("The custom zoom curve is the Bezier curve of its points", "[zoom][curve]")
{
    const auto bezier = [](double t, double from, double first, double second, double to) {
        const double s = 1.0 - t;
        return s * s * s * from + 3.0 * s * s * t * first + 3.0 * s * t * t * second + t * t * t * to;
    };
    for (const Curve &curve : curves()) {
        if (curve.shape() != Curve::Shape::Custom) {
            continue;
        }
        const Curve::Points &p = curve.points();
        CAPTURE(p.x1, p.y1, p.x2, p.y2);
        // Between two samples of the table a curve that starts upright is off by
        // up to 0.0023, less than a millionth of a pixel from the pointer.
        for (int i = 1; i < 10000; ++i) {
            const double t = i / 10000.0;
            const double distance = 2.0 * bezier(t, 0.0, p.x1, p.x2, 1.0);
            REQUIRE_THAT(curve.height(distance), WithinAbs(bezier(t, 1.0, p.y1, p.y2, 0.0), 3e-3));
        }
    }
    // All points in the corner of no zoom: x = t^3, y = (1 - t)^3.
    const double t = std::cbrt(1.0 / 1024.0);
    REQUIRE_THAT(Curve(Curve::Points{}).height(1.0 / 512.0), WithinAbs((1.0 - t) * (1.0 - t) * (1.0 - t), 1e-3));
}

TEST_CASE("Custom control points never make the curve rise", "[zoom][curve]")
{
    REQUIRE(Curve::Points{-1.0, 0.4, 3.0, 0.9}.valid() == Curve::Points{0.0, 0.4, 1.0, 0.4});
    REQUIRE(Curve::Points{0.2, 2.0, 0.3, -1.0}.valid() == Curve::Points{0.2, 1.0, 0.3, 0.0});
}

TEST_CASE("Custom starts close to the shape it replaces", "[zoom][curve]")
{
    for (const auto shape : {Curve::Shape::Bell, Curve::Shape::Dome, Curve::Shape::Straight}) {
        for (const double spacing : {0.0, 4.0, 12.0}) {
            const Curve from(shape);
            const Curve custom(from.fittedPoints(48.0, spacing));
            for (double x = 0.0; x < 250.0; x += 1.0) {
                CAPTURE(static_cast<int>(shape), spacing, x);
                REQUIRE_THAT(custom.height(x / custom.widthFor(1.2, 48.0, spacing)), WithinAbs(from.height(x / from.widthFor(1.2, 48.0, spacing)), 0.03));
            }
        }
    }
}

TEST_CASE("Every zoom curve keeps the pointer on its icon and the ends still", "[zoom][curve][layout]")
{
    constexpr int count = 14;
    constexpr double icon = 48.0;
    const double zoom = GENERATE(1.05, 1.6, 8.0);
    const double spread = GENERATE(0.6, 1.2, 2.4);
    const double spacing = GENERATE(0.0, 4.0, 16.0);
    const double room = GENERATE(30.0, 1e6);
    const double end = count * (icon + spacing) - spacing;
    const auto centre = [&](int i) {
        return i * (icon + spacing) + icon / 2.0;
    };
    // The two shapes that Bell's own tests do not cover, and the steepest and
    // flattest Custom curves.
    const std::vector<Curve> tested{Curve(Curve::Shape::Dome),
                                    Curve(Curve::Shape::Straight),
                                    Curve(Curve::Points{0.0, 0.0, 0.0, 0.0}),
                                    Curve(Curve::Points{1.0, 1.0, 1.0, 1.0}),
                                    Curve(Curve::Points{0.0, 0.5, 1.0, 0.5}),
                                    Curve(Curve::Points{1.0, 1.0, 1.0, 0.0})};
    for (const Curve &curve : tested) {
        CAPTURE(zoom, spread, spacing, room, static_cast<int>(curve.shape()), curve.points().x1, curve.points().y1, curve.points().x2);
        double still = -1.0;
        for (double cursor = 0.0; cursor <= end; cursor += 1.0) {
            const auto layout = krema::computeDockZoom(count,
                                                       0.0,
                                                       icon,
                                                       spacing,
                                                       -1,
                                                       0.0,
                                                       -8.0,
                                                       end + 8.0,
                                                       zoom,
                                                       krema::ZoomStyle::Parabolic,
                                                       true,
                                                       cursor,
                                                       -8.0 - room,
                                                       end + 8.0 + room,
                                                       spread,
                                                       {},
                                                       curve);
            CAPTURE(cursor);
            const int under = std::clamp(static_cast<int>((cursor + spacing / 2.0) / (icon + spacing)), 0, count - 1);
            const auto k = static_cast<std::size_t>(under);
            REQUIRE(std::abs(centre(under) + layout.offsets[k] - cursor) <= icon * layout.scales[k] / 2.0 + spacing / 2.0 + 0.5);
            for (int i = 1; i < count; ++i) {
                const auto at = static_cast<std::size_t>(i);
                REQUIRE(centre(i) + layout.offsets[at] > centre(i - 1) + layout.offsets[at - 1]);
            }
            REQUIRE(layout.leadingGrowth <= room + 1e-9);
            // Around the middle the curve ends before the row does.
            if (cursor > centre(6) && cursor < centre(7)) {
                still = still < 0.0 ? layout.leadingGrowth : still;
                REQUIRE_THAT(layout.leadingGrowth, WithinAbs(still, 0.05));
            }
        }
    }
}
