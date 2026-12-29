// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Who may report panels and the pointer to Krema, and what a report may hold.
//
// The watcher's object is reachable by every process on the session bus. This
// test plays KWin and an unrelated process on their own bus connections.
// tests/kwin/test_panel_margin.cpp covers the script in a real KWin.
//
// main() starts a session bus of its own, whatever bus the caller is on.

#include "../waitlimit.h"

#include "platform/kwinpanelwatcher.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <climits>
#include <memory>
#include <optional>

#include <signal.h>
#include <sys/prctl.h>
#include <unistd.h>

// Named, not anonymous: the fake KWin objects go through moc.
namespace panelwatcher
{

using krema::test::kTimeoutMs;
const QString kKWinService = QStringLiteral("org.kde.KWin");
pid_t s_daemonPid = 0; // the bus daemon main() started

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
        return finished(method, arguments).error();
    }

    /// What the watcher answered; the error text when it refused.
    QVariantList reply(const QString &method, const QVariantList &arguments)
    {
        return finished(method, arguments).reply().arguments();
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
    QDBusPendingCall finished(const QString &method, const QVariantList &arguments)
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
        return pending;
    }

    QString m_name;
    QDBusConnection m_bus;
};

class FakeScripting : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Scripting")
public:
    bool hold = false; // answer loadScript only with answerHeld()
    std::optional<QDBusMessage> held;
    int others = 0; // scripts that were loaded before
    int loads = 0;
    QStringList files;
    QStringList plugins;
    QStringList unloaded;
    void answerHeld(QDBusConnection &bus)
    {
        REQUIRE(bus.send(held->createReply(0)));
    }
    /// Does what the script does first.
    void start(QDBusConnection bus, int script)
    {
        QFile file(files.at(script));
        CHECK(file.open(QIODevice::ReadOnly));
        static const QRegularExpression report(QStringLiteral(R"re(^var pluginName = "(.+)";\ncallDBus\("(.+)", "(.+)", "(.+)", "(.+)", pluginName\);\n)re"));
        const auto call = report.match(QString::fromUtf8(file.readAll()));
        CHECK(call.captured(1) == plugins.at(script));
        auto started = QDBusMessage::createMethodCall(call.captured(2), call.captured(3), call.captured(4), call.captured(5));
        started << call.captured(1);
        CHECK(bus.send(started));
    }
public Q_SLOTS:
    Q_SCRIPTABLE int loadScript(const QString &file, const QString &plugin)
    {
        files << file;
        plugins << plugin;
        if (hold) {
            setDelayedReply(true);
            held = message();
        }
        return others + loads++;
    }
    Q_SCRIPTABLE bool unloadScript(const QString &plugin)
    {
        unloaded << plugin;
        return true;
    }
};

/// What KWin exports as a script; run() starts one of Krema's, if any.
class FakeScript : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Script")
public:
    explicit FakeScript(FakeScripting *scripting, int script = 0)
        : m_scripting(scripting)
        , m_script(script)
    {
    }
    bool running = false;
public Q_SLOTS:
    Q_SCRIPTABLE void run()
    {
        running = true;
        if (m_scripting) {
            m_scripting->start(connection(), m_script);
        }
    }

private:
    FakeScripting *m_scripting;
    int m_script;
};

/// Owns org.kde.KWin until destroyed; the bus then reports the name as free.
class FakeKWin : public Peer
{
public:
    explicit FakeKWin(const QString &name, bool holdLoad = false)
        : Peer(name)
    {
        m_scripting.hold = holdLoad;
        REQUIRE(bus().registerObject(QStringLiteral("/Scripting"), &m_scripting, QDBusConnection::ExportScriptableSlots));
        REQUIRE(bus().registerObject(QStringLiteral("/Scripting/Script0"), &m_script, QDBusConnection::ExportScriptableSlots));
        REQUIRE(bus().registerService(kKWinService));
    }

    FakeScripting &scripting()
    {
        return m_scripting;
    }

    bool scriptRunning() const
    {
        return m_script.running;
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
    FakeScript m_script{&m_scripting};
};

QString report(const QString &geometry,
               const QString &anchor = QStringLiteral("null"),
               const QString &panels = QStringLiteral("[]"),
               const QString &dock = QStringLiteral("null"))
{
    return QStringLiteral(R"({"A":{"geometry":%1,"free":%1,"anchor":%2,"dock":%4,"panels":%3}})").arg(geometry, anchor, panels, dock);
}

} // namespace panelwatcher

using namespace panelwatcher;

