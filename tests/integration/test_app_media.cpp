// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors
//
// Media players on a real session bus, matched to rows of a task model.
//
// Must run under run-with-kwin.sh, which provides a private session bus and
// WAYLAND_DISPLAY for Plasma's task manager module (task model roles).

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "models/appmedia.h"
#include "models/backgroundapps.h"
#include "models/dockitemsmodel.h"
#include "models/dockitemsource.h"
#include "models/mediasession.h"
#include "models/taskbackend.h"
#include "models/trashmanager.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <KService>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{

using krema::test::kTimeoutMs;
const QString kPath = u"/org/mpris/MediaPlayer2"_s;
const QString kPlayer = u"org.mpris.MediaPlayer2.Player"_s;

/// An MPRIS player on a bus connection of its own. Its process is this one.
class FakePlayer : public QDBusVirtualObject
{
public:
    explicit FakePlayer(const QString &name)
        : m_connection(QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"fake-"_s + name))
        , m_name(name)
    {
        root = {{u"Identity"_s, name}};
        player = {{u"PlaybackStatus"_s, u"Playing"_s},
                  {u"Metadata"_s, track(1)},
                  {u"Position"_s, 5'000'000LL},
                  {u"CanControl"_s, true},
                  {u"CanPlay"_s, true},
                  {u"CanPause"_s, true},
                  {u"CanSeek"_s, true},
                  {u"CanGoNext"_s, true},
                  {u"CanGoPrevious"_s, false}};
    }

    ~FakePlayer() override
    {
        m_connection.unregisterObject(kPath);
        QDBusConnection::disconnectFromBus(m_connection.name());
    }

    void start()
    {
        REQUIRE(m_connection.registerVirtualObject(kPath, this));
        own(m_name);
    }

    void own(const QString &name)
    {
        REQUIRE(m_connection.registerService(u"org.mpris.MediaPlayer2."_s + name));
    }

    void disown(const QString &name)
    {
        REQUIRE(m_connection.unregisterService(u"org.mpris.MediaPlayer2."_s + name));
    }

    static QVariantMap track(int number)
    {
        return {{u"mpris:trackid"_s, QVariant::fromValue(QDBusObjectPath(u"/track/%1"_s.arg(number)))},
                {u"xesam:title"_s, u"Track %1"_s.arg(number)},
                {u"xesam:artist"_s, QStringList{u"One"_s, u"Two"_s}},
                {u"mpris:length"_s, 60'000'000LL}};
    }

    void change(const QVariantMap &changed, const QStringList &invalidated = {})
    {
        player.insert(changed);
        signal(changed, invalidated);
    }

    void signal(const QVariantMap &changed, const QStringList &invalidated = {})
    {
        auto message = QDBusMessage::createSignal(kPath, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
        message << kPlayer << changed << invalidated;
        m_connection.send(message);
    }

    /// Until the bus has passed on everything sent so far.
    void flush()
    {
        REQUIRE(m_connection.call(QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"GetId"_s))
                    .type()
                == QDBusMessage::ReplyMessage);
    }

    /// A change of something that is no media player.
    void signalOther()
    {
        auto message = QDBusMessage::createSignal(kPath, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
        message << u"org.example.Other"_s << QVariantMap{{u"Metadata"_s, u"x"_s}} << QStringList{};
        m_connection.send(message);
    }

    void seeked(qlonglong position)
    {
        player.insert(u"Position"_s, position);
        auto message = QDBusMessage::createSignal(kPath, kPlayer, u"Seeked"_s);
        message << position;
        m_connection.send(message);
    }

    /// Answer every call that is held back, with the values of when it came in.
    void answer()
    {
        for (const QDBusMessage &reply : std::exchange(held, {})) {
            m_connection.send(reply);
        }
    }

    QString introspect(const QString &) const override
    {
        return {};
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const QVariantList arguments = message.arguments();
        QDBusMessage reply;
        if (message.member() == u"GetAll"_s) {
            ++queries;
            reply = message.createReply(QVariant(arguments.at(0).toString() == kPlayer ? player : root));
        } else if (message.member() == u"Get"_s) {
            ++positionReads;
            reply = message.createReply(QVariant::fromValue(QDBusVariant(player.value(arguments.at(1).toString()))));
        } else {
            calls.append(message.member());
            lastArguments = arguments;
            reply = refuse ? message.createErrorReply(QDBusError::Failed, u"no"_s) : message.createReply();
        }
        message.setDelayedReply(true);
        if (hold) {
            held.append(reply);
        } else {
            connection.send(reply);
        }
        return true;
    }

    QVariantMap root;
    QVariantMap player;
    bool hold = false; ///< do not answer until answer()
    bool refuse = false;
    QList<QDBusMessage> held;
    QStringList calls;
    QVariantList lastArguments;
    int queries = 0;
    int positionReads = 0;

private:
    QDBusConnection m_connection;
    QString m_name;
};

struct Fixture {
    Fixture()
    {
        media = std::make_unique<krema::AppMedia>(&tasks);
        session = std::make_unique<krema::MediaSession>(media.get());
        media->setPlayersEnabled(true);
    }

    int addTask(const QString &appId, int pid = 0)
    {
        return addTask(tasks, appId, pid);
    }

