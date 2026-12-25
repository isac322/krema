// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QObject>
#include <QUrl>
#include <QVariant>

namespace krema
{

class AppMedia;

/**
 * Media controls of the dock item whose preview popup is open.
 *
 * Picks one of the item's players when the popup opens and keeps it, so pausing
 * a player does not swap the controls for another one under the pointer.
 */
class MediaSession : public QObject
{
    Q_OBJECT
    /// Whether there are controls to show; the same test opens the popup.
    Q_PROPERTY(bool hasMedia READ hasMedia NOTIFY changed)
    // Player
    Q_PROPERTY(bool hasPlayer READ hasPlayer NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString artist READ artist NOTIFY changed)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY changed)
    Q_PROPERTY(bool canPlayPause READ canPlayPause NOTIFY changed)
    Q_PROPERTY(bool canSeek READ canSeek NOTIFY changed)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY changed)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY changed)
    /// Seconds; 0 when the player does not know (live streams).
    Q_PROPERTY(double length READ length NOTIFY changed)
    /// Seconds; valid when positionKnown. Moves on its own while playing:
    /// call refreshPosition() to read it again.
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(bool positionKnown READ isPositionKnown NOTIFY positionChanged)
    /// Identifies the shown player. A click counts only if it is still the one
    /// that was pressed.
    Q_PROPERTY(qulonglong player READ player NOTIFY changed)
    /// Identifies the player and its track; see seekTo().
    Q_PROPERTY(qulonglong track READ track NOTIFY changed)
    // Several players in one item
    Q_PROPERTY(int playerCount READ playerCount NOTIFY changed)
    Q_PROPERTY(int playerIndex READ playerIndex NOTIFY changed)
    // Audio streams of the application. Players may close theirs while paused;
    // volume and mute state then keep their last values.
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY changed)
    /// False when the application's streams refuse volume changes.
    Q_PROPERTY(bool volumeWritable READ isVolumeWritable NOTIFY changed)
    Q_PROPERTY(bool muted READ isMuted NOTIFY changed)
    Q_PROPERTY(int volume READ volume NOTIFY changed)

public:
    explicit MediaSession(AppMedia *media, QObject *parent = nullptr);

    /// Follow the media of the dock item with these windows, or with this
    /// launcher while it has no window. Neither ends the session.
    void setItem(const QVariantList &windows, const QUrl &launcher);
    /// The followed item is known by these now; keeps the chosen player.
    void updateItem(const QVariantList &windows, const QUrl &launcher);

    [[nodiscard]] bool hasMedia() const;
    [[nodiscard]] bool hasPlayer() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] QString artist() const;
    [[nodiscard]] bool isPlaying() const;
    [[nodiscard]] bool canPlayPause() const;
    [[nodiscard]] bool canSeek() const;
    [[nodiscard]] bool canGoPrevious() const;
    [[nodiscard]] bool canGoNext() const;
    [[nodiscard]] double length() const;
    [[nodiscard]] double position() const;
    [[nodiscard]] bool isPositionKnown() const;
    [[nodiscard]] qulonglong player() const;
    [[nodiscard]] qulonglong track() const;
    [[nodiscard]] int playerCount() const;
    [[nodiscard]] int playerIndex() const;
    [[nodiscard]] bool hasAudio() const;
    [[nodiscard]] bool isVolumeWritable() const;
    [[nodiscard]] bool isMuted() const;
    [[nodiscard]] int volume() const;

    Q_INVOKABLE void playPause();
    /// Do nothing when the player already plays or does not play.
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void next();
    Q_INVOKABLE void seekBy(double seconds);
    /// Seek within @p track; does nothing when another track or player is shown.
    Q_INVOKABLE void seekTo(double seconds, qulonglong track);
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void setVolume(int percent);
    /// Change the volume by @p delta percent points. Never raises it above 100,
    /// and never lowers a louder application when asked to raise it.
    Q_INVOKABLE void adjustVolume(double delta);
    /// Show the item's next (+1) or previous (-1) player.
    Q_INVOKABLE void cyclePlayer(int delta);
    Q_INVOKABLE void refreshPosition();

Q_SIGNALS:
    void changed();
    void positionChanged();

private:
    void refresh();
    /// Brings the match up to date. False when the shown player is not (or no
    /// longer) this item's: a command meant for it must be dropped.
    [[nodiscard]] bool settledPlayer();
    void follow(quint64 player);
    [[nodiscard]] bool hasItem() const;

    AppMedia *m_media;
    QVariantList m_windows;
    QUrl m_launcher; ///< names the item while it has no window
    QList<quint64> m_players;
    quint64 m_player = 0; ///< shown player, 0 if none
    int m_volume = 100;
    double m_volumeRest = 0.0; ///< fraction left over by small scroll steps
    bool m_muted = false;
};

} // namespace krema
