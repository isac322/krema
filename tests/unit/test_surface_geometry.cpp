// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "utils/surfacegeometry.h"

#include <algorithm>

TEST_CASE("Surface geometry calculations", "[geometry]")
{
    SECTION("Zoom overflow height")
    {
        REQUIRE(krema::zoomOverflowHeight(48, 1.6) == 29); // ceil(48 * 0.6)
        REQUIRE(krema::zoomOverflowHeight(48, 1.0) == 0);
        REQUIRE(krema::zoomOverflowHeight(48, 2.0) == 48);
        REQUIRE(krema::zoomOverflowHeight(64, 1.5) == 32); // ceil(64 * 0.5)
    }

    SECTION("Animation overflow includes the indicator cell and bounce")
    {
        REQUIRE(krema::animationOverflowHeight(48, 8, 1.0) == 6);
        REQUIRE(krema::animationOverflowHeight(48, 8, 1.6) == 48);
        REQUIRE(krema::animationOverflowHeight(48, 8, 2.0) == 76);
        // Past double size the indicator cell stops growing: 48 * 3 + 8 + 14 * 4 - 8.
        REQUIRE(krema::animationOverflowHeight(48, 8, 4.0) == 200);
    }

    SECTION("The tooltip clears an icon magnified past double size")
    {
        REQUIRE(krema::tooltipClearance(48, 8, 1.6) == 0);
        REQUIRE(krema::tooltipClearance(48, 8, 2.0) == 0);
        REQUIRE(krema::tooltipClearance(48, 8, 4.0) == 144);
        // 64 px of panel, 144 px of icon past it and the label's 90 px.
        REQUIRE(krema::surfaceHeight(48, 8, 4.0, 90, 0) == 298);
    }

    SECTION("The fitting zoom stays within the setting, down to no room at all")
    {
        for (double wanted : {1.0, 1.8, 2.0, 2.0000001, 8.0}) {
            for (int depth : {0, 48, 1080}) {
                for (int length : {0, 40, 1920}) {
                    CAPTURE(wanted, depth, length);
                    const double zoom = krema::fittingZoomFactor(wanted, 96, 8, 36, 8, depth, length);
                    CHECK(zoom <= wanted);
                    CHECK(zoom >= std::min(wanted, 2.0));
                }
            }
        }
    }

    SECTION("A magnified icon and its label fit on the screen")
    {
        const auto fits = [](int icon, double wanted, int tooltip, int depth, int length) {
            return krema::fittingZoomFactor(wanted, icon, 8, tooltip, 8, depth, length);
        };
        // Room for all of it.
        CHECK(fits(96, 8.0, 36, 1080, 1920) == 8.0);
        CHECK(fits(96, 8.0, 278, 1920, 1080) == 8.0);
        // Too shallow: the label ends exactly at the far screen edge.
        for (int icon : {64, 96}) {
            CAPTURE(icon);
            const double zoom = fits(icon, 8.0, 36, 480, 1366);
            CHECK(zoom < 8.0);
            CHECK(icon + 2 * 8 + 8 + krema::tooltipClearance(icon, 8, zoom) + 36 == 480);
        }
        // Too short along the dock.
        CHECK(fits(96, 8.0, 278, 1280, 480) == 5.0);
        // Up to double size nothing changes, whatever the screen.
        CHECK(fits(96, 2.0, 36, 100, 100) == 2.0);
        CHECK(fits(96, 8.0, 36, 100, 100) == 2.0);
    }

    SECTION("Surface height includes all components")
    {
        // iconSize=48, padding=8, zoom=1.6, tooltipReserve=36, floatingPad=8
        int h = krema::surfaceHeight(48, 8, 1.6, 36, 8);
        // dockHeight = 48 + 16 = 64
        // animation overflow = ceil(56 * 0.6 + 14 * 1.6 - 8) = 48
        // (56 includes the fixed 8 px indicator cell)
        // total = 64 + 48 + 8 = 120
        REQUIRE(h == 120);
    }

    SECTION("Shadow overflow covers low light heights")
    {
        const int overflow = krema::shadowOverflowHeight(64, -150, 100, 15, 5.0);
        REQUIRE(overflow >= 60);
        // Shadow reserve is inward only; the requested gap remains the
        // screen-side reserve.
        REQUIRE(krema::surfaceHeight(48, 8, 1.6, 36, 8, overflow) == 132);
    }

    SECTION("Shadow overflow is reserved only on the inward side")
    {
        const int overflow = krema::shadowOverflowHeight(64, -150, 100, 15, 5.0);
        const int surface = krema::surfaceHeight(48, 8, 1.6, 36, 0, overflow);
        REQUIRE(surface - (48 + 8 * 2) == overflow);
        REQUIRE(overflow >= 60);
    }

    SECTION("Animation and shadow reserves coexist")
    {
        const int shadow = krema::shadowOverflowHeight(64, -150, 100, 15, 5.0);
        // With 2x zoom the 76 px animation reserve exceeds the 60 px shadow.
        REQUIRE(krema::surfaceHeight(48, 8, 2.0, 36, 0, shadow) == 140);
        // A larger floating gap remains the screen-side reserve.
        REQUIRE(krema::surfaceHeight(48, 8, 2.0, 36, 100, shadow) == 240);
        // A tooltip wider than either reserve wins on the inward side.
        REQUIRE(krema::surfaceHeight(48, 8, 2.0, 90, 0, shadow) == 154);
    }

    SECTION("Screen reservation follows the visible panel edge")
    {
        REQUIRE(krema::screenReserveDepth(48, 8, 0, 0) == 64);
        REQUIRE(krema::screenReserveDepth(48, 8, 8, 0) == 72);
        REQUIRE(krema::screenReserveDepth(48, 8, 8, 8) == 64);
    }

    SECTION("Shadow overflow is not capped for valid extreme settings")
    {
        REQUIRE(krema::shadowOverflowHeight(64, 300, 100, 50, 20.0) > 200);
    }

    SECTION("A flat layer casts no shadow")
    {
        REQUIRE(krema::shadowOverflowHeight(64, -150, 500, 0, 5.0) == 0);
        REQUIRE(krema::iconShadowOverflowHeight(64, 48, 150, 500, 15, 0, 5.0) == 0);
    }

    SECTION("Icon shadow reserve follows the lamp's side")
    {
        // The icon ends 32 + 48 = 80 px from the centre. A lamp 150 px out on
        // that side throws the shadow back: 150 + (80 - 150 + 15) * 500 / 475.
        REQUIRE(krema::iconShadowOverflowHeight(64, 48, 150, 500, 15, 10, 5.0) == 61);
        // From the other side it is thrown out: -150 + (230 + 15) * 500 / 475.
        REQUIRE(krema::iconShadowOverflowHeight(64, 48, -150, 500, 15, 10, 5.0) == 76);
        // Lamp barely above the icons: far, but finite.
        const int far = krema::iconShadowOverflowHeight(64, 48, -300, 100, 50, 30, 20.0);
        REQUIRE(far > 1000);
        REQUIRE(far < 5000);
    }

    SECTION("The surface grows by whole device pixels")
    {
        REQUIRE(krema::wholeDevicePixels(13, 1.0) == 13);
        REQUIRE(krema::wholeDevicePixels(13, 2.0) == 13);
        REQUIRE(krema::wholeDevicePixels(13, 1.25) == 16);
        REQUIRE(krema::wholeDevicePixels(13, 1.5) == 14);
        REQUIRE(krema::wholeDevicePixels(0, 1.25) == 0);
    }

    SECTION("Tooltip reserve wins when zoom overflow is small")
    {
        int h = krema::surfaceHeight(48, 8, 1.2, 36, 0);
        // animation overflow = ceil(56 * 0.2 + 14 * 1.2 - 8) = 20
        // max(20, 36) = 36
        // 64 + 36 + 0 = 100
        REQUIRE(h == 100);
    }

    SECTION("Zoom overflow wins when large")
    {
        int h = krema::surfaceHeight(48, 8, 2.0, 36, 0);
        // animation overflow = ceil(56 * 1.0 + 14 * 2.0 - 8) = 76
        // 64 + 76 + 0 = 140
        REQUIRE(h == 140);
    }

    SECTION("Non-floating has zero floating padding")
    {
        int h = krema::surfaceHeight(48, 8, 1.6, 36, 0);
        REQUIRE(h == 112); // 64 + 48 + 0
    }

    SECTION("Panel bar height")
    {
        REQUIRE(krema::panelBarHeight(48, 8, 8) == 72); // 48+16+8
        REQUIRE(krema::panelBarHeight(48, 8, 0) == 64); // non-floating
        REQUIRE(krema::panelBarHeight(64, 8, 0) == 80); // larger icon
    }

    SECTION("Non-default floating margin is kept apart from padding")
    {
        // padding and the default margin are both 8; a custom margin must
        // only change the floating term.
        REQUIRE(krema::panelBarHeight(48, 8, 20) == 84); // 48+16+20
        REQUIRE(krema::surfaceHeight(48, 8, 1.6, 36, 20) == 132); // 64+48+20
        REQUIRE(krema::panelBarHeight(48, 8, 1) == 65); // minimum margin
        REQUIRE(krema::panelBarHeight(48, 8, 32) == 96); // maximum margin
    }
}

