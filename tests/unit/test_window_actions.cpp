// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "models/windowactions.h"

#include <catch2/catch_test_macros.hpp>

using namespace Qt::StringLiterals;
using krema::withActivity;
using krema::withoutActivity;

TEST_CASE("Windows of a group keep their own activities when one is added", "[window-actions]")
{
    CHECK(withActivity({u"work"_s}, u"travel"_s, false) == QStringList{u"work"_s, u"travel"_s});
    CHECK(withActivity({u"personal"_s}, u"travel"_s, false) == QStringList{u"personal"_s, u"travel"_s});
    CHECK_FALSE(withActivity({u"travel"_s}, u"travel"_s, false));
    CHECK_FALSE(withActivity({}, u"travel"_s, false)); // on all of them already
    // As in Plasma, when every window of the menu is on all activities.
    CHECK(withActivity({}, u"travel"_s, true) == QStringList{u"travel"_s});
}

TEST_CASE("Leaving an activity never puts a window of a group on all activities", "[window-actions]")
{
    CHECK(withoutActivity({u"work"_s, u"personal"_s}, u"work"_s, false) == QStringList{u"personal"_s});
    CHECK_FALSE(withoutActivity({u"personal"_s}, u"work"_s, false));
    CHECK_FALSE(withoutActivity({u"work"_s}, u"work"_s, false));
    CHECK_FALSE(withoutActivity({}, u"work"_s, false));
    // As in Plasma, when the entry was about this one activity.
    CHECK(withoutActivity({u"work"_s}, u"work"_s, true) == QStringList{});
}
