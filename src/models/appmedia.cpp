// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "appmedia.h"

#include "taskbackend.h"
#include "utils/processinfo.h"

#include <KService>

#include <PulseAudioQt/Client>
#include <PulseAudioQt/Context>
#include <PulseAudioQt/Server>
#include <PulseAudioQt/SinkInput>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace krema
{

namespace
{

/// Shortest time between two updates, however fast players and streams change.
constexpr int minUpdateInterval = 100;

/// Name of a snap's main application, which is that of the snap.
QString snapApp(const QString &snap)
{
    return snap.isEmpty() ? QString() : snap + u'_' + snap;
}

/// Application streams only: no loopbacks, no notification or key click sounds.
bool isMediaStream(const PulseAudioQt::SinkInput *stream)
{
    const QString role = stream->properties().value(u"media.role"_s).toString();
    return !stream->isVirtualStream() && role.compare("event"_L1, Qt::CaseInsensitive) != 0 && role.compare("notification"_L1, Qt::CaseInsensitive) != 0;
}

/// The installed application one of @p ids names, "" if none. Terminals are
/// left out: what runs in them is not them. So are hidden entries (helpers).
QString installedApp(const QStringList &ids)
{
    for (const QString &id : ids) {
        if (const auto service = KService::serviceByDesktopName(id)) {
            const bool own = service->isApplication() && !service->noDisplay() && !service->categories().contains("TerminalEmulator"_L1);
            // The name that launchers have, too.
            return own ? AppMedia::appOf(QUrl(u"applications:"_s + service->menuId())) : QString();
        }
    }
    return {};
}

} // namespace

AppMedia::AppMedia(QAbstractItemModel *tasksModel, QObject *parent)
    : QObject(parent)
    , m_tasks(tasksModel)
{
    m_updateTimer.setSingleShot(true);
    connect(&m_updateTimer, &QTimer::timeout, this, &AppMedia::update);
    connect(&m_facts, &process::FactsCache::ready, this, [this] {
        schedule(true);
    });
    if (m_tasks) { // null without a usable Plasma task model
        watchTasks(m_tasks);
    }
}

AppMedia::~AppMedia() = default;

void AppMedia::setAllTasks(QAbstractItemModel *model)
{
    if (model == m_allTasks) {
        return;
    }
    if (m_allTasks) {
        disconnect(m_allTasks, nullptr, this, nullptr);
    }
    m_allTasks = model;
    if (model) {
        watchTasks(model);
    }
    schedule(true);
}

void AppMedia::watchTasks(QAbstractItemModel *model)
{
    const auto rematch = [this] {
        schedule(true);
    };
    connect(model, &QAbstractItemModel::rowsInserted, this, rematch);
    connect(model, &QAbstractItemModel::rowsRemoved, this, rematch);
    connect(model, &QAbstractItemModel::modelReset, this, rematch);
    connect(model, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
        const auto &known = tasks::roles();
        const auto matters = [&](int role) {
            return role == known.AppPid || role == known.AppId || role == known.IsWindow || role == known.WinIdList || role == known.LauncherUrlWithoutIcon
                || (m_titlesMatter && role == Qt::DisplayRole);
        };
        if (roles.isEmpty() || std::ranges::any_of(roles, matters)) {
            schedule(true);
        }
    });
}

void AppMedia::setPlayersEnabled(bool enabled)
{
    if (enabled == (m_mpris != nullptr)) {
        return;
    }
    if (enabled) {
        m_mpris = std::make_unique<MprisPlayers>();
        connect(m_mpris.get(), &MprisPlayers::playersChanged, this, [this] {
            m_stateChanged = true;
            schedule(true);
        });
        connect(m_mpris.get(), &MprisPlayers::playerUpdated, this, [this] {
            schedule(false);
        });
    } else {
        m_mpris.reset();
        m_knownApps.clear();
    }
    schedule(true);
}

void AppMedia::setAudioEnabled(bool enabled)
{
    if (enabled == m_audioEnabled) {
        return;
    }
    m_audioEnabled = enabled;
    // The context connects to the audio server by itself, without waiting.
    auto *context = PulseAudioQt::Context::instance();
    if (enabled) {
        connect(context, &PulseAudioQt::Context::sinkInputAdded, this, &AppMedia::watchStream);
        connect(context, &PulseAudioQt::Context::sinkInputRemoved, this, [this](PulseAudioQt::SinkInput *stream) {
            m_streams.remove(stream);
            schedule(true);
        });
        const auto streams = context->sinkInputs();
        for (auto *stream : streams) {
            watchStream(stream);
        }
    } else {
        disconnect(context, nullptr, this, nullptr);
        for (auto *stream : std::as_const(m_streams)) {
            disconnect(stream, nullptr, this, nullptr);
        }
        m_streams.clear();
    }
    schedule(true);
}

