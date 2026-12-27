// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinshowdesktopwatcher.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QLoggingCategory>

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
    ask(ownerCall, &KWinShowDesktopWatcher::readOwner);
}

KWinShowDesktopWatcher::~KWinShowDesktopWatcher() = default;

bool KWinShowDesktopWatcher::isShowingDesktop() const
{
    return m_showingDesktop;
}

void KWinShowDesktopWatcher::ask(const QDBusMessage &question, void (KWinShowDesktopWatcher::*answered)(const QDBusMessage &answer))
{
    m_question = std::make_unique<QDBusPendingCallWatcher>(QDBusConnection::sessionBus().asyncCall(question, s_answerTimeout.count()));
    connect(m_question.get(), &QDBusPendingCallWatcher::finished, this, [this, question, answered](QDBusPendingCallWatcher *finished) {
        const QDBusMessage answer = finished->reply();
        m_question.release()->deleteLater();
        // Out of time, which has no sender. KWin sends only changes on its own:
        // without its answer the state could stay wrong until the next one.
        if (answer.errorName() == QDBusError::errorString(QDBusError::NoReply) && answer.service().isEmpty()) {
            ask(question, answered);
            return;
        }
        (this->*answered)(answer);
    });
}

void KWinShowDesktopWatcher::readOwner(const QDBusMessage &answer)
{
    // An error: KWin is not running. The service watcher tells when it is.
    if (answer.type() == QDBusMessage::ReplyMessage) {
        setOwner(answer.arguments().value(0).toString());
    }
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
    m_question.reset();
    setShowingDesktop(false);
    if (m_owner.isEmpty()) {
        return;
    }
    bus.connect(m_owner, kKWinPath, kKWinInterface, kChangedSignal, this, slot);
    auto get = QDBusMessage::createMethodCall(m_owner, kKWinPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get << kKWinInterface << QStringLiteral("showingDesktop");
    ask(get, &KWinShowDesktopWatcher::readState);
}

void KWinShowDesktopWatcher::readState(const QDBusMessage &answer)
{
    const QVariant state = answer.arguments().value(0).value<QDBusVariant>().variant();
    if (answer.type() != QDBusMessage::ReplyMessage || state.typeId() != QMetaType::Bool) {
        qCWarning(lcShowDesktop) << "Cannot read KWin's Show Desktop state:" << answer;
        return;
    }
    setShowingDesktop(state.toBool());
}

void KWinShowDesktopWatcher::onShowingDesktopChanged(bool showing, const QDBusMessage &message)
{
    // Signals of the previous KWin may still be queued.
    if (message.service() != m_owner) {
        return;
    }
    m_question.reset(); // its answer may be older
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
