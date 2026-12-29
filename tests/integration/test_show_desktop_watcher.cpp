// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Krema's idea of Show Desktop across KWin restarts and late answers.
//
// Runs on the private bus that main() in test_panel_watcher.cpp starts and
// plays KWin there. tests/appium/test_07_visibility.py covers a real KWin.

#include "../waitlimit.h"

#include "platform/kwinshowdesktopwatcher.h"

#include <catch2/catch_test_macros.hpp>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <chrono>
#include <memory>
#include <optional>

namespace krema
{
class KWinShowDesktopWatcherTestAccess
{
public:
    static void setAnswerTimeout(std::chrono::milliseconds timeout)
    {
        KWinShowDesktopWatcher::s_answerTimeout = timeout;
    }
    static std::chrono::milliseconds answerTimeout()
    {
        return KWinShowDesktopWatcher::s_answerTimeout;
    }
};
}

// Named, not anonymous: Barrier goes through moc.
namespace showdesktopwatcher
{

using krema::test::kTimeoutMs;
const QString kKWinService = QStringLiteral("org.kde.KWin");

class Barrier : public QObject
{
    Q_OBJECT
public:
    bool passed = false;
public Q_SLOTS:
    void pass()
    {
        passed = true;
    }
};

/// The bus has handled everything sent on @p bus before, and this process has
/// received everything the bus sent to it until then.
void roundTrip(QDBusConnection bus)
{
    const auto question = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                                         QStringLiteral("/org/freedesktop/DBus"),
                                                         QStringLiteral("org.freedesktop.DBus"),
                                                         QStringLiteral("GetId"));
    REQUIRE(bus.call(question, QDBus::Block, kTimeoutMs).type() == QDBusMessage::ReplyMessage);
}

/// A KWin on a bus connection of its own that answers only when told to.
class FakeKWin : public QDBusVirtualObject
{
public:
    explicit FakeKWin(const QString &name)
        : m_name(name)
        , m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, name))
    {
        REQUIRE(m_bus.isConnected());
        REQUIRE(m_bus.registerVirtualObject(QStringLiteral("/KWin"), this));
    }
    ~FakeKWin() override
    {
        QDBusConnection::disconnectFromBus(m_name);
    }

    /// Own the KWin name, or wait in line for it.
    void takeName()
    {
        const auto reply = m_bus.interface()->registerService(kKWinService, QDBusConnectionInterface::QueueService);
        REQUIRE(reply.isValid());
        REQUIRE(reply.value() != QDBusConnectionInterface::ServiceNotRegistered);
    }
    void dropName()
    {
        REQUIRE(m_bus.unregisterService(kKWinService));
    }

    bool waitForQuery()
    {
        return QTest::qWaitFor(
            [this] {
                return m_query.has_value();
            },
            kTimeoutMs);
    }
    /// @p state is a bool, unless this KWin is broken.
    void answer(const QVariant &state)
    {
        REQUIRE(m_query);
        REQUIRE(m_bus.send(m_query->createReply(QVariant::fromValue(QDBusVariant(state)))));
        m_query.reset();
    }
    void announce(bool showing)
    {
        auto signal = QDBusMessage::createSignal(QStringLiteral("/KWin"), kKWinService, QStringLiteral("showingDesktopChanged"));
        signal << showing;
        REQUIRE(m_bus.send(signal));
    }

    /// Wait until the test process has received everything sent before, without
    /// handling any of it: neither call runs the event loop.
    void deliver()
    {
        roundTrip(m_bus);
        roundTrip(QDBusConnection::sessionBus());
    }

    /// Wait until the test process has handled everything sent before: the bus
    /// keeps the order of messages from one connection.
    void settle()
    {
        Barrier barrier;
        const QString path = QStringLiteral("/barrier");
        const QString interface = QStringLiteral("com.bhyoo.krema.test.Barrier");
        const QString name = QStringLiteral("passed");
        REQUIRE(QDBusConnection::sessionBus().connect(m_bus.baseService(), path, interface, name, &barrier, SLOT(pass())));
        roundTrip(QDBusConnection::sessionBus()); // the bus knows the subscription
        REQUIRE(m_bus.send(QDBusMessage::createSignal(path, interface, name)));
        REQUIRE(QTest::qWaitFor(
            [&barrier] {
                return barrier.passed;
            },
            kTimeoutMs));
    }

    [[nodiscard]] int queries() const
    {
        return m_queries;
    }

    QString introspect(const QString & /*path*/) const override
    {
        return {};
    }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection & /*connection*/) override
    {
        if (message.member() != QLatin1String("Get") || message.arguments() != QVariantList{kKWinService, QStringLiteral("showingDesktop")}) {
            return false;
        }
        m_query = message;
        ++m_queries;
        return true;
    }

private:
    QString m_name;
    QDBusConnection m_bus;
    std::optional<QDBusMessage> m_query;
    int m_queries = 0;
};

