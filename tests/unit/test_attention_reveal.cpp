// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// When a hidden dock is held shown for attention. The tests feed task states and
// watch the reveal over (short) real time.

#include "shell/attentionreveal.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QEventLoop>

#include <functional>
#include <memory>

namespace
{

using krema::AttentionReveal;
using krema::TaskAttention;

const QString kMail = QStringLiteral("applications:mail.desktop");
const QString kChat = QStringLiteral("applications:chat.desktop");

TaskAttention task(const QString &key, bool demanding, int badge = 0, bool active = false)
{
    return {.key = key, .demanding = demanding, .unread = {{QStringLiteral("notifications"), badge}}, .active = active};
}

struct Fixture {
    Fixture()
    {
        if (!QCoreApplication::instance()) {
            static int argc = 1;
            static char name[] = "krema_unit_tests";
            static char *argv[] = {name, nullptr};
            app = std::make_unique<QCoreApplication>(argc, argv);
        }
        QObject::connect(&reveal, &AttentionReveal::revealingChanged, &reveal, [this]() {
            ++changes;
        });
        reveal.setDuration(200);
    }

    static void spin(int ms)
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < ms) {
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, QDeadlineTimer(ms - timer.elapsed()));
        }
    }

    bool endsWithin(int ms) const
    {
        const QDeadlineTimer deadline(ms);
        while (reveal.isRevealing() && !deadline.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, deadline);
        }
        return !reveal.isRevealing();
    }

    std::unique_ptr<QCoreApplication> app;
    AttentionReveal reveal;
    int changes = 0;
};

} // namespace

TEST_CASE("A demand reveals the dock once for the set time", "[attention-reveal]")
{
    Fixture f;
    // Pending already in the first update: krema started after the demand.
    f.reveal.update({task(kMail, true)});
    REQUIRE(f.reveal.isRevealing());
    REQUIRE(f.endsWithin(3000));

    // Still demanding, e.g. after an unrelated model change: already shown.
    f.reveal.update({task(kMail, true)});
    CHECK_FALSE(f.reveal.isRevealing());
    CHECK(f.changes == 2);

    f.reveal.update({task(kMail, false)});
    f.reveal.update({task(kMail, true)});
    CHECK(f.reveal.isRevealing());
}

TEST_CASE("Another app's demand extends one continuous reveal", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(600);
    f.reveal.update({task(kMail, true), task(kChat, false)});
    Fixture::spin(400);
    f.reveal.update({task(kMail, true), task(kChat, true)});
    Fixture::spin(400);
    CHECK(f.reveal.isRevealing());
    REQUIRE(f.endsWithin(3000));
    CHECK(f.changes == 2);
}

TEST_CASE("Until cleared, the dock waits for the last attention", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(0);
    f.reveal.update({task(kMail, false), task(kChat, false)});
    f.reveal.update({task(kMail, true), task(kChat, false, 2)});
    Fixture::spin(400);
    REQUIRE(f.reveal.isRevealing());

    f.reveal.update({task(kMail, false), task(kChat, false, 2)});
    Fixture::spin(1300);
    CHECK(f.reveal.isRevealing());

    // One of two notifications remains unread, then none.
    f.reveal.update({task(kMail, false), task(kChat, false, 1)});
    Fixture::spin(1300);
    CHECK(f.reveal.isRevealing());
    f.reveal.update({task(kMail, false), task(kChat, false, 0)});
    CHECK(f.endsWithin(3000));
}

TEST_CASE("A badge reveals only when it grows for an app in the background", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(0);

    // The badge an app already has when krema starts, or a new task brings along.
    f.reveal.update({task(kMail, false, 40)});
    CHECK_FALSE(f.reveal.isRevealing());
    // Notifications of the app the user is in.
    f.reveal.update({task(kMail, false, 41, true)});
    CHECK_FALSE(f.reveal.isRevealing());

    f.reveal.update({task(kMail, false, 42)});
    REQUIRE(f.reveal.isRevealing());
    // Switching to the app acknowledges it even if the count stays.
    f.reveal.update({task(kMail, false, 42, true)});
    CHECK(f.endsWithin(3000));
}

TEST_CASE("An expiring notification popup does not shorten the set time", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(1800);
    f.reveal.update({task(kMail, false)});
    f.reveal.update({task(kMail, false, 1)});
    f.reveal.update({task(kMail, false, 0)});
    Fixture::spin(1400); // past the linger time
    CHECK(f.reveal.isRevealing());
    CHECK(f.endsWithin(3000));
}

TEST_CASE("Attention cleared early ends the reveal before the set time", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(60000);
    f.reveal.update({task(kMail, true)});
    f.reveal.update({task(kMail, false)});
    // Not in the same instant.
    CHECK(f.reveal.isRevealing());
    CHECK(f.endsWithin(3000));

    // The app's window was closed instead.
    f.reveal.update({task(kChat, true)});
    REQUIRE(f.reveal.isRevealing());
    f.reveal.update({});
    CHECK(f.endsWithin(3000));
}

TEST_CASE("An app toggling its demand does not make the dock flap", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(0);
    for (int i = 0; i < 3; ++i) {
        f.reveal.update({task(kMail, true)});
        Fixture::spin(20);
        f.reveal.update({task(kMail, false)});
        // Longer than the normal linger time once the app is known to repeat.
        Fixture::spin(i == 0 ? 500 : 1300);
    }
    CHECK(f.reveal.isRevealing());
    CHECK(f.changes == 1);
}

