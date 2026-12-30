// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QPromise>
#include <QString>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>

namespace krema
{

/// Threads offThread() may have running. Those stuck on a dead mount count, so
/// they cannot pile up.
inline constexpr int MaxOffThread = 8;
inline std::atomic<int> offThreadRunning = 0;

/// Let running threads finish, as they may use Qt's global data, which goes
/// away when the application ends. Does not wait for stuck ones.
inline void finishOffThread()
{
    for (int i = 0; i < 100 && offThreadRunning > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

/**
 * Run @p work, which may block on the file system, away from the GUI thread.
 *
 * @p done runs once in @p context's thread with the result, or with nothing
 * once @p deadline has passed or too many threads are stuck. It does not run
 * after @p context is gone. A late result is dropped.
 *
 * Not a QThreadPool: that waits for a stuck thread when the application quits.
 * Call finishOffThread() before the application ends instead.
 */
template<typename Work, typename Done>
void offThread(QObject *context, std::chrono::milliseconds deadline, Work work, Done done)
{
    using Result = std::invoke_result_t<Work>;
    auto *watcher = new QFutureWatcher<Result>(context);
    auto *timer = new QTimer(watcher);
    timer->setSingleShot(true);
    const auto finish = [watcher, timer, done = std::move(done)](std::optional<Result> result) mutable {
        timer->stop();
        timer->disconnect();
        watcher->disconnect();
        watcher->deleteLater();
        done(std::move(result));
    };
    QObject::connect(timer, &QTimer::timeout, watcher, [finish]() mutable {
        auto call = std::move(finish); // finish() disconnects, and so destroys, this lambda
        call(std::nullopt);
    });
    if (++offThreadRunning > MaxOffThread) {
        --offThreadRunning;
        timer->start(0);
        return;
    }
    QObject::connect(watcher, &QFutureWatcherBase::finished, watcher, [watcher, finish]() mutable {
        auto call = std::move(finish);
        call(watcher->result());
    });
    QPromise<Result> promise;
    watcher->setFuture(promise.future());
    timer->start(deadline);
    std::thread([promise = std::move(promise), work = std::move(work)]() mutable {
        promise.start();
        promise.addResult(work());
        --offThreadRunning;
        promise.finish();
    }).detach();
}

/**
 * offThread() for work that looks at @p place, one at a time: however often the
 * user tries, a mount that does not answer holds one thread.
 *
 * Returns false, and @p done never runs, while an earlier call for this place
 * still waits for its answer. Once that one has passed its deadline, @p done
 * runs with nothing. For the GUI thread.
 */
template<typename Work, typename Done>
bool offThreadOnce(QObject *context, const QString &place, std::chrono::milliseconds deadline, Work work, Done done)
{
    struct Pending {
        std::weak_ptr<int> thread;
        std::weak_ptr<bool> answered; ///< gone with the context
    };
    static QHash<QString, Pending> places;
    places.removeIf([](const auto &entry) {
        return entry.value().thread.expired();
    });
    if (const auto pending = places.constFind(place); pending != places.cend()) {
        if (const auto answered = pending->answered.lock(); answered && !*answered) {
            return false;
        }
        QTimer::singleShot(0, context, [done = std::move(done)]() mutable {
            done(std::nullopt);
        });
        return true;
    }
    auto thread = std::make_shared<int>();
    auto answered = std::make_shared<bool>(false);
    places.insert(place, {.thread = thread, .answered = answered});
    offThread(
        context,
        deadline,
        [work = std::move(work), thread = std::move(thread)]() mutable {
            auto result = work();
            thread.reset(); // before the result arrives, whose user may ask again
            return result;
        },
        [done = std::move(done), answered = std::move(answered)](auto result) mutable {
            *answered = true;
            done(std::move(result));
        });
    return true;
}

} // namespace krema