    int addTask(QStandardItemModel &model, const QString &appId, int pid)
    {
        const auto &roles = krema::tasks::roles();
        auto *item = new QStandardItem(appId);
        item->setData(appId, roles.AppId);
        item->setData(pid, roles.AppPid);
        item->setData(QVariantList{u"window-%1"_s.arg(++windowCount)}, roles.WinIdList);
        item->setData(true, roles.IsWindow);
        model.appendRow(item);
        return item->row();
    }

    int addLauncher(const QString &app)
    {
        auto *item = new QStandardItem(app);
        item->setData(launcher(app), krema::tasks::roles().LauncherUrlWithoutIcon);
        tasks.appendRow(item);
        return item->row();
    }

    static QUrl launcher(const QString &app)
    {
        return QUrl(u"applications:%1.desktop"_s.arg(app));
    }

    QVariantList windowsOf(int row) const
    {
        return tasks.index(row, 0).data(krema::tasks::roles().WinIdList).toList();
    }

    QList<quint64> playersOf(int row) const
    {
        return media->players(windowsOf(row), tasks.index(row, 0).data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl());
    }

    void open(int row)
    {
        session->setItem(windowsOf(row), {});
    }

    /// Until everything the players sent so far was handled.
    void settle()
    {
        // Messages of one sender arrive in order, so its answer comes last.
        // The bus answers for all: every signal it passed on before is here.
        auto message = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"GetId"_s);
        for (int round = 0; round < 3; ++round) {
            QDBusPendingCallWatcher reply(QDBusConnection::sessionBus().asyncCall(message));
            QSignalSpy finished(&reply, &QDBusPendingCallWatcher::finished);
            REQUIRE((reply.isFinished() || finished.wait(kTimeoutMs)));
            QCoreApplication::processEvents();
        }
        media->settle();
    }

    int windowCount = 0;
    QStandardItemModel allTasks;
    QStandardItemModel tasks;
    std::unique_ptr<krema::AppMedia> media;
    std::unique_ptr<krema::MediaSession> session;
};

int self()
{
    return static_cast<int>(QCoreApplication::applicationPid());
}

} // namespace

#define WAIT_FOR(condition)                                                                                                                                    \
    REQUIRE(QTest::qWaitFor(                                                                                                                                   \
        [&] {                                                                                                                                                  \
            return (condition);                                                                                                                                \
        },                                                                                                                                                     \
        kTimeoutMs))

TEST_CASE("A player follows its application and vanishes with it", "[media]")
{
    Fixture f;
    const int other = f.addTask(u"org.kde.dolphin"_s, 1);
    int row = f.addTask(u"org.kde.elisa"_s, self());
    auto player = std::make_unique<FakePlayer>(u"elisa"_s);
    player->start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    CHECK(f.playersOf(other).isEmpty());

    f.open(row);
    CHECK(f.session->hasPlayer());
    WAIT_FOR(f.session->title() == u"Track 1"_s);
    CHECK(f.session->artist() == u"One, Two"_s);
    CHECK(f.session->isPlaying());
    CHECK(f.session->canGoNext());
    CHECK_FALSE(f.session->canGoPrevious());
    CHECK(f.session->length() == 60.0);

    // The dock item keeps its player when the row moves.
    f.tasks.insertRow(0, f.tasks.takeRow(row));
    row = 0;
    CHECK(f.playersOf(row).size() == 1);
    CHECK(f.session->hasPlayer());

    player.reset();
    WAIT_FOR(f.playersOf(row).isEmpty());
    CHECK_FALSE(f.session->hasPlayer());
}

TEST_CASE("A window that appears after its player gets it", "[media]")
{
    Fixture f;
    FakePlayer player(u"late"_s);
    player.start();
    WAIT_FOR(f.media->mpris()->players().size() == 1 && f.media->mpris()->players().first().ready);
    const int row = f.addTask(u"org.example.late"_s, self());
    WAIT_FOR(f.playersOf(row).size() == 1);
}

TEST_CASE("Transport controls reach the player", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"player"_s, self());
    FakePlayer player(u"player"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    CHECK(player.positionReads == 0); // nobody looks at the position yet
    f.open(row);
    WAIT_FOR(player.positionReads == 1);

    f.session->playPause();
    WAIT_FOR(player.calls.contains(u"PlayPause"_s));
    f.session->play(); // plays already
    f.session->pause();
    WAIT_FOR(player.calls.contains(u"Pause"_s));
    player.change({{u"PlaybackStatus"_s, u"Paused"_s}});
    WAIT_FOR(!f.session->isPlaying());
    f.session->pause(); // paused already
    f.session->play();
    WAIT_FOR(player.calls.contains(u"Play"_s));
    CHECK(player.calls == QStringList{u"PlayPause"_s, u"Pause"_s, u"Play"_s});
    f.session->next();
    WAIT_FOR(player.calls.contains(u"Next"_s));
    f.session->seekBy(-10);
    WAIT_FOR(player.calls.contains(u"Seek"_s));
    CHECK(player.lastArguments.value(0).toLongLong() == -10'000'000);
    f.session->seekTo(75, f.session->track()); // past the end
    WAIT_FOR(player.calls.contains(u"SetPosition"_s));
    CHECK(player.lastArguments.value(0).value<QDBusObjectPath>().path() == u"/track/1"_s);
    CHECK(player.lastArguments.value(1).toLongLong() == 60'000'000);

    // Unsupported actions stay in the dock.
    f.session->previous();
    player.change({{u"CanSeek"_s, false}, {u"CanGoNext"_s, false}});
    WAIT_FOR(!f.session->canSeek());
    player.calls.clear();
    f.session->seekTo(10, f.session->track());
    f.session->next();
    f.settle();
    CHECK(player.calls.isEmpty());
}

