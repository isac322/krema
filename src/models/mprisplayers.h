// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QVariantMap>

namespace krema
{

/**
 * The MPRIS media players on the session bus.
 *
 * Any program can be a player, so nothing it sends is trusted: texts are cut
 * on arrival, numbers are bounded, the number of players is limited, and a
 * player that floods the bus is not listened to for a while. No call waits
 * for an answer, and at most one call of a kind is on its way to a player.
 */
class MprisPlayers : public QObject
{
    Q_OBJECT

public:
    enum class Status {
        Stopped,
        Paused,
        Playing,
    };

    struct Player {
        quint64 id = 0; ///< never used again in this process
        QString service;
        QString owner; ///< unique bus name
        int pid = 0; ///< process of the owner, reported by the bus
        int browserPid = 0; ///< claim of Plasma Browser Integration ("kde:pid")
        QString identity;
        Status status = Status::Stopped;
        QString title;
        QString artist;
        QString trackId;
        qint64 length = 0; ///< microseconds, 0 when unknown (live streams)
        double rate = 1.0;
        bool canControl = true;
        bool canPlay = false;
        bool canPause = false;
        bool canSeek = false;
        bool canGoPrevious = false;
        bool canGoNext = false;
        bool canRaise = false;
        bool ready = false; ///< answered the player interface query
        quint64 track = 0; ///< differs for every track of every player
        quint64 lastPlayed = 0; ///< grows each time any player starts playing
        // Position is not signalled while playing: extrapolate from the last sample.
        qint64 sampledPosition = -1; ///< microseconds, -1 when unknown
        QElapsedTimer sampledAt;
    };

    static constexpr int maxPlayers = 32;
    static constexpr int maxNamesPerOwner = 4;
    static constexpr int maxTextLength = 256;

    explicit MprisPlayers(QObject *parent = nullptr);

    [[nodiscard]] const QList<Player> &players() const;
    [[nodiscard]] const Player *find(quint64 id) const;
    /// Extrapolated position in microseconds, -1 when unknown.
    [[nodiscard]] static qint64 position(const Player &player);

    /// Ask the player for its position; positionSampled() follows.
    void requestPosition(quint64 id);
    void playPause(quint64 id);
    void play(quint64 id);
    void pause(quint64 id);
    void previous(quint64 id);
    void next(quint64 id);
    void seekBy(quint64 id, qint64 microseconds);
    /// Seek within @p track (Player::track); ignored when it is over.
    void seekTo(quint64 id, quint64 track, qint64 microseconds);
    /// Ask the player to show its window. Emits raiseFailed() when it refuses.
    void raise(quint64 id);

Q_SIGNALS:
    /// A player appeared or vanished, or something that identifies it changed.
    void playersChanged();
    /// Playback state, track or capabilities of a listed player changed.
    void playerUpdated();
    /// The position of player @p id jumped or was sampled again.
    void positionSampled(quint64 id);
    /// The last known position of player @p id is no longer reliable.
    void positionInvalidated(quint64 id);
    void raiseFailed(quint64 id);

private Q_SLOTS:
    // The whole message: nothing in it is decoded before it is counted.
    void onPropertiesChanged(const QDBusMessage &message);
    void onSeeked(const QDBusMessage &message);

private:
    /// Properties or the position of a player: one request at a time.
    struct Query {
        bool busy = false;
        bool again = false; ///< asked for while busy
    };
    struct Command {
        bool busy = false;
        bool queued = false;
        QVariantList arguments; ///< of the queued call
        quint64 track = 0; ///< the queued call is meant for, 0 for any
    };
    /// What is on its way to and from one player.
    struct Traffic {
        Query root;
        Query player;
        Query position;
        QHash<QString, Command> commands;
        /// Number of the last signal that carried a property. An answer to a
        /// question asked before that signal is older than the signal.
        QHash<QString, quint64> signalledAt;
        quint64 positionEpoch = 0; ///< changes with everything that moves the position
    };
    /// A bus connection with players, and how much it signals.
    struct Peer {
        QElapsedTimer since;
        int signalCount = 0;
        qsizetype bytes = 0;
        bool paused = false; ///< neither listened to nor asked anything
        bool listening = false;
    };

    void discover();
    void add(const QString &service, const QString &owner);
    void remove(const QString &service);
    void listen(const QString &owner, bool on);
    /// Counts a signal of @p owner. False when it sends too many.
    bool admitSignal(const QString &owner);
    /// Counts what was copied from messages of @p owner.
    void charge(const QString &owner, qsizetype bytes);
    /// Stop listening to @p owner for a while.
    void pause(const QString &owner);
    void queryProperties(quint64 id, const QString &interface);
    void applyRootProperties(Player &player, const QVariantMap &properties);
    /// Returns the bytes it copied out of the metadata.
    qsizetype applyPlayerProperties(Player &player, const QVariantMap &properties);
    /// @p track: drop the call if it has to wait and another track plays then.
    void send(quint64 id, const QString &interface, const QString &method, const QVariantList &arguments = {}, quint64 track = 0);
    void call(quint64 id, const QString &interface, const QString &method, const QVariantList &arguments);
    [[nodiscard]] Player *findMutable(quint64 id);
    static void sample(Player &player, qint64 position);

    QDBusServiceWatcher m_watcher;
    QList<Player> m_players;
    QHash<quint64, Traffic> m_traffic;
    QHash<QString, Peer> m_peers;
    bool m_overflow = false; ///< a player was left out
    bool m_discovering = false;
    QElapsedTimer m_addsSince;
    int m_addCount = 0;
    quint64 m_signalNumber = 0;
    quint64 m_playSequence = 0;
    quint64 m_trackSequence = 0;
};

} // namespace krema
