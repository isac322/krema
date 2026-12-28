// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinversion.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QLoggingCategory>
#include <QRegularExpression>

Q_LOGGING_CATEGORY(lcKWinVersion, "krema.platform.kwinversion", QtInfoMsg)

using namespace Qt::StringLiterals;

namespace krema
{

KWinVersion *KWinVersion::instance()
{
    static auto *version = new KWinVersion(qApp);
    return version;
}

KWinVersion::KWinVersion(QObject *parent)
    : QObject(parent)
{
    auto *watcher = new QDBusServiceWatcher(u"org.kde.KWin"_s,
                                            QDBusConnection::sessionBus(),
                                            QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,
                                            this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &KWinVersion::ask);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        m_version = {};
        Q_EMIT lost();
    });
    ask();
}

QVersionNumber KWinVersion::version() const
{
    return m_version;
}

bool KWinVersion::isPending() const
{
    return m_pending;
}

QVersionNumber KWinVersion::parse(const QString &supportInformation)
{
    // KWin does not translate this line.
    static const QRegularExpression line(u"^KWin version: (\\d+(?:\\.\\d+)+)"_s, QRegularExpression::MultilineOption);
    return QVersionNumber::fromString(line.match(supportInformation).capturedView(1));
}

void KWinVersion::ask()
{
    m_pending = true;
    // KWin has no smaller answer that holds its version.
    auto call = QDBusMessage::createMethodCall(u"org.kde.KWin"_s, u"/KWin"_s, u"org.kde.KWin"_s, u"supportInformation"_s);
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *finished) {
        finished->deleteLater();
        m_pending = false;
        const QDBusPendingReply<QString> reply = *finished;
        if (reply.isError()) {
            qCInfo(lcKWinVersion) << "KWin does not tell its version:" << reply.error().message();
        } else {
            m_version = parse(reply.value());
        }
        Q_EMIT answered();
    });
}

} // namespace krema
