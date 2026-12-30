// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Errors of Trash jobs carry file names, which anyone can choose.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "utils/plaintexterrors.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QDBusConnection>
#include <QGuiApplication>
#include <QTest>
#include <QVariantMap>

class NotificationServer : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    QStringList bodies;

public Q_SLOTS:
    QStringList GetCapabilities()
    {
        return {QStringLiteral("body"), QStringLiteral("body-markup")};
    }
    uint Notify(const QString &, uint, const QString &, const QString &, const QString &body, const QStringList &, const QVariantMap &, int)
    {
        bodies.append(body);
        return bodies.size();
    }
};

namespace
{
using krema::test::kTimeoutMs;
class FailingJob : public KJob
{
public:
    void start() override
    {
        setError(UserDefinedError);
        setErrorText(QStringLiteral("/home/me/<a href=\"x\">Report</a> & more"));
        emitResult();
    }
};
/// Shows errors itself, as KIO's delegate does.
class Questions : public KJobUiDelegate
{
public:
    Questions()
        : KJobUiDelegate(AutoHandlingEnabled)
    {
    }
    void showErrorMessage() override
    {
        FAIL_CHECK("shown by the delegate");
    }
};
} // namespace

TEST_CASE("A file name in a warning is no markup", "[notification]")
{
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("notification-server"));
    NotificationServer server;
    REQUIRE(bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &server, QDBusConnection::ExportAllSlots));
    REQUIRE(bus.registerService(QStringLiteral("org.freedesktop.Notifications")));
    FailingJob job;
    job.setAutoDelete(false);
    auto *delegate = new Questions;
    job.setUiDelegate(delegate);
    krema::showErrorInPlainText(&job);
    CHECK_FALSE(delegate->isAutoWarningHandlingEnabled());
    Q_EMIT job.warning(&job, QStringLiteral("Skipped <h1>Text"));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !server.bodies.isEmpty();
        },
        kTimeoutMs));
    CHECK(server.bodies.first().contains(QLatin1String("Skipped &lt;h1&gt;Text")));
}

TEST_CASE("A canceled job shows no error", "[notification]")
{
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("notification-server"));
    NotificationServer server;
    REQUIRE(bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &server, QDBusConnection::ExportAllSlots));
    REQUIRE(bus.registerService(QStringLiteral("org.freedesktop.Notifications")));
    auto *job = new FailingJob;
    krema::showErrorInPlainText(job);
    job->kill(KJob::EmitResult);
    QTest::qWait(300);
    CHECK(server.bodies.isEmpty());
}

TEST_CASE("A file name in an error notification is no markup", "[trash][notification]")
{
    // Of a job that has another delegate for its questions, too.
    const bool keepsDelegate = GENERATE(false, true);
    CAPTURE(keepsDelegate);
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("notification-server"));
    NotificationServer server;
    REQUIRE(bus.registerObject(QStringLiteral("/org/freedesktop/Notifications"), &server, QDBusConnection::ExportAllSlots));
    REQUIRE(bus.registerService(QStringLiteral("org.freedesktop.Notifications")));

    auto *job = new FailingJob;
    auto *delegate = new Questions;
    if (keepsDelegate) {
        job->setUiDelegate(delegate);
        krema::showErrorInPlainText(job);
    } else {
        delete delegate;
        job->setUiDelegate(new krema::PlainTextErrors);
    }
    job->start();

    REQUIRE(QTest::qWaitFor(
        [&] {
            return !server.bodies.isEmpty();
        },
        kTimeoutMs));
    CHECK(server.bodies.size() == 1);
    CHECK(server.bodies.first().contains(QLatin1String("/home/me/&lt;a href=&quot;x&quot;&gt;Report&lt;/a&gt; &amp; more")));
    CHECK_FALSE(server.bodies.first().contains(QLatin1Char('<')));
}

int main(int argc, char **argv)
{
    krema::test::requireIsolatedSession();

    QGuiApplication app(argc, argv);
    return Catch::Session().run(argc, argv);
}

#include "test_plain_text_errors.moc"