TEST_CASE("Only the KWin that runs the script can report the pointer and panels", "[panel-watcher]")
{
    auto kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-1"));
    Peer other(QStringLiteral("other"));
    const auto watcher = krema::KWinPanelWatcher::acquire();
    // Replaces the script that is still loading.
    FakeScript tracking(&kwin->scripting(), 1);
    REQUIRE(kwin->bus().registerObject(QStringLiteral("/Scripting/Script1"), &tracking, QDBusConnection::ExportScriptableSlots));
    const auto cursorTracking = watcher->trackCursor();
    QSignalSpy panelsChanged(watcher.get(), &krema::KWinPanelWatcher::panelsChanged);
    QSignalSpy cursorMoved(watcher.get(), &krema::KWinPanelWatcher::cursorMoved);

    // Not before KWin has accepted the script either.
    CHECK(other.moveCursor(1, 1).type() == QDBusError::AccessDenied);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return tracking.running;
        },
        kTimeoutMs));
    CHECK_FALSE(kwin->scriptRunning());
    CHECK(kwin->scripting().unloaded == kwin->scripting().plugins.first(1));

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
    refused(other);
    CHECK_FALSE(kwin->reportPanels(report(QStringLiteral("[0,0,640,480]")), 50, 60).isValid());
    CHECK(watcher->output(QStringLiteral("A")).geometry == QRect(0, 0, 640, 480));
    CHECK(watcher->cursorPos() == QPoint(50, 60));

    // KWin that lost the name is a foreign process, without a gap in ownership.
    auto next = std::make_unique<Peer>(QStringLiteral("kwin-3"));
    FakeScripting scripting;
    FakeScript script(&scripting);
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

TEST_CASE("Docks fall back while KWin is gone and until its new script reports", "[panel-watcher]")
{
    const auto watcher = krema::KWinPanelWatcher::acquire();
    const auto cursorTracking = watcher->trackCursor();
    auto kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-5"));
    REQUIRE(kwin->waitForScript());
    const QString good = report(QStringLiteral("[0,0,800,600]"));
    REQUIRE_FALSE(kwin->reportPanels(good, 10, 599).isValid());
    REQUIRE(watcher->isAvailable());

    // What a dock sees when it is told.
    QList<bool> told;
    QObject::connect(watcher.get(), &krema::KWinPanelWatcher::availableChanged, watcher.get(), [&] {
        told << watcher->isAvailable();
        const bool known = !watcher->output(QStringLiteral("A")).geometry.isEmpty() && watcher->cursorPos();
        CHECK(known == watcher->isAvailable());
    });
    const auto disconnect = qScopeGuard([&] {
        watcher->disconnect(watcher.get());
    });
    const auto waitForTold = [&](const QList<bool> &expected) {
        return QTest::qWaitFor(
            [&] {
                return told == expected;
            },
            kTimeoutMs);
    };
    kwin.reset();
    REQUIRE(waitForTold({false}));

    // Loses the name while loading, and answers only then.
    kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-6"), true);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return kwin->scripting().held.has_value();
        },
        kTimeoutMs));
    REQUIRE(kwin->bus().unregisterService(kKWinService));
    QTest::qWait(100);
    kwin->scripting().answerHeld(kwin->bus());
    QTest::qWait(200);
    CHECK_FALSE(kwin->scriptRunning());
    CHECK(told == QList<bool>{false});

    // Loading is not enough: only a report tells where the panels are.
    kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-7"));
    REQUIRE(kwin->waitForScript());
    CHECK(told == QList<bool>{false});
    REQUIRE_FALSE(kwin->reportPanels(good, 10, 20).isValid());
    REQUIRE(waitForTold({false, true}));
}

TEST_CASE("The script follows the pointer only for those that hold a token", "[panel-watcher]")
{
    const auto follows = [](FakeKWin &kwin) {
        QFile file(kwin.scripting().files.last());
        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll().contains("var trackCursor = true;");
    };
    const auto watcher = krema::KWinPanelWatcher::acquire();
    auto token = watcher->trackCursor();
    auto kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-11"));
    REQUIRE(kwin->waitForScript());
    CHECK(follows(*kwin));

    // Docks that are rebuilt: no reload.
    token.reset();
    token = watcher->trackCursor();
    QTest::qWait(100);
    CHECK(kwin->scripting().loads == 1);

    // KWin restarts after the last one left.
    kwin.reset();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !watcher->isAvailable();
        },
        kTimeoutMs));
    token.reset();
    kwin = std::make_unique<FakeKWin>(QStringLiteral("kwin-12"));
    REQUIRE(kwin->waitForScript());
    CHECK_FALSE(follows(*kwin));
}

