// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <catch2/catch_test_macros.hpp>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryFile>

#include <unistd.h>

namespace krema::test
{

/// Calls @p method of KWin's effects interface for one effect. False when the
/// method returns nothing.
inline bool kwinEffect(const QString &method, const QString &effect)
{
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Effects"), QStringLiteral("org.kde.kwin.Effects"), method);
    message << effect;
    const QDBusMessage reply = QDBusConnection::sessionBus().call(message);
    INFO(reply.errorMessage().toStdString());
    REQUIRE(reply.type() == QDBusMessage::ReplyMessage);
    return !reply.arguments().isEmpty() && reply.arguments().constFirst().toBool();
}

inline QString waylandLog;

/// Runs @p tests, which create the application, with libwayland's log of this
/// client in a file. libwayland logs to stderr, and decides so when it connects.
template<typename Tests>
int runWithWaylandLog(Tests tests)
{
    QTemporaryFile log;
    if (!log.open()) {
        return 1;
    }
    waylandLog = log.fileName();
    const int terminal = dup(STDERR_FILENO);
    dup2(log.handle(), STDERR_FILENO);
    qputenv("WAYLAND_DEBUG", "client");
    const int result = tests();
    dup2(terminal, STDERR_FILENO);
    close(terminal);
    return result;
}

/// How often this client asked for blur in a region. KWin does not tell whether
/// it blurs a window.
inline qsizetype blurRequests()
{
    QFile log(waylandLog);
    REQUIRE(log.open(QIODevice::ReadOnly));
    // Plasma 6.7 and newer, or the protocol before that.
    static const QRegularExpression request(
        QStringLiteral("-> (ext_background_effect_surface_v1[#@]\\d+\\.set_blur_region|org_kde_kwin_blur[#@]\\d+\\.set_region)\\(wl_region"));
    return QString::fromUtf8(log.readAll()).count(request);
}

} // namespace krema::test
