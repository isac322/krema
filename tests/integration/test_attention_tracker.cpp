// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Which chat counts reveal the dock. They are read asynchronously from the
// apps, so counts from before krema (or the app) started arrive late, and one
// slow app must not hide what another one reports.

#include "../notification/fixtures/dbuspeers.h"
#include "models/attentiontracker.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "shell/attentionreveal.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <functional>

namespace
{

constexpr int kTimeoutMs = 5000;
const QString kSlack = QStringLiteral("slack");
const QString kFerdium = QStringLiteral("ferdium");

bool waitFor(const std::function<bool()> &condition)
{
    return QTest::qWaitFor(condition, kTimeoutMs);
}

QVariant mentions(int count)
{
    return QVariant::fromValue(krema::test::ToolTipData{kSlack, {}, QStringLiteral("You have %1 notifications").arg(count), QString()});
}

/// The objects Application wires up, with one pinned app and the dock held
/// until attention is cleared.
class Session
{
public:
    explicit Session(const QString &app)
    {
        const QString path = m_dir.filePath(app + QStringLiteral(".desktop"));
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write("[Desktop Entry]\nType=Application\nName=App\nExec=true\nIcon=" + app.toUtf8() + "\n");
        file.close();
        m_model.setPinnedLaunchers({QUrl::fromLocalFile(path).toString()});

        reveal.setHold(krema::AttentionReveal::Hold::UntilCleared);
        QObject::connect(&reveal, &krema::AttentionReveal::revealingChanged, &reveal, [this] {
            everRevealed = everRevealed || reveal.isRevealing();
        });
        QObject::connect(&m_tracker, &krema::AttentionTracker::updated, &reveal, [this](const QList<krema::TaskAttention> &tasks) {
            hasTask = !tasks.isEmpty();
            reveal.update(tasks);
        });
        m_tracker.setEnabled(true);
    }

    ~Session()
    {
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/NotificationWatcher"));
    }

    bool waitForReveal()
    {
        return waitFor([this] {
            return reveal.isRevealing();
        });
    }

private:
    QTemporaryDir m_dir;
    krema::DockModel m_model;
    krema::LauncherEntryTracker m_launcherEntries;

public:
    krema::NotificationTracker notifications;
    krema::AttentionReveal reveal;
    bool everRevealed = false;
    bool hasTask = false;

private:
    krema::AttentionTracker m_tracker{&m_model, &m_launcherEntries, &notifications};
};

/// A tray item that answers only some property queries. The others fail, or
/// never get a reply at all.
class PartialItem : public QDBusVirtualObject
{
public:
    enum class Missing {
        Fails,
        NeverReplies,
    };

    PartialItem(const QVariantMap &properties, Missing missing)
        : properties(properties)
        , missing(missing)
        , m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("partial-item")))
    {
        REQUIRE(m_bus.registerService(service()));
        REQUIRE(m_bus.registerVirtualObject(path(), this));
    }

    ~PartialItem() override
    {
        m_bus.unregisterObject(path());
        m_bus.unregisterService(service());
        QDBusConnection::disconnectFromBus(QStringLiteral("partial-item"));
    }

    static QString service()
    {
        return QStringLiteral("org.example.PartialItem");
    }

    static QString path()
    {
        return QStringLiteral("/StatusNotifierItem");
    }

    void announceToolTip()
    {
        m_bus.send(QDBusMessage::createSignal(path(), QStringLiteral("org.kde.StatusNotifierItem"), QStringLiteral("NewToolTip")));
    }

    QString introspect(const QString &) const override
    {
        return {};
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const QString property = message.arguments().value(1).toString();
        asked = asked || property == QLatin1String("ToolTip");
        if (properties.contains(property)) {
            connection.send(message.createReply(QVariant::fromValue(QDBusVariant(properties.value(property)))));
        } else if (missing == Missing::Fails) {
            connection.send(message.createErrorReply(QDBusError::UnknownProperty, property));
        }
        return true;
    }

    QVariantMap properties;
    Missing missing;
    bool asked = false;

private:
    QDBusConnection m_bus;
};

} // namespace