TEST_CASE("A player that cannot pause is started with Play", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"radio"_s, self());
    FakePlayer player(u"radio"_s);
    player.player.insert({{u"PlaybackStatus"_s, u"Stopped"_s}, {u"CanPause"_s, false}});
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    REQUIRE(f.session->canPlayPause());
    f.session->playPause(); // PlayPause would be an error
    WAIT_FOR(!player.calls.isEmpty());
    CHECK(player.calls == QStringList{u"Play"_s});
}

TEST_CASE("Seeking without a track object is relative", "[media]")
{
    const QVariant trackId = GENERATE(QVariant(),
                                      QVariant(u"/bad-path"_s),
                                      QVariant(u"/trailing/"_s),
                                      QVariant(u"/double//slash"_s),
                                      QVariant(u"/org/mpris/MediaPlayer2/TrackList/NoTrack"_s),
                                      QVariant(u"/"_s + QString(5000, u'a')));
    Fixture f;
    const int row = f.addTask(u"plain"_s, self());
    FakePlayer player(u"plain"_s);
    QVariantMap metadata = FakePlayer::track(1);
    metadata.remove(u"mpris:trackid"_s);
    if (trackId.isValid()) {
        metadata.insert(u"mpris:trackid"_s, trackId); // a string, as many players send it
    }
    player.player.insert({{u"Metadata"_s, metadata}, {u"PlaybackStatus"_s, u"Paused"_s}});
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    WAIT_FOR(f.session->isPositionKnown());
    f.session->seekTo(20, f.session->track());
    WAIT_FOR(player.calls.contains(u"Seek"_s));
    CHECK(player.lastArguments.value(0).toLongLong() == 15'000'000);
}

TEST_CASE("A player that never answers does not hold up the others", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"app"_s, self());
    FakePlayer hung(u"hung"_s);
    hung.hold = true;
    hung.start();
    FakePlayer healthy(u"healthy"_s);
    healthy.start();
    WAIT_FOR(f.playersOf(row).size() == 1);

    // It is picked up once it responds again.
    hung.hold = false;
    hung.answer();
    WAIT_FOR(f.playersOf(row).size() == 2);
}

TEST_CASE("The controls stay on one player of an application", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"mpv"_s, self());
    FakePlayer first(u"mpv.instance1"_s);
    FakePlayer second(u"mpv.instance2"_s);
    second.player.insert(u"Metadata"_s, FakePlayer::track(2));
    first.player.insert(u"PlaybackStatus"_s, u"Paused"_s);
    first.start();
    second.start();
    WAIT_FOR(f.playersOf(row).size() == 2);
    f.open(row);
    CHECK(f.session->playerCount() == 2);
    CHECK(f.session->title() == u"Track 2"_s); // the playing one

    first.change({{u"PlaybackStatus"_s, u"Playing"_s}});
    second.change({{u"PlaybackStatus"_s, u"Paused"_s}});
    WAIT_FOR(!f.session->isPlaying());
    CHECK(f.session->title() == u"Track 2"_s);
    f.session->cyclePlayer(1);
    CHECK(f.session->title() == u"Track 1"_s);
    f.session->cyclePlayer(1);
    CHECK(f.session->title() == u"Track 2"_s);

    // Reopening the popup picks the playing one again.
    f.session->setItem({}, {});
    f.open(row);
    CHECK(f.session->title() == u"Track 1"_s);
}

TEST_CASE("Absurd positions and rates stay out of the controls", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"odd"_s, self());
    FakePlayer player(u"odd"_s);
    QVariantMap metadata = FakePlayer::track(1);
    metadata.insert(u"mpris:length"_s, std::numeric_limits<double>::infinity());
    player.player.insert({{u"Metadata"_s, metadata}, {u"Position"_s, std::numeric_limits<qlonglong>::max() - 10}, {u"Rate"_s, 1e300}});
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    QSignalSpy sampled(f.media->mpris(), &krema::MprisPlayers::positionSampled);
    f.open(row);
    REQUIRE(sampled.wait(kTimeoutMs));
    CHECK_FALSE(f.session->isPositionKnown());
    CHECK(f.session->position() == 0.0);
    CHECK(f.session->length() == 0.0);

    // A sane position with an unusable rate counts at normal speed.
    const double rate = GENERATE(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -1e300);
    player.change({{u"Rate"_s, rate}, {u"Position"_s, 5'000'000LL}});
    WAIT_FOR(f.session->isPositionKnown());
    CHECK(f.session->position() >= 5.0);
    CHECK(f.session->position() < 15.0);
}

TEST_CASE("A seek belongs to the track and player it was started on", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"player"_s, self());
    auto player = std::make_unique<FakePlayer>(u"player"_s);
    player->start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    const qulonglong grabbed = f.session->track();
    const qulonglong pressed = f.session->player();
    player->change({{u"Metadata"_s, FakePlayer::track(2)}});
    WAIT_FOR(f.session->title() == u"Track 2"_s);
    // Back on the same track is still not the moment the slider was grabbed.
    player->change({{u"Metadata"_s, FakePlayer::track(1)}});
    WAIT_FOR(f.session->title() == u"Track 1"_s);
    f.session->seekTo(20, grabbed);
    CHECK(f.session->player() == pressed);

    // Another connection takes over the name between press and release.
    player.reset();
    WAIT_FOR(!f.session->hasPlayer());
    f.session->seekTo(20, grabbed);
    FakePlayer second(u"player"_s);
    second.start();
    WAIT_FOR(f.session->hasPlayer());
    CHECK(f.session->player() != pressed); // the button drops the click
    f.session->seekTo(20, grabbed);
    f.settle();
    CHECK(second.calls.isEmpty());
    f.session->seekTo(20, f.session->track());
    WAIT_FOR(second.calls.contains(u"SetPosition"_s));
}

