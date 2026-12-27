// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The distance by which KWin picks the dock a window minimizes to.

#include "shell/minimizewatcher.h"

#include <catch2/catch_test_macros.hpp>

using krema::MinimizeWatcher;

TEST_CASE("The distance to a dock is KWin's", "[minimize-target]")
{
    // Docks along the bottom of two outputs next to each other.
    const QRect left(0, 668, 1024, 100);
    const QRect right(1024, 668, 1024, 100);

    // The center of an odd width, 1023.5, is half a pixel left of the border.
    const QRect odd(863, 200, 321, 240);
    CHECK(MinimizeWatcher::targetDistance(odd, left, true) == 909); // 511.5 + 398
    CHECK(MinimizeWatcher::targetDistance(odd, right, true) == 910); // 512.5 + 398

    // The fraction is dropped from the sum, not from each axis.
    const QRect oddBoth(863, 200, 321, 241);
    CHECK(MinimizeWatcher::targetDistance(oddBoth, left, true) == 909); // 511.5 + 397.5
    CHECK(MinimizeWatcher::targetDistance(oddBoth, right, true) == 910); // 512.5 + 397.5

    // Up to Plasma 6.6 the corners count, and this one is nearer to the right.
    CHECK(MinimizeWatcher::targetDistance(odd, left, false) == 1331); // 863 + 468
    CHECK(MinimizeWatcher::targetDistance(odd, right, false) == 629); // 161 + 468
}
