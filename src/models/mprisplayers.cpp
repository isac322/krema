// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "mprisplayers.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <optional>
#include <ranges>
#include <utility>

Q_LOGGING_CATEGORY(lcMpris, "krema.media.mpris", QtInfoMsg)

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace krema
{

namespace
{

const QString s_prefix = u"org.mpris.MediaPlayer2."_s;
const QString s_path = u"/org/mpris/MediaPlayer2"_s;
const QString s_rootInterface = u"org.mpris.MediaPlayer2"_s;
const QString s_playerInterface = u"org.mpris.MediaPlayer2.Player"_s;
const QString s_propertiesInterface = u"org.freedesktop.DBus.Properties"_s;
const QString s_noTrack = u"/org/mpris/MediaPlayer2/TrackList/NoTrack"_s;

/// Pause between two answers and the next question of the same kind.
constexpr auto queryInterval = 200ms;
/// A connection that sends more signals per second is ignored for a while.
constexpr int maxSignalsPerSecond = 100;
constexpr auto floodPause = 5s;
/// So is one whose texts are longer than this per second, in bytes.
constexpr qsizetype maxBytesPerSecond = 256 * 1024;
/// New players per second; names that come and go faster are looked up later.
constexpr int maxAddsPerSecond = 16;
constexpr qsizetype maxTrackIdLength = 1024;
constexpr int maxArtists = 8;
/// Entries read from a dictionary of properties or metadata.
constexpr int maxEntries = 64;
const QStringList s_rootKeys{u"Identity"_s, u"CanRaise"_s};
const QStringList s_playerKeys{u"CanControl"_s,
                               u"CanPlay"_s,
                               u"CanPause"_s,
                               u"CanSeek"_s,
                               u"CanGoPrevious"_s,
                               u"CanGoNext"_s,
                               u"Rate"_s,
                               u"PlaybackStatus"_s,
                               u"Metadata"_s,
                               u"Position"_s};
const QStringList s_metadataKeys{u"mpris:trackid"_s, u"mpris:length"_s, u"xesam:title"_s, u"xesam:artist"_s, u"kde:pid"_s};
/// Longest time taken from a player, in microseconds (about 30 years). Leaves
/// room for extrapolation and differences.
constexpr double maxTime = 1e15;

bool isPlayerService(const QString &service)
{
    // playerctld mirrors the other players on the bus.
    return service.startsWith(s_prefix) && service != "org.mpris.MediaPlayer2.playerctld"_L1;
}

/// One short line, whatever the player sent.
QString textOf(const QVariant &value)
{
    return value.toString().left(MprisPlayers::maxTextLength).simplified();
}

QString artistOf(const QVariant &value)
{
    return textOf(value.toStringList().mid(0, maxArtists).join(u", "_s)); // "as" arrives as a list
}

/// Bytes that QtDBus copied for a value. A nested dictionary is still in the message.
qsizetype sizeOf(const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<QStringList>()) {
        const QStringList texts = value.toStringList();
        return std::accumulate(texts.cbegin(), texts.cend(), texts.size() * qsizetype(sizeof(QString)), [](qsizetype sum, const QString &text) {
            return sum + text.size() * qsizetype(sizeof(QChar));
        });
    }
    if (value.metaType() == QMetaType::fromType<QByteArray>()) {
        return value.toByteArray().size();
    }
    return value.toString().size() * qsizetype(sizeof(QChar));
}

/// The @p known entries of a D-Bus dictionary, up to maxEntries into it. The
/// values of others are not even read. Adds what was copied to @p bytes.
QVariantMap entriesOf(const QVariant &value, const QStringList &known, qsizetype &bytes)
{
    QVariantMap entries;
    if (value.metaType() != QMetaType::fromType<QDBusArgument>()) {
        return entries;
    }
    const auto argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != "a{sv}"_L1) {
        return entries;
    }
    // Every begin needs its end, or QtDBus keeps the whole message forever.
    argument.beginMap();
    for (int count = 0; count < maxEntries && !argument.atEnd(); ++count) {
        argument.beginMapEntry();
        QString key;
        argument >> key;
        bytes += sizeOf(key);
        if (known.contains(key)) {
            QDBusVariant entry;
            argument >> entry;
            bytes += sizeOf(entry.variant());
            entries.insert(key, entry.variant());
        }
        argument.endMapEntry();
    }
    argument.endMap();
    return entries;
}