bool becomes(const krema::KWinShowDesktopWatcher &watcher, bool showing)
{
    return QTest::qWaitFor(
        [&] {
            return watcher.isShowingDesktop() == showing;
        },
        kTimeoutMs);
}

} // namespace showdesktopwatcher

using namespace showdesktopwatcher;

TEST_CASE("Docks share one Show Desktop state and do not wait for KWin's answer", "[show-desktop-watcher]")
{
    FakeKWin kwin(QStringLiteral("show-desktop-1"));
    kwin.takeName();

    const auto watcher = krema::KWinShowDesktopWatcher::acquire();
    CHECK(krema::KWinShowDesktopWatcher::acquire() == watcher);
    CHECK_FALSE(watcher->isShowingDesktop());
    REQUIRE(kwin.waitForQuery());
    CHECK_FALSE(watcher->isShowingDesktop());

    QSignalSpy changed(watcher.get(), &krema::KWinShowDesktopWatcher::showingDesktopChanged);
    kwin.answer(true);
    REQUIRE(becomes(*watcher, true));
    kwin.announce(false);
    REQUIRE(becomes(*watcher, false));
    CHECK(changed.count() == 2);
}

TEST_CASE("A change that KWin announces outdates the pending query", "[show-desktop-watcher]")
{
    FakeKWin kwin(QStringLiteral("show-desktop-2"));
    kwin.takeName();
    const auto watcher = krema::KWinShowDesktopWatcher::acquire();
    REQUIRE(kwin.waitForQuery());

    kwin.announce(true);
    REQUIRE(becomes(*watcher, true));
    kwin.answer(false);
    kwin.settle();
    CHECK(watcher->isShowingDesktop());
}

TEST_CASE("Show Desktop ends with its KWin and is read again from the next one", "[show-desktop-watcher]")
{
    FakeKWin first(QStringLiteral("show-desktop-3"));
    first.takeName();
    const auto watcher = krema::KWinShowDesktopWatcher::acquire();
    REQUIRE(first.waitForQuery());
    first.answer(true);
    REQUIRE(becomes(*watcher, true));

    first.dropName();
    REQUIRE(becomes(*watcher, false));

    FakeKWin second(QStringLiteral("show-desktop-4"));
    second.takeName();
    REQUIRE(second.waitForQuery());
    second.answer(true);
    REQUIRE(becomes(*watcher, true));

    // Handed over without a gap: the state of the old KWin does not stay.
    FakeKWin third(QStringLiteral("show-desktop-5"));
    third.takeName();
    second.dropName();
    REQUIRE(becomes(*watcher, false));
    REQUIRE(third.waitForQuery());
}

TEST_CASE("A KWin that lost its name cannot change the Show Desktop state", "[show-desktop-watcher]")
{
    FakeKWin first(QStringLiteral("show-desktop-6"));
    first.takeName();
    const auto watcher = krema::KWinShowDesktopWatcher::acquire();
    REQUIRE(first.waitForQuery());

    FakeKWin second(QStringLiteral("show-desktop-7"));
    second.takeName();
    first.dropName();
    // Received together with the owner change, while still subscribed.
    first.announce(true);
    first.deliver();
    REQUIRE(second.waitForQuery());

    first.answer(true);
    first.announce(true);
    first.settle();
    CHECK_FALSE(watcher->isShowingDesktop());

    // The new one is still being asked.
    second.answer(true);
    CHECK(becomes(*watcher, true));
}

TEST_CASE("A KWin that does not answer in time is asked again", "[show-desktop-watcher]")
{
    using Access = krema::KWinShowDesktopWatcherTestAccess;
    const auto restore = qScopeGuard([timeout = Access::answerTimeout()] {
        Access::setAnswerTimeout(timeout);
    });
    Access::setAnswerTimeout(std::chrono::milliseconds(300));

    FakeKWin kwin(QStringLiteral("show-desktop-8"));
    kwin.takeName();
    const auto watcher = krema::KWinShowDesktopWatcher::acquire();
    REQUIRE(kwin.waitForQuery());

    // Long enough for the next question to be answered in time.
    Access::setAnswerTimeout(std::chrono::milliseconds(kTimeoutMs));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return kwin.queries() == 2;
        },
        kTimeoutMs));
    kwin.answer(true);
    CHECK(becomes(*watcher, true));
    CHECK(kwin.queries() == 2);
}

TEST_CASE("Only a real yes or no from KWin counts", "[show-desktop-watcher]")
{
    FakeKWin kwin(QStringLiteral("show-desktop-9"));
    kwin.takeName();
    const auto watcher = krema::KWinShowDesktopWatcher::acquire();
    REQUIRE(kwin.waitForQuery());
    kwin.answer(QStringLiteral("yes"));
    kwin.settle();
    CHECK_FALSE(watcher->isShowingDesktop());

    // It is still followed.
    kwin.announce(true);
    CHECK(becomes(*watcher, true));
}

#include "test_show_desktop_watcher.moc"
