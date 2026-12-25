// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "mprisplayers.h"
#include "utils/mediaowner.h"

#include <QAbstractItemModel>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariant>

#include <memory>
#include <optional>

namespace PulseAudioQt
{
class Client;
class SinkInput;
}

namespace krema
{

/**
 * The media of the applications in the dock: players (MPRIS) and audio streams
 * (PulseAudio protocol), each with its owner (utils/mediaowner.h).
 *
 * A dock item is named by its windows, or by its launcher while it has none.
 * Rows are never used: they shift under pending input.
 *
 * Both sources are off until enabled and purely event driven: while nothing
 * plays, no timer runs and changes of the task model are ignored.
 */
class AppMedia : public QObject
{
    Q_OBJECT

    /// Read it in a binding to re-evaluate the invokables below.
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    enum AudioIndicator {
        NoAudio,
        AudioPlaying,
        AudioMuted,
    };
    Q_ENUM(AudioIndicator)

    /// An application with players but without a dock item.
    struct Background {
        QString app; ///< desktop entry name
        bool playing = false;
        bool hadWindow = false; ///< seen with a window before
    };

    static constexpr int maxStreams = 64;

    /// @p tasksModel is the dock's TasksModel (see tasks::roles()).
    explicit AppMedia(QAbstractItemModel *tasksModel, QObject *parent = nullptr);
    ~AppMedia() override;

    /// The same tasks without the dock's window filter, null while the dock
    /// filters nothing. Decides who owns a source; only items of the dock's
    /// own model get media. Not owned; reset it before deleting the model.
    void setAllTasks(QAbstractItemModel *model);
    void setPlayersEnabled(bool enabled);
    void setAudioEnabled(bool enabled);

    [[nodiscard]] int revision() const;

    /// What the speaker badge of an item shows now.
    Q_INVOKABLE krema::AppMedia::AudioIndicator audioIndicator(const QVariantList &windows, const QUrl &launcher) const;
    /// Whether there is something to control: a player, or a stream with a volume.
    Q_INVOKABLE bool hasMedia(const QVariantList &windows, const QUrl &launcher) const;
    Q_INVOKABLE void toggleMute(const QVariantList &windows, const QUrl &launcher);

    /// Ids of the players of an item (MprisPlayers::Player::id).
    [[nodiscard]] QList<quint64> players(const QVariantList &windows, const QUrl &launcher) const;
    /// The one of @p players to show first: playing before paused before
    /// stopped, then the one that started last. 0 if none.
    [[nodiscard]] quint64 preferredPlayer(const QList<quint64> &players) const;
    [[nodiscard]] MprisPlayers *mpris() const;
    [[nodiscard]] bool hasAudio(const QVariantList &windows, const QUrl &launcher) const;
    /// False when a stream refuses volume changes.
    [[nodiscard]] bool isVolumeWritable(const QVariantList &windows, const QUrl &launcher) const;
    [[nodiscard]] bool isMuted(const QVariantList &windows, const QUrl &launcher) const;
    /// Loudest stream in percent; 100 is unamplified.
    [[nodiscard]] int volume(const QVariantList &windows, const QUrl &launcher) const;
    void setVolume(const QVariantList &windows, const QUrl &launcher, int percent);

    [[nodiscard]] QList<Background> background() const;
    /// Whether an item of the dock, or a window on another desktop, is this application's.
    [[nodiscard]] bool hasItem(const QString &app) const;
    /// Players of an application without a dock item.
    [[nodiscard]] QList<quint64> backgroundPlayers(const QString &app) const;

    /// Apply queued changes now. Commands call it so that they never act on a
    /// match from before the last window change.
    void settle();

    /// Desktop entry name behind a launcher URL, "" if none.
    [[nodiscard]] static QString appOf(const QUrl &launcher);

Q_SIGNALS:
    void changed();

private:
    /// Media of one application: of a dock item or in the background.
    struct Entry {
        QVariantList windows; ///< empty: no window in the dock
        QString app;
        bool background = false; ///< no dock item either
        bool hadWindow = false;
        QList<quint64> players;
        QList<QPointer<PulseAudioQt::SinkInput>> streams;

        bool operator==(const Entry &other) const = default;
    };
    /// The rows of a task model.
    struct TaskList {
        QList<media::WindowItem> items;
        QList<QVariantList> windows; ///< window IDs, per item
        QStringList launchers; ///< applications with a row but no window
        bool shareProcess = false; ///< windows of several items belong to one process
    };

    void watchTasks(QAbstractItemModel *model);
    void watchStream(PulseAudioQt::SinkInput *stream);
    /// Queue one update for all changes of this event loop pass.
    void schedule(bool rematch);
    void update();
    [[nodiscard]] static TaskList readTasks(const QAbstractItemModel *model);
    [[nodiscard]] QList<Entry> matchEntries();
    /// The process or sandbox of a stream, none while unknown. Adds the peers it
    /// asked about to @p peers.
    [[nodiscard]] std::optional<media::Source> sourceOf(const PulseAudioQt::SinkInput *stream, QSet<QString> &peers);
    [[nodiscard]] const Entry *entry(const QVariantList &windows, const QUrl &launcher) const;

    QAbstractItemModel *m_tasks;
    QAbstractItemModel *m_allTasks = nullptr;
    std::unique_ptr<MprisPlayers> m_mpris;
    bool m_audioEnabled = false;
    QSet<PulseAudioQt::SinkInput *> m_streams; ///< watched, at most maxStreams
    process::FactsCache m_facts; ///< per bus connection and audio client
    /// Applications whose window a player's process owned, per player id.
    QHash<quint64, QString> m_knownApps;
    QList<Entry> m_entries;
    /// Window titles matter only while windows of several items share a process.
    bool m_titlesMatter = false;
    QTimer m_updateTimer; ///< coalesces bursts
    QElapsedTimer m_sinceUpdate;
    bool m_rematch = false;
    bool m_stateChanged = false;
    int m_revision = 0;
};

} // namespace krema