/// A position or length, or nothing when the player reports nonsense.
std::optional<qint64> timeOf(const QVariant &value)
{
    bool ok = false;
    const double time = value.toDouble(&ok);
    if (!ok || !std::isfinite(time) || time < 0 || time > maxTime) {
        return std::nullopt;
    }
    return value.toLongLong();
}

/// SetPosition takes a track object. A string that is not an object path would
/// make QtDBus refuse the whole call.
bool isTrackObject(const QString &trackId)
{
    static const QRegularExpression objectPath(u"^(/[A-Za-z0-9_]+)+$"_s);
    return trackId != s_noTrack && objectPath.match(trackId).hasMatch();
}

QString trackIdOf(const QVariant &value)
{
    // The specification says object path; many players send a string.
    const QString id = value.metaType() == QMetaType::fromType<QDBusObjectPath>() ? value.value<QDBusObjectPath>().path() : value.toString();
    return id.size() <= maxTrackIdLength ? id : QString();
}

/// Run @p handler with the reply; replies that arrive after @p context died are dropped.
template<typename... Reply, typename Handler>
void whenReplied(const QDBusMessage &message, QObject *context, Handler handler)
{
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [handler](QDBusPendingCallWatcher *finished) {
        finished->deleteLater();
        handler(QDBusPendingReply<Reply...>(*finished));
    });
}

QDBusMessage busCall(const QString &method, const QVariantList &arguments = {})
{
    auto message = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, method);
    message.setArguments(arguments);
    return message;
}

} // namespace

MprisPlayers::MprisPlayers(QObject *parent)
    : QObject(parent)
    // The trailing * makes the bus filter by name, so unrelated services do not wake the dock.
    , m_watcher(u"org.mpris.MediaPlayer2*"_s, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &service, const QString &, const QString &newOwner) {
        remove(service);
        if (!newOwner.isEmpty()) {
            add(service, newOwner);
        }
    });
    discover();
}

void MprisPlayers::discover()
{
    if (std::exchange(m_discovering, true)) {
        return;
    }
    m_overflow = false;
    whenReplied<QStringList>(busCall(u"ListNames"_s), this, [this](const QDBusPendingReply<QStringList> &names) {
        m_discovering = false;
        if (names.isError()) {
            qCWarning(lcMpris) << "Cannot list D-Bus services:" << names.error().message();
            return;
        }
        int lookups = 0;
        const QStringList services = names.value();
        for (const QString &service : services) {
            if (!isPlayerService(service) || std::ranges::contains(m_players, service, &Player::service)) {
                continue;
            }
            if (++lookups > maxPlayers) {
                break;
            }
            whenReplied<QString>(busCall(u"GetNameOwner"_s, {service}), this, [this, service](const QDBusPendingReply<QString> &owner) {
                if (!owner.isError() && !std::ranges::contains(m_players, service, &Player::service)) {
                    add(service, owner.value());
                }
            });
        }
    });
}

const QList<MprisPlayers::Player> &MprisPlayers::players() const
{
    return m_players;
}

const MprisPlayers::Player *MprisPlayers::find(quint64 id) const
{
    const auto it = std::ranges::find(m_players, id, &Player::id);
    return it == m_players.cend() ? nullptr : &*it;
}

MprisPlayers::Player *MprisPlayers::findMutable(quint64 id)
{
    const auto it = std::ranges::find(m_players, id, &Player::id);
    return it == m_players.end() ? nullptr : &*it;
}

void MprisPlayers::sample(Player &player, qint64 position)
{
    player.sampledPosition = position;
    player.sampledAt.start();
}

