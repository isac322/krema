// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinshowdesktopwatcher.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QLoggingCategory>

#include <limits>
#include <utility>

Q_LOGGING_CATEGORY(lcShowDesktop, "krema.platform.showdesktop", QtInfoMsg)

namespace krema
{

namespace
{
const QString kKWinService = QStringLiteral("org.kde.KWin");
const QString kKWinPath = QStringLiteral("/KWin");
const QString kKWinInterface = QStringLiteral("org.kde.KWin");
const QString kChangedSignal = QStringLiteral("showingDesktopChanged");
// Nothing waits for the replies, and a late one is still right.
constexpr int kNoTimeout = std::numeric_limits<int>::max();

std::weak_ptr<KWinShowDesktopWatcher> s_shared;
} // namespace

std::shared_ptr<KWinShowDesktopWatcher> KWinShowDesktopWatcher::acquire()
{
    if (auto existing = s_shared.lock()) {
        return existing;
    }
    std::shared_ptr<KWinShowDesktopWatcher> created(new KWinShowDesktopWatcher());
    s_shared = created;
    return created;
}

KWinShowDesktopWatcher::KWinShowDesktopWatcher()
    : m_kwinWatcher(std::make_unique<QDBusServiceWatcher>(kKWinService, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange))
{
    connect(m_kwinWatcher.get(),
            &QDBusServiceWatcher::serviceOwnerChanged,
            this,
            [this](const QString & /*service*/, const QString & /*oldOwner*/, const QString &newOwner) {
                setOwner(newOwner);
            });

    auto ownerCall = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                                    QStringLiteral("/org/freedesktop/DBus"),
                                                    QStringLiteral("org.freedesktop.DBus"),
                                                    QStringLiteral("GetNameOwner"));
    ownerCall << kKWinService;
    const quint64 query = ++m_query;
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ownerCall, kNoTimeout), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, query](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        // An owner change reported meanwhile is newer than this answer.
        if (query == m_query && reply.isValid()) {
            setOwner(reply.value());
        }
    });
}

KWinShowDesktopWatcher::~KWinShowDesktopWatcher() = default;

bool KWinShowDesktopWatcher::isShowingDesktop() const
{
    return m_showingDesktop;
}

void KWinShowDesktopWatcher::setOwner(const QString &owner)
{
    // Subscribing to the unique name keeps Qt from looking up the owner of
    // the well-known one with a blocking call.
    auto bus = QDBusConnection::sessionBus();
    const char *slot = SLOT(onShowingDesktopChanged(bool, QDBusMessage));
    if (!m_owner.isEmpty()) {
        bus.disconnect(m_owner, kKWinPath, kKWinInterface, kChangedSignal, this, slot);
    }
    m_owner = owner;
    ++m_query;
    setShowingDesktop(false);
    if (!m_owner.isEmpty()) {
        bus.connect(m_owner, kKWinPath, kKWinInterface, kChangedSignal, this, slot);
        queryState();
    }
}

void KWinShowDesktopWatcher::queryState()
{
    auto get = QDBusMessage::createMethodCall(m_owner, kKWinPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << kKWinInterface << QStringLiteral("showingDesktop");
    const quint64 query = ++m_query;
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(get, kNoTimeout), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, query](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (query != m_query) {
            return; // another KWin, or a change it reported, came first
        }
        const QDBusPendingReply<QDBusVariant> reply = *w;
        if (reply.isError()) {
            qCWarning(lcShowDesktop) << "Cannot read KWin's Show Desktop state:" << reply.error().message();
            return;
        }
        setShowingDesktop(reply.value().variant().toBool());
    });
}

void KWinShowDesktopWatcher::onShowingDesktopChanged(bool showing, const QDBusMessage &message)
{
    // Signals of the previous KWin may still be queued.
    if (message.service() != m_owner) {
        return;
    }
    ++m_query;
    setShowingDesktop(showing);
}

void KWinShowDesktopWatcher::setShowingDesktop(bool showing)
{
    if (std::exchange(m_showingDesktop, showing) == showing) {
        return;
    }
    qCDebug(lcShowDesktop) << "showingDesktop:" << showing;
    Q_EMIT showingDesktopChanged();
}

} // namespace krema