void AppMedia::watchStream(PulseAudioQt::SinkInput *stream)
{
    if (m_streams.size() >= maxStreams || m_streams.contains(stream)) {
        return;
    }
    m_streams.insert(stream);
    const auto notify = [this] {
        schedule(false);
    };
    const auto rematch = [this] {
        schedule(true);
    };
    connect(stream, &PulseAudioQt::SinkInput::corkedChanged, this, notify);
    connect(stream, &PulseAudioQt::SinkInput::mutedChanged, this, notify);
    connect(stream, &PulseAudioQt::SinkInput::volumeChanged, this, notify);
    connect(stream, &PulseAudioQt::SinkInput::hasVolumeChanged, this, notify);
    connect(stream, &PulseAudioQt::SinkInput::isVolumeWritableChanged, this, notify);
    connect(stream, &PulseAudioQt::SinkInput::propertiesChanged, this, rematch);
    connect(stream, &PulseAudioQt::SinkInput::clientChanged, this, rematch);
    schedule(true);
}

void AppMedia::schedule(bool rematch)
{
    if (rematch) {
        // Nothing to place and nothing placed: changes of the tasks cost nothing.
        if (m_entries.isEmpty() && m_streams.isEmpty() && !(m_mpris && !m_mpris->players().isEmpty())) {
            return;
        }
        m_rematch = true;
    } else {
        m_stateChanged = true;
    }
    if (!m_updateTimer.isActive()) {
        const qint64 since = m_sinceUpdate.isValid() ? m_sinceUpdate.elapsed() : minUpdateInterval;
        m_updateTimer.start(static_cast<int>(std::clamp<qint64>(minUpdateInterval - since, 0, minUpdateInterval)));
    }
}

void AppMedia::settle()
{
    if (m_rematch) {
        m_updateTimer.stop();
        update();
    }
}

void AppMedia::update()
{
    m_sinceUpdate.start();
    bool different = std::exchange(m_stateChanged, false);
    if (std::exchange(m_rematch, false)) {
        QList<Entry> entries = matchEntries();
        if (entries != m_entries) {
            m_entries = std::move(entries);
            different = true;
        }
    }
    if (different) {
        ++m_revision;
        Q_EMIT changed();
    }
}

QString AppMedia::appOf(const QUrl &launcher)
{
    QString name = launcher.fileName();
    if (!name.endsWith(".desktop"_L1)) {
        return {};
    }
    name.chop(8);
    return name;
}

AppMedia::TaskList AppMedia::readTasks(const QAbstractItemModel *model)
{
    const auto &roles = tasks::roles();
    TaskList list;
    const int rows = model ? model->rowCount() : 0;
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = model->index(row, 0);
        media::WindowItem item;
        item.app = appOf(index.data(roles.LauncherUrlWithoutIcon).toUrl());
        if (item.app.isEmpty()) {
            item.app = index.data(roles.AppId).toString();
        }
        if (!index.data(roles.IsWindow).toBool()) {
            list.launchers.append(item.app); // pinned, or starting
            continue;
        }
        QVariantList windows = index.data(roles.WinIdList).toList();
        const auto addWindow = [&](const QModelIndex &window) {
            if (const int pid = window.data(roles.AppPid).toInt(); pid > 1 && !item.pids.contains(pid)) {
                item.pids.append(pid);
                list.shareProcess |= std::ranges::any_of(list.items, [pid](const media::WindowItem &other) {
                    return other.pids.contains(pid);
                });
            }
            // A group's own list can lag behind its children.
            const QVariantList ids = window.data(roles.WinIdList).toList();
            for (const QVariant &id : ids) {
                if (!windows.contains(id)) {
                    windows.append(id);
                }
            }
            item.titles.append(window.data(Qt::DisplayRole).toString());
        };
        const int children = model->rowCount(index);
        for (int child = 0; child < children; ++child) {
            addWindow(model->index(child, 0, index));
        }
        if (children == 0) {
            addWindow(index);
        }
        list.items.append(item);
        list.windows.append(windows);
    }
    return list;
}

/*
 * Only what the server puts on a client itself counts (docs/kde/media-integration.md).
 * PipeWire names the process of each connection. Behind pipewire-pulse that is
 * pipewire-pulse, which in turn marks the clients that are in a sandbox. One
 * without a mark is not confined; its own word is good enough to find its
 * window, as it could control that application anyway.
 */
