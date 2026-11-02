// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "mediacontroller.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>

Q_LOGGING_CATEGORY(lcMedia, "krema.media")

namespace krema
{

namespace
{
const QString s_mprisPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString s_mprisPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString s_propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString s_mprisInterface = QStringLiteral("org.mpris.MediaPlayer2");
const QString s_playerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");

QString normalizedIdentifier(QString value)
{
    value = QFileInfo(value.trimmed()).fileName().toLower();
    if (value.endsWith(QStringLiteral(".desktop"))) {
        value.chop(8);
    }
    return value;
}

QString lastIdentifierComponent(const QString &value)
{
    return value.section(QLatin1Char('.'), -1);
}

enum class MatchQuality {
    None,
    WeakAlias,
    Exact
};

MatchQuality matchQuality(const QString &left, const QString &right)
{
    const QString normalizedLeft = normalizedIdentifier(left);
    const QString normalizedRight = normalizedIdentifier(right);
    if (normalizedLeft.isEmpty() || normalizedRight.isEmpty()) {
        return MatchQuality::None;
    }
    if (normalizedLeft == normalizedRight) {
        return MatchQuality::Exact;
    }

    const QString leftLeaf = lastIdentifierComponent(normalizedLeft);
    const QString rightLeaf = lastIdentifierComponent(normalizedRight);
    if (leftLeaf == rightLeaf) {
        return MatchQuality::Exact;
    }

    // Snap desktop files commonly have the form "app_app" or "pkg_app"
    const auto hasSnapAlias = [](const QString &longer, const QString &shorter) {
        return longer == (shorter + QLatin1Char('_') + shorter)
            || longer.startsWith(shorter + QLatin1Char('_'))
            || longer.endsWith(QLatin1Char('_') + shorter);
    };
    if (hasSnapAlias(leftLeaf, rightLeaf) || hasSnapAlias(rightLeaf, leftLeaf)) {
        return MatchQuality::Exact;
    }

    // Distro / subvariant suffix like "firefox-esr" vs "firefox" or "player-beta"
    const auto hasDistroSuffix = [](const QString &longer, const QString &shorter) {
        return longer.startsWith(shorter + QLatin1Char('-'));
    };
    if (hasDistroSuffix(leftLeaf, rightLeaf) || hasDistroSuffix(rightLeaf, leftLeaf)) {
        return MatchQuality::WeakAlias;
    }

    return MatchQuality::None;
}


int parentProcessId(int processId)
{
    QFile statFile(QStringLiteral("/proc/%1/stat").arg(processId));
    if (!statFile.open(QIODevice::ReadOnly)) {
        return 0;
    }

    const QByteArray stat = statFile.readAll();
    const qsizetype commandEnd = stat.lastIndexOf(')');
    if (commandEnd < 0 || commandEnd + 2 >= stat.size()) {
        return 0;
    }

    // /proc/<pid>/stat starts with "pid (comm) state ppid ...". comm can
    // contain spaces, so split only after the closing parenthesis.
    const QList<QByteArray> fields = stat.mid(commandEnd + 2).simplified().split(' ');
    bool ok = false;
    const int parentId = fields.value(1).toInt(&ok);
    return ok ? parentId : 0;
}

bool processHasAncestor(int processId, int ancestorProcessId)
{
    int currentProcessId = processId;
    for (int depth = 0; currentProcessId > 1 && depth < 16; ++depth) {
        if (currentProcessId == ancestorProcessId) {
            return true;
        }
        currentProcessId = parentProcessId(currentProcessId);
    }
    return false;
}

QVariant unwrapDbusVariant(const QVariant &value)
{
    if (value.metaType() == QMetaType::fromType<QDBusVariant>()) {
        return value.value<QDBusVariant>().variant();
    }
    return value;
}

QVariantMap demarshalMetadata(const QVariant &value)
{
    const QVariant unwrapped = unwrapDbusVariant(value);
    if (unwrapped.metaType() == QMetaType::fromType<QVariantMap>()) {
        return unwrapped.toMap();
    }
    if (unwrapped.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = unwrapped.value<QDBusArgument>();
        return qdbus_cast<QVariantMap>(arg);
    }
    return {};
}

QStringList stringListValue(const QVariant &value)
{
    const QVariant unwrapped = unwrapDbusVariant(value);
    if (unwrapped.metaType() == QMetaType::fromType<QStringList>()) {
        return unwrapped.toStringList();
    }
    if (unwrapped.canConvert<QString>()) {
        const QString stringValue = unwrapped.toString();
        return stringValue.isEmpty() ? QStringList{} : QStringList{stringValue};
    }
    return {};
}

} // namespace

MediaController::MediaController(QObject *parent)
    : QObject(parent)
    , m_audioSubscription(this)
{
    m_audioReconnectTimer.setSingleShot(true);
    m_audioReconnectTimer.setInterval(2000);
    connect(&m_audioReconnectTimer, &QTimer::timeout, this, [this] {
        if (m_isShuttingDown || m_pactlPath.isEmpty()) {
            return;
        }
        if (m_audioSubscription.state() == QProcess::NotRunning) {
            m_audioSubscription.start(m_pactlPath, {QStringLiteral("subscribe")});
            refreshAudioStreams();
        }
    });

    QDBusConnection sessionBus = QDBusConnection::sessionBus();
    const bool watchingServiceChanges = sessionBus.connect(QStringLiteral("org.freedesktop.DBus"),
                                                           QStringLiteral("/org/freedesktop/DBus"),
                                                           QStringLiteral("org.freedesktop.DBus"),
                                                           QStringLiteral("NameOwnerChanged"),
                                                           this,
                                                           SLOT(onMprisNameOwnerChanged(QString,QString,QString)));
    if (!watchingServiceChanges) {
        qCWarning(lcMedia) << "Unable to watch session D-Bus service changes";
    }

    const auto busInterface = sessionBus.interface();
    if (busInterface) {
        const QDBusReply<QStringList> services = busInterface->registeredServiceNames();
        if (services.isValid()) {
            for (const QString &service : services.value()) {
                if (service.startsWith(s_mprisPrefix)) {
                    watchMprisService(service);
                }
            }
        }
    }

    startAudioMonitor();
}

MediaController::~MediaController()
{
    m_isShuttingDown = true;
    m_audioReconnectTimer.stop();
    m_audioSubscription.disconnect(this);
    if (m_audioSubscription.state() != QProcess::NotRunning) {
        m_audioSubscription.terminate();
        if (!m_audioSubscription.waitForFinished(200)) {
            m_audioSubscription.kill();
            m_audioSubscription.waitForFinished(500);
        }
    }
    if (m_audioQuery) {
        m_audioQuery->disconnect(this);
        if (m_audioQuery->state() != QProcess::NotRunning) {
            m_audioQuery->terminate();
            if (!m_audioQuery->waitForFinished(100)) {
                m_audioQuery->kill();
                m_audioQuery->waitForFinished(300);
            }
        }
        delete m_audioQuery;
        m_audioQuery = nullptr;
    }
}

int MediaController::revision() const
{
    return m_revision;
}

QVariantMap MediaController::playerForApp(const QString &appId, int processId) const
{
    const QString taskId = normalizedIdentifier(appId);
    if (taskId.isEmpty()) {
        return {};
    }

    const Player *bestPlayer = nullptr;
    QString bestService;
    int bestMatchScore = 0;
    int bestPlaybackScore = -1;
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
        const Player &player = it.value();
        const QString desktopEntry = normalizedIdentifier(player.desktopEntry);
        const QString serviceEntry = normalizedIdentifier(it.key().mid(s_mprisPrefix.size()));
        // MPRIS instance names commonly look like "vlc.instance1234". The
        // first component is the application identifier; the final component
        // is only an instance token.
        const QString serviceApplication = serviceEntry.section(QLatin1Char('.'), 0, 0);
        const QString identity = normalizedIdentifier(player.identity);
        const bool processMatches = processId > 1 && player.processId == static_cast<uint>(processId);

        int matchScore = 0;
        if (desktopEntry == taskId) {
            matchScore = 3;
        } else if (matchQuality(desktopEntry, taskId) == MatchQuality::Exact) {
            matchScore = 2;
        } else if (processMatches) {
            matchScore = 2;
        } else if (serviceEntry == taskId || matchQuality(serviceApplication, taskId) == MatchQuality::Exact
                   || matchQuality(serviceEntry, taskId) == MatchQuality::Exact) {
            matchScore = 1;
        } else if (matchQuality(identity, taskId) == MatchQuality::Exact) {
            matchScore = 1;
        }
        if (matchScore == 0) {
            continue;
        }

        const int playbackScore = player.playbackStatus == QLatin1String("Playing") ? 2
            : (player.playbackStatus == QLatin1String("Paused") ? 1 : 0);
        if (matchScore > bestMatchScore || (matchScore == bestMatchScore && playbackScore > bestPlaybackScore)) {
            bestPlayer = &player;
            bestService = it.key();
            bestMatchScore = matchScore;
            bestPlaybackScore = playbackScore;
        }
    }