TEST_CASE("Outdated owner notifications do not load the script again", "[panel-watcher]")
{
    // The same position as after changes queued during construction: KWin is
    // bound, and the notifications still to come describe the past.
    FakeKWin kwin(QStringLiteral("kwin-8"));
    QDBusServiceWatcher names(kKWinService, QDBusConnection::sessionBus());
    QSignalSpy changes(&names, &QDBusServiceWatcher::serviceOwnerChanged);
    auto watcher = krema::KWinPanelWatcher::acquire();
    REQUIRE(kwin.bus().unregisterService(kKWinService));
    REQUIRE(kwin.bus().registerService(kKWinService));

    REQUIRE(QTest::qWaitFor(
        [&] {
            return changes.count() == 2;
        },
        kTimeoutMs));
    QCoreApplication::processEvents(); // the watcher has its notifications too
    // Answered after everything the watcher asked the bus because of them, and
    // then after every loadScript that followed.
    const auto fence = [](const QString &service) {
        const auto pending = QDBusConnection::sessionBus().asyncCall(
            QDBusMessage::createMethodCall(service, QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.Peer"), QStringLiteral("Ping")));
        REQUIRE(QTest::qWaitFor(
            [&] {
                return pending.isFinished();
            },
            kTimeoutMs));
        QCoreApplication::processEvents();
    };
    fence(QStringLiteral("org.freedesktop.DBus"));
    fence(kwin.bus().baseService());
    REQUIRE(kwin.waitForScript());
    CHECK(kwin.scripting().loads == 1);
    CHECK_FALSE(kwin.reportPanels(report(QStringLiteral("[0,0,800,600]"))).isValid());
    CHECK(watcher->isAvailable());
}

TEST_CASE("A KWin that lost its name is refused before the new owner is known", "[panel-watcher]")
{
    const auto watcher = krema::KWinPanelWatcher::acquire();
    const auto cursorTracking = watcher->trackCursor();
    FakeKWin kwin(QStringLiteral("kwin-10"));
    REQUIRE(kwin.waitForScript());
    REQUIRE_FALSE(kwin.moveCursor(10, 20).isValid());
    QSignalSpy cursorMoved(watcher.get(), &krema::KWinPanelWatcher::cursorMoved);

    // No event loop runs here, so the notification and the report are both
    // waiting, in this order, before the watcher can ask for the owner.
    REQUIRE(kwin.bus().unregisterService(kKWinService));
    auto message = QDBusMessage::createMethodCall(QDBusConnection::sessionBus().baseService(),
                                                  QStringLiteral("/com/bhyoo/krema/PanelWatcher"),
                                                  QStringLiteral("com.bhyoo.krema.PanelWatcher"),
                                                  QStringLiteral("notifyCursorMoved"));
    message << 30 << 40;
    const auto late = kwin.bus().asyncCall(message);
    REQUIRE(kwin.bus().interface()->isServiceRegistered(QStringLiteral("org.freedesktop.DBus")).isValid());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return late.isFinished();
        },
        kTimeoutMs));
    CHECK(late.error().type() == QDBusError::AccessDenied);
    CHECK(cursorMoved.isEmpty());
}

TEST_CASE("A script that KWin starts by itself is kept", "[panel-watcher]")
{
    // A KWin that has just started runs all loaded scripts, and answers run()
    // before ours has started. That looks like a number that was taken.
    Peer kwin(QStringLiteral("kwin-11"));
    FakeScripting scripting;
    FakeScript numbered(nullptr);
    FakeScript last(nullptr);
    scripting.others = GENERATE(0, 1);
    const int copies = scripting.others + 1;
    INFO(scripting.others << " other scripts");
    REQUIRE(kwin.bus().registerObject(QStringLiteral("/Scripting"), &scripting, QDBusConnection::ExportScriptableSlots));
    if (scripting.others > 0) {
        REQUIRE(kwin.bus().registerObject(QStringLiteral("/Scripting/Script1"), &numbered, QDBusConnection::ExportScriptableSlots));
    }
    REQUIRE(kwin.bus().registerObject(QStringLiteral("/Scripting/Script%1").arg(2 * scripting.others), &last, QDBusConnection::ExportScriptableSlots));
    REQUIRE(kwin.bus().registerService(kKWinService));

    const auto watcher = krema::KWinPanelWatcher::acquire();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return last.running;
        },
        kTimeoutMs));
    // Long enough for another try, which must not come.
    QTest::qWait(200);
    CHECK(scripting.loads == copies);
    CHECK(scripting.unloaded.isEmpty());
    CHECK(watcher->isAvailable());

    for (int script = 0; script < copies; ++script) {
        scripting.start(kwin.bus(), script);
    }
    CHECK(QTest::qWaitFor(
        [&] {
            return scripting.unloaded == scripting.plugins.mid(1);
        },
        kTimeoutMs));
    CHECK_FALSE(kwin.reportPanels(report(QStringLiteral("[0,0,800,600]"))).isValid());
    CHECK(watcher->isAvailable());
}