qint64 MprisPlayers::position(const Player &player)
{
    if (player.sampledPosition < 0) {
        return -1;
    }
    qint64 position = player.sampledPosition;
    if (player.status == Status::Playing) {
        const double end = player.length > 0 ? static_cast<double>(player.length) : maxTime;
        const double moved = static_cast<double>(player.sampledAt.nsecsElapsed()) / 1000.0 * player.rate;
        position = static_cast<qint64>(std::clamp(static_cast<double>(position) + moved, 0.0, end));
    }
    return player.length > 0 ? std::min(position, player.length) : position;
}

void MprisPlayers::add(const QString &service, const QString &owner)
{
    if (!isPlayerService(service)) {
        return;
    }
    if (m_players.size() >= maxPlayers || std::ranges::count(m_players, owner, &Player::owner) >= maxNamesPerOwner) {
        m_overflow = true; // looked up again when a player leaves
        return;
    }
    if (!m_addsSince.isValid() || m_addsSince.hasExpired(1000)) {
        m_addsSince.start();
        m_addCount = 0;
    }
    if (++m_addCount > maxAddsPerSecond) {
        if (!std::exchange(m_overflow, true)) {
            QTimer::singleShot(1s, this, &MprisPlayers::discover);
        }
        return;
    }

    Player player;
    static quint64 sequence = 0;
    player.id = ++sequence;
    player.service = service;
    player.owner = owner;
    player.track = ++m_trackSequence;
    const quint64 id = player.id;
    m_players.append(player);
    m_traffic.insert(id, {});
    listen(owner, true);

    whenReplied<uint>(busCall(u"GetConnectionUnixProcessID"_s, {owner}), this, [this, id](const QDBusPendingReply<uint> &pid) {
        if (Player *player = findMutable(id); player && !pid.isError()) {
            player->pid = static_cast<int>(pid.value());
            Q_EMIT playersChanged();
        }
    });
    queryProperties(id, s_rootInterface);
    queryProperties(id, s_playerInterface);
}

void MprisPlayers::remove(const QString &service)
{
    const auto it = std::ranges::find(m_players, service, &Player::service);
    if (it == m_players.end()) {
        return;
    }
    const QString owner = it->owner;
    m_traffic.remove(it->id);
    m_players.erase(it);
    if (!std::ranges::contains(m_players, owner, &Player::owner)) {
        listen(owner, false);
        // Dropping its names does not end the pause.
        if (!m_peers.value(owner).paused) {
            m_peers.remove(owner);
        }
    }
    if (m_overflow) {
        discover();
    }
    Q_EMIT playersChanged();
}

void MprisPlayers::listen(const QString &owner, bool on)
{
    Peer &peer = m_peers[owner];
    if (peer.listening == on || (on && peer.paused)) {
        return;
    }
    peer.listening = on;
    // Matching the unique name spares QtDBus a blocking owner lookup.
    auto bus = QDBusConnection::sessionBus();
    const auto changed = SLOT(onPropertiesChanged(QDBusMessage));
    const auto seeked = SLOT(onSeeked(QDBusMessage));
    // The bus itself drops changes of other interfaces.
    for (const QString &interface : {s_rootInterface, s_playerInterface}) {
        if (on) {
            bus.connect(owner, s_path, s_propertiesInterface, u"PropertiesChanged"_s, {interface}, QString(), this, changed);
        } else {
            bus.disconnect(owner, s_path, s_propertiesInterface, u"PropertiesChanged"_s, {interface}, QString(), this, changed);
        }
    }
    if (on) {
        bus.connect(owner, s_path, s_playerInterface, u"Seeked"_s, this, seeked);
    } else {
        bus.disconnect(owner, s_path, s_playerInterface, u"Seeked"_s, this, seeked);
    }
}