    if (!bestPlayer) {
        return {};
    }

    // Latte's tooltip exposes a controllable MPRIS player even while it is
    // stopped, so the user can start it from the dock preview.
    const bool available = bestPlayer->canControl;
    return {
        {QStringLiteral("service"), bestPlayer->canControl ? bestService : QString{}},
        {QStringLiteral("identity"), bestPlayer->identity},
        {QStringLiteral("title"), bestPlayer->title},
        {QStringLiteral("artist"), bestPlayer->artist},
        {QStringLiteral("playbackStatus"), bestPlayer->playbackStatus},
        {QStringLiteral("available"), available},
        {QStringLiteral("canControl"), bestPlayer->canControl},
        {QStringLiteral("canPlay"), bestPlayer->canPlay},
        {QStringLiteral("canPause"), bestPlayer->canPause},
        {QStringLiteral("canSeek"), bestPlayer->canSeek},
        {QStringLiteral("canGoPrevious"), bestPlayer->canGoPrevious},
        {QStringLiteral("canGoNext"), bestPlayer->canGoNext},
        {QStringLiteral("length"), bestPlayer->length},
        {QStringLiteral("position"), bestPlayer->position},
    };
}

void MediaController::playPause(const QString &service)
{
    const auto it = m_players.constFind(service);
    if (it != m_players.cend() && it->canControl && (it->canPlay || it->canPause)) {
        callPlayerMethod(service, QStringLiteral("PlayPause"));
    }
}

