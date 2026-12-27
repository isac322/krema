// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The stored form of the dock icon decorations: what is valid survives a round
// trip, everything else in a hand-edited or damaged kremarc becomes a default.

#include "config/decorations.h"
#include "krema.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <KConfig>
#include <KConfigGroup>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using krema::Decoration;
using namespace Qt::StringLiterals;

namespace
{
/// kremarc with @p general as its [General] group, in a private directory.
struct ConfigHome {
    explicit ConfigHome(const QByteArray &general)
    {
        previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", dir.path().toLocal8Bit());
        QFile file(QDir(dir.path()).filePath(u"kremarc"_s));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write("[General]\n" + general);
    }
    ~ConfigHome()
    {
        if (previous.isNull()) {
            qunsetenv("XDG_CONFIG_HOME");
        } else {
            qputenv("XDG_CONFIG_HOME", previous);
        }
    }
    ConfigHome(const ConfigHome &) = delete;
    ConfigHome &operator=(const ConfigHome &) = delete;

    QTemporaryDir dir;
    QByteArray previous;
};
} // namespace

TEST_CASE("A decoration survives being stored", "[decorations]")
{
    Decoration badge(Decoration::Badge);
    CHECK(badge.spec().isEmpty());
    badge.setSlot(Decoration::BottomLeft);
    badge.setBackground(Decoration::Pill);
    badge.setBackgroundColor(u"#ABC"_s);
    badge.setContentColor(u"#102030"_s);
    badge.setSize(1.249);
    badge.setFont(u"Noto Sans"_s);
    badge.setWeight(400);
    badge.setAlignment(Decoration::AlignEnd);
    badge.setShown(false);

    Decoration restored(Decoration::Badge);
    restored.setSpec(badge.spec());
    CHECK(restored.spec() == badge.spec());
    CHECK_FALSE(restored.shown());
    CHECK(restored.slot() == Decoration::BottomLeft);
    CHECK(restored.background() == Decoration::Pill);
    CHECK(restored.backgroundColor() == u"#aabbcc"_s);
    CHECK(restored.contentColor() == u"#102030"_s);
    CHECK(restored.size() == 1.25);
    CHECK(restored.font() == u"Noto Sans"_s);
    CHECK(restored.weight() == 400);
    CHECK(restored.alignment() == Decoration::AlignEnd);
}

TEST_CASE("Invalid entries of a decoration fall back to the default look", "[decorations]")
{
    const QString spec = GENERATE(u"garbage"_s,
                                  u";;;===;=;"_s,
                                  u"slot=middle"_s,
                                  u"slot=5"_s,
                                  u"slot=TOP"_s,
                                  u"style=bar"_s,
                                  u"style="_s,
                                  u"background=square"_s,
                                  u"background-color=red"_s,
                                  u"background-color=#12345"_s,
                                  u"background-color=#80ff0000"_s,
                                  u"color=url(file:///etc/passwd)"_s,
                                  u"size=nan"_s,
                                  u"size=inf"_s,
                                  u"size=-1"_s,
                                  u"size=0"_s,
                                  u"size=1e308"_s,
                                  u"size=100000"_s,
                                  u"weight=0"_s,
                                  u"weight=99999999999999999999"_s,
                                  u"weight=bold"_s,
                                  u"align=justify"_s,
                                  u"font=a\nb"_s,
                                  u"font="_s + QString(65, u'x'),
                                  u"slot=left;"_s + QString(1'000'000, u'x'));
    INFO(spec.left(80).toStdString());
    Decoration badge(Decoration::Badge);
    badge.setSpec(spec);
    CHECK(badge.spec().isEmpty());
}

TEST_CASE("One invalid entry leaves the others alone", "[decorations]")
{
    Decoration badge(Decoration::Badge);
    badge.setSpec(u"size=huge; slot=left ;unknown=1;style=dot"_s);
    CHECK(badge.spec() == u"slot=left;style=dot"_s);
}

TEST_CASE("A decoration only takes what fits its kind", "[decorations]")
{
    Decoration status(Decoration::Status);
    status.setSpec(u"slot=auto;style=number;background=pill"_s);
    CHECK(status.spec().isEmpty());

    // A circle is no background for dots, whatever the order in the file.
    Decoration windows(Decoration::Windows);
    windows.setSpec(u"background=circle;style=dots"_s);
    CHECK(windows.background() == Decoration::NoBackground);
    windows.setSpec(u"background=circle;style=number"_s);
    CHECK(windows.background() == Decoration::Circle);
    // Nor does it stay behind when the style changes.
    windows.setStyle(Decoration::Dots);
    CHECK(windows.spec().isEmpty());
}