bool MprisPlayers::admitSignal(const QString &owner)
{
    const auto it = m_peers.find(owner);
    if (it == m_peers.end() || !it->listening) {
        return false; // sent before the bus stopped delivering
    }
    if (!it->since.isValid() || it->since.hasExpired(1000)) {
        it->since.start();
        it->signalCount = 0;
        it->bytes = 0;
    }
    if (++it->signalCount <= maxSignalsPerSecond) {
        return true;
    }
    pause(owner);
    return false;
}

void MprisPlayers::charge(const QString &owner, qsizetype bytes)
{
    const auto it = m_peers.find(owner);
    if (it == m_peers.end() || !it->listening) {
        return;
    }
    if (!it->since.isValid() || it->since.hasExpired(1000)) {
        it->since.start();
        it->signalCount = 0;
        it->bytes = 0;
    }
    it->bytes += bytes;
    if (it->bytes > maxBytesPerSecond) {
        pause(owner);
    }
}

void MprisPlayers::pause(const QString &owner)
{
    qCWarning(lcMpris) << owner << "sends too much; ignoring it for a while";
    // The bus itself drops the signals meanwhile.
    listen(owner, false);
    m_peers[owner].paused = true;
    QTimer::singleShot(floodPause, this, [this, owner] {
        const QList<Player> players = m_players;
        if (!std::ranges::contains(players, owner, &Player::owner)) {
            m_peers.remove(owner);
            return;
        }
        m_peers[owner].paused = false;
        listen(owner, true);
        for (const Player &player : players) {
            if (player.owner == owner) {
                queryProperties(player.id, s_rootInterface);
                queryProperties(player.id, s_playerInterface);
            }
        }
    });
}

void MprisPlayers::queryProperties(quint64 id, const QString &interface)
{
    const Player *player = find(id);
    if (!player || m_peers.value(player->owner).paused) {
        return; // after the pause everything is asked for
    }
    const bool root = interface == s_rootInterface;
    Traffic &traffic = m_traffic[id];
    Query &query = root ? traffic.root : traffic.player;
    if (query.busy) {
        query.again = true;
        return;
    }
    query.busy = true;
    query.again = false;

    auto message = QDBusMessage::createMethodCall(player->owner, s_path, s_propertiesInterface, u"GetAll"_s);
    message << interface;
    const quint64 asked = m_signalNumber;
    const quint64 epoch = traffic.positionEpoch;
    whenReplied<>(message, this, [this, id, interface, root, asked, epoch](const QDBusPendingReply<> &reply) {
        Player *player = findMutable(id);
        if (!player) {
            return;
        }
        Traffic &traffic = m_traffic[id];
        // The next question waits a little, however fast the player answers.
        QTimer::singleShot(queryInterval, this, [this, id, interface, root] {
            const auto it = m_traffic.find(id);
            if (it == m_traffic.end()) {
                return;
            }
            Query &query = root ? it->root : it->player;
            query.busy = false;
            if (query.again) {
                queryProperties(id, interface);
            }
        });
        if (reply.isError()) {
            qCDebug(lcMpris) << player->service << "did not answer:" << reply.error().message();
            return;
        }
        qsizetype bytes = 0;
        QVariantMap properties = entriesOf(reply.reply().arguments().value(0), root ? s_rootKeys : s_playerKeys, bytes);
        // A player can answer late, with values from before its last signals.
        for (auto it = traffic.signalledAt.cbegin(); it != traffic.signalledAt.cend(); ++it) {
            if (it.value() > asked) {
                properties.remove(it.key());
            }
        }
        if (epoch != traffic.positionEpoch) {
            properties.remove(u"Position"_s);
        }
        if (root) {
            applyRootProperties(*player, properties);
        } else {
            player->ready = true;
            bytes += applyPlayerProperties(*player, properties);
        }
        charge(player->owner, bytes);
        Q_EMIT playersChanged();
    });
}

void MprisPlayers::applyRootProperties(Player &player, const QVariantMap &properties)
{
    if (const auto it = properties.constFind(u"Identity"_s); it != properties.cend()) {
        player.identity = textOf(*it);
    }
    if (const auto it = properties.constFind(u"CanRaise"_s); it != properties.cend()) {
        player.canRaise = it->toBool();
    }
}

