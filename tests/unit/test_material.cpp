// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "platform/kwinversion.h"
#include "shell/materialbackdrop.h"
#include "style/backgroundstyle.h"
#include "style/systemcolors.h"
#include "utils/surfacegeometry.h"
#include "utils/zoomcalculator.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <memory>

using krema::BackgroundStyleType;

TEST_CASE("Acrylic and Liquid Glass are blurred by KWin only while nobody draws them", "[material]")
{
    // With both, the backdrop would be blurred twice.
    for (const BackgroundStyleType style : {BackgroundStyleType::Acrylic, BackgroundStyleType::LiquidGlass}) {
        CAPTURE(int(style));
        CHECK(krema::styleUsesBlur(style, false));
        CHECK_FALSE(krema::styleUsesBlur(style, true));
    }

    // The effect draws no other style.
    for (const bool materialDrawn : {false, true}) {
        CAPTURE(materialDrawn);
        CHECK(krema::styleUsesBlur(BackgroundStyleType::PanelInherit, materialDrawn));
        CHECK_FALSE(krema::styleUsesBlur(BackgroundStyleType::Transparent, materialDrawn));
        CHECK_FALSE(krema::styleUsesBlur(BackgroundStyleType::Tinted, materialDrawn));
    }
}

TEST_CASE("The effect is named after the version that KWin reports", "[material]")
{
    const auto effectFor = [](const char *line) {
        const QString text = QStringLiteral("KWin-Informationen:\n\nVersion\n=======\n%1\nQt Version: 6.12.1\n").arg(QString::fromLatin1(line));
        return krema::MaterialManager::effectName(krema::KWinVersion::parse(text));
    };
    CHECK(effectFor("KWin version: 6.8.4") == QStringLiteral("krema_material_6_8_4"));
    CHECK(effectFor("KWin version: 6.6.12") == QStringLiteral("krema_material_6_6_12"));
    // KWin compares only three numbers.
    CHECK(effectFor("KWin version: 6.3.2.1") == QStringLiteral("krema_material_6_3_2"));

    CHECK(krema::KWinVersion::parse(QStringLiteral("Qt Version: 6.12.1\n")).isNull());
    CHECK(krema::KWinVersion::parse(QString()).isNull());
}

TEST_CASE("The material has room for every zoom of the panel", "[material]")
{
    // Krema draws the material into a surface of this size, which it must not
    // leave while the pointer moves.
    constexpr int kIcon = 48;
    constexpr int kSpacing = 6;
    for (const double zoom : {1.0, 1.2, 1.6, 2.0, 3.0}) {
        for (const double spread : {0.6, 1.2, 2.4}) {
            const krema::ZoomCurve curves[] = {krema::ZoomCurve(),
                                               krema::ZoomCurve(krema::ZoomCurve::Shape::Dome),
                                               krema::ZoomCurve(krema::ZoomCurve::Shape::Straight),
                                               krema::ZoomCurve(krema::ZoomCurve::Points{1.0, 1.0, 1.0, 1.0}),
                                               krema::ZoomCurve(krema::ZoomCurve::Points{0.0, 0.0, 0.0, 0.0})};
            for (const krema::ZoomCurve &curve : curves) {
                const int room = krema::maxZoomGrowth(kIcon, zoom, spread, curve);
                for (const int count : {1, 4, 25}) {
                    const double end = count * (kIcon + kSpacing) - kSpacing;
                    for (double cursor = -kIcon; cursor <= end + kIcon; cursor += 3) {
                        const auto layout = krema::computeDockZoom(count,
                                                                   0,
                                                                   kIcon,
                                                                   kSpacing,
                                                                   -1,
                                                                   0,
                                                                   -8,
                                                                   end + 8,
                                                                   zoom,
                                                                   krema::ZoomStyle::Parabolic,
                                                                   true,
                                                                   cursor,
                                                                   -1e6,
                                                                   1e6,
                                                                   spread,
                                                                   {},
                                                                   curve);
                        CAPTURE(zoom, spread, count, cursor, room);
                        CHECK(layout.leadingGrowth <= room);
                        CHECK(layout.trailingGrowth <= room);
                    }
                }
            }
        }
    }
}

TEST_CASE("Liquid Glass is light or dark like the windows of the color scheme", "[material]")
{
    int argc = 1;
    char name[] = "krema_unit_tests";
    char *argv[] = {name, nullptr};
    std::unique_ptr<QCoreApplication> application;
    if (!QCoreApplication::instance()) {
        application = std::make_unique<QCoreApplication>(argc, argv);
    }
    const QTemporaryDir dir;
    REQUIRE(dir.isValid());
    // What KColorSchemeManager sets for a scheme chosen for one application.
    constexpr const char *kSchemePath = "KDE_COLOR_SCHEME_PATH";
    const QVariant previous = qApp->property(kSchemePath);
    const auto restore = qScopeGuard([&] {
        qApp->setProperty(kSchemePath, previous);
    });

    struct Scheme {
        const char *name;
        const char *window;
        const char *header;
        bool light;
    };
    const Scheme schemes[] = {
        {"Breeze Light", "239,240,241", "222,224,226", true},
        {"Breeze Dark", "32,35,38", "41,44,48", false},
        // As Breeze Classic: the title bar does not decide.
        {"dark header", "239,240,241", "71,80,87", true},
    };
    for (const Scheme &scheme : schemes) {
        CAPTURE(scheme.name);
        const QString path = dir.filePath(QString::fromLatin1(scheme.name) + QStringLiteral(".colors"));
        {
            QFile file(path);
            REQUIRE(file.open(QIODevice::WriteOnly));
            file.write(QByteArray("[Colors:Window]\nBackgroundNormal=") + scheme.window + "\n[Colors:Header]\nBackgroundNormal=" + scheme.header + '\n');
        }
        qApp->setProperty(kSchemePath, path);
        CHECK(krema::SystemColors::isLight() == scheme.light);
    }
}