std::optional<media::Source> AppMedia::sourceOf(const PulseAudioQt::SinkInput *stream, QSet<QString> &peers)
{
    const auto *context = PulseAudioQt::Context::instance();
    const auto *client = stream->client();
    if (!client || !context->server() || !context->server()->isPipeWire()) {
        return std::nullopt; // PulseAudio marks nobody
    }
    const auto factsOf = [&](QLatin1StringView role, int pid) {
        const QString peer = role + QString::number(client->index());
        peers.insert(peer);
        return m_facts.find(peer, pid);
    };
    const QVariantMap properties = client->properties();
    media::Source source;
    // Chromium names every stream "Playback".
    if (const QString title = stream->properties().value(u"media.name"_s).toString(); title != "Playback"_L1) {
        source.title = title.left(MprisPlayers::maxTextLength);
    }

    const int peer = media::pidOf(properties.value(u"pipewire.sec.pid"_s));
    const auto *facts = peer > 0 ? factsOf("client:"_L1, peer) : nullptr;
    if (!facts) {
        return std::nullopt;
    }
    const bool relayed = facts->sandbox.isEmpty() && (facts->program == "pipewire-pulse"_L1 || facts->program == "pipewire"_L1);
    if (!relayed) {
        source.process = *facts;
        return source;
    }

    if (media::isMarked(properties)) {
        const QString flatpak = properties.value(u"pipewire.access.portal.app_id"_s).toString();
        source.process.sandbox = flatpak.isEmpty() ? snapApp(properties.value(u"pipewire.snap.id"_s).toString()) : flatpak;
        QList<QVariantMap> clients;
        const auto all = context->clients();
        std::ranges::transform(all, std::back_inserter(clients), &PulseAudioQt::Client::properties);
        const bool marksAreGenuine = media::marksAreGenuine(peer, clients);
        return source.process.sandbox.isEmpty() || !marksAreGenuine ? std::nullopt : std::optional(source);
    }
    // A process ID from a container or another machine means another process
    // here, most likely running another program.
    const int claimed = media::pidOf(properties.value(u"application.process.id"_s));
    facts = claimed > 0 ? factsOf("claim:"_L1, claimed) : nullptr;
    if (!facts || !facts->sandbox.isEmpty() || facts->program.isEmpty() || facts->program != properties.value(u"application.process.binary"_s).toString()) {
        return std::nullopt;
    }
    source.process = *facts;
    return source;
}

