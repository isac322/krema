// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Which chat counts reveal the dock: Slack's tray item is read asynchronously,
// so mentions from before krema (or Slack) started arrive late.

#include "../notification/fixtures/dbuspeers.h"
#include "models/attentiontracker.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/taskbackend.h"
#include "shell/attentionreveal.h"

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

namespace
{

constexpr int kTimeoutMs = 5000;
const QString kSlack = QStringLiteral("slack");

QVariant mentions(int count)
{
    return QVariant::fromValue(krema::test::ToolTipData{kSlack, {}, QStringLiteral("You have %1 notifications").arg(count), QString()});
}

} // namespace

TEST_CASE("Old Slack mentions do not reveal the dock, new ones do", "[attention-tracker][slack]")
{
    QTemporaryDir dir;
    const QString desktopFile = dir.filePath(QStringLiteral("slack.desktop"));
    {
        QFile file(desktopFile);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write("[Desktop Entry]\nType=Application\nName=Slack\nExec=true\nIcon=slack\n");
    }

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

    krema::DockModel model;
    model.setPinnedLaunchers({QUrl::fromLocalFile(desktopFile).toString()});
    krema::LauncherEntryTracker launcherEntries;
    krema::NotificationTracker notifications;
    krema::AttentionTracker tracker(&model, &launcherEntries, &notifications);
    krema::AttentionReveal reveal;
    reveal.setHold(krema::AttentionReveal::Hold::UntilCleared);
    bool everRevealed = false;
    int badge = -1;
    QObject::connect(&reveal, &krema::AttentionReveal::revealingChanged, &reveal, [&] {
        everRevealed = everRevealed || reveal.isRevealing();
    });
    QObject::connect(&tracker, &krema::AttentionTracker::updated, &reveal, [&](const QList<krema::TaskAttention> &tasks) {
        badge = tasks.isEmpty() ? -1 : tasks.constFirst().badgeCount;
        reveal.update(tasks);
    });
    tracker.setEnabled(true);

    if (!trayFirst || !slackFirst) {
        REQUIRE(QTest::qWaitFor(
            [&] {
                return badge == 0;
            },
            kTimeoutMs));
    }
    if (!slackFirst) {
        REQUIRE(item.start());
        watcher.addItem(item.itemAddress());
    }
    if (!trayFirst) {
        REQUIRE(watcher.start());
    }

    INFO("task app id: " << model.appId(0).toStdString() << ", badge " << badge);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return badge == 3;
        },
        kTimeoutMs));
    QTest::qWait(300);
    CHECK_FALSE(everRevealed);

    item.setToolTip(mentions(4));
    CHECK(QTest::qWaitFor(
        [&] {
            return reveal.isRevealing();
        },
        kTimeoutMs));
}