void MediaController::seekBackward(const QString &service)
{
    seek(service, -10'000'000);
}

void MediaController::seekForward(const QString &service)
{
    seek(service, 10'000'000);
}

void MediaController::previous(const QString &service)
{
    const auto it = m_players.constFind(service);
    if (it != m_players.cend() && it->canControl && it->canGoPrevious) {
        callPlayerMethod(service, QStringLiteral("Previous"));
    }
}

void MediaController::next(const QString &service)
{
    const auto it = m_players.constFind(service);
    if (it != m_players.cend() && it->canControl && it->canGoNext) {
        callPlayerMethod(service, QStringLiteral("Next"));
    }
}

qlonglong MediaController::position(const QString &service)
{
    const auto it = m_players.find(service);
    if (it == m_players.end()) {
        return 0;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(service, s_mprisPath, s_propertiesInterface, QStringLiteral("Get"));
    msg << s_playerInterface << QStringLiteral("Position");
    QDBusReply<QDBusVariant> reply = QDBusConnection::sessionBus().call(msg);
    if (reply.isValid()) {
        it->position = unwrapDbusVariant(reply.value().variant()).toLongLong();
    }
    return it->position;
}

void MediaController::setPosition(const QString &service, qlonglong positionMicroseconds)
{
    const auto it = m_players.find(service);
    if (it == m_players.end()) {
        return;
    }
    if (!it->trackId.isEmpty() && it->trackId != QLatin1String("/org/mpris/MediaPlayer2/TrackList/NoTrack")) {
        QDBusMessage message = QDBusMessage::createMethodCall(service, s_mprisPath, s_playerInterface, QStringLiteral("SetPosition"));
        message << QVariant::fromValue(QDBusObjectPath(it->trackId)) << positionMicroseconds;
        QDBusConnection::sessionBus().asyncCall(message);
    } else {
        qlonglong diff = positionMicroseconds - it->position;
        seek(service, diff);
    }
    it->position = positionMicroseconds;
}

QVariantMap MediaController::audioState(const QString &appId, int processId) const
{
    const QVector<AudioStream> streams = matchingAudioStreams(appId, processId);
    const bool hasAudio = !streams.isEmpty();
    const bool muted = hasAudio && std::all_of(streams.cbegin(), streams.cend(), [](const AudioStream &stream) {
        return stream.muted;
    });
    int avgVolume = 100;
    if (!streams.isEmpty()) {
        int sum = 0;
        for (const AudioStream &s : streams) {
            sum += s.volume;
        }
        avgVolume = sum / streams.size();
    }
    return {
        {QStringLiteral("hasAudio"), hasAudio},
        {QStringLiteral("muted"), muted},
        {QStringLiteral("volume"), avgVolume},
        {QStringLiteral("streamCount"), streams.size()},
    };
}

void MediaController::toggleAudioMute(const QString &appId, int processId)
{
    const QVector<AudioStream> streams = matchingAudioStreams(appId, processId);
    if (streams.isEmpty() || m_pactlPath.isEmpty()) {
        return;
    }

    const bool shouldMute = std::any_of(streams.cbegin(), streams.cend(), [](const AudioStream &stream) {
        return !stream.muted;
    });
    for (const AudioStream &stream : streams) {
        auto *process = new QProcess(this);
        connect(process, &QProcess::finished, this, [this, process](int, QProcess::ExitStatus) {
            process->deleteLater();
            refreshAudioStreams();
        });
        connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                process->deleteLater();
                refreshAudioStreams();
            }
        });
        process->start(m_pactlPath,
                       {QStringLiteral("set-sink-input-mute"),
                        QString::number(stream.index),
                        shouldMute ? QStringLiteral("1") : QStringLiteral("0")});
    }
}

