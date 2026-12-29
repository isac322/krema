// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Krema 0.10 stored a single ZoomAnimationDuration (applied with OutCubic in
// both directions). Application::migrateLegacySettings() must carry a
// customised value over to the Custom zoom animation preset with the same
// feel, and leave untouched configurations on the Natural default. A Custom
// animation from before ZoomFollowDelay existed stays on the pointer.

#include "app/application.h"
#include "krema.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <KConfig>
#include <KConfigGroup>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <array>
#include <cmath>

namespace
{

const QString kGroup = QStringLiteral("General");
const QString kLegacyKey = QStringLiteral("ZoomAnimationDuration");
const QString kPresetKey = QStringLiteral("ZoomAnimationPreset");

constexpr int kNaturalPreset = 0;
constexpr int kQuickPreset = 1;
constexpr int kCustomPreset = 4;
constexpr int kEaseOut = 2;
constexpr int kEaseInOut = 3;

class ScopedConfigHome
{
public:
    ScopedConfigHome()
        : m_previous(qgetenv("XDG_CONFIG_HOME"))
        , m_hadPrevious(qEnvironmentVariableIsSet("XDG_CONFIG_HOME"))
    {
        qputenv("XDG_CONFIG_HOME", m_dir.path().toLocal8Bit());
    }
    ~ScopedConfigHome()
    {
        if (m_hadPrevious) {
            qputenv("XDG_CONFIG_HOME", m_previous);
        } else {
            qunsetenv("XDG_CONFIG_HOME");
        }
    }
    ScopedConfigHome(const ScopedConfigHome &) = delete;
    ScopedConfigHome &operator=(const ScopedConfigHome &) = delete;

    QString kremarcPath() const
    {
        return QDir(m_dir.path()).filePath(QStringLiteral("kremarc"));
    }

private:
    QTemporaryDir m_dir;
    QByteArray m_previous;
    bool m_hadPrevious;
};

// Writes kremarc as an older Krema release would have left it.
void writeKremarc(const ScopedConfigHome &home, const QByteArray &generalEntries)
{
    QFile file(home.kremarcPath());
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write("[General]\n");
    file.write(generalEntries);
    file.close();
}

// The [General] group as stored on disk, independent of KremaSettings.
KConfigGroup storedGroup(KConfig &config)
{
    return config.group(kGroup);
}

} // namespace

TEST_CASE("Legacy zoom animation duration migrates to the Custom preset", "[settings][migration]")
{
    const auto [legacy, expected] = GENERATE(table<int, int>({
        {0, 0},
        {400, 400},
        {1000, 1000},
        {5000, 1000}, // hand-edited out-of-range value is clamped
    }));
    INFO("legacy ZoomAnimationDuration=" << legacy);

    const ScopedConfigHome home;
    writeKremarc(home, "ZoomAnimationDuration=" + QByteArray::number(legacy) + "\nIconSize=56\n");

    {
        KremaSettings settings;
        settings.load();
        krema::Application::migrateLegacySettings(&settings);

        CHECK(settings.zoomAnimationPreset() == kCustomPreset);
        CHECK(settings.zoomInDuration() == expected);
        CHECK(settings.zoomOutDuration() == expected);
        CHECK(settings.zoomInEasing() == kEaseOut);
        CHECK(settings.zoomOutEasing() == kEaseOut);
        CHECK(settings.zoomFollowDelay() == 0);
        CHECK(settings.iconSize() == 56);
    }

    // The migration is saved: a restarted Krema sees the Custom preset...
    KremaSettings restarted;
    restarted.load();
    CHECK(restarted.zoomAnimationPreset() == kCustomPreset);
    CHECK(restarted.zoomInDuration() == expected);
    CHECK(restarted.zoomOutDuration() == expected);
    CHECK(restarted.zoomInEasing() == kEaseOut);
    CHECK(restarted.zoomOutEasing() == kEaseOut);
    CHECK(restarted.zoomFollowDelay() == 0);
    CHECK(restarted.iconSize() == 56);

    // ...and the legacy key is gone from kremarc, so it never migrates twice.
    KConfig stored(home.kremarcPath(), KConfig::SimpleConfig);
    CHECK_FALSE(storedGroup(stored).hasKey(kLegacyKey));
    CHECK(storedGroup(stored).readEntry(kPresetKey, -1) == kCustomPreset);
}

TEST_CASE("A stored zoom animation preset wins over the legacy duration", "[settings][migration]")
{
    const ScopedConfigHome home;
    writeKremarc(home, "ZoomAnimationDuration=400\nZoomAnimationPreset=1\n");

    {
        KremaSettings settings;
        settings.load();
        krema::Application::migrateLegacySettings(&settings);
        CHECK(settings.zoomAnimationPreset() == kQuickPreset);
        CHECK(settings.zoomInDuration() == settings.defaultZoomInDurationValue());
        CHECK(settings.zoomOutDuration() == settings.defaultZoomOutDurationValue());
    }

    KConfig stored(home.kremarcPath(), KConfig::SimpleConfig);
    CHECK_FALSE(storedGroup(stored).hasKey(kLegacyKey));
    CHECK(storedGroup(stored).readEntry(kPresetKey, -1) == kQuickPreset);
    CHECK_FALSE(storedGroup(stored).hasKey(QStringLiteral("ZoomInDuration")));
    CHECK_FALSE(storedGroup(stored).hasKey(QStringLiteral("ZoomOutDuration")));
}

