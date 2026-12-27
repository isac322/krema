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

#include "style/backgroundstyle.h"

#include <KWindowEffects>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QFile>
#include <QGuiApplication>
#include <QRasterWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryFile>
#include <QTest>

#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{

constexpr int kTimeoutMs = 10000;

QString waylandLog;

bool blurEffect(const QString &method)
{
    auto message = QDBusMessage::createMethodCall(u"org.kde.KWin"_s, u"/Effects"_s, u"org.kde.kwin.Effects"_s, method);
    message << u"blur"_s;
    const QDBusMessage reply = QDBusConnection::sessionBus().call(message);
    INFO(reply.errorMessage().toStdString());
    REQUIRE(reply.type() == QDBusMessage::ReplyMessage);
    return !reply.arguments().isEmpty() && reply.arguments().constFirst().toBool();
}

/// How often this client asked for blur in a region.
qsizetype blurRequests()
{
    QFile log(waylandLog);
    REQUIRE(log.open(QIODevice::ReadOnly));
    // Plasma 6.7 and newer, or the protocol before that.
    static const QRegularExpression request(
        u"-> (ext_background_effect_surface_v1[#@]\\d+\\.set_blur_region|org_kde_kwin_blur[#@]\\d+\\.set_region)\\(wl_region"_s);
    return QString::fromUtf8(log.readAll()).count(request);
}

} // namespace

TEST_CASE("Blur that KWin announces late still reaches the dock", "[kwin][blur]")
{
    if (!blurEffect(u"isEffectSupported"_s)) {
        SKIP("KWin cannot blur with this renderer");
    }
    const auto style = GENERATE(krema::BackgroundStyleType::PanelInherit, krema::BackgroundStyleType::Acrylic);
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

    // libwayland logs to stderr, and decides so when it connects.
    QTemporaryFile log;
    if (!log.open()) {
        return 1;
    }
    waylandLog = log.fileName();
    const int terminal = dup(STDERR_FILENO);
    dup2(log.handle(), STDERR_FILENO);
    qputenv("WAYLAND_DEBUG", "client");
    int result = 0;
    {
        QGuiApplication application(argc, argv);
        result = Catch::Session().run(argc, argv);
    }
    dup2(terminal, STDERR_FILENO);
    return result;
}