void MediaController::setAppVolume(const QString &appId, int processId, int volumePercent)
{
    const QVector<AudioStream> streams = matchingAudioStreams(appId, processId);
    if (streams.isEmpty() || m_pactlPath.isEmpty()) {
        return;
    }

    const int clampedVolume = qBound(0, volumePercent, 100);
    const QString volumeArg = QString::number(clampedVolume) + QLatin1Char('%');

    for (const AudioStream &stream : streams) {
        auto *process = new QProcess(this);
        connect(process, &QProcess::finished, this, [this, process](int, QProcess::ExitStatus) {
            process->deleteLater();
            refreshAudioStreams();
        });
        connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                process->deleteLater();
                refreshAudioStreams();
            }
        });
        process->start(m_pactlPath,
                       {QStringLiteral("set-sink-input-volume"),
                        QString::number(stream.index),
                        volumeArg});
    }
}

void MediaController::onMprisNameOwnerChanged(const QString &service, const QString &oldOwner, const QString &newOwner)
{
    if (!service.startsWith(s_mprisPrefix) || oldOwner == newOwner) {
        return;
    }

    if (!oldOwner.isEmpty()) {
        onMprisServiceUnregistered(service);
    }
    if (!newOwner.isEmpty()) {
        watchMprisService(service);
    }
}

void MediaController::onMprisServiceUnregistered(const QString &service)
{
    auto it = m_players.find(service);
    if (it == m_players.end()) {
        return;
    }

    if (!it->owner.isEmpty()) {
        m_ownerToService.remove(it->owner);
    }
    QDBusConnection::sessionBus().disconnect(service,
                                             s_mprisPath,
                                             s_propertiesInterface,
                                             QStringLiteral("PropertiesChanged"),
                                             this,
                                             SLOT(onMprisPropertiesChanged(QString,
                                                                            QVariantMap,
                                                                            QStringList,
                                                                            QDBusMessage)));
    m_players.erase(it);
    bumpRevision();
}

void MediaController::onMprisPropertiesChanged(const QString &interfaceName,
                                               const QVariantMap &changed,
                                               const QStringList &invalidated,
                                               const QDBusMessage &message)
{
    if (interfaceName != s_mprisInterface && interfaceName != s_playerInterface) {
        return;
    }

    QString service = message.service();
    if (!m_players.contains(service)) {
        service = m_ownerToService.value(service);
    }
    const auto player = m_players.constFind(service);
    if (player == m_players.cend()) {
        return;
    }

    applyPlayerProperties(service, interfaceName, changed, /*isSignal=*/true, ++m_propertySequence);
    if (!invalidated.isEmpty()) {
        queryPlayerProperties(service, interfaceName, player->generation, ++m_propertySequence);
    }
}