TEST_CASE("Old Slack mentions do not reveal the dock, new ones do", "[attention-tracker][slack]")
{
    krema::test::StatusNotifierItemPeer item(QStringLiteral("com.slack.Slack"));
    item.setId(QStringLiteral("Slack_status_icon_1"));
    item.setTitle(QStringLiteral("Slack"));
    item.setToolTip(mentions(3));
    krema::test::StatusNotifierWatcherPeer watcher;

    bool trayFirst = true;
    bool slackFirst = true;
    SECTION("krema starts into a running session")
    {
    }
    SECTION("the tray appears after krema, as at login")
    {
        trayFirst = false;
    }
    SECTION("Slack starts after krema")
    {
        slackFirst = false;
    }
    if (slackFirst) {
        REQUIRE(item.start());
        watcher.setRegisteredItems({item.itemAddress()});
    }
    if (trayFirst) {
        REQUIRE(watcher.start());
    }

    Session session(kSlack);
    REQUIRE(waitFor([&] {
        return session.hasTask;
    }));
    if (!slackFirst) {
        REQUIRE(item.start());
        watcher.addItem(item.itemAddress());
    }
    if (!trayFirst) {
        REQUIRE(watcher.start());
    }

    REQUIRE(waitFor([&] {
        return session.notifications.sniChatMentionCount(kSlack) == 3;
    }));
    QTest::qWait(300);
    CHECK_FALSE(session.everRevealed);

    item.setToolTip(mentions(4));
    CHECK(session.waitForReveal());
}

TEST_CASE("A new tray item that does not answer does not hide Slack's new mentions", "[attention-tracker][slack]")
{
    krema::test::StatusNotifierItemPeer item(QStringLiteral("com.slack.Slack"));
    item.setId(QStringLiteral("Slack_status_icon_1"));
    item.setTitle(QStringLiteral("Slack"));
    item.setToolTip(mentions(3));
    REQUIRE(item.start());
    krema::test::StatusNotifierWatcherPeer watcher;
    watcher.setRegisteredItems({item.itemAddress()});
    REQUIRE(watcher.start());

    Session session(kSlack);
    REQUIRE(waitFor([&] {
        return session.hasTask && session.notifications.sniChatMentionCount(kSlack) == 3;
    }));
    QTest::qWait(300);
    REQUIRE_FALSE(session.everRevealed);

    PartialItem stalled(GENERATE(QVariantMap{}, QVariantMap{{QStringLiteral("Id"), QStringLiteral("chrome_status_icon_1")}}),
                        PartialItem::Missing::NeverReplies);
    watcher.addItem(PartialItem::service() + PartialItem::path());
    REQUIRE(waitFor([&] {
        return stalled.asked;
    }));
    QTest::qWait(100);

    item.setToolTip(mentions(4));
    CHECK(session.waitForReveal());
}

TEST_CASE("Slack's new mentions count although its tray item lacks a property", "[attention-tracker][slack]")
{
    // Registers the tooltip type on D-Bus.
    const krema::test::StatusNotifierItemPeer types(QStringLiteral("org.example.unused"));
    PartialItem item({{QStringLiteral("Id"), QStringLiteral("Slack_status_icon_1")}, {QStringLiteral("ToolTip"), mentions(3)}}, PartialItem::Missing::Fails);
    krema::test::StatusNotifierWatcherPeer watcher;
    watcher.setRegisteredItems({PartialItem::service() + PartialItem::path()});
    REQUIRE(watcher.start());

    Session session(kSlack);
    REQUIRE(waitFor([&] {
        return session.hasTask && session.notifications.sniChatMentionCount(kSlack) == 3;
    }));
    QTest::qWait(300);
    REQUIRE_FALSE(session.everRevealed);

    // Krema asks again for what failed; that must not reset what it knows.
    item.missing = PartialItem::Missing::NeverReplies;
    item.properties.insert(QStringLiteral("ToolTip"), mentions(4));
    item.announceToolTip();
    CHECK(session.waitForReveal());
}

TEST_CASE("Ferdium's unread messages from before it started do not reveal the dock", "[attention-tracker][ferdium]")
{
    krema::test::FerdiumPeer ferdium;
    ferdium.setUnreadDirectMessageCount(3);
    const bool ferdiumFirst = GENERATE(true, false);
    INFO("Ferdium runs before krema: " << ferdiumFirst);
    if (ferdiumFirst) {
        REQUIRE(ferdium.start());
    }

    Session session(kFerdium);
    REQUIRE(waitFor([&] {
        return session.hasTask;
    }));
    QTest::qWait(300);
    const auto shows = [&](int count) {
        return waitFor([&] {
            return session.notifications.sniChatMentionCount(kFerdium) == count;
        });
    };
    if (!ferdiumFirst) {
        REQUIRE(ferdium.start());
    }
    REQUIRE(shows(3));
    QTest::qWait(300);
    CHECK_FALSE(session.everRevealed);

    // Restarted with more unread messages than it had.
    ferdium.stop();
    REQUIRE(shows(0));
    ferdium.setUnreadDirectMessageCount(5);
    REQUIRE(ferdium.start());
    REQUIRE(shows(5));
    QTest::qWait(300);
    CHECK_FALSE(session.everRevealed);

    ferdium.setUnreadDirectMessageCount(6);
    CHECK(session.waitForReveal());
}