TEST_CASE("Without a legacy key the Natural preset stays the default", "[settings][migration]")
{
    const ScopedConfigHome home;
    writeKremarc(home, "IconSize=56\n");

    {
        KremaSettings settings;
        settings.load();
        krema::Application::migrateLegacySettings(&settings);

        CHECK(settings.zoomAnimationPreset() == kNaturalPreset);
        CHECK(settings.zoomInDuration() == 180);
        CHECK(settings.zoomOutDuration() == 240);
        CHECK(settings.zoomInEasing() == kEaseInOut);
        CHECK(settings.zoomOutEasing() == kEaseInOut);
    }

    // Nothing is written for the zoom animation: the defaults keep applying,
    // so a future change of the default reaches this user too.
    KConfig stored(home.kremarcPath(), KConfig::SimpleConfig);
    const KConfigGroup group = storedGroup(stored);
    CHECK_FALSE(group.hasKey(kPresetKey));
    CHECK_FALSE(group.hasKey(QStringLiteral("ZoomInDuration")));
    CHECK_FALSE(group.hasKey(QStringLiteral("ZoomOutDuration")));
    CHECK_FALSE(group.hasKey(QStringLiteral("ZoomInEasing")));
    CHECK_FALSE(group.hasKey(QStringLiteral("ZoomOutEasing")));
    CHECK(group.readEntry(QStringLiteral("IconSize"), 0) == 56);
}

TEST_CASE("The follow delay keeps an existing Custom zoom on the pointer", "[settings][migration]")
{
    const auto [entries, expected] = GENERATE(table<QByteArray, int>({
        {"", 70},
        {"ZoomAnimationPreset=1\n", 70},
        {"ZoomAnimationPreset=4\n", 0},
        {"ZoomAnimationPreset=4\nZoomInDuration=300\n", 0},
        // A Custom animation that is set up but not selected at the moment.
        {"ZoomInDuration=300\n", 0},
        {"ZoomAnimationPreset=2\nZoomOutEasing=1\n", 0},
        {"ZoomAnimationPreset=4\nZoomFollowDelay=120\n", 120},
    }));
    INFO("kremarc: " << entries.toStdString());

    const ScopedConfigHome home;
    writeKremarc(home, entries);
    for (int start = 0; start < 2; ++start) {
        KremaSettings settings;
        settings.load();
        krema::Application::migrateLegacySettings(&settings);
        CHECK(settings.zoomFollowDelay() == expected);
    }
}

// KConfig drops an entry that is back at its default, so on disk this choice
// looks like a Custom animation from an older Krema.
TEST_CASE("A follow delay set to the default survives a restart", "[settings][migration]")
{
    const QByteArray before = GENERATE("", "ZoomAnimationPreset=4\n");
    const ScopedConfigHome home;
    writeKremarc(home, before);
    {
        KremaSettings settings;
        settings.load();
        krema::Application::migrateLegacySettings(&settings);
        settings.setZoomAnimationPreset(kCustomPreset);
        settings.setZoomInDuration(300);
        settings.setZoomFollowDelay(settings.defaultZoomFollowDelayValue());
        settings.save();
    }

    KremaSettings restarted;
    restarted.load();
    krema::Application::migrateLegacySettings(&restarted);
    CHECK(restarted.zoomAnimationPreset() == kCustomPreset);
    CHECK(restarted.zoomFollowDelay() == 70);
}

TEST_CASE("Broken control points of the zoom curve are repaired", "[settings][zoom]")
{
    struct Case {
        QByteArray stored;
        std::array<double, 4> points;
    };
    const std::array bell{0.35, 0.9, 0.36, 0.05};
    const auto [stored, points] = GENERATE_COPY(
        // The outer point above the inner one, and values out of range.
        Case{"ZoomShape=3\nZoomCurveX1=0.2\nZoomCurveY1=0.4\nZoomCurveX2=0.7\nZoomCurveY2=0.9\n", {0.2, 0.4, 0.7, 0.4}},
        Case{"ZoomShape=3\nZoomCurveX1=9\nZoomCurveY1=1\nZoomCurveX2=0.5\nZoomCurveY2=0\n", {1.0, 1.0, 0.5, 0.0}},
        // Not all of them, or none although Custom is chosen.
        Case{"ZoomCurveX1=0.8\n", bell},
        Case{"ZoomShape=3\n", bell},
        Case{"ZoomShape=3\nZoomCurveX1=0.25\nZoomCurveY1=0.5\nZoomCurveX2=0.75\nZoomCurveY2=0.1\n", {0.25, 0.5, 0.75, 0.1}},
        Case{"", {-1.0, -1.0, -1.0, -1.0}});
    CAPTURE(stored.toStdString());
    const ScopedConfigHome home;
    writeKremarc(home, stored);
    {
        KremaSettings settings;
        settings.load();
        krema::Application::migrateLegacySettings(&settings);
    }
    KremaSettings settings;
    settings.load();
    CHECK(std::abs(settings.zoomCurveX1() - points[0]) < 1e-6);
    CHECK(std::abs(settings.zoomCurveY1() - points[1]) < 1e-6);
    CHECK(std::abs(settings.zoomCurveX2() - points[2]) < 1e-6);
    CHECK(std::abs(settings.zoomCurveY2() - points[3]) < 1e-6);
}
