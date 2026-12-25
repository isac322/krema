// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "utils/mediaowner.h"
#include "utils/processinfo.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QFile>
#include <QHash>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <iterator>

#include <unistd.h>

using namespace Qt::StringLiterals;
using krema::media::Owner;
using krema::media::Source;
using krema::media::WindowItem;
using krema::process::AppUnit;
using krema::process::Facts;
using krema::process::parseAppUnit;
using krema::process::parseFlatpakInfo;
using krema::process::parseSnapLabel;
using krema::process::Process;

namespace
{

Owner item(int index)
{
    return {.item = index, .app = {}};
}

Owner app(const QString &id)
{
    return {.item = -1, .app = id};
}

/// A process of these tests started when its ID says so.
Process running(int pid)
{
    return {.pid = pid, .startTime = static_cast<quint64>(pid)};
}

/// Finds the owner among installed applications named "spotify" and "discord".
/// @p reused are process IDs that belong to another process by now.
Owner ownerOf(const QList<WindowItem> &items, const Source &source, const QHash<Process, Owner> &owners = {}, const QList<int> &reused = {})
{
    const auto installed = [](const QStringList &ids) {
        for (const QString &id : ids) {
            if (id == u"spotify" || id == u"discord") {
                return id;
            }
        }
        return QString();
    };
    const auto isRunning = [&reused](const Process &process) {
        return !reused.contains(process.pid);
    };
    return krema::media::ownerOf(items, source, {.appNamed = installed, .isRunning = isRunning}, owners);
}

Source process(const QList<int> &lineage, const QStringList &unitIds = {}, const QString &sandbox = {})
{
    QList<Process> processes;
    std::ranges::transform(lineage, std::back_inserter(processes), running);
    return {.process = {.lineage = processes, .unitIds = unitIds, .sandbox = sandbox, .program = {}}, .knownApp = {}, .title = {}};
}

} // namespace

TEST_CASE("Application units are read from the control group", "[media][process]")
{
    struct Case {
        QByteArray unit;
        QStringList ids;
    };
    const auto test = GENERATE(Case{"app-spotify@0123456789abcdef.service", {u"spotify"_s}}, // KIO
                               Case{"app-org.kde.elisa-4711.scope", {u"org.kde.elisa"_s}},
                               Case{"app-google\\x2dchrome-4711.scope", {u"google-chrome"_s}},
                               Case{"app-gnome-org.gnome.Rhythmbox3-4711.scope", {u"gnome-org.gnome.Rhythmbox3"_s, u"org.gnome.Rhythmbox3"_s}},
                               Case{"app-spotify@autostart.service", {u"spotify"_s}},
                               Case{"app-flatpak-com.spotify.Client-4711.scope", {u"com.spotify.Client"_s}},
                               Case{"flatpak-com.spotify.Client-4711.scope", {u"com.spotify.Client"_s}},
                               Case{"snap.spotify.spotify-01234567-89ab-cdef-0123-456789abcdef.scope", {u"spotify_spotify"_s}},
                               Case{"snap.vlc.vlc.01234567-89ab-cdef-0123-456789abcdef.scope", {u"vlc_vlc"_s}},
                               Case{"dbus-:1.2-org.gnome.Music@0.service", {u"org.gnome.Music"_s}});
    CAPTURE(test.unit.toStdString());
    const AppUnit unit = parseAppUnit("12:cpu:/ignored\n0::/user.slice/app.slice/" + test.unit + '\n');
    CHECK(unit.ids == test.ids);
    CHECK(unit.path == u"/user.slice/app.slice/"_s + QString::fromUtf8(test.unit));
}

TEST_CASE("What is no application unit names no application", "[media][process]")
{
    CHECK(parseAppUnit("0::/user.slice/user-1000.slice/session-2.scope\n") == AppUnit{});
    CHECK(parseAppUnit("0::/user.slice/session.slice/plasma-plasmashell.service\n") == AppUnit{});
    CHECK(parseAppUnit("0::/user.slice/app.slice/run-u12.scope\n") == AppUnit{});
    CHECK(parseAppUnit("0::/\n") == AppUnit{});
    CHECK(parseAppUnit("") == AppUnit{});
    // A terminal has a unit of its own for every tab.
    const AppUnit tab = parseAppUnit("0::/app.slice/app-org.kde.konsole-12.scope/tab(34).scope\n");
    CHECK(tab.ids == QStringList{u"org.kde.konsole"_s});
    CHECK(tab.path == u"/app.slice/app-org.kde.konsole-12.scope"_s);
}

