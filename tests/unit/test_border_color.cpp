// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "style/backgroundstyle.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>

#include <memory>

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

TEST_CASE("An invalid custom border color falls back to the header color", "[border]")
{
    const Application application;
    const QColor header = computeBorderColor(BorderColorSource::SystemHeader, {});
    REQUIRE(header.isValid());
    CHECK(computeBorderColor(BorderColorSource::Custom, QStringLiteral("not a color")) == header);
    CHECK(computeBorderColor(BorderColorSource::Custom, {}) == header);
}

TEST_CASE("The blurred area stays inside the border", "[border]")
{
    const QRect panel(10, 20, 200, 60);

    // No border: the whole rounded panel.
    const QRegion full = krema::computeBlurRegion(panel, 12, 0);
    CHECK(full.boundingRect() == panel);
    CHECK_FALSE(full.contains(panel.topLeft()));

    for (const int width : {1, 2, 6}) {
        INFO("border width " << width);
        const QRegion inner = krema::computeBlurRegion(panel, 12, width);
        CHECK(inner.boundingRect() == panel.adjusted(width, width, -width, -width));
        CHECK(inner.subtracted(full).isEmpty());
    }

    // Border wider than the radius: square inner corners.
    CHECK(krema::computeBlurRegion(panel, 4, 6) == QRegion(panel.adjusted(6, 6, -6, -6)));
    // An empty region means "no panel rect yet".
    CHECK(krema::computeBlurRegion(QRect(), 12, 0).isEmpty());
}
