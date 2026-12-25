// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "mediasession.h"

#include "appmedia.h"

#include <algorithm>
#include <cmath>

namespace krema
{

using Status = MprisPlayers::Status;

namespace
{

constexpr double usPerSecond = 1'000'000.0;

const MprisPlayers::Player *playerOf(const AppMedia *media, quint64 id)
{
    return media->mpris() ? media->mpris()->find(id) : nullptr;
}

} // namespace

MediaSession::MediaSession(AppMedia *media, QObject *parent)
    : QObject(parent)
    , m_media(media)
{
    connect(media, &AppMedia::changed, this, [this] {
        if (hasItem() || m_player != 0) {
            refresh();
        }
    });
}

bool MediaSession::hasItem() const
{
    return !m_windows.isEmpty() || !m_launcher.isEmpty();
}

void MediaSession::setItem(const QVariantList &windows, const QUrl &launcher)
{
    if (m_windows == windows && m_launcher == launcher) {
        return;
    }
    m_windows = windows;
    m_launcher = launcher;
    m_volume = 100;
    m_volumeRest = 0.0;
    m_muted = false;
    follow(0);
    refresh();
}

void MediaSession::updateItem(const QVariantList &windows, const QUrl &launcher)
{
    // No refresh here: AppMedia matches changed items anew and reports it.
    m_windows = windows;
    m_launcher = launcher;
}

bool MediaSession::settledPlayer()
{
    const quint64 shown = m_player;
    m_media->settle();
    return shown == m_player && hasPlayer();
}

void MediaSession::refresh()
{
    m_players = m_media->players(m_windows, m_launcher);
    if (!m_players.contains(m_player)) {
        follow(m_media->preferredPlayer(m_players));
    }
    if (hasAudio()) {
        m_volume = m_media->volume(m_windows, m_launcher);
        m_muted = m_media->isMuted(m_windows, m_launcher);
    }
    Q_EMIT changed();
}

void MediaSession::follow(quint64 player)
{
    if (player == m_player) {
        return;
    }
    m_player = player;
    auto *mpris = m_media->mpris();
    if (!mpris) {
        return;
    }
    // Positions are only asked for while the popup shows this player.
    disconnect(mpris, &MprisPlayers::positionSampled, this, nullptr);
    disconnect(mpris, &MprisPlayers::positionInvalidated, this, nullptr);
    if (player != 0) {
        connect(mpris, &MprisPlayers::positionSampled, this, [this](quint64 sampled) {
            if (sampled == m_player) {
                Q_EMIT positionChanged();
            }
        });
        connect(mpris, &MprisPlayers::positionInvalidated, this, [this, mpris](quint64 invalidated) {
            if (invalidated == m_player) {
                mpris->requestPosition(m_player);
            }
        });
        mpris->requestPosition(player);
    }
    Q_EMIT positionChanged();
}

bool MediaSession::hasMedia() const
{
    return m_media->hasMedia(m_windows, m_launcher);
}

bool MediaSession::hasPlayer() const
{
    return playerOf(m_media, m_player) != nullptr;
}

QString MediaSession::title() const
{
    const auto *player = playerOf(m_media, m_player);
    return !player ? QString() : player->title.isEmpty() ? player->identity : player->title;
}

QString MediaSession::artist() const
{
    const auto *player = playerOf(m_media, m_player);
    return player ? player->artist : QString();
}

bool MediaSession::isPlaying() const
{
    const auto *player = playerOf(m_media, m_player);
    return player && player->status == Status::Playing;
}

bool MediaSession::canPlayPause() const
{
    const auto *player = playerOf(m_media, m_player);
    return player && player->canControl && (player->status == Status::Playing ? player->canPause : player->canPlay);
}

bool MediaSession::canSeek() const
{
    const auto *player = playerOf(m_media, m_player);
    return player && player->canControl && player->canSeek;
}

bool MediaSession::canGoPrevious() const
{
    const auto *player = playerOf(m_media, m_player);
    return player && player->canControl && player->canGoPrevious;
}

bool MediaSession::canGoNext() const
{
    const auto *player = playerOf(m_media, m_player);
    return player && player->canControl && player->canGoNext;
}

double MediaSession::length() const
{
    const auto *player = playerOf(m_media, m_player);
    return player ? static_cast<double>(player->length) / usPerSecond : 0.0;
}

double MediaSession::position() const
{
    const auto *player = playerOf(m_media, m_player);
    return player ? std::max(0.0, static_cast<double>(MprisPlayers::position(*player)) / usPerSecond) : 0.0;
}

bool MediaSession::isPositionKnown() const
{
    const auto *player = playerOf(m_media, m_player);
    return player && player->sampledPosition >= 0;
}

qulonglong MediaSession::player() const
{
    return m_player;
}

qulonglong MediaSession::track() const
{
    const auto *player = playerOf(m_media, m_player);
    return player ? player->track : 0;
}

int MediaSession::playerCount() const
{
    return static_cast<int>(m_players.size());
}

int MediaSession::playerIndex() const
{
    return static_cast<int>(m_players.indexOf(m_player));
}

bool MediaSession::hasAudio() const
{
    return m_media->hasAudio(m_windows, m_launcher);
}

bool MediaSession::isVolumeWritable() const
{
    return m_media->isVolumeWritable(m_windows, m_launcher);
}

bool MediaSession::isMuted() const
{
    return m_muted;
}

int MediaSession::volume() const
{
    return m_volume;
}

void MediaSession::playPause()
{
    if (settledPlayer()) {
        m_media->mpris()->playPause(m_player);
    }
}

void MediaSession::play()
{
    if (settledPlayer()) {
        m_media->mpris()->play(m_player);
    }
}

void MediaSession::pause()
{
    if (settledPlayer()) {
        m_media->mpris()->pause(m_player);
    }
}

void MediaSession::previous()
{
    if (settledPlayer()) {
        m_media->mpris()->previous(m_player);
    }
}

void MediaSession::next()
{
    if (settledPlayer()) {
        m_media->mpris()->next(m_player);
    }
}

void MediaSession::seekBy(double seconds)
{
    if (settledPlayer()) {
        m_media->mpris()->seekBy(m_player, qRound64(seconds * usPerSecond));
    }
}

void MediaSession::seekTo(double seconds, qulonglong track)
{
    if (settledPlayer() && std::isfinite(seconds)) {
        m_media->mpris()->seekTo(m_player, track, qRound64(seconds * usPerSecond));
    }
}

void MediaSession::toggleMute()
{
    m_media->toggleMute(m_windows, m_launcher);
}

void MediaSession::adjustVolume(double delta)
{
    m_media->settle();
    if (!isVolumeWritable()) {
        return;
    }
    const double wanted = std::clamp(m_volume + m_volumeRest + delta, 0.0, std::max(100.0, static_cast<double>(m_volume)));
    const int volume = static_cast<int>(std::lround(wanted));
    if (volume != m_volume) {
        setVolume(volume);
    }
    m_volumeRest = wanted - volume;
}

void MediaSession::setVolume(int percent)
{
    m_media->settle();
    if (!isVolumeWritable()) {
        return;
    }
    m_media->setVolume(m_windows, m_launcher, percent);
    // The server confirms later; further steps build on the new value.
    m_volume = percent;
    m_volumeRest = 0.0;
    Q_EMIT changed();
}

void MediaSession::cyclePlayer(int delta)
{
    const auto count = m_players.size();
    if (count > 1) {
        follow(m_players.at((m_players.indexOf(m_player) + delta + count) % count));
        Q_EMIT changed();
    }
}

void MediaSession::refreshPosition()
{
    Q_EMIT positionChanged();
}

} // namespace krema
