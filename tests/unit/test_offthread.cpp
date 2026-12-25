// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "utils/offthread.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>

#include <future>
#include <memory>

using namespace std::chrono_literals;
using krema::offThread;

namespace
{

void ensureApplication()
{
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char name[] = "krema-unit-tests";
        static char *argv[] = {name, nullptr};
        qputenv("QT_QPA_PLATFORM", "offscreen");
        new QGuiApplication(argc, argv);
    }
}

template<typename Condition>
bool waitFor(Condition condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return condition();
}

/// A mount that does not answer until resume().
struct StalledMount {
    std::promise<void> gate;
    std::shared_future<void> open = gate.get_future().share();

    auto stat()
    {
        return [open = open]() {
            open.wait();
            return 1;
        };
    }
    void resume()
    {
        gate.set_value();
        REQUIRE(waitFor([] {
            return krema::offThreadRunning == 0;
        }));
    }
};

} // namespace

TEST_CASE("A stalled file check gives up at its deadline and leaves the caller running", "[offthread]")
{
    ensureApplication();
    QObject context;
    StalledMount mount;
    int calls = 0;
    std::optional<int> result = 7;
    QElapsedTimer timer;
    timer.start();
    offThread(&context, 100ms, mount.stat(), [&](std::optional<int> value) {
        ++calls;
        result = value;
    });
    REQUIRE(timer.elapsed() < 90); // did not wait
    REQUIRE(calls == 0);
    REQUIRE(waitFor([&] {
        return calls == 1;
    }));
    REQUIRE_FALSE(result);

    // The late answer is not used.
    mount.resume();
    QCoreApplication::processEvents();
    REQUIRE(calls == 1);
}

TEST_CASE("A file check delivers its result once, and none after its context is gone", "[offthread]")
{
    ensureApplication();
    auto context = std::make_unique<QObject>();
    QList<std::optional<int>> results;
    const auto store = [&results](std::optional<int> value) {
        results.append(value);
    };
    offThread(
        context.get(),
        5s,
        [] {
            return 42;
        },
        store);
    REQUIRE(waitFor([&] {
        return !results.isEmpty();
    }));
    REQUIRE(results == QList<std::optional<int>>{42});

    StalledMount mount;
    offThread(context.get(), 5s, mount.stat(), store);
    context.reset();
    mount.resume();
    QCoreApplication::processEvents();
    REQUIRE(results.size() == 1);
}

TEST_CASE("Stalled file checks do not pile up threads", "[offthread]")
{
    ensureApplication();
    QObject context;
    StalledMount mount;
    int refused = 0;
    int answered = 0;
    for (int i = 0; i < krema::MaxOffThread + 3; ++i) {
        offThread(&context, 5s, mount.stat(), [&](std::optional<int> value) {
            ++(value ? answered : refused);
        });
    }
    REQUIRE(krema::offThreadRunning == krema::MaxOffThread);
    REQUIRE(waitFor([&] {
        return refused == 3;
    }));
    mount.resume();
    REQUIRE(waitFor([&] {
        return answered == krema::MaxOffThread;
    }));
}