void MediaController::watchMprisService(const QString &service)
{
    if (!service.startsWith(s_mprisPrefix) || m_players.contains(service)) {
        return;
    }

    Player player;
    player.generation = ++m_playerGeneration;
    if (const auto busInterface = QDBusConnection::sessionBus().interface()) {
        const QDBusReply<QString> ownerReply = busInterface->serviceOwner(service);
        if (ownerReply.isValid()) {
            player.owner = ownerReply.value();
            m_ownerToService.insert(player.owner, service);
        }
    }

    const quint64 generation = player.generation;
    m_players.insert(service, player);
    QDBusConnection::sessionBus().connect(service,
                                          s_mprisPath,
                                          s_propertiesInterface,
                                          QStringLiteral("PropertiesChanged"),
                                          this,
                                          SLOT(onMprisPropertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    queryPlayerProperties(service, s_mprisInterface, generation, ++m_propertySequence);
    queryPlayerProperties(service, s_playerInterface, generation, ++m_propertySequence);
    queryPlayerProcessId(service, generation);
    bumpRevision();
}

void MediaController::queryPlayerProcessId(const QString &service, quint64 generation)
{
    const auto player = m_players.constFind(service);
    if (player == m_players.cend() || player->owner.isEmpty()) {
        return;
    }

    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                                          QStringLiteral("/org/freedesktop/DBus"),
                                                          QStringLiteral("org.freedesktop.DBus"),
                                                          QStringLiteral("GetConnectionUnixProcessID"));
    message << player->owner;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, service, generation] {
        watcher->deleteLater();
        const auto player = m_players.find(service);
        if (player == m_players.end() || player->generation != generation) {
            return;
        }

        const QDBusPendingReply<uint> reply = *watcher;
        if (reply.isError()) {
            qCDebug(lcMedia) << "MPRIS owner PID query failed for" << service << reply.error().message();
            return;
        }

        if (player->processId != reply.value()) {
            player->processId = reply.value();
            bumpRevision();
        }
    });
}

void MediaController::queryPlayerProperties(const QString &service, const QString &interfaceName, quint64 generation, quint64 querySeq)
{
    QDBusMessage message = QDBusMessage::createMethodCall(service,
                                                          s_mprisPath,
                                                          s_propertiesInterface,
                                                          QStringLiteral("GetAll"));
    message << interfaceName;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, service, interfaceName, generation, querySeq] {
        watcher->deleteLater();
        const auto player = m_players.constFind(service);
        if (player == m_players.cend() || player->generation != generation) {
            return;
        }

        const QDBusPendingReply<QVariantMap> reply = *watcher;
        if (reply.isError()) {
            qCDebug(lcMedia) << "MPRIS property query failed for" << service << interfaceName
                             << reply.error().message();
            return;
        }
        applyPlayerProperties(service, interfaceName, reply.value(), /*isSignal=*/false, querySeq);
    });
}