TEST_CASE("Late answers do not undo newer signals", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"slow"_s, self());
    FakePlayer player(u"slow"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    WAIT_FOR(f.session->isPositionKnown());
    QTest::qWait(250); // past the pause between two questions

    SECTION("properties")
    {
        player.hold = true;
        player.queries = 0;
        player.signal({}, {u"Metadata"_s}); // makes the dock ask for all of them
        WAIT_FOR(player.queries == 1);
        // The answer now on hold says "Track 1, playing, can go next".
        player.change({{u"Metadata"_s, FakePlayer::track(2)}, {u"PlaybackStatus"_s, u"Paused"_s}});
        WAIT_FOR(f.session->title() == u"Track 2"_s);
        QSignalSpy answered(f.media->mpris(), &krema::MprisPlayers::playersChanged);
        player.answer();
        REQUIRE(answered.wait(kTimeoutMs));
        f.media->settle();
        CHECK(f.session->title() == u"Track 2"_s);
        CHECK_FALSE(f.session->isPlaying());
        CHECK(f.session->canGoNext()); // not signalled since: taken from the answer
    }
    SECTION("position")
    {
        player.change({{u"PlaybackStatus"_s, u"Paused"_s}});
        WAIT_FOR(!f.session->isPlaying());
        QTest::qWait(450);
        player.hold = true;
        const int before = player.positionReads;
        f.media->mpris()->requestPosition(f.session->player());
        WAIT_FOR(player.positionReads == before + 1); // answers 5 s
        player.seeked(30'000'000);
        WAIT_FOR(f.session->position() == 30.0);
        player.hold = false;
        player.answer();
        // Stale, so the dock asks again instead of showing it.
        WAIT_FOR(player.positionReads == before + 2);
        f.settle();
        CHECK(f.session->position() == 30.0);
    }
}

TEST_CASE("One request of a kind is on its way to a player", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"mute"_s, self());
    FakePlayer player(u"mute"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    WAIT_FOR(f.session->isPositionKnown());
    QTest::qWait(250);
    player.hold = true;

    SECTION("commands")
    {
        for (int i = 0; i < 20; ++i) {
            f.session->next();
            f.session->seekBy(10);
        }
        for (int i = 0; i < 3; ++i) {
            f.session->playPause();
        }
        WAIT_FOR(player.calls.size() == 3);
        f.settle();
        CHECK(player.calls.count(u"Next"_s) == 1);
        CHECK(player.calls.count(u"Seek"_s) == 1);
        CHECK(player.calls.count(u"PlayPause"_s) == 1);

        // The rest is folded into one more call of each kind; the second and
        // the third toggle cancel out.
        player.answer();
        WAIT_FOR(player.calls.size() == 5);
        f.settle();
        CHECK(player.calls.count(u"Next"_s) == 2);
        CHECK(player.calls.count(u"Seek"_s) == 2);
        CHECK(player.calls.count(u"PlayPause"_s) == 1);
        player.answer();
        f.settle();
        CHECK(player.calls.size() == 5);
    }
    SECTION("a storm of signals without answers")
    {
        player.queries = 0;
        const int reads = player.positionReads;
        for (int i = 0; i < 3000; ++i) {
            player.signal({{u"Rate"_s, 1.0}}, {u"Metadata"_s, u"PlaybackStatus"_s});
        }
        WAIT_FOR(player.queries == 1);
        f.settle();
        QTest::qWait(500);
        CHECK(player.queries == 1);
        CHECK(player.positionReads - reads <= 1);
        // The dock stopped listening, and asks for the state once it does again.
        player.player.insert(u"Metadata"_s, FakePlayer::track(3));
        player.hold = false;
        player.answer();
        WAIT_FOR(f.session->title() == u"Track 3"_s);
        CHECK(player.queries <= 5);
    }
}

TEST_CASE("Changes of other interfaces never arrive", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"chatty"_s, self());
    FakePlayer player(u"chatty"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    for (int i = 0; i < 1000; ++i) {
        player.signalOther();
    }
    // Otherwise the dock would have stopped listening.
    player.change({{u"Metadata"_s, FakePlayer::track(2)}});
    player.flush();
    f.settle();
    CHECK(f.session->title() == u"Track 2"_s);
}

TEST_CASE("Only the start of a huge dictionary is read", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"huge"_s, self());
    FakePlayer player(u"huge"_s);
    QVariantMap metadata = FakePlayer::track(1);
    for (int i = 0; i < 1000; ++i) {
        metadata.insert(u"a%1"_s.arg(i), i); // sorted before "mpris:" and "xesam:"
    }
    player.player.insert(u"Metadata"_s, metadata);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    CHECK(f.media->mpris()->players().first().title.isEmpty());
}

TEST_CASE("Large values that nobody reads do no harm", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"cover"_s, self());
    FakePlayer player(u"cover"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    // Some players put the picture itself into the address.
    for (int number = 2; number <= 20; ++number) {
        QVariantMap metadata = FakePlayer::track(number);
        metadata.insert(u"mpris:artUrl"_s, QString(1'000'000, u'x'));
        player.signal({{u"Metadata"_s, metadata}});
    }
    // Still listened to: asked for its state, the player would say "Track 1".
    WAIT_FOR(f.session->title() == u"Track 20"_s);
}