qsizetype MprisPlayers::applyPlayerProperties(Player &player, const QVariantMap &properties)
{
    qsizetype bytes = 0;
    // Freeze the extrapolation before the values it depends on change.
    if (player.sampledPosition >= 0) {
        sample(player, position(player));
    }
    quint64 &epoch = m_traffic[player.id].positionEpoch;

    const auto readBool = [&properties](const QString &name, bool &target) {
        if (const auto it = properties.constFind(name); it != properties.cend()) {
            target = it->toBool();
        }
    };
    readBool(u"CanControl"_s, player.canControl);
    readBool(u"CanPlay"_s, player.canPlay);
    readBool(u"CanPause"_s, player.canPause);
    readBool(u"CanSeek"_s, player.canSeek);
    readBool(u"CanGoPrevious"_s, player.canGoPrevious);
    readBool(u"CanGoNext"_s, player.canGoNext);

    if (const auto it = properties.constFind(u"Rate"_s); it != properties.cend()) {
        // Real players stay well below this; anything else plays at normal speed.
        constexpr double maxRate = 100.0;
        const double rate = it->toDouble();
        player.rate = std::isfinite(rate) && std::abs(rate) <= maxRate ? rate : 1.0;
        ++epoch;
    }
    if (const auto it = properties.constFind(u"PlaybackStatus"_s); it != properties.cend()) {
        const QString name = it->toString();
        const Status status = name == "Playing"_L1 ? Status::Playing : name == "Paused"_L1 ? Status::Paused : Status::Stopped;
        if (status != player.status) {
            ++epoch;
            if (status == Status::Playing) {
                player.lastPlayed = ++m_playSequence;
            }
        }
        player.status = status;
    }
    if (const auto it = properties.constFind(u"Metadata"_s); it != properties.cend()) {
        const QVariantMap metadata = entriesOf(*it, s_metadataKeys, bytes);
        const QString trackId = trackIdOf(metadata.value(u"mpris:trackid"_s));
        const QString title = textOf(metadata.value(u"xesam:title"_s));
        if (trackId != player.trackId || title != player.title) {
            player.sampledPosition = -1;
            player.track = ++m_trackSequence;
            ++epoch;
        }
        player.trackId = trackId;
        player.title = title;
        player.artist = artistOf(metadata.value(u"xesam:artist"_s));
        player.length = timeOf(metadata.value(u"mpris:length"_s)).value_or(0);
        player.browserPid = metadata.value(u"kde:pid"_s).toInt();
    }
    if (const auto it = properties.constFind(u"Position"_s); it != properties.cend()) {
        ++epoch;
        sample(player, timeOf(*it).value_or(-1));
    }
    return bytes;
}

void MprisPlayers::onPropertiesChanged(const QDBusMessage &message)
{
    if (!admitSignal(message.service()) || message.signature() != "sa{sv}as"_L1) {
        return;
    }
    const QVariantList arguments = message.arguments();
    const bool root = arguments.at(0).toString() == s_rootInterface;
    const QStringList &known = root ? s_rootKeys : s_playerKeys;
    qsizetype bytes = sizeOf(arguments.at(2));
    const QVariantMap changed = entriesOf(arguments.at(1), known, bytes);
    const QStringList invalidated = arguments.at(2).toStringList();
    const quint64 number = ++m_signalNumber;
    const bool stale = std::ranges::any_of(std::views::take(invalidated, maxEntries), [&known](const QString &name) {
        return known.contains(name);
    });

    QList<quint64> ids;
    bool identityChanged = false;
    for (Player &player : m_players) {
        if (player.owner != message.service()) {
            continue;
        }
        ids.append(player.id);
        auto &signalledAt = m_traffic[player.id].signalledAt;
        for (const QString &name : known) {
            if (changed.contains(name)) {
                signalledAt.insert(name, number);
            }
        }
        if (root) {
            applyRootProperties(player, changed);
            continue;
        }
        const QString title = player.title;
        const int browserPid = player.browserPid;
        bytes += applyPlayerProperties(player, changed);
        // The track title takes part in matching a player to a window.
        identityChanged |= title != player.title || browserPid != player.browserPid;
    }
    for (const quint64 id : std::as_const(ids)) {
        const Player *player = find(id);
        // A player that did not answer at first is back when it starts signalling.
        const bool returned = player && !player->ready && !root;
        if (stale || returned) {
            queryProperties(id, root ? s_rootInterface : s_playerInterface);
        }
        if (returned) {
            queryProperties(id, s_rootInterface); // its name
        }
    }

    charge(message.service(), bytes);
    if (ids.isEmpty()) {
        return;
    }
    if (identityChanged) {
        Q_EMIT playersChanged();
    }
    Q_EMIT playerUpdated();
    if (!root) {
        for (const quint64 id : std::as_const(ids)) {
            Q_EMIT positionInvalidated(id);
        }
    }
}