void MediaController::applyPlayerProperties(const QString &service,
                                            const QString &interfaceName,
                                            const QVariantMap &properties,
                                            bool isSignal,
                                            quint64 querySeq)
{
    auto it = m_players.find(service);
    if (it == m_players.end()) {
        return;
    }

    bool changed = false;
    auto updateString = [&](QString &target, const QString &propName, const QVariant &value) {
        if (!isSignal && it->propertySignalSeq.value(propName, 0) > querySeq) {
            return;
        }
        if (isSignal) {
            it->propertySignalSeq[propName] = querySeq;
        }
        const QString nextValue = unwrapDbusVariant(value).toString();
        if (target != nextValue) {
            target = nextValue;
            changed = true;
        }
    };
    auto updateBool = [&](bool &target, const QString &propName, const QVariant &value) {
        if (!isSignal && it->propertySignalSeq.value(propName, 0) > querySeq) {
            return;
        }
        if (isSignal) {
            it->propertySignalSeq[propName] = querySeq;
        }
        const bool nextValue = unwrapDbusVariant(value).toBool();
        if (target != nextValue) {
            target = nextValue;
            changed = true;
        }
    };

    if (interfaceName == s_mprisInterface) {
        if (properties.contains(QStringLiteral("DesktopEntry"))) {
            updateString(it->desktopEntry, QStringLiteral("DesktopEntry"), properties.value(QStringLiteral("DesktopEntry")));
        }
        if (properties.contains(QStringLiteral("Identity"))) {
            updateString(it->identity, QStringLiteral("Identity"), properties.value(QStringLiteral("Identity")));
        }
    } else if (interfaceName == s_playerInterface) {
        if (properties.contains(QStringLiteral("PlaybackStatus"))) {
            updateString(it->playbackStatus, QStringLiteral("PlaybackStatus"), properties.value(QStringLiteral("PlaybackStatus")));
        }
        if (properties.contains(QStringLiteral("CanControl"))) {
            updateBool(it->canControl, QStringLiteral("CanControl"), properties.value(QStringLiteral("CanControl")));
        }
        if (properties.contains(QStringLiteral("CanPlay"))) {
            updateBool(it->canPlay, QStringLiteral("CanPlay"), properties.value(QStringLiteral("CanPlay")));
        }
        if (properties.contains(QStringLiteral("CanPause"))) {
            updateBool(it->canPause, QStringLiteral("CanPause"), properties.value(QStringLiteral("CanPause")));
        }
        if (properties.contains(QStringLiteral("CanSeek"))) {
            updateBool(it->canSeek, QStringLiteral("CanSeek"), properties.value(QStringLiteral("CanSeek")));
        }
        if (properties.contains(QStringLiteral("CanGoPrevious"))) {
            updateBool(it->canGoPrevious, QStringLiteral("CanGoPrevious"), properties.value(QStringLiteral("CanGoPrevious")));
        }
        if (properties.contains(QStringLiteral("CanGoNext"))) {
            updateBool(it->canGoNext, QStringLiteral("CanGoNext"), properties.value(QStringLiteral("CanGoNext")));
        }
        if (properties.contains(QStringLiteral("Position"))) {
            const qlonglong nextPos = unwrapDbusVariant(properties.value(QStringLiteral("Position"))).toLongLong();
            if (it->position != nextPos) {
                it->position = nextPos;
                changed = true;
            }
        }
        if (properties.contains(QStringLiteral("Metadata"))) {
            if (isSignal || it->propertySignalSeq.value(QStringLiteral("Metadata"), 0) <= querySeq) {
                if (isSignal) {
                    it->propertySignalSeq[QStringLiteral("Metadata")] = querySeq;
                }
                const QVariantMap metadata = demarshalMetadata(properties.value(QStringLiteral("Metadata")));
                if (!metadata.isEmpty()) {
                    const QString nextTitle = unwrapDbusVariant(metadata.value(QStringLiteral("xesam:title"))).toString();
                    const QString nextArtist = stringListValue(metadata.value(QStringLiteral("xesam:artist")))
                                                   .join(QStringLiteral(", "));
                    const QVariant trackValue = unwrapDbusVariant(metadata.value(QStringLiteral("mpris:trackid")));
                    const QString nextTrackId = trackValue.toString();
                    const qlonglong nextLength = unwrapDbusVariant(metadata.value(QStringLiteral("mpris:length"))).toLongLong();
                    if (it->title != nextTitle || it->artist != nextArtist || it->trackId != nextTrackId || it->length != nextLength) {
                        it->title = nextTitle;
                        it->artist = nextArtist;
                        it->trackId = nextTrackId;
                        it->length = nextLength;
                        changed = true;
                    }
                }
            }
        }
    }

    if (changed) {
        bumpRevision();
    }
}

void MediaController::callPlayerMethod(const QString &service, const QString &method)
{
    QDBusMessage message = QDBusMessage::createMethodCall(service, s_mprisPath, s_playerInterface, method);
    QDBusConnection::sessionBus().asyncCall(message);
}