TEST_CASE("A stalled bus neither blocks Krema nor loses KWin", "[panel-watcher]")
{
    FakeKWin kwin(QStringLiteral("kwin-9"));
    REQUIRE(::kill(s_daemonPid, SIGSTOP) == 0);
    std::shared_ptr<krema::KWinPanelWatcher> watcher;
    QElapsedTimer elapsed;
    {
        const auto resume = qScopeGuard([&] {
            ::kill(s_daemonPid, SIGCONT);
        });
        elapsed.start();
        watcher = krema::KWinPanelWatcher::acquire();
    }
    // Far above the bound and far below Qt's default of 25 s.
    CHECK(elapsed.elapsed() < 5000);
    CHECK_FALSE(watcher->isAvailable());

    REQUIRE(kwin.waitForScript());
    CHECK(kwin.scripting().loads == 1);
    REQUIRE_FALSE(kwin.reportPanels(report(QStringLiteral("[0,0,800,600]"))).isValid());
    CHECK(watcher->isAvailable());
}

TEST_CASE("A malformed or out of range report changes nothing", "[panel-watcher]")
{
    // Krema first, then KWin. Also lets KWin go first at the end: unloading
    // waits for an answer that this thread could not give.
    const auto watcher = krema::KWinPanelWatcher::acquire();
    const auto cursorTracking = watcher->trackCursor();
    FakeKWin kwin(QStringLiteral("kwin-4"));
    REQUIRE(kwin.waitForScript());

    // Real layouts: an output left of the origin, no probe yet, a hidden panel off screen.
    const QString good = report(QStringLiteral("[-1920,0,1920,1080]"),
                                QStringLiteral("[-960,1035,2,1]"),
                                QStringLiteral("[[-1920,1036,1920,44],[0,1080,0,0]]"),
                                QStringLiteral("[-1920,836,1920,200]"));
    REQUIRE_FALSE(kwin.reportPanels(good, -3, 4).isValid());
    const auto accepted = watcher->output(QStringLiteral("A"));
    REQUIRE(accepted.geometry == QRect(-1920, 0, 1920, 1080));
    REQUIRE(accepted.anchor == QRect(-960, 1035, 2, 1));
    REQUIRE(accepted.panels == QList<QRect>{QRect(-1920, 1036, 1920, 44), QRect(0, 1080, 0, 0)});
    REQUIRE(accepted.dock == QRect(-1920, 836, 1920, 200));

    QSignalSpy panelsChanged(watcher.get(), &krema::KWinPanelWatcher::panelsChanged);
    QSignalSpy cursorMoved(watcher.get(), &krema::KWinPanelWatcher::cursorMoved);
    const QString screen = QStringLiteral("[0,0,800,600]");
    const QString none = QStringLiteral("null");
    QStringList bad{
        QString(),
        QStringLiteral("[]"),
        QStringLiteral("{\"A\":"),
        QStringLiteral("{\"A\":null}"),
        QStringLiteral("{\"A\":{\"geometry\":[0,0,800,600]}}"),
        // One bad output spoils the report, whatever the order.
        QStringLiteral(
            R"({"A":{"geometry":[0,0,8,8],"free":[0,0,8,8],"anchor":null,"dock":null,"panels":[]},"B":{"geometry":[0,0,1e9,8],"free":[0,0,8,8],"anchor":null,"dock":null,"panels":[]}})"),
        report(screen, none, QStringLiteral("{}")),
        report(screen, none, QStringLiteral("[null]")),
    };
    for (const char *rect : {
             "null",
             "7",
             "[0,0,800]",
             "[0,0,800,600,1]",
             "[\"0\",0,800,600]",
             "[null,0,800,600]",
             "[0,0,-1,600]",
             "[0,0,800,-600]",
             "[0,0,-0.25,600]",
             "[0,0,800,-0.25]",
             "[2147483647,0,800,600]",
             "[0,-2147483648,800,600]",
             "[0,0,2147483647,2147483647]",
             "[1e300,0,800,600]",
             "[0,0,1e999,600]",
         }) {
        const QString r = QString::fromLatin1(rect);
        bad << report(r) << report(screen, none, QStringLiteral("[%1]").arg(r));
        if (r != none) {
            bad << report(screen, r) << report(screen, none, QStringLiteral("[]"), r);
        }
    }
    const auto unchanged = [&] {
        const auto now = watcher->output(QStringLiteral("A"));
        return now.geometry == accepted.geometry && now.anchor == accepted.anchor && now.panels == accepted.panels && now.dock == accepted.dock
            && watcher->cursorPos() == QPoint(-3, 4) && panelsChanged.isEmpty() && cursorMoved.isEmpty();
    };
    for (const QString &json : std::as_const(bad)) {
        INFO(json.toStdString());
        kwin.reportPanels(json);
        REQUIRE(unchanged());
    }
    for (const QPoint pos : {QPoint(INT_MAX, 0), QPoint(0, INT_MIN)}) {
        kwin.reportPanels(report(screen), pos.x(), pos.y());
        kwin.moveCursor(pos.x(), pos.y());
        REQUIRE(unchanged());
    }
}

