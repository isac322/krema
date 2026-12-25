// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QFutureWatcher>
#include <QPromise>
#include <QTimer>

#include <atomic>
#include <chrono>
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

} // namespace krema