void MediaController::seek(const QString &service, qlonglong offsetMicroseconds)
{
    const auto it = m_players.constFind(service);
    if (it == m_players.cend() || !it->canControl || !it->canSeek) {
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(service,
                                                          s_mprisPath,
                                                          s_playerInterface,
                                                          QStringLiteral("Seek"));
    message << offsetMicroseconds;
    QDBusConnection::sessionBus().asyncCall(message);
}

void MediaController::startAudioMonitor()
{
    m_pactlPath = QStandardPaths::findExecutable(QStringLiteral("pactl"));
    if (m_pactlPath.isEmpty()) {
        qCDebug(lcMedia) << "pactl is unavailable; per-application mute controls are disabled";
        return;
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    m_audioSubscription.setProcessEnvironment(env);

    connect(&m_audioSubscription,
            &QProcess::readyReadStandardOutput,
            this,
            &MediaController::handleAudioSubscriptionOutput);
    connect(&m_audioSubscription, &QProcess::finished, this, [this] {
        handleAudioSubscriptionOutput();
        if (!m_audioStreams.isEmpty()) {
            m_audioStreams.clear();
            bumpRevision();
        }
        if (!m_isShuttingDown) {
            m_audioReconnectTimer.start();
        }
    });
    connect(&m_audioSubscription, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (!m_isShuttingDown) {
            m_audioReconnectTimer.start();
        }
    });
    m_audioSubscription.start(m_pactlPath, {QStringLiteral("subscribe")});
    refreshAudioStreams();
}

void MediaController::refreshAudioStreams()
{
    if (m_isShuttingDown || m_pactlPath.isEmpty()) {
        return;
    }
    if (m_audioQuery && m_audioQuery->state() != QProcess::NotRunning) {
        m_audioRefreshPending = true;
        return;
    }

    auto *query = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    query->setProcessEnvironment(env);
    m_audioQuery = query;
    connect(query, &QProcess::finished, this, [this, query](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_isShuttingDown) {
            query->deleteLater();
            return;
        }
        const QByteArray output = query->readAllStandardOutput();
        if (exitCode == 0 && exitStatus == QProcess::NormalExit) {
            parseAudioStreams(output);
        }

        if (m_audioQuery == query) {
            m_audioQuery = nullptr;
        }
        query->deleteLater();

        if (m_audioRefreshPending && !m_isShuttingDown) {
            m_audioRefreshPending = false;
            refreshAudioStreams();
        }
    });
    connect(query, &QProcess::errorOccurred, this, [this, query](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) {
            return;
        }
        if (m_audioQuery == query) {
            m_audioQuery = nullptr;
        }
        query->deleteLater();
    });
    query->start(m_pactlPath, {QStringLiteral("--format=json"), QStringLiteral("list"), QStringLiteral("sink-inputs")});
}

void MediaController::parseAudioStreams(const QByteArray &json)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        qCDebug(lcMedia) << "Unable to read pactl sink-input response:" << parseError.errorString();
        return;
    }

    QVector<AudioStream> streams;
    const QJsonArray inputs = document.array();
    streams.reserve(inputs.size());
    for (const QJsonValue &value : inputs) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject object = value.toObject();
        const QJsonObject properties = object.value(QStringLiteral("properties")).toObject();
        AudioStream stream;
        stream.index = object.value(QStringLiteral("index")).toInt(-1);
        stream.processId = properties.value(QStringLiteral("application.process.id")).toString().toInt();
        if (stream.processId <= 0) {
            stream.processId = properties.value(QStringLiteral("application.process.id")).toInt();
        }
        stream.applicationId = properties.value(QStringLiteral("application.id")).toString();
        stream.processBinary = QFileInfo(properties.value(QStringLiteral("application.process.binary")).toString())
                                   .fileName();
        stream.applicationName = properties.value(QStringLiteral("application.name")).toString();
        stream.muted = object.value(QStringLiteral("mute")).toBool();
        stream.corked = object.value(QStringLiteral("corked")).toBool();

        int streamVolume = 100;
        const QJsonObject volumeObj = object.value(QStringLiteral("volume")).toObject();
        if (!volumeObj.isEmpty()) {
            int sum = 0;
            int count = 0;
            for (auto it = volumeObj.constBegin(); it != volumeObj.constEnd(); ++it) {
                if (it.value().isObject()) {
                    QString pctStr = it.value().toObject().value(QStringLiteral("value_percent")).toString();
                    if (pctStr.endsWith(QLatin1Char('%'))) {
                        pctStr.chop(1);
                    }
                    bool ok = false;
                    int pct = pctStr.toInt(&ok);
                    if (ok) {
                        sum += pct;
                        count++;
                    }
                }
            }
            if (count > 0) {
                streamVolume = qBound(0, sum / count, 150);
            }
        }
        stream.volume = streamVolume;

        if (stream.index >= 0) {
            streams.append(std::move(stream));
        }
    }

    std::sort(streams.begin(), streams.end(), [](const AudioStream &left, const AudioStream &right) {
        return left.index < right.index;
    });

    if (!sameAudioStreams(m_audioStreams, streams)) {
        m_audioStreams = std::move(streams);
        bumpRevision();
    }
}

