// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "platform/kwinblur.h"

#include <KConfig>
#include <KConfigGroup>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using krema::KWinBlur;

namespace
{

// The radius for each strength, from the passes that KWin runs
// (BlurEffect::initBlurStrengthValues(), downsample.frag, upsample.frag).
std::vector<qreal> kwinRadii()
{
    constexpr int steps = 15;
    constexpr struct {
        float min, max;
    } offsets[] = {{1, 2}, {2, 3}, {2, 5}, {3, 8}};
    std::vector<qreal> radii;
    int remaining = steps;
    for (int i = 0; i < 4; ++i) {
        const float range = offsets[i].max - offsets[i].min;
        int count = std::ceil(range / 10 * steps);
        remaining -= count;
        if (remaining < 0) {
            count += remaining;
        }
        for (int j = 1; j <= count; ++j) {
            const qreal offset = offsets[i].min + range / count * j;
            qreal variance = 0;
            for (int pass = 0; pass <= i; ++pass) {
                const qreal down = offset * 0.5 * std::pow(2, pass);
                const qreal up = 2 * down;
                variance += 4 * down * down / 8; // 4 of 8 weights at ±down
                variance += (2 * 4 * up * up + 4 * 2 * up * up) / 12; // 2 at ±2 up, 4 double ones at ±up
            }
            radii.push_back(std::sqrt(variance));
        }
    }
    return radii;
}

} // namespace

TEST_CASE("The previews blur as far as KWin at every strength", "[blur]")
{
    const std::vector<qreal> radii = kwinRadii();
    REQUIRE(radii.size() == 15);
    KConfig kwinrc(QString(), KConfig::SimpleConfig);
    KConfigGroup effect(&kwinrc, QStringLiteral("Effect-blur"));

    const QVersionNumber kwin(6, 8, 4);
    CHECK(KWinBlur::read(kwinrc, kwin).radius == Catch::Approx(radii.back()));
    for (int strength = 1; strength <= 15; ++strength) {
        CAPTURE(strength);
        effect.writeEntry("BlurStrength", strength);
        CHECK(KWinBlur::read(kwinrc, kwin).radius == Catch::Approx(radii[strength - 1]));
    }
    // Written by hand; KWin's own page cannot set these.
    effect.writeEntry("BlurStrength", 0);
    CHECK(KWinBlur::read(kwinrc, kwin).radius == Catch::Approx(radii.front()));
    effect.writeEntry("BlurStrength", 99);
    CHECK(KWinBlur::read(kwinrc, kwin).radius == Catch::Approx(radii.back()));
}

TEST_CASE("Only KWin 6.6 and newer saturate what they blur", "[blur]")
{
    KConfig kwinrc(QString(), KConfig::SimpleConfig);
    CHECK(KWinBlur::read(kwinrc, QVersionNumber(6, 6, 0)).saturation == 1.5);
    CHECK(KWinBlur::read(kwinrc, QVersionNumber(6, 5, 6)).saturation == 1.0);
    CHECK(KWinBlur::read(kwinrc, {}).saturation == 1.0);

    KConfigGroup(&kwinrc, QStringLiteral("Effect-blur")).writeEntry("Saturation", 80);
    CHECK(KWinBlur::read(kwinrc, QVersionNumber(6, 8, 4)).saturation == 0.8);
    CHECK(KWinBlur::read(kwinrc, QVersionNumber(6, 5, 6)).saturation == 1.0);
}