QList<AppMedia::Entry> AppMedia::matchEntries()
{
    const TaskList shown = readTasks(m_tasks);
    // Windows the dock leaves out can own the media, too: with only the visible
    // half of a browser and its web apps, that half would look like the owner.
    const TaskList all = m_allTasks ? readTasks(m_allTasks) : shown;
    m_titlesMatter = all.shareProcess;

    QList<Entry> entries;
    entries.reserve(shown.windows.size());
    for (const QVariantList &windows : shown.windows) {
        entries.append({.windows = windows});
    }
    // Index of the entry of @p owner, -1 if it has no place in the dock.
    const auto place = [&](const media::Owner &owner) -> qsizetype {
        QString app = owner.app;
        bool elsewhere = false;
        if (owner.item >= 0) {
            const QVariantList &windows = all.windows.at(owner.item);
            const auto it = std::ranges::find_if(shown.windows, [&windows](const QVariantList &candidate) {
                return std::ranges::any_of(candidate, [&windows](const QVariant &window) {
                    return windows.contains(window);
                });
            });
            if (it != shown.windows.cend()) {
                return std::distance(shown.windows.cbegin(), it);
            }
            app = all.items.at(owner.item).app;
            elsewhere = true; // on a desktop the user does not want to see
        }
        if (app.isEmpty()) {
            return -1;
        }
        const bool launcher = std::ranges::any_of(shown.launchers, [&app](const QString &other) {
            return other == app;
        });
        if (elsewhere && !launcher) {
            return -1;
        }
        const auto it = std::ranges::find_if(entries, [&app](const Entry &entry) {
            return entry.windows.isEmpty() && entry.app == app;
        });
        if (it != entries.cend()) {
            return std::distance(entries.begin(), it);
        }
        entries.append({.windows = {}, .app = app, .background = !launcher});
        return entries.size() - 1;
    };

    const media::Lookup lookup{.appNamed = installedApp};
    QHash<process::Process, media::Owner> owners; // of the players' processes
    QSet<QString> peers; // whose processes matter
    if (m_mpris) {
        const auto &players = m_mpris->players();
        m_knownApps.removeIf([this](const std::pair<const quint64 &, QString &> &known) {
            return !m_mpris->find(known.first);
        });

        QStringList connections;
        QSet<int> integrated; // browsers that Plasma Browser Integration reports better
        // @p facts are about the player's process or, for Plasma Browser
        // Integration, about the browser that started it.
        const auto placePlayer = [&](const MprisPlayers::Player &player, const process::Facts &facts, bool browser) {
            // One connection is one player, however many names it owns.
            if (!player.ready || connections.contains(player.owner) || facts.lineage.isEmpty()) {
                return;
            }
            const media::Source source{
                .process = facts,
                .knownApp = m_knownApps.value(player.id),
                .title = player.title,
                .needsWindow = browser,
            };
            const media::Owner owner = media::ownerOf(all.items, source, lookup);
            if (!owner.isValid()) {
                return;
            }
            const int pid = facts.lineage.constFirst().pid;
            const qsizetype index = place(owner);
            owners.insert(facts.lineage.constFirst(), owner);
            const auto holders = std::ranges::count_if(all.items, [pid](const media::WindowItem &item) {
                return item.pids.contains(pid);
            });
            if (holders == 1 && !browser && owner.item >= 0 && all.items.at(owner.item).pids.contains(pid)) {
                m_knownApps.insert(player.id, all.items.at(owner.item).app);
            }
            connections.append(player.owner);
            if (browser) {
                integrated.insert(pid);
            }
            if (index >= 0) {
                entries[index].players.append(player.id);
                entries[index].hadWindow |= m_knownApps.contains(player.id);
            }
        };
        for (const bool browsers : {true, false}) {
            for (const MprisPlayers::Player &player : players) {
                peers.insert(player.owner);
                const auto *known = player.pid > 0 ? m_facts.find(player.owner, player.pid) : nullptr;
                if (!known) {
                    continue;
                }
                process::Facts facts = *known;
                // Its metadata names the browser, which must be a parent.
                const auto parent = std::ranges::find(facts.lineage, player.browserPid, &process::Process::pid);
                const auto browser = parent == facts.lineage.end() ? -1 : std::distance(facts.lineage.begin(), parent);
                if ((browser > 0) != browsers || integrated.contains(player.pid)) {
                    continue;
                }
                facts.lineage.remove(0, std::max<qsizetype>(browser, 0));
                placePlayer(player, facts, browsers);
            }
        }
    }

    if (!m_streams.isEmpty()) {
        // In the order of the server, so that equal matches compare equal.
        const auto streams = PulseAudioQt::Context::instance()->sinkInputs();
        for (auto *stream : streams) {
            if (!m_streams.contains(stream) || !isMediaStream(stream)) {
                continue;
            }
            const auto source = sourceOf(stream, peers);
            const qsizetype index = source ? place(media::ownerOf(all.items, *source, lookup, owners)) : -1;
            if (index >= 0) {
                entries[index].streams.append(stream);
            }
        }
    }
    m_facts.retain(peers);
    entries.removeIf([](const Entry &entry) {
        return entry.players.isEmpty() && entry.streams.isEmpty();
    });
    return entries;
}

const AppMedia::Entry *AppMedia::entry(const QVariantList &windows, const QUrl &launcher) const
{
    if (m_entries.isEmpty()) {
        return nullptr;
    }
    const QString app = windows.isEmpty() ? appOf(launcher) : QString();
    const auto it = std::ranges::find_if(m_entries, [&](const Entry &entry) {
        if (windows.isEmpty()) {
            return entry.windows.isEmpty() && entry.app == app;
        }
        return std::ranges::any_of(entry.windows, [&windows](const QVariant &window) {
            return windows.contains(window);
        });
    });
    return it == m_entries.cend() ? nullptr : &*it;
}

int AppMedia::revision() const
{
    return m_revision;
}

AppMedia::AudioIndicator AppMedia::audioIndicator(const QVariantList &windows, const QUrl &launcher) const
{
    const Entry *media = entry(windows, launcher);
    if (!media || media->streams.isEmpty()) {
        return NoAudio;
    }
    // A muted application keeps its badge while paused, so it can be unmuted.
    if (isMuted(windows, launcher)) {
        return AudioMuted;
    }
    const bool audible = std::ranges::any_of(media->streams, [](const auto &stream) {
        return stream && !stream->isCorked();
    });
    return audible ? AudioPlaying : NoAudio;
}