void MediaController::handleAudioSubscriptionOutput()
{
    m_audioSubscriptionBuffer.append(m_audioSubscription.readAllStandardOutput());
    qsizetype lineEnd = -1;
    while ((lineEnd = m_audioSubscriptionBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_audioSubscriptionBuffer.left(lineEnd).trimmed();
        m_audioSubscriptionBuffer.remove(0, lineEnd + 1);
        if (line.contains("sink-input")) {
            refreshAudioStreams();
        }
    }
}

QVector<MediaController::AudioStream> MediaController::matchingAudioStreams(const QString &appId, int processId) const
{
    QVector<AudioStream> matches;
    const QString taskId = normalizedIdentifier(appId);
    if (taskId.isEmpty()) {
        return matches;
    }

    for (const AudioStream &stream : m_audioStreams) {
        const MatchQuality idQuality = std::max(matchQuality(taskId, stream.applicationId),
                                                matchQuality(taskId, stream.processBinary));
        const MatchQuality nameQuality = matchQuality(taskId, stream.applicationName);

        // Match stream subprocesses to their owning task, as Latte does. The
        // bounded ancestry walk avoids relying on a browser's changing child PID.
        const bool processMatches = processId > 1
            && (processId == stream.processId || processHasAncestor(stream.processId, processId));
        // TaskManager's AppPid can be KWin's PID on some Wayland setups. Use a
        // non-exact display-name match only when that PID confirms the task.
        const bool processConfirms = processId > 1 && processId == stream.processId;

        // Attribution:
        // 1. Process matching directly attributes the stream to the owning task.
        // 2. Exact identifier matches (e.g. VLC vs vlc, spotify vs spotify).
        // 3. Weak aliases (e.g. hyphen suffix "player-beta" vs "player", or PWAs
        //    "brave-xxx-Default" vs "brave") MUST be corroborated by process
        //    membership to prevent cross-attribution between distinct applications.
        // 4. Application name matches are corroborated when process confirms.
        bool attributable = false;
        if (processMatches) {
            attributable = true;
        } else if (idQuality == MatchQuality::Exact) {
            attributable = true;
        } else if (idQuality == MatchQuality::WeakAlias) {
            attributable = (processId > 1 && processMatches);
        } else if (nameQuality != MatchQuality::None && (processId <= 1 || processConfirms)) {
            attributable = (nameQuality == MatchQuality::Exact) || (processId > 1 && processConfirms);
        }

        if (attributable && (!stream.corked || stream.muted)) {
            matches.append(stream);
        }
    }
    return matches;
}

bool MediaController::sameAudioStreams(const QVector<AudioStream> &left, const QVector<AudioStream> &right)
{
    if (left.size() != right.size()) {
        return false;
    }
    for (qsizetype i = 0; i < left.size(); ++i) {
        const AudioStream &a = left.at(i);
        const AudioStream &b = right.at(i);
        if (a.index != b.index || a.processId != b.processId || a.applicationId != b.applicationId
            || a.processBinary != b.processBinary || a.applicationName != b.applicationName
            || a.volume != b.volume || a.muted != b.muted || a.corked != b.corked) {
            return false;
        }
    }
    return true;
}

void MediaController::bumpRevision()
{
    ++m_revision;
    Q_EMIT revisionChanged();
}

} // namespace krema