void MprisPlayers::onSeeked(const QDBusMessage &message)
{
    if (!admitSignal(message.service()) || message.signature() != "x"_L1) {
        return;
    }
    const QVariant position = message.arguments().constFirst();
    QList<quint64> ids;
    for (Player &player : m_players) {
        if (player.owner == message.service()) {
            ++m_traffic[player.id].positionEpoch;
            sample(player, timeOf(position).value_or(-1));
            ids.append(player.id);
        }
    }
    for (const quint64 id : std::as_const(ids)) {
        Q_EMIT positionSampled(id);
    }
}

void MprisPlayers::requestPosition(quint64 id)
{
    const Player *player = find(id);
    if (!player || m_peers.value(player->owner).paused) {
        return; // comes with the properties after the pause
    }
    Traffic &traffic = m_traffic[id];
    if (traffic.position.busy) {
        traffic.position.again = true;
        return;
    }
    traffic.position = {.busy = true, .again = false};
    const quint64 epoch = traffic.positionEpoch;
    auto message = QDBusMessage::createMethodCall(player->owner, s_path, s_propertiesInterface, u"Get"_s);
    message << s_playerInterface << u"Position"_s;
    whenReplied<QDBusVariant>(message, this, [this, id, epoch](const QDBusPendingReply<QDBusVariant> &reply) {
        Player *player = findMutable(id);
        if (!player) {
            return;
        }
        Traffic &traffic = m_traffic[id];
        QTimer::singleShot(queryInterval, this, [this, id] {
            const auto it = m_traffic.find(id);
            if (it == m_traffic.end()) {
                return;
            }
            it->position.busy = false;
            if (it->position.again) {
                requestPosition(id);
            }
        });
        charge(player->owner, sizeOf(reply.isError() ? QVariant() : reply.value().variant()));
        if (epoch != traffic.positionEpoch) {
            // Paused, sought or another track since: this position is history.
            traffic.position.again = true;
            return;
        }
        if (reply.isError()) {
            player->sampledPosition = -1;
        } else {
            sample(*player, timeOf(reply.value().variant()).value_or(-1));
        }
        Q_EMIT positionSampled(id);
    });
}

void MprisPlayers::send(quint64 id, const QString &interface, const QString &method, const QVariantList &arguments, quint64 track)
{
    if (!find(id)) {
        return;
    }
    Command &command = m_traffic[id].commands[method];
    if (!command.busy) {
        call(id, interface, method, arguments);
        return;
    }
    // The player has not answered yet: one more call waits, and further ones
    // of the same kind are folded into it.
    if (method == "PlayPause"_L1) {
        command.queued = !command.queued;
    } else if (method == "Seek"_L1 && command.queued && command.track == track) {
        const double sum = command.arguments.constFirst().toDouble() + arguments.constFirst().toDouble();
        command.arguments = {static_cast<qlonglong>(std::clamp(sum, -maxTime, maxTime))};
    } else {
        command.queued = true;
        command.arguments = arguments;
        command.track = track;
    }
}