TEST_CASE("Sandboxes are named by Flatpak and AppArmor", "[media][process][security]")
{
    CHECK(parseFlatpakInfo("[Application]\nname=org.example.App\nruntime=x\n[Instance]\nname=other\n") == u"org.example.App"_s);
    CHECK(parseFlatpakInfo("[Instance]\nname=other\n").isEmpty());
    CHECK(parseSnapLabel("snap.spotify.spotify (enforce)\n") == u"spotify_spotify"_s);
    CHECK(parseSnapLabel("snap.vlc.vlc (complain)") == u"vlc_vlc"_s);
    CHECK(parseSnapLabel("unconfined\n") == QString());
    CHECK(parseSnapLabel("firefox//snap.a.b (enforce)") == QString());
    // Unknown is not unconfined.
    CHECK_FALSE(parseSnapLabel("snap.").has_value());
    CHECK_FALSE(parseSnapLabel("snap..app (enforce)").has_value());
    CHECK_FALSE(parseSnapLabel("").has_value());
}

TEST_CASE("The kernel tells about a process", "[media][process]")
{
    const auto self = static_cast<int>(getpid());
    const Facts facts = krema::process::readFacts(self);
    REQUIRE_FALSE(facts.lineage.isEmpty());
    CHECK(facts.lineage.constFirst().pid == self);
    CHECK(krema::process::isRunning(facts.lineage.constFirst()));
    CHECK_FALSE(krema::process::isRunning({.pid = self, .startTime = facts.lineage.constFirst().startTime + 1}));
    CHECK_FALSE(krema::process::isRunning({}));
    CHECK(facts.sandbox.isEmpty());
    CHECK_FALSE(facts.program.isEmpty());
    CHECK(krema::process::readFacts(0) == Facts{});
    CHECK(krema::process::readFacts(1) == Facts{});
}

TEST_CASE("A program keeps its name when it is upgraded while it runs", "[media][process]")
{
    QTemporaryDir directory;
    const QString copy = directory.filePath(u"upgraded"_s);
    REQUIRE(QFile::copy(QStandardPaths::findExecutable(u"cat"_s), copy));
    QProcess program;
    program.start(copy, {u"/dev/null"_s, u"/proc/self/stat"_s, u"-"_s});
    program.setProcessChannelMode(QProcess::MergedChannels);
    REQUIRE(program.waitForStarted());
    // It is a copy of this program until it says something.
    REQUIRE(program.waitForReadyRead());
    REQUIRE(QFile::remove(copy));
    CHECK(krema::process::readFacts(static_cast<int>(program.processId())).program == u"upgraded"_s);
    program.kill();
    program.waitForFinished();
}

TEST_CASE("Media goes to the window of its process or a parent", "[media]")
{
    const QList<WindowItem> items{
        {.app = u"org.kde.konsole"_s, .pids = {100}, .titles = {u"bash"_s}},
        {.app = u"mpv"_s, .pids = {210, 211}, .titles = {u"a.mkv"_s, u"b.mkv"_s}},
    };
    CHECK(ownerOf(items, process({210, 101, 100})) == item(1)); // not the terminal it was started from
    CHECK(ownerOf(items, process({211})) == item(1));
    CHECK(ownerOf(items, process({102, 101, 100})) == item(0)); // a command line player: the terminal plays
    CHECK_FALSE(ownerOf(items, process({999})).isValid());
    CHECK_FALSE(ownerOf(items, process({})).isValid());
}

TEST_CASE("A player without a window belongs to the application of its unit", "[media]")
{
    CHECK(ownerOf({}, process({10}, {u"spotify"_s})) == app(u"spotify"_s));
    CHECK_FALSE(ownerOf({}, process({10}, {u"org.kde.konsole"_s})).isValid());
    // Browser helpers need the browser's window.
    Source helper = process({10}, {u"spotify"_s});
    helper.needsWindow = true;
    CHECK_FALSE(ownerOf({}, helper).isValid());
    // A second instance has no window: its application's item takes it.
    CHECK(ownerOf({{.app = u"Spotify"_s, .pids = {50}, .titles = {}}}, process({10}, {u"spotify"_s})) == item(0));
}

TEST_CASE("Confined media belongs to its sandbox and nothing else", "[media][security]")
{
    const QList<WindowItem> items{
        {.app = u"org.kde.konsole"_s, .pids = {100}, .titles = {}},
        {.app = u"com.example.Player"_s, .pids = {70}, .titles = {}},
    };
    CHECK(ownerOf(items, process({71, 100}, {}, u"com.example.Player"_s)) == item(1));
    // Neither a parent's window nor a unit named after an application counts.
    CHECK(ownerOf(items, process({81, 100}, {u"spotify"_s}, u"org.evil.App"_s)) == app(u"org.evil.App"_s));
    CHECK(ownerOf(items, process({81}, {}, u"com.example"_s)) == app(u"com.example"_s));
    Source former = process({81}, {}, u"org.evil.App"_s);
    former.knownApp = u"com.example.Player"_s;
    CHECK(ownerOf(items, former) == app(u"org.evil.App"_s));
}