TEST_CASE("Do Not Disturb hides the dock and holds attention back", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(60000);
    f.reveal.update({task(kMail, true)});
    REQUIRE(f.reveal.isRevealing());
    f.reveal.setInhibited(true);
    CHECK_FALSE(f.reveal.isRevealing());

    f.reveal.update({task(kMail, false), task(kChat, true)});
    CHECK_FALSE(f.reveal.isRevealing());
    f.reveal.setInhibited(false);
    CHECK(f.reveal.isRevealing());

    // Cleared while Do Not Disturb was on: nothing to show afterwards.
    f.reveal.setInhibited(true);
    f.reveal.update({task(kMail, false), task(kChat, false)});
    f.reveal.setInhibited(false);
    CHECK_FALSE(f.reveal.isRevealing());
}

TEST_CASE("Hiding the dock acknowledges the current attention only", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(0);
    f.reveal.update({task(kMail, true), task(kChat, false)});
    f.reveal.dismiss();
    CHECK_FALSE(f.reveal.isRevealing());
    f.reveal.update({task(kMail, true), task(kChat, false)});
    CHECK_FALSE(f.reveal.isRevealing());
    f.reveal.update({task(kMail, true), task(kChat, true)});
    CHECK(f.reveal.isRevealing());
}

TEST_CASE("Changing how long to hold applies to a running reveal", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(0);
    f.reveal.update({task(kMail, true)});
    Fixture::spin(400);
    REQUIRE(f.reveal.isRevealing());
    f.reveal.setDuration(200);
    CHECK(f.endsWithin(3000));
}

TEST_CASE("Switching to until cleared drops notifications that already expired", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(60000);
    f.reveal.update({task(kMail, false)});
    f.reveal.update({task(kMail, false, 1)});
    f.reveal.update({task(kMail, false, 0)});
    REQUIRE(f.reveal.isRevealing());
    f.reveal.setDuration(0);
    CHECK(f.endsWithin(3000));
}

TEST_CASE("A message after the unread ones were read counts as new", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(60000);
    // Three old messages and a new one; all read elsewhere, then another one.
    for (const int count : {3, 4, 0, 1}) {
        f.reveal.update({task(kMail, false, count)});
    }
    REQUIRE(f.reveal.isRevealing());

    SECTION("switching to until cleared")
    {
        f.reveal.setDuration(0);
        Fixture::spin(1300); // past the linger time
        CHECK(f.reveal.isRevealing());
    }
    SECTION("Do Not Disturb")
    {
        f.reveal.setInhibited(true);
        CHECK_FALSE(f.reveal.isRevealing());
        f.reveal.setInhibited(false);
        CHECK(f.reveal.isRevealing());
    }
}

TEST_CASE("A notification that expired during Do Not Disturb does not reveal afterwards", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(60000);
    f.reveal.update({task(kMail, false)});

    SECTION("arrived during Do Not Disturb")
    {
        f.reveal.setInhibited(true);
        f.reveal.update({task(kMail, false, 1)});
        f.reveal.update({task(kMail, false, 0)});
    }
    SECTION("arrived and expired before it")
    {
        f.reveal.update({task(kMail, false, 1)});
        f.reveal.update({task(kMail, false, 0)});
        f.reveal.setInhibited(true);
    }
    f.reveal.setInhibited(false);
    CHECK_FALSE(f.reveal.isRevealing());

    // One that is still there is shown.
    f.reveal.setInhibited(true);
    f.reveal.update({task(kMail, false, 1)});
    f.reveal.setInhibited(false);
    CHECK(f.reveal.isRevealing());
}

TEST_CASE("Repeats during Do Not Disturb do not prolong a later reveal", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(60000);
    f.reveal.setInhibited(true);
    for (int i = 0; i < 3; ++i) {
        f.reveal.update({task(kMail, true)});
        f.reveal.update({task(kMail, false)});
    }
    f.reveal.setInhibited(false);
    REQUIRE_FALSE(f.reveal.isRevealing());

    f.reveal.update({task(kMail, false), task(kChat, true)});
    REQUIRE(f.reveal.isRevealing());
    f.reveal.update({task(kMail, false), task(kChat, false)});
    CHECK(f.endsWithin(3000));
}

TEST_CASE("Each unread source is compared with itself from its first count on", "[attention-reveal]")
{
    Fixture f;
    f.reveal.setDuration(0);
    const auto unread = [](const QHash<QString, int> &sources) {
        return QList<TaskAttention>{{.key = kChat, .unread = sources}};
    };
    const QString tray = QStringLiteral("tray");
    const QString other = QStringLiteral("notifications");

    f.reveal.update(unread({{other, 0}}));
    f.reveal.update(unread({{other, 0}, {tray, 7}})); // the tray answers
    CHECK_FALSE(f.reveal.isRevealing());
    f.reveal.update(unread({{other, 0}})); // its app quits
    f.reveal.update(unread({{other, 0}, {tray, 9}})); // and returns
    CHECK_FALSE(f.reveal.isRevealing());

    // Another source's first answer does not swallow this one's news.
    f.reveal.update(unread({{other, 1}, {tray, 9}, {QStringLiteral("titles"), 4}}));
    CHECK(f.reveal.isRevealing());
    CHECK(f.reveal.pendingApps() == QStringList{kChat});
}