TEST_CASE("Only KWin gets the rectangle to watch, and only as the answer to its latest report", "[panel-watcher]")
{
    const auto watcher = krema::KWinPanelWatcher::acquire();
    const auto cursorTracking = watcher->trackCursor();
    FakeKWin kwin(QStringLiteral("kwin-5"));
    Peer other(QStringLiteral("other-5"));
    REQUIRE(kwin.waitForScript());
    REQUIRE_FALSE(kwin.reportPanels(report(QStringLiteral("[0,0,800,600]"))).isValid());

    // Without a dock that waits for the pointer.
    CHECK(kwin.reply(QStringLiteral("notifyCursorMoved"), {1, 1}) == QVariantList{QString()});

    QObject dock;
    int asked = 0;
    QObject::connect(watcher.get(), &krema::KWinPanelWatcher::cursorMoved, &dock, [&] {
        ++asked;
        if (watcher->cursorPos()->x() < 400) {
            watcher->reportLeaving(QRect(100, 550, 300, 50));
            watcher->reportLeaving(QRect(200, 540, 400, 60));
        }
    });
    CHECK(kwin.reply(QStringLiteral("notifyCursorMoved"), {300, 590}) == QVariantList{QStringLiteral("[200,550,200,50]")});
    CHECK(asked == 1);

    // Refused and dropped reports neither ask the docks nor hand out the rectangle.
    CHECK(other.moveCursor(300, 590).type() == QDBusError::AccessDenied);
    CHECK(other.reply(QStringLiteral("notifyCursorMoved"), {300, 590}).value(0).toString() != QLatin1String("[200,550,200,50]"));
    CHECK(kwin.reply(QStringLiteral("notifyCursorMoved"), {INT_MAX, 0}) == QVariantList{QString()});
    CHECK(asked == 1);

    // The rectangle of an earlier report is gone.
    CHECK(kwin.reply(QStringLiteral("notifyCursorMoved"), {500, 300}) == QVariantList{QString()});
    CHECK(asked == 2);
}

int main(int argc, char *argv[])
{
    QCoreApplication application(argc, argv);

    // Never the bus this was started on: the tests pose as KWin and stop the
    // daemon. The kernel kills the child, stopped or not, if this process dies.
    QProcess daemon;
    const pid_t self = ::getpid();
    daemon.setChildProcessModifier([self] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != self) {
            ::_exit(1);
        }
    });
    daemon.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    daemon.start(QStringLiteral("dbus-daemon"), {QStringLiteral("--session"), QStringLiteral("--nofork"), QStringLiteral("--print-address")});
    const auto stop = qScopeGuard([&] {
        daemon.kill();
        daemon.waitForFinished();
    });
    if (!daemon.waitForReadyRead(kTimeoutMs)) {
        qCritical("Cannot start a private dbus-daemon");
        return 1;
    }
    qputenv("DBUS_SESSION_BUS_ADDRESS", daemon.readLine().trimmed());
    auto *bus = QDBusConnection::sessionBus().interface();
    if (!bus || bus->servicePid(QStringLiteral("org.freedesktop.DBus")).value() != daemon.processId()) {
        qCritical("Not connected to the private dbus-daemon");
        return 1;
    }
    s_daemonPid = daemon.processId();
    return Catch::Session().run(argc, argv);
}

#include "test_panel_watcher.moc"
