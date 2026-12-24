// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Who may report panels and the pointer to Krema.
//
// The watcher's object is reachable by every process on the session bus. This
// test plays KWin and an unrelated process on their own bus connections.
// tests/kwin/test_panel_margin.cpp covers the script in a real KWin.
//
// Must run under dbus-run-session: it takes the name org.kde.KWin.

#include "platform/kwinpanelwatcher.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusReply>
#include <QSignalSpy>
#include <QTest>

// Named, not anonymous: the fake KWin objects go through moc.
namespace panelwatcher
{

constexpr int kTimeoutMs = 10000;
const QString kKWinService = QStringLiteral("org.kde.KWin");

/// A process of its own as far as the bus can tell.
class Peer
{
public:
    explicit Peer(const QString &name)
        : m_name(name)
        , m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, name))
    {
        REQUIRE(m_bus.isConnected());
    }
    ~Peer()
    {
        QDBusConnection::disconnectFromBus(m_name);
    }
    Peer(const Peer &) = delete;
    Peer &operator=(const Peer &) = delete;

    QDBusConnection &bus()
    {
        return m_bus;
    }

    /// Calls the watcher and waits until it has answered.
    QDBusError call(const QString &method, const QVariantList &arguments)
    {
        auto message = QDBusMessage::createMethodCall(QDBusConnection::sessionBus().baseService(),
                                                      QStringLiteral("/com/bhyoo/krema/PanelWatcher"),
                                                      QStringLiteral("com.bhyoo.krema.PanelWatcher"),
                                                      method);
        message.setArguments(arguments);
        const auto pending = m_bus.asyncCall(message);
        REQUIRE(QTest::qWaitFor(
            [&] {
                return pending.isFinished();
            },
            kTimeoutMs));
        return pending.error();
    }

    QDBusError moveCursor(int x, int y)
    {
        return call(QStringLiteral("notifyCursorMoved"), {x, y});
    }

    QDBusError reportPanels(const QString &json, int x = 5, int y = 5)
    {
        return call(QStringLiteral("updatePanels"), {json, x, y});
    }

private:
    QString m_name;
    QDBusConnection m_bus;
};

class FakeScript : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Script")
public:
    bool running = false;
public Q_SLOTS:
    Q_SCRIPTABLE void run()
    {
        running = true;
    }
};

class FakeScripting : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Scripting")
public Q_SLOTS:
    Q_SCRIPTABLE int loadScript(const QString & /*file*/, const QString & /*plugin*/)
    {
        return 0;
    }
};

/// Owns org.kde.KWin until destroyed; the bus then reports the name as free.
class FakeKWin : public Peer
{
public:
    explicit FakeKWin(const QString &name)
        : Peer(name)
    {
        REQUIRE(bus().registerObject(QStringLiteral("/Scripting"), &m_scripting, QDBusConnection::ExportScriptableSlots));
        REQUIRE(bus().registerObject(QStringLiteral("/Scripting/Script0"), &m_script, QDBusConnection::ExportScriptableSlots));
        REQUIRE(bus().registerService(kKWinService));
    }

    bool waitForScript()
    {
        return QTest::qWaitFor(
            [&] {
                return m_script.running;
            },
            kTimeoutMs);
    }

private:
    FakeScripting m_scripting;
    FakeScript m_script;
};

QString report(const QString &geometry, const QString &anchor = QStringLiteral("null"), const QString &panels = QStringLiteral("[]"))
{
    return QStringLiteral(R"({"A":{"geometry":%1,"anchor":%2,"panels":%3}})").arg(geometry, anchor, panels);
}

} // namespace panelwatcher

using namespace panelwatcher;

TEST_CASE("Only the KWin that runs the script can report the pointer and panels", "[panel-watcher]")
{
    auto kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-1"));
    Peer other(QStringLiteral("other"));
    const auto watcher = krema::KWinPanelWatcher::acquire();
    QSignalSpy panelsChanged(watcher.get(), &krema::KWinPanelWatcher::panelsChanged);
    QSignalSpy cursorMoved(watcher.get(), &krema::KWinPanelWatcher::cursorMoved);

    // Not before KWin has accepted the script either.
    CHECK(other.moveCursor(1, 1).type() == QDBusError::AccessDenied);
    REQUIRE(kwin->waitForScript());

    const QString good = report(QStringLiteral("[0,0,800,600]"));
    const QString forged = report(QStringLiteral("[0,0,100,100]"));
    REQUIRE_FALSE(kwin->reportPanels(good, 10, 20).isValid());
    REQUIRE_FALSE(kwin->moveCursor(30, 40).isValid());
    REQUIRE(watcher->output(QStringLiteral("A")).geometry == QRect(0, 0, 800, 600));
    REQUIRE(watcher->cursorPos() == QPoint(30, 40));

    const auto refused = [&](Peer &peer) {
        panelsChanged.clear();
        cursorMoved.clear();
        const auto cursor = watcher->cursorPos();
        const QRect geometry = watcher->output(QStringLiteral("A")).geometry;
        CHECK(peer.moveCursor(1, 1).type() == QDBusError::AccessDenied);
        CHECK(peer.reportPanels(forged, 1, 1).type() == QDBusError::AccessDenied);
        CHECK(watcher->cursorPos() == cursor);
        CHECK(watcher->output(QStringLiteral("A")).geometry == geometry);
        CHECK(panelsChanged.isEmpty());
        CHECK(cursorMoved.isEmpty());
    };
    refused(other);

    // KWin restarts: nobody may report in between, then only the new one.
    kwin.reset();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !watcher->cursorPos();
        },
        kTimeoutMs));
    refused(other);
    kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-2"));
    REQUIRE(kwin->waitForScript());
    CHECK(watcher->isAvailable());
    refused(other);
    CHECK_FALSE(kwin->reportPanels(report(QStringLiteral("[0,0,640,480]")), 50, 60).isValid());
    CHECK(watcher->output(QStringLiteral("A")).geometry == QRect(0, 0, 640, 480));
    CHECK(watcher->cursorPos() == QPoint(50, 60));

    // KWin that lost the name is a foreign process, without a gap in ownership.
    auto next = std::make_unique<Peer>(QStringLiteral("kwin-3"));
    FakeScripting scripting;
    FakeScript script;
    REQUIRE(next->bus().registerObject(QStringLiteral("/Scripting"), &scripting, QDBusConnection::ExportScriptableSlots));
    REQUIRE(next->bus().registerObject(QStringLiteral("/Scripting/Script0"), &script, QDBusConnection::ExportScriptableSlots));
    REQUIRE(next->bus().interface()->registerService(kKWinService, QDBusConnectionInterface::QueueService).value() == QDBusConnectionInterface::ServiceQueued);
    REQUIRE(kwin->bus().unregisterService(kKWinService));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return script.running;
        },
        kTimeoutMs));
    refused(*kwin);
    CHECK_FALSE(next->moveCursor(70, 80).isValid());
    CHECK(watcher->cursorPos() == QPoint(70, 80));
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);
    return Catch::Session().run(argc, argv);
}

#include "test_panel_watcher.moc"
