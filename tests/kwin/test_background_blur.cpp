// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The blur behind the dock must not depend on when KWin announces the effect.
//
// At startup the dock sets its background before the event loop has delivered
// KWin's announcement. The test makes that order certain: it unloads the blur
// effect, sets the background, and loads the effect again. KWin does not tell
// whether it blurs a window, so the test reads the requests of this client from
// libwayland's own log.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"
#include "kwineffects.h"

#include "style/backgroundstyle.h"

#include <KWindowEffects>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QGuiApplication>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QTest>

using namespace Qt::StringLiterals;
using krema::test::blurRequests;

namespace
{

using krema::test::kTimeoutMs;

bool blurEffect(const QString &method)
{
    return krema::test::kwinEffect(method, u"blur"_s);
}

} // namespace

TEST_CASE("Blur that KWin announces late still reaches the dock", "[kwin][blur]")
{
    if (!blurEffect(u"isEffectSupported"_s)) {
        SKIP("KWin cannot blur with this renderer");
    }
    // Liquid Glass is blurred by KWin while its own effect is missing.
    const auto style = GENERATE(krema::BackgroundStyleType::PanelInherit, krema::BackgroundStyleType::Acrylic, krema::BackgroundStyleType::LiquidGlass);
    blurEffect(u"unloadEffect"_s);
    REQUIRE_FALSE(blurEffect(u"isEffectLoaded"_s));
    const auto restore = qScopeGuard([] {
        blurEffect(u"loadEffect"_s);
    });

    QRasterWindow window;
    window.resize(200, 100);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window, kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [] {
            return !KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
        },
        kTimeoutMs));

    const qsizetype before = blurRequests();
    krema::applyBackgroundToWindow(&window, style, QRegion(10, 10, 100, 50));
    REQUIRE(blurEffect(u"loadEffect"_s));
    CHECK(QTest::qWaitFor(
        [before] {
            return blurRequests() > before;
        },
        kTimeoutMs));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();
    return krema::test::runWithWaylandLog([&] {
        QGuiApplication application(argc, argv);
        return Catch::Session().run(argc, argv);
    });
}