TEST_CASE("Names of sandboxes differ in case, names of applications do not", "[media][security]")
{
    const QList<WindowItem> items{{.app = u"org.example.App"_s, .pids = {70}, .titles = {}}};
    CHECK(ownerOf(items, process({81}, {}, u"org.example.App"_s)) == item(0));
    CHECK(ownerOf(items, process({81}, {}, u"org.example.app"_s)) == app(u"org.example.app"_s));
}

TEST_CASE("Nothing known means no owner", "[media][security]")
{
    Source unknown;
    unknown.knownApp = u"spotify"_s;
    unknown.process.unitIds = {u"spotify"_s};
    CHECK_FALSE(ownerOf({{.app = u"spotify"_s, .pids = {0}, .titles = {}}}, unknown).isValid());
}

TEST_CASE("A window that got the process ID of a parent that is gone is no owner", "[media]")
{
    // A detached player, 30, outlived the application, 20, that started it.
    const QList<WindowItem> items{{.app = u"unrelated"_s, .pids = {20}, .titles = {}}};
    const Source player = process({30, 20});
    CHECK(ownerOf(items, player) == item(0));
    CHECK_FALSE(ownerOf(items, player, {}, {20}).isValid());
    CHECK(ownerOf(items, process({30, 20}, {u"spotify"_s}), {}, {20}) == app(u"spotify"_s));
    // The same ID with another start time is another process.
    CHECK_FALSE(ownerOf({}, player, {{Process{.pid = 20, .startTime = 99}, app(u"spotify"_s)}}).isValid());
}

TEST_CASE("Marks of the audio server count only when it protects them", "[media][security]")
{
    const auto client = [](const QString &version, bool marked, int server = 17) {
        QVariantMap properties{{u"pipewire.sec.pid"_s, QString::number(server)}, {u"core.version"_s, version}};
        if (marked) {
            properties.insert(u"pipewire.client.access"_s, QString()); // even an empty one is a mark
        }
        return properties;
    };
    using krema::media::marksAreGenuine;
    CHECK(marksAreGenuine(17, {client(u"1.6.12"_s, false), client(u"1.6.12"_s, true)}));
    CHECK_FALSE(marksAreGenuine(17, {client(u"1.6.11"_s, false), client(u"99"_s, true)}));
    // Only confined clients say so, or nobody.
    CHECK_FALSE(marksAreGenuine(17, {client(u"99"_s, true)}));
    CHECK_FALSE(marksAreGenuine(17, {client(u"1.6.12"_s, false, 18), client(u"99"_s, true)}));
    CHECK_FALSE(marksAreGenuine(17, {client(u"99"_s, false), client(QString(), true)}));
    CHECK_FALSE(marksAreGenuine(17, {}));
}

TEST_CASE("Streams follow the player whose process they come from", "[media]")
{
    // An Electron application without a window: its audio service is a child.
    CHECK_FALSE(ownerOf({}, process({41, 40})).isValid());
    CHECK(ownerOf({}, process({41, 40}), {{running(40), app(u"spotify"_s)}}) == app(u"spotify"_s));
    // The application it had a window of keeps a player without a unit.
    Source former = process({40});
    former.knownApp = u"spotify"_s;
    CHECK(ownerOf({}, former) == app(u"spotify"_s));
}

TEST_CASE("A title only chooses between windows of one process", "[media][security]")
{
    const QList<WindowItem> items{
        {.app = u"google-chrome"_s, .pids = {50}, .titles = {u"News - Google Chrome"_s}},
        {.app = u"chrome-music-Default"_s, .pids = {50}, .titles = {u"Blue in Green | YouTube Music"_s}},
        {.app = u"bank"_s, .pids = {60}, .titles = {u"My Bank"_s}},
    };
    const auto titled = [&items](const QList<int> &lineage, const QString &title) {
        Source source = process(lineage);
        source.title = title;
        return ownerOf(items, source);
    };
    CHECK(titled({50}, u"Blue in Green"_s) == item(1));
    CHECK(titled({51, 50}, u"blue in green"_s) == item(1));
    CHECK_FALSE(titled({50}, u"Something else"_s).isValid());
    CHECK_FALSE(titled({50}, {}).isValid());
    // Naming another application's window leads nowhere.
    CHECK_FALSE(titled({50}, u"My Bank"_s).isValid());
    CHECK_FALSE(titled({99}, u"My Bank"_s).isValid());
}