void MprisPlayers::call(quint64 id, const QString &interface, const QString &method, const QVariantList &arguments)
{
    const Player *player = find(id);
    m_traffic[id].commands[method] = {.busy = true, .queued = false, .arguments = {}, .track = 0};
    // To the connection that was chosen: its name can have another owner by now.
    auto message = QDBusMessage::createMethodCall(player->owner, s_path, interface, method);
    message.setArguments(arguments);
    whenReplied<>(message, this, [this, id, interface, method](const QDBusPendingReply<> &reply) {
        const auto traffic = m_traffic.find(id);
        if (traffic == m_traffic.end()) {
            return;
        }
        const Command command = std::exchange(traffic->commands[method], {});
        if (reply.isError()) {
            qCDebug(lcMpris) << method << "failed:" << reply.error().message();
        }
        if (interface == s_rootInterface) {
            if (reply.isError()) {
                Q_EMIT raiseFailed(id);
            }
            return;
        }
        if (command.queued && (command.track == 0 || command.track == find(id)->track)) {
            call(id, interface, method, command.arguments);
        }
        Q_EMIT positionInvalidated(id);
    });
}

void MprisPlayers::playPause(quint64 id)
{
    const Player *player = find(id);
    if (!player || !player->canControl) {
        return;
    }
    // PlayPause is an error for a player that cannot pause.
    if (player->canPause) {
        send(id, s_playerInterface, u"PlayPause"_s);
    } else {
        play(id);
    }
}

void MprisPlayers::play(quint64 id)
{
    if (const Player *player = find(id); player && player->canControl && player->canPlay && player->status != Status::Playing) {
        send(id, s_playerInterface, u"Play"_s);
    }
}

void MprisPlayers::pause(quint64 id)
{
    if (const Player *player = find(id); player && player->canControl && player->canPause && player->status == Status::Playing) {
        send(id, s_playerInterface, u"Pause"_s);
    }
}

void MprisPlayers::previous(quint64 id)
{
    if (const Player *player = find(id); player && player->canControl && player->canGoPrevious) {
        send(id, s_playerInterface, u"Previous"_s);
    }
}

void MprisPlayers::next(quint64 id)
{
    if (const Player *player = find(id); player && player->canControl && player->canGoNext) {
        send(id, s_playerInterface, u"Next"_s);
    }
}

void MprisPlayers::seekBy(quint64 id, qint64 microseconds)
{
    if (const Player *player = find(id); player && player->canControl && player->canSeek) {
        send(id, s_playerInterface, u"Seek"_s, {static_cast<qlonglong>(microseconds)}, player->track);
    }
}

void MprisPlayers::seekTo(quint64 id, quint64 track, qint64 microseconds)
{
    Player *player = findMutable(id);
    if (!player || !player->canControl || !player->canSeek || player->track != track) {
        return;
    }
    const qint64 target = std::clamp<qint64>(microseconds, 0, player->length > 0 ? player->length : static_cast<qint64>(maxTime));
    const qint64 current = position(*player);
    // Show the new position at once; the player's own report follows.
    ++m_traffic[id].positionEpoch;
    sample(*player, target);
    // SetPosition needs a valid track object; without one only a relative seek is possible.
    if (isTrackObject(player->trackId)) {
        send(id, s_playerInterface, u"SetPosition"_s, {QVariant::fromValue(QDBusObjectPath(player->trackId)), static_cast<qlonglong>(target)});
    } else if (current >= 0) {
        send(id, s_playerInterface, u"Seek"_s, {static_cast<qlonglong>(target - current)}, player->track);
    }
    Q_EMIT positionSampled(id);
}

void MprisPlayers::raise(quint64 id)
{
    if (const Player *player = find(id); player && player->canRaise) {
        send(id, s_rootInterface, u"Raise"_s);
    }
}

} // namespace krema