bool AppMedia::hasMedia(const QVariantList &windows, const QUrl &launcher) const
{
    return !players(windows, launcher).isEmpty() || hasAudio(windows, launcher);
}

QList<quint64> AppMedia::players(const QVariantList &windows, const QUrl &launcher) const
{
    const Entry *media = entry(windows, launcher);
    return media ? media->players : QList<quint64>{};
}

quint64 AppMedia::preferredPlayer(const QList<quint64> &players) const
{
    const auto rank = [this](quint64 id) {
        const auto *player = m_mpris ? m_mpris->find(id) : nullptr;
        return player ? std::pair(static_cast<int>(player->status), player->lastPlayed) : std::pair(-1, quint64{0});
    };
    const auto it = std::ranges::max_element(players, {}, rank);
    return it == players.cend() ? 0 : *it;
}

MprisPlayers *AppMedia::mpris() const
{
    return m_mpris.get();
}

bool AppMedia::hasAudio(const QVariantList &windows, const QUrl &launcher) const
{
    const Entry *media = entry(windows, launcher);
    return media && std::ranges::any_of(media->streams, [](const auto &stream) {
               return stream && stream->hasVolume();
           });
}

bool AppMedia::isVolumeWritable(const QVariantList &windows, const QUrl &launcher) const
{
    const Entry *media = entry(windows, launcher);
    return hasAudio(windows, launcher) && std::ranges::all_of(media->streams, [](const auto &stream) {
               return !stream || !stream->hasVolume() || stream->isVolumeWritable();
           });
}

bool AppMedia::isMuted(const QVariantList &windows, const QUrl &launcher) const
{
    const Entry *media = entry(windows, launcher);
    return media && !media->streams.isEmpty() && std::ranges::all_of(media->streams, [](const auto &stream) {
               return !stream || stream->isMuted();
           });
}

int AppMedia::volume(const QVariantList &windows, const QUrl &launcher) const
{
    qint64 loudest = 0;
    if (const Entry *media = entry(windows, launcher)) {
        for (const auto &stream : media->streams) {
            if (stream) {
                loudest = std::max(loudest, stream->volume());
            }
        }
    }
    return static_cast<int>(std::lround(100.0 * static_cast<double>(loudest) / static_cast<double>(PulseAudioQt::normalVolume())));
}

void AppMedia::toggleMute(const QVariantList &windows, const QUrl &launcher)
{
    settle();
    if (const Entry *media = entry(windows, launcher)) {
        const bool mute = !isMuted(windows, launcher);
        for (const auto &stream : media->streams) {
            if (stream) {
                stream->setMuted(mute);
            }
        }
    }
}

void AppMedia::setVolume(const QVariantList &windows, const QUrl &launcher, int percent)
{
    settle();
    if (const Entry *media = entry(windows, launcher)) {
        const qint64 volume = PulseAudioQt::normalVolume() * std::max(percent, 0) / 100;
        for (const auto &stream : media->streams) {
            if (stream && stream->isVolumeWritable()) {
                // "Louder" for the loudest one must not amplify the others.
                stream->setVolume(std::min(volume, std::max(stream->volume(), qint64{PulseAudioQt::normalVolume()})));
            }
        }
    }
}

QList<AppMedia::Background> AppMedia::background() const
{
    QList<Background> result;
    for (const Entry &entry : m_entries) {
        if (entry.background && !entry.players.isEmpty()) {
            const bool playing = std::ranges::any_of(entry.players, [this](quint64 id) {
                const auto *player = m_mpris ? m_mpris->find(id) : nullptr;
                return player && player->status == MprisPlayers::Status::Playing;
            });
            result.append({.app = entry.app, .playing = playing, .hadWindow = entry.hadWindow});
        }
    }
    return result;
}

QList<quint64> AppMedia::backgroundPlayers(const QString &app) const
{
    const auto it = std::ranges::find_if(m_entries, [&app](const Entry &entry) {
        return entry.background && entry.app == app;
    });
    return it == m_entries.cend() ? QList<quint64>{} : it->players;
}

bool AppMedia::hasItem(const QString &app) const
{
    const auto among = [&app](const TaskList &list) {
        return std::ranges::any_of(list.launchers,
                                   [&app](const QString &launcher) {
                                       return launcher == app;
                                   })
            || std::ranges::any_of(list.items, [&app](const media::WindowItem &item) {
                   return item.app == app;
               });
    };
    return among(readTasks(m_tasks)) || (m_allTasks && among(readTasks(m_allTasks)));
}

} // namespace krema