TEST_CASE("Decorations and settings follow each other", "[decorations]")
{
    const ConfigHome home("BadgeDecoration=slot=nowhere;style=dot\nAudioDecoration=\\x00\\xff;;size=9\n");
    KremaSettings settings;
    settings.load();
    auto *decorations = krema::createDecorations(&settings);
    CHECK(settings.badgeDecoration() == u"style=dot"_s);
    CHECK(settings.audioDecoration().isEmpty());

    decorations->badge()->setSlot(Decoration::Left);
    CHECK(settings.badgeDecoration() == u"slot=left;style=dot"_s);
    // Undo and Restore Defaults write the setting.
    settings.setBadgeDecoration(QString());
    CHECK(decorations->badge()->slot() == Decoration::TopRight);
    CHECK(decorations->badge()->style() == Decoration::Number);
}

TEST_CASE("Badge and indicator settings of older releases keep their look", "[decorations][migration]")
{
    struct Case {
        QByteArray stored;
        QString windows, badge, status, audio;
    };
    const Case data = GENERATE(Case{"BadgePosition=2\n", {}, u"slot=auto"_s, {}, {}},
                               Case{"BadgePosition=1\nBadgeDisplayMode=1\n", {}, u"slot=top-left;style=dot"_s, {}, {}},
                               Case{"BadgeDisplayMode=2\n", {}, u"style=urgent"_s, u"style=urgent"_s, {}},
                               Case{"BadgeUseAccentColor=false\n", {}, u"background-color=#e93a40"_s, {}, {}},
                               Case{"BadgeUseAccentColor=false\nBadgeCustomColor=#0F0\n", {}, u"background-color=#00ff00"_s, {}, {}},
                               Case{"BadgeUseAccentColor=false\nBadgeCustomColor=mauve\n", {}, {}, {}, {}},
                               Case{"BadgeCustomColor=#00ff00\n", {}, {}, {}, {}},
                               Case{"RunningIndicator=1\nAudioIndicator=false\n", u"style=number"_s, {}, {}, u"shown=false"_s},
                               Case{"BadgePosition=77\nBadgeDisplayMode=-3\nRunningIndicator=x\n", {}, {}, {}, {}},
                               // The new form wins.
                               Case{"BadgePosition=1\nBadgeDecoration=slot=left\n", {}, u"slot=left"_s, {}, {}});
    INFO(data.stored.toStdString());
    const ConfigHome home(data.stored);
    for (int start = 0; start < 2; ++start) {
        KremaSettings settings;
        settings.load();
        CHECK(krema::migrateDecorationSettings(&settings) == (start == 0));
        settings.save();
        CHECK(settings.windowDecoration() == data.windows);
        CHECK(settings.badgeDecoration() == data.badge);
        CHECK(settings.statusDecoration() == data.status);
        CHECK(settings.audioDecoration() == data.audio);
    }
    // An older version still finds its settings.
    KConfig stored(u"kremarc"_s);
    for (const QByteArray &line : data.stored.split('\n')) {
        const qsizetype separator = line.indexOf('=');
        if (separator > 0) {
            CHECK(stored.group(u"General"_s).readEntry(line.first(separator).constData(), QByteArray()) == line.sliced(separator + 1));
        }
    }
}

TEST_CASE("Old settings do not come back after a change", "[decorations][migration]")
{
    const ConfigHome home("BadgeDisplayMode=1\nAudioIndicator=false\n");
    {
        KremaSettings settings;
        settings.load();
        REQUIRE(krema::migrateDecorationSettings(&settings));
        // Back to the defaults, which are not stored.
        settings.setBadgeDecoration({});
        settings.setAudioDecoration({});
        settings.save();
    }
    KremaSettings settings;
    settings.load();
    CHECK_FALSE(krema::migrateDecorationSettings(&settings));
    CHECK(settings.badgeDecoration().isEmpty());
    CHECK(settings.audioDecoration().isEmpty());
}

TEST_CASE("A choice made in an older release later is not imported", "[decorations][migration]")
{
    const ConfigHome home("IconSize=48\n");
    {
        KremaSettings settings;
        settings.load();
        REQUIRE(krema::migrateDecorationSettings(&settings));
        settings.save();
    }
    {
        KConfig older(u"kremarc"_s);
        older.group(u"General"_s).writeEntry("BadgeDisplayMode", 2);
        older.group(u"General"_s).writeEntry("AudioIndicator", false);
    }
    KremaSettings settings;
    settings.load();
    CHECK_FALSE(krema::migrateDecorationSettings(&settings));
    CHECK(settings.badgeDecoration().isEmpty());
    CHECK(settings.statusDecoration().isEmpty());
    CHECK(settings.audioDecoration().isEmpty());
}
