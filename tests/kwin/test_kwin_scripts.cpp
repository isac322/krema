// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Krema's KWin scripts start whatever other scripts came and went before.
//
// KWin numbers a script by how many are loaded and exports it on D-Bus under
// that number. Once a script is unloaded, the next one gets the number of a
// script that is still there: it is not exported, and running that number
// reaches the other script.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "fakepointer.h"

#include "platform/kwinpanelwatcher.h"
#include "platform/kwinpointermotionwatcher.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QGuiApplication>
#include <QScreen>
#include <QSignalSpy>
#include <QTemporaryFile>
#include <QTest>

#include <memory>
#include <vector>

namespace
{

using krema::test::kTimeoutMs;

template<typename T>
T scripting(const QString &method, const QVariantList &arguments)
{
    auto message =
        QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"), QStringLiteral("org.kde.kwin.Scripting"), method);
    message.setArguments(arguments);
    const QDBusReply<T> reply = QDBusConnection::sessionBus().call(message);
    REQUIRE(reply.isValid());
    return reply.value();
}

/// A script of another application, loaded until destroyed.
class OtherScript
{
public:
    OtherScript()
    {
        REQUIRE(m_file.open());
        m_file.write("void 0;\n");
        m_file.flush();
        m_number = scripting<int>(QStringLiteral("loadScript"), {m_file.fileName(), m_file.fileName()});
        REQUIRE(m_number >= 0);
    }
    ~OtherScript()
    {
        scripting<bool>(QStringLiteral("unloadScript"), {m_file.fileName()});
        // KWin deletes it a moment later.
        CHECK(QTest::qWaitFor(
            [this] {
                return !scripting<bool>(QStringLiteral("isScriptLoaded"), {m_file.fileName()});
            },
            kTimeoutMs));
    }
    OtherScript(const OtherScript &) = delete;
    OtherScript &operator=(const OtherScript &) = delete;

    [[nodiscard]] int number() const
    {
        return m_number;
    }

private:
    QTemporaryFile m_file;
    int m_number = -1;
};

int loadedScripts()
{
    return OtherScript().number();
}

/// Scripts that hold the next numbers KWin gives out.
class TakenNumbers
{
public:
    explicit TakenNumbers(int count)
    {
        std::vector<std::unique_ptr<OtherScript>> gone;
        for (int i = 0; i < count; ++i) {
            gone.push_back(std::make_unique<OtherScript>());
        }
        for (int i = 0; i < count; ++i) {
            m_scripts.push_back(std::make_unique<OtherScript>());
        }
        gone.clear();
        REQUIRE(loadedScripts() == m_scripts.front()->number());
    }

private:
    std::vector<std::unique_ptr<OtherScript>> m_scripts;
};

krema::test::FakePointer &fakePointer()
{
    static krema::test::FakePointer pointer("krema-kwin-script-tests", "test");
    return pointer;
}

} // namespace

TEST_CASE("Pointer motion is reported although other scripts hold the next numbers", "[kwin-script]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    const TakenNumbers taken(2);
    const int others = loadedScripts();

    krema::KWinPointerMotionWatcher watcher;
    const QSignalSpy moved(&watcher, &krema::KWinPointerMotionWatcher::pointerMoved);
    int x = 100;
    // Every time the dock takes the keyboard.
    for (int round = 1; round <= 3; ++round) {
        INFO("round " << round);
        watcher.arm();
        // Nothing tells when the script listens: keep moving.
        REQUIRE(QTest::qWaitFor(
            [&] {
                pointer.moveTo({++x, 100});
                return moved.count() == round;
            },
            kTimeoutMs));
        // Nothing stays behind in KWin.
        CHECK(QTest::qWaitFor(
            [&] {
                return loadedScripts() == others;
            },
            kTimeoutMs));
    }

    watcher.arm();
    watcher.disarm();
    CHECK(QTest::qWaitFor(
        [&] {
            return loadedScripts() == others;
        },
        kTimeoutMs));
}

TEST_CASE("Panels are reported although other scripts hold the next numbers", "[kwin-script]")
{
    const TakenNumbers taken(2);
    const int others = loadedScripts();

    auto watcher = krema::KWinPanelWatcher::acquire();
    const QString output = QGuiApplication::primaryScreen()->name();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !watcher->output(output).geometry.isEmpty();
        },
        kTimeoutMs));
    CHECK(watcher->isAvailable());
    CHECK(QTest::qWaitFor(
        [&] {
            return loadedScripts() == others + 1;
        },
        kTimeoutMs));

    watcher.reset();
    CHECK(QTest::qWaitFor(
        [&] {
            return loadedScripts() == others;
        },
        kTimeoutMs));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();
    QGuiApplication application(argc, argv);
    return Catch::Session().run(argc, argv);
}