TEST_CASE("Icons shrink until the whole dock fits on the screen", "[geometry]")
{
    // The panel of main.qml: icons, spacings, dividers and padding.
    const auto panel = [](int icon, int slots, int spacing, const QList<int> &dividers) {
        int length = slots * icon + (slots - 1 - static_cast<int>(dividers.size())) * spacing + 2 * 8;
        for (const int percent : dividers) {
            length += krema::dividerSpace(icon, percent);
        }
        return length;
    };
    REQUIRE(krema::dividerSpace(64, 27) == 2 * 17 + 1);
    const QList<int> dividers = GENERATE(QList<int>{}, QList<int>{27}, QList<int>{27, 100});
    for (int screen : {1080, 1920, 3840}) {
        for (int spacing : {0, 6}) {
            for (int wanted : {24, 64, 96}) {
                int previous = wanted;
                for (int slots = static_cast<int>(dividers.size()) + 1; slots <= 40; ++slots) {
                    CAPTURE(screen, spacing, wanted, slots);
                    const int size = krema::fittingIconSize(wanted, slots, spacing, dividers, 8, screen);
                    // Never larger than set, never larger for one more icon.
                    REQUIRE(size <= previous);
                    REQUIRE(size >= 16);
                    REQUIRE((size == 16 || panel(size, slots, spacing, dividers) <= screen - 88));
                    // As large as fits.
                    REQUIRE((size == wanted || panel(size + 1, slots, spacing, dividers) > screen - 88));
                    previous = size;
                }
            }
        }
    }
    // Before the row or the screen is known the size is the set one.
    REQUIRE(krema::fittingIconSize(64, 0, 6, {27}, 8, 1920) == 64);
    REQUIRE(krema::fittingIconSize(64, 50, 6, {27}, 8, 0) == 64);
}

TEST_CASE("The number of icons that a row has room for", "[surface-geometry]")
{
    for (const int size : {16, 48, 96}) {
        for (const int spacing : {0, 4, 24}) {
            for (const QList<int> &dividers : {QList<int>{}, QList<int>{27}, QList<int>{0, 100}}) {
                const int screen = 1366;
                const int slots = krema::fittingSlots(size, spacing, dividers, 8, screen);
                const auto length = [&](int count) {
                    int sum = count * size + (count - 1 - static_cast<int>(dividers.size())) * spacing + 16;
                    for (const int percent : dividers) {
                        sum += krema::dividerSpace(size, percent);
                    }
                    return sum;
                };
                CHECK(length(slots) <= screen - 88);
                CHECK(length(slots + 1) > screen - 88);
            }
        }
    }
    CHECK(krema::fittingSlots(48, 4, {}, 8, 0) == 0);
}
