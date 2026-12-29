// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "style/backgroundstyle.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <KConfigGroup>
#include <KSharedConfig>

#include <QCoreApplication>
#include <QScopeGuard>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

using krema::BackgroundStyleType;
using krema::BorderColorSource;
using krema::computeBorderColor;

namespace
{

// KColorScheme reads its scheme through the application object.
struct Application {
    Application()
    {
        if (!QCoreApplication::instance()) {
            m_application = std::make_unique<QCoreApplication>(m_argc, m_argv);
        }
    }

private:
    int m_argc = 1;
    char m_name[18] = "krema_unit_tests";
    char *m_argv[2] = {m_name, nullptr};
    std::unique_ptr<QCoreApplication> m_application;
};

} // namespace

TEST_CASE("The custom border color keeps its alpha", "[border]")
{
    CHECK(computeBorderColor(BorderColorSource::Custom, QStringLiteral("#ff8000")) == QColor(255, 128, 0));
    CHECK(computeBorderColor(BorderColorSource::Custom, QStringLiteral("#40ff8000")) == QColor(255, 128, 0, 0x40));
}

TEST_CASE("The border takes the opaque panel colors whatever the custom color is", "[border]")
{
    const Application application;
    const QColor header = krema::computeBackgroundColor(BackgroundStyleType::PanelInherit, {}, 1.0, false);
    const QColor accent = krema::computeBackgroundColor(BackgroundStyleType::PanelInherit, {}, 1.0, true);
    REQUIRE(header != accent);
    CHECK(computeBorderColor(BorderColorSource::SystemHeader, QStringLiteral("#ff8000")).rgba() == header.rgba());
    CHECK(computeBorderColor(BorderColorSource::Accent, QStringLiteral("#ff8000")).rgba() == accent.rgba());
}

TEST_CASE("Acrylic is light or dark after the color scheme, unless the accent color tints it", "[background]")
{
    const Application application;
    KConfigGroup window(KSharedConfig::openConfig(), QStringLiteral("Colors:Window"));
    const auto restore = qScopeGuard([&window] {
        window.deleteGroup();
    });
    const auto [background, tint] = GENERATE(std::pair(QColor(239, 240, 241), QColor(252, 252, 252)), std::pair(QColor(32, 35, 38), QColor(44, 44, 44)));
    window.writeEntry("BackgroundNormal", background);

    const QColor acrylic = krema::computeBackgroundColor(BackgroundStyleType::Acrylic, {}, 0.6, false);
    CHECK(acrylic.rgb() == tint.rgb());
    CHECK(std::abs(acrylic.alphaF() - 0.6) < 0.01);
    CHECK(krema::computeBackgroundColor(BackgroundStyleType::Acrylic, {}, 1.0, true)
          == krema::computeBackgroundColor(BackgroundStyleType::PanelInherit, {}, 1.0, true));
}

TEST_CASE("An invalid custom border color falls back to the header color", "[border]")
{
    const Application application;
    const QColor header = computeBorderColor(BorderColorSource::SystemHeader, {});
    REQUIRE(header.isValid());
    CHECK(computeBorderColor(BorderColorSource::Custom, QStringLiteral("not a color")) == header);
    CHECK(computeBorderColor(BorderColorSource::Custom, {}) == header);
}

TEST_CASE("The blurred area never reaches under the border", "[border]")
{
    // Fill edges as drawn at 100%, 125%, 150% and 200%, on and off whole
    // logical pixels.
    const QRectF fill = GENERATE(QRectF(11, 21, 198, 58), QRectF(101.5, 20.8, 197.6, 58.4), QRectF(424.67, 21.33, 214.66, 57.34));
    const qreal radius = GENERATE(0.0, 6.5, 11.0, 28.0);
    INFO("fill x " << fill.x() << " radius " << radius);

    const QRegion region = krema::computeInnerRegion(fill, radius, krema::CornerShape::Round);
    REQUIRE_FALSE(region.isEmpty());
    const QRect bounds = region.boundingRect();
    // Inward, by less than one logical pixel.
    CHECK(bounds.left() >= fill.left());
    CHECK(bounds.left() < fill.left() + 1);
    CHECK(bounds.right() + 1 <= fill.right());
    CHECK(bounds.top() >= fill.top());
    CHECK(bounds.bottom() + 1 <= fill.bottom());

    // Every corner of every rectangle lies within the rounded fill.
    for (const QRect &rect : region) {
        for (const QPointF corner : {QPointF(rect.left(), rect.top()),
                                     QPointF(rect.right() + 1, rect.top()),
                                     QPointF(rect.left(), rect.bottom() + 1),
                                     QPointF(rect.right() + 1, rect.bottom() + 1)}) {
            const qreal dx = std::max({fill.left() + radius - corner.x(), corner.x() - (fill.right() - radius), 0.0});
            const qreal dy = std::max({fill.top() + radius - corner.y(), corner.y() - (fill.bottom() - radius), 0.0});
            CHECK((dx == 0 || dy == 0 || std::hypot(dx, dy) <= radius + 0.05));
        }
    }
}

TEST_CASE("The blurred area has the corners of the panel", "[border]")
{
    // A smooth corner of 28 px leaves the sides after 1.53 radii instead of one. On
    // the diagonal it meets the circle, 8.2 px from both sides.
    const auto [shape, start] = GENERATE(std::pair(krema::CornerShape::Round, 28), std::pair(krema::CornerShape::Smooth, 43));
    const QRegion region = krema::computeInnerRegion(QRectF(0, 0, 400, 100), 28, shape);
    const auto left = [&region](int row) {
        return (region & QRect(0, row, 400, 1)).boundingRect().left();
    };
    CHECK(left(0) == start);
    CHECK(left(8) == 9);
    CHECK(left(start - 1) <= 1);
    CHECK(left(start) == 0);
    // The other corners mirror it.
    CHECK((region & QRect(0, 99, 400, 1)).boundingRect() == QRect(start, 99, 400 - 2 * start, 1));

    // No room for smooth corners: the ends are half circles in both shapes.
    CHECK(krema::computeInnerRegion(QRectF(0, 0, 40, 40), 20, shape) == krema::computeInnerRegion(QRectF(0, 0, 40, 40), 20, krema::CornerShape::Round));
}

TEST_CASE("No blur region without a drawn panel", "[border]")
{
    const auto shape = GENERATE(krema::CornerShape::Round, krema::CornerShape::Smooth);
    CHECK(krema::computeInnerRegion(QRectF(), 12, shape).isEmpty());
    CHECK(krema::computeInnerRegion(QRectF(5, 5, 0.6, 40), 0, shape).isEmpty());
    CHECK(krema::computePanelRegion(QRect(), 12).isEmpty());
}
