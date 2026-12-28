// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinscript.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QTemporaryFile>

#include <algorithm>
#include <limits>
#include <utility>

Q_LOGGING_CATEGORY(lcKWinScript, "krema.platform.kwinscript", QtInfoMsg)

namespace krema
{

namespace
{
QDBusMessage scriptingCall(const QString &kwin, const QString &method)
{
    return QDBusMessage::createMethodCall(kwin, QStringLiteral("/Scripting"), QStringLiteral("org.kde.kwin.Scripting"), method);
}

int s_instanceCount = 0;
} // namespace

KWinScript::KWinScript(const QString &name, QObject *parent)
    : QObject(parent)
    , m_name(name)
    , m_objectPath(QStringLiteral("/com/bhyoo/krema/KWinScript/%1").arg(s_instanceCount++))
{
}

KWinScript::~KWinScript()
{
    unload();
    if (m_registered) {
        QDBusConnection::sessionBus().unregisterObject(m_objectPath);
    }
}

bool KWinScript::isLoaded() const
{
    return !m_copies.empty();
}

bool KWinScript::isPending(const QString &pluginName) const
{
    return !m_started && !m_copies.empty() && m_copies.back().pluginName == pluginName;
}

void KWinScript::load(const QString &kwin, const QString &source)
{
    unload();
    if (!m_registered) {
        auto bus = QDBusConnection::sessionBus();
        m_registered = bus.registerObject(m_objectPath, this, QDBusConnection::ExportScriptableSlots);
        if (!m_registered) {
            Q_EMIT failed(QStringLiteral("cannot register %1: %2").arg(m_objectPath, bus.lastError().message()));
            return;
        }
    }
    m_kwin = kwin;
    m_source = source;
    loadCopy();
}

void KWinScript::loadCopy()
{
    // KWin reads the script from a file. The plugin is named after it, so the
    // name is always new: KWin unloads scripts with deleteLater(), and the
    // previous name can still be taken.
    auto file = std::make_unique<QTemporaryFile>(QDir::tempPath() + QLatin1Char('/') + m_name + QStringLiteral("-XXXXXX.js"));
    if (!file->open()) {
        fail(QStringLiteral("cannot create %1: %2").arg(file->fileTemplate(), file->errorString()));
        return;
    }
    const QString pluginName = QFileInfo(file->fileName()).completeBaseName();
    const QString start = QStringLiteral(
                              "var pluginName = \"%1\";\n"
                              "callDBus(\"%2\", \"%3\", \"com.bhyoo.krema.KWinScript\", \"notifyStarted\", pluginName);\n")
                              .arg(pluginName, QDBusConnection::sessionBus().baseService(), m_objectPath);
    file->write(start.toUtf8());
    file->write(m_source.toUtf8());
    if (!file->flush()) {
        fail(QStringLiteral("cannot write %1: %2").arg(file->fileName(), file->errorString()));
        return;
    }

    auto load = scriptingCall(m_kwin, QStringLiteral("loadScript"));
    load << file->fileName() << pluginName;
    m_copies.push_back({pluginName, std::move(file)});
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(load), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, pluginName](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!isPending(pluginName)) {
            return;
        }
        const QDBusPendingReply<int> reply = *w;
        if (reply.isError() || reply.value() < 0) {
            fail(reply.isError() ? reply.error().message() : QStringLiteral("script refused"));
            return;
        }
        runCopy(reply.value());
    });
}

void KWinScript::runCopy(int number)
{
    if (m_copies.size() == 1) {
        m_otherScripts = number;
    }
    const auto run =
        QDBusMessage::createMethodCall(m_kwin, QStringLiteral("/Scripting/Script%1").arg(number), QStringLiteral("org.kde.kwin.Script"), QStringLiteral("run"));
    // No timeout: a KWin that is busy still starts the script.
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(run, std::numeric_limits<int>::max()), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, number, pluginName = m_copies.back().pluginName](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!isPending(pluginName)) {
            return;
        }
        // Each of the other scripts has one number, so with one copy more than
        // that, a copy has a number of its own.
        if (m_copies.size() <= m_otherScripts) {
            qCDebug(lcKWinScript) << pluginName << "got the number of another script:" << number;
            loadCopy();
        } else if (w->isError()) {
            fail(w->error().message());
        }
        // Else KWin is starting it already: a KWin that has just started runs
        // all loaded scripts, and then answers run() at once.
    });
}

void KWinScript::notifyStarted(const QString &pluginName)
{
    const auto started = std::ranges::find(m_copies, pluginName, &Copy::pluginName);
    if (m_started || started == m_copies.end()) {
        return;
    }
    qCDebug(lcKWinScript) << pluginName << "started";
    m_started = true;
    std::iter_swap(started, m_copies.begin());
    for (; m_copies.size() > 1; m_copies.pop_back()) {
        unloadCopy(m_copies.back(), QDBus::NoBlock);
    }
}

void KWinScript::unload(QDBus::CallMode mode)
{
    for (; !m_copies.empty(); m_copies.pop_back()) {
        unloadCopy(m_copies.back(), mode);
    }
    m_started = false;
}

void KWinScript::unloadCopy(const Copy &copy, QDBus::CallMode mode)
{
    auto message = scriptingCall(m_kwin, QStringLiteral("unloadScript"));
    message << copy.pluginName;
    QDBusConnection::sessionBus().call(message, mode, 1000);
}

void KWinScript::fail(const QString &reason)
{
    unload();
    Q_EMIT failed(reason);
}

} // namespace krema