TEST_CASE("A player with huge texts is not listened to", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"loud"_s, self());
    FakePlayer player(u"loud"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    WAIT_FOR(f.session->title() == u"Track 1"_s);
    SECTION("a title")
    {
        QVariantMap metadata = FakePlayer::track(1);
        metadata.insert(u"xesam:title"_s, QString(1'000'000, u'x'));
        player.signal({{u"Metadata"_s, metadata}});
    }
    SECTION("invalidated names")
    {
        player.signal({}, QStringList(100'000, u"name"_s));
    }
    player.flush();
    f.settle();
    player.signal({{u"Metadata"_s, FakePlayer::track(2)}});
    player.flush();
    f.settle();
    CHECK(f.session->title() != u"Track 2"_s);
    // The dock asks again after a while.
    player.player.insert(u"Metadata"_s, FakePlayer::track(3));
    WAIT_FOR(f.session->title() == u"Track 3"_s);
}

TEST_CASE("Nothing is asked of a player that is shut out", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"loud"_s, self());
    FakePlayer player(u"loud"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    WAIT_FOR(f.session->isPositionKnown());
    QTest::qWait(500); // earlier questions are over

    // Both kinds of question are on their way, and both have to be repeated.
    player.hold = true;
    player.signal({}, {u"Metadata"_s});
    WAIT_FOR(player.held.size() == 2);
    player.signal({}, {u"Metadata"_s});
    player.seeked(7'000'000);
    QVariantMap metadata = FakePlayer::track(1);
    metadata.insert(u"xesam:title"_s, QString(1'000'000, u'x'));
    player.signal({{u"Metadata"_s, metadata}});
    player.flush();
    f.settle();
    const int queries = player.queries;
    const int positionReads = player.positionReads;
    player.hold = false;
    player.answer();
    f.settle();
    f.media->mpris()->requestPosition(f.playersOf(row).constFirst());
    SECTION("under the same name")
    {
    }
    SECTION("under other names")
    {
        player.own(u"louder"_s);
        player.disown(u"loud"_s);
        player.disown(u"louder"_s);
        player.own(u"loud"_s);
    }
    player.player.insert(u"Metadata"_s, FakePlayer::track(3));
    QTest::qWait(3000);
    CHECK(player.queries == queries);
    CHECK(player.positionReads == positionReads);

    WAIT_FOR(f.playersOf(row).size() == 1);
    WAIT_FOR(f.session->title() == u"Track 3"_s);
    WAIT_FOR(f.session->isPositionKnown());
    // Signals count again.
    player.change({{u"Metadata"_s, FakePlayer::track(4)}});
    WAIT_FOR(f.session->title() == u"Track 4"_s);
}

TEST_CASE("Metadata updates leave no memory behind", "[media][security]")
{
    const auto privateKiB = [] {
        QFile file(u"/proc/self/smaps_rollup"_s);
        REQUIRE(file.open(QIODevice::ReadOnly));
        qint64 sum = 0;
        for (const QByteArray &line : file.readAll().split('\n')) {
            if (line.startsWith("Private_Dirty:")) {
                sum += line.mid(14).trimmed().split(' ').constFirst().toLongLong();
            }
        }
        return sum;
    };
    Fixture f;
    f.addTask(u"many"_s, self());
    std::vector<std::unique_ptr<FakePlayer>> players;
    for (int i = 0; i < 25; ++i) {
        players.push_back(std::make_unique<FakePlayer>(u"many%1"_s.arg(i)));
        players.back()->start();
    }
    const auto ready = [&f] {
        const auto &known = f.media->mpris()->players();
        return known.size() == 25 && std::ranges::all_of(known, &krema::MprisPlayers::Player::ready);
    };
    WAIT_FOR(ready());
    const QString cover(10'000, u'x');
    int number = 0;
    // Below the limit of signals per second, or the dock would not listen. Each
    // round waits until the last one arrived: a bus that stands still for a
    // while would deliver many at once.
    const auto update = [&](int rounds) {
        for (int round = 0; round < rounds; ++round) {
            ++number;
            QVariantMap metadata = FakePlayer::track(number);
            metadata.insert(u"mpris:artUrl"_s, cover);
            for (const auto &player : players) {
                player->signal({{u"Metadata"_s, metadata}});
            }
            QTest::qWait(12);
            f.settle();
        }
        const QString last = u"Track %1"_s.arg(number);
        CHECK(std::ranges::all_of(f.media->mpris()->players(), [&last](const auto &player) {
            return player.title == last;
        }));
    };
    update(100); // caches fill
    const qint64 before = privateKiB();
    update(1000); // 25,000 messages of 10 kB
    CHECK(privateKiB() - before < 20 * 1024);
}

TEST_CASE("A waiting relative seek is dropped with its track", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"plain"_s, self());
    FakePlayer player(u"plain"_s);
    const auto untracked = [](int number) {
        QVariantMap metadata = FakePlayer::track(number);
        metadata.remove(u"mpris:trackid"_s);
        return metadata;
    };
    player.player.insert(u"Metadata"_s, untracked(1));
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    WAIT_FOR(f.session->isPositionKnown());
    player.hold = true;
    f.session->seekBy(10);
    WAIT_FOR(player.calls == QStringList{u"Seek"_s});
    f.session->seekTo(40, f.session->track());
    player.change({{u"Metadata"_s, untracked(2)}});
    WAIT_FOR(f.session->title() == u"Track 2"_s);
    SECTION("alone")
    {
        player.answer();
        f.settle();
        CHECK(player.calls.count(u"Seek"_s) == 1);
    }
    SECTION("a seek in the new track takes its place")
    {
        f.session->seekBy(-10);
        player.answer();
        WAIT_FOR(player.calls.count(u"Seek"_s) == 2);
        CHECK(player.lastArguments.value(0).toLongLong() == -10'000'000);
    }
}

TEST_CASE("Names and texts of a player are cut on arrival", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"loud"_s, self());
    FakePlayer player(u"loud"_s);
    const QString huge(4'000'000, u'x');
    player.root.insert(u"Identity"_s, huge);
    QVariantMap metadata = FakePlayer::track(1);
    metadata.insert(u"xesam:title"_s, QString(u"a\n\n\u2028b "_s + huge));
    metadata.insert(u"xesam:artist"_s, QStringList(1000, u"<img src='http://example.org/'>"_s));
    metadata.insert(u"mpris:artUrl"_s, u"http://example.org/cover.png"_s);
    player.player.insert(u"Metadata"_s, metadata);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    const auto &known = f.media->mpris()->players().first();
    WAIT_FOR(!known.identity.isEmpty());
    CHECK(f.session->title().size() <= krema::MprisPlayers::maxTextLength);
    CHECK(f.session->title().startsWith(u"a b xxx"_s)); // one line
    CHECK(f.session->artist().size() <= krema::MprisPlayers::maxTextLength);
    CHECK(known.identity.size() == krema::MprisPlayers::maxTextLength);
}

TEST_CASE("The number of players is limited", "[media][security]")
{
    Fixture f;
    f.addTask(u"many"_s, self());
    FakePlayer player(u"many.n0"_s);
    player.start();
    for (int i = 1; i < 40; ++i) {
        player.own(u"many.n%1"_s.arg(i));
    }
    WAIT_FOR(!f.media->mpris()->players().isEmpty());
    f.settle();
    CHECK(f.media->mpris()->players().size() <= krema::MprisPlayers::maxNamesPerOwner);
    // One connection is one player, however many names it has.
    WAIT_FOR(f.playersOf(0).size() == 1);

    // Names that were left out are found when others go.
    for (int i = 0; i < 39; ++i) {
        player.disown(u"many.n%1"_s.arg(i));
    }
    WAIT_FOR(f.media->mpris()->players().size() == 1 && f.media->mpris()->players().first().service.endsWith(u"n39"_s));
}

TEST_CASE("What a player says about itself places it nowhere", "[media][security]")
{
    Fixture f;
    const int bank = f.addTask(u"org.example.bank"_s, 1);
    const int pinned = f.addLauncher(u"org.kde.dolphin"_s);
    FakePlayer player(u"org.example.bank"_s);
    player.root = {{u"Identity"_s, u"org.example.bank"_s}, {u"DesktopEntry"_s, u"org.example.bank"_s}, {u"CanRaise"_s, true}};
    QVariantMap metadata = FakePlayer::track(1);
    metadata.insert(u"xesam:title"_s, u"org.example.bank"_s); // the window's title
    metadata.insert(u"kde:pid"_s, 1); // the window's process
    player.player.insert(u"Metadata"_s, metadata);
    player.start();
    WAIT_FOR(f.media->mpris()->players().size() == 1 && f.media->mpris()->players().first().ready && f.media->mpris()->players().first().pid == self());
    f.settle();
    CHECK(f.playersOf(bank).isEmpty());

    FakePlayer second(u"dolphin"_s);
    second.root.insert(u"DesktopEntry"_s, u"org.kde.dolphin"_s);
    second.start();
    WAIT_FOR(f.media->mpris()->players().size() == 2 && f.media->mpris()->players().last().ready && f.media->mpris()->players().last().pid == self());
    f.settle();
    CHECK(f.playersOf(pinned).isEmpty());
    for (const auto &app : f.media->background()) { // at most what started this test
        CHECK(app.app != u"org.kde.dolphin"_s);
        CHECK(app.app != u"org.example.bank"_s);
    }
}

TEST_CASE("Plasma Browser Integration replaces the player of the browser that started it", "[media]")
{
    Fixture f;
    // This process stands in for the integration, its parent for the browser.
    const auto browser = static_cast<int>(getppid());
    const int row = f.addTask(u"browser"_s, browser);
    const int other = f.addTask(u"other"_s, 1);
    FakePlayer integration(u"plasma-browser-integration"_s);
    QVariantMap metadata = FakePlayer::track(1);
    metadata.insert(u"kde:pid"_s, browser);
    integration.player.insert(u"Metadata"_s, metadata);
    integration.start();
    WAIT_FOR(f.playersOf(row).size() == 1);

    // A process it has nothing to do with is not its browser.
    metadata.insert(u"kde:pid"_s, 1);
    metadata.insert(u"xesam:title"_s, u"Other"_s);
    integration.change({{u"Metadata"_s, metadata}});
    WAIT_FOR(f.media->mpris()->players().first().title == u"Other"_s);
    f.settle();
    CHECK(f.playersOf(other).isEmpty());
}

TEST_CASE("Disabling the controls forgets the players", "[media]")
{
    Fixture f;
    const int row = f.addTask(u"player"_s, self());
    FakePlayer player(u"player"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    f.media->setPlayersEnabled(false);
    WAIT_FOR(f.playersOf(row).isEmpty());
    CHECK_FALSE(f.session->hasPlayer());
    f.media->setPlayersEnabled(true);
    WAIT_FOR(f.session->hasPlayer());
}

TEST_CASE("A player after re-enabling inherits nothing", "[media][security]")
{
    Fixture f;
    const int launcher = f.addLauncher(u"org.kde.dolphin"_s);
    const int row = f.addTask(u"org.kde.dolphin"_s, self());
    auto first = std::make_unique<FakePlayer>(u"first"_s);
    first->start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    const quint64 id = f.playersOf(row).constFirst();
    f.tasks.removeRow(row);
    WAIT_FOR(f.playersOf(launcher).size() == 1); // remembered

    f.media->setPlayersEnabled(false);
    first.reset();
    FakePlayer second(u"second"_s);
    second.start();
    f.media->setPlayersEnabled(true);
    WAIT_FOR(f.media->mpris()->players().size() == 1 && f.media->mpris()->players().first().ready);
    QTest::qWait(300); // its process is read
    f.settle();
    CHECK(f.media->mpris()->players().first().id > id);
    CHECK(f.playersOf(launcher).isEmpty());
}

TEST_CASE("Media stays with its window the moment rows shift", "[media]")
{
    Fixture f;
    f.addTask(u"first"_s, 1);
    const int row = f.addTask(u"player"_s, self());
    FakePlayer player(u"player"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);

    // No event loop pass in between: a click can come first.
    const int before = f.media->revision();
    f.tasks.insertRow(0, f.tasks.takeRow(row));
    REQUIRE(f.media->revision() == before);
    CHECK(f.playersOf(0).size() == 1);
    CHECK(f.playersOf(1).isEmpty());
}

TEST_CASE("A window the dock leaves out still counts as an owner", "[media]")
{
    Fixture f;
    // One process, two dock items: only the browser is on this desktop.
    const int browser = f.addTask(u"browser"_s, self());
    f.allTasks.appendRow(f.tasks.item(browser)->clone());
    const int webApp = f.addTask(f.allTasks, u"web-app"_s, self());
    f.media->setAllTasks(&f.allTasks);
    FakePlayer player(u"browser"_s);
    player.start();
    WAIT_FOR(f.media->mpris()->players().size() == 1 && f.media->mpris()->players().first().ready);
    f.settle();
    CHECK(f.playersOf(browser).isEmpty());

    // The title names the hidden web app: still nothing for the browser, and
    // no icon for an application the user has on another desktop.
    f.allTasks.item(webApp)->setText(u"Track 1 | Music"_s);
    f.settle();
    CHECK(f.playersOf(browser).isEmpty());
    CHECK(f.media->background().isEmpty());

    SECTION("the title names the visible window")
    {
        f.allTasks.item(webApp)->setText(u"Inbox"_s);
        f.allTasks.item(browser)->setText(u"Track 1 - Browser"_s);
        WAIT_FOR(f.playersOf(browser).size() == 1);
    }
    SECTION("the hidden window closes")
    {
        f.allTasks.removeRow(webApp);
        WAIT_FOR(f.playersOf(browser).size() == 1);
    }
    SECTION("the hidden application is pinned")
    {
        const int launcher = f.addLauncher(u"web-app"_s);
        WAIT_FOR(f.playersOf(launcher).size() == 1);
    }
    SECTION("the filter goes away")
    {
        f.media->setAllTasks(nullptr);
        WAIT_FOR(f.playersOf(browser).size() == 1);
    }
}

TEST_CASE("Commands wait for no stale match", "[media][security]")
{
    Fixture f;
    const int row = f.addTask(u"player"_s, self());
    FakePlayer player(u"player"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    f.open(row);
    REQUIRE(f.session->hasPlayer());

    // The item now shows another application; the update is still queued.
    f.tasks.item(row)->setData(1, krema::tasks::roles().AppPid);
    f.tasks.item(row)->setData(u"other"_s, krema::tasks::roles().AppId);
    REQUIRE(f.session->hasPlayer());
    f.session->playPause();
    CHECK_FALSE(f.session->hasPlayer());
    f.settle();
    CHECK(player.calls.isEmpty());
}

TEST_CASE("A player whose window closed stays with its launcher", "[media][background]")
{
    Fixture f;
    const int launcher = f.addLauncher(u"org.kde.dolphin"_s);
    const int row = f.addTask(u"org.kde.dolphin"_s, self());
    FakePlayer player(u"dolphin"_s);
    player.start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    CHECK(f.playersOf(launcher).isEmpty());
    f.tasks.removeRow(row);
    WAIT_FOR(f.playersOf(launcher).size() == 1);
    CHECK(f.media->background().isEmpty());
    f.session->setItem({}, Fixture::launcher(u"org.kde.dolphin"_s));
    f.session->next();
    WAIT_FOR(player.calls.contains(u"Next"_s));
}

namespace
{
// Answers no role of the task model itself.
class OneApp : public krema::DockItemSource
{
public:
    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : 1;
    }
    QVariant data(const QModelIndex &, int role) const override
    {
        return role == Qt::DisplayRole ? u"One"_s : QVariant();
    }
    QString kind() const override
    {
        return u"one"_s;
    }
    Section section() const override
    {
        return Section::Running;
    }
    QString key(int) const override
    {
        return u"one"_s;
    }
    QString iconName(int) const override
    {
        return {};
    }
    QUrl launcherUrl(int) const override
    {
        return QUrl(u"applications:one.desktop"_s);
    }
    QString appId(int) const override
    {
        return u"one"_s;
    }
    bool open(int) override
    {
        return false;
    }
};
}

TEST_CASE("The dock knows the application of a source's item", "[background]")
{
    Fixture f;
    krema::BackgroundApps apps(f.media.get());
    const krema::TrashManager trash;
    krema::DockItemsModel items(&f.tasks, &apps, &trash);
    OneApp source;
    items.addSource(&source);
    const auto &roles = krema::tasks::roles();
    const QModelIndex item = items.index(0);
    // Read by the dock item, for its badges, and by its menu.
    CHECK(item.data(roles.LauncherUrlWithoutIcon).toUrl() == source.launcherUrl(0));
    CHECK(item.data(roles.LauncherUrl).toUrl() == source.launcherUrl(0));
    CHECK(item.data(roles.AppId).toString() == source.appId(0));
    CHECK(item.data().toString() == u"One"_s);
}

TEST_CASE("An unpinned background player gets a dock item for a while", "[media][background]")
{
    REQUIRE(KService::serviceByDesktopName(u"org.kde.krema.testplayer"_s)); // see main()
    Fixture f;
    krema::BackgroundApps apps(f.media.get());
    const krema::TrashManager trash;
    krema::DockItemsModel items(&f.tasks, &apps, &trash);
    apps.setEnabled(true);
    f.addTask(u"other"_s, 1);
    const int row = f.addTask(u"org.kde.krema.testplayer"_s, self());
    auto player = std::make_unique<FakePlayer>(u"tray"_s);
    player->root.insert({{u"Identity"_s, u"Not my name"_s}, {u"CanRaise"_s, true}});
    player->start();
    WAIT_FOR(f.playersOf(row).size() == 1);
    CHECK(items.rowCount() == 2);

    f.tasks.removeRow(row);
    WAIT_FOR(apps.rowCount() == 1);
    REQUIRE(items.rowCount() == 2);
    // Name and icon come from the desktop entry.
    CHECK(items.index(1).data().toString() == u"Test Player"_s);
    CHECK(apps.iconName(0) == u"multimedia-player"_s);
    CHECK(items.index(1).data(krema::BackgroundApps::IsBackgroundRole).toBool());
    CHECK_FALSE(items.index(0).data(krema::BackgroundApps::IsBackgroundRole).toBool());

    SECTION("a short pause changes nothing")
    {
        QSignalSpy removed(&items, &QAbstractItemModel::rowsRemoved);
        player->change({{u"PlaybackStatus"_s, u"Paused"_s}});
        WAIT_FOR(!f.media->background().constFirst().playing);
        QTest::qWait(500);
        player->change({{u"PlaybackStatus"_s, u"Playing"_s}});
        WAIT_FOR(f.media->background().constFirst().playing);
        CHECK(removed.isEmpty());
    }
    SECTION("a new window replaces it at once")
    {
        f.addTask(u"org.kde.krema.testplayer"_s, self());
        WAIT_FOR(apps.rowCount() == 0);
        CHECK(items.rowCount() == 2);
    }
    SECTION("pinning replaces it at once")
    {
        f.addLauncher(u"org.kde.krema.testplayer"_s);
        WAIT_FOR(apps.rowCount() == 0);
    }
    SECTION("a click raises the player")
    {
        CHECK_FALSE(apps.open(0));
        WAIT_FOR(player->calls.contains(u"Raise"_s));
        CHECK(player->calls.size() == 1);
    }
    SECTION("it leaves after the player quit, but not while in use")
    {
        // Two popups show it, one on each screen; the second one is never closed.
        QObject popup;
        auto other = std::make_unique<QObject>();
        apps.hold(&popup, apps.launcherUrl(0));
        apps.hold(other.get(), apps.launcherUrl(0));
        player.reset();
        QTest::qWait(krema::BackgroundApps::quitStay + 500);
        CHECK(apps.rowCount() == 1);
        apps.hold(&popup, {});
        CHECK(apps.rowCount() == 1);
        other.reset();
        WAIT_FOR(apps.rowCount() == 0);
    }
    SECTION("the setting removes it")
    {
        apps.setEnabled(false);
        CHECK(apps.rowCount() == 0);
        CHECK(items.rowCount() == 1);
    }
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    // An installed application to be recognized.
    QTemporaryDir data;
    QDir(data.path()).mkpath(u"applications"_s);
    QFile entry(data.filePath(u"applications/org.kde.krema.testplayer.desktop"_s));
    if (!entry.open(QIODevice::WriteOnly)
        || entry.write("[Desktop Entry]\nType=Application\nName=Test Player\nIcon=multimedia-player\nExec=true\nCategories=AudioVideo;\n") < 0) {
        return 1;
    }
    entry.close();
    const QByteArray dataDirs = QFile::encodeName(data.path()) + ':' + qEnvironmentVariable("XDG_DATA_DIRS", u"/usr/share"_s).toLocal8Bit();
    qputenv("XDG_DATA_DIRS", dataDirs);
    qputenv("XDG_CACHE_HOME", QFile::encodeName(data.filePath(u"cache"_s)));

    QApplication app(argc, argv);
    if (!krema::tasks::Backend::instance().ensureLoaded()) {
        return 1;
    }
    return Catch::Session().run(argc, argv);
}
