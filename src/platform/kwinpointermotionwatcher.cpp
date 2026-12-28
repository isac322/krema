// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinpointermotionwatcher.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcPointerMotion, "krema.platform.pointermotion", QtInfoMsg)

namespace krema
{

namespace
{
int s_instanceCount = 0;
} // namespace

KWinPointerMotionWatcher::KWinPointerMotionWatcher(QObject *parent)
    : QObject(parent)
    , m_objectPath(QStringLiteral("/com/bhyoo/krema/PointerMotionWatcher/%1").arg(s_instanceCount++))
    , m_script(QStringLiteral("krema-pointer-motion"))
{
    connect(&m_script, &KWinScript::failed, this, [](const QString &reason) {
        qCWarning(lcPointerMotion) << "KWin does not report pointer motion:" << reason;
    });
}

KWinPointerMotionWatcher::~KWinPointerMotionWatcher()
{
    if (m_registered) {
        QDBusConnection::sessionBus().unregisterObject(m_objectPath);
    }
}

void KWinPointerMotionWatcher::arm()
{
    if (m_script.isLoaded()) {
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    if (!m_registered) {
        m_registered = bus.registerObject(m_objectPath, this, QDBusConnection::ExportScriptableSlots);
        if (!m_registered) {
            qCWarning(lcPointerMotion) << "Failed to register" << m_objectPath << bus.lastError().message();
            return;
        }
    }
    // Reports the first cursor motion back to this object and then stays
    // silent until it is unloaded.
    m_script.load(QStringLiteral("org.kde.KWin"),
                  QStringLiteral("function kremaPointerMoved() {\n"
                                 "    workspace.cursorPosChanged.disconnect(kremaPointerMoved);\n"
                                 "    callDBus(\"%1\", \"%2\", \"com.bhyoo.krema.PointerMotionWatcher\", \"notifyPointerMoved\");\n"
                                 "}\n"
                                 "workspace.cursorPosChanged.connect(kremaPointerMoved);\n")
                      .arg(bus.baseService(), m_objectPath));
}

void KWinPointerMotionWatcher::disarm()
{
    m_script.unload();
}

void KWinPointerMotionWatcher::notifyPointerMoved()
{
    if (!m_script.isLoaded()) {
        return; // stale report from a script being unloaded
    }
    qCDebug(lcPointerMotion) << "Pointer moved";
    disarm();
    Q_EMIT pointerMoved();
}

} // namespace krema
