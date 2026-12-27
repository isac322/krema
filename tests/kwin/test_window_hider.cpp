// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// WindowHider unmaps a Qt Quick window only between two frames and never makes
// the GUI thread wait for the render thread.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"

#include "shell/windowhider.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QGuiApplication>
#include <QQuickWindow>
#include <QSemaphore>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

using krema::WindowHider;

namespace
{
constexpr int kTimeoutMs = 10000;

/// A window whose frames can be held in the render thread.
struct Fixture {
    std::unique_ptr<QQuickWindow> window = std::make_unique<QQuickWindow>();
    WindowHider *hider = new WindowHider(window.get());
    std::atomic<bool> threaded = false;
    std::atomic<bool> inFrame = false;
    std::atomic<bool> hold = false;
    QSemaphore held;
    QSemaphore resume;
    bool hiddenInFrame = false;

    Fixture()
    {
        QObject::connect(
            window.get(),
            &QQuickWindow::beforeSynchronizing,
            window.get(),
            [this]() {
                threaded = QThread::currentThread() != qApp->thread();
                inFrame = true;
            },
            Qt::DirectConnection);
        QObject::connect(
            window.get(),
            &QQuickWindow::afterRendering,
            window.get(),
            [this]() {
                if (hold.exchange(false)) {
                    held.release();
                    resume.acquire();
                }
            },
            Qt::DirectConnection);
        QObject::connect(
            window.get(),
            &QQuickWindow::afterFrameEnd,
            window.get(),
            [this]() {
                inFrame = false;
            },
            Qt::DirectConnection);
        QObject::connect(window.get(), &QWindow::visibleChanged, window.get(), [this](bool visible) {
            hiddenInFrame |= !visible && inFrame;
        });
        window->resize(200, 100);
        showWindow();
        if (!threaded) {
            SKIP("Qt Quick renders on the GUI thread");
        }
    }

    ~Fixture()
    {
        hold = false;
        resume.release();
        window.reset();
    }

    void showWindow()
    {
        window->show();
        REQUIRE(QTest::qWaitForWindowExposed(window.get(), kTimeoutMs));
        // Let the frames of the new surface pass.
        QTest::qWait(100);
    }

    void holdFrame()
    {
        hold = true;
        window->update();
        REQUIRE(QTest::qWaitFor(
            [this]() {
                return held.tryAcquire();
            },
            kTimeoutMs));
    }
};
}

TEST_CASE("A window is hidden once its frame is out, without blocking", "[window-hider]")
{
    Fixture f;
    f.holdFrame();

    int hidden = 0;
    f.hider->hide([&hidden]() {
        ++hidden;
    });
    // Were the GUI thread waiting for the frame, this would never return.
    QTest::qWait(100);
    CHECK(f.window->isVisible());
    CHECK(f.hider->isPending());
    CHECK(hidden == 0);

    f.resume.release();
    REQUIRE(QTest::qWaitFor(
        [&hidden]() {
            return hidden == 1;
        },
        kTimeoutMs));
    CHECK_FALSE(f.window->isVisible());
    CHECK_FALSE(f.hiddenInFrame);
    CHECK_FALSE(f.hider->isPending());
}

TEST_CASE("A cancelled hide does not come back", "[window-hider]")
{
    Fixture f;
    f.holdFrame();
    int first = 0;
    f.hider->hide([&first]() {
        ++first;
    });
    f.hider->cancel();

    SECTION("the window stays")
    {
        f.resume.release();
        QTest::qWait(200);
        CHECK(f.window->isVisible());
        CHECK(first == 0);

        // Rendering goes on.
        f.holdFrame();
        f.resume.release();
    }

    SECTION("a frame asked for meanwhile is drawn")
    {
        f.hider->hide();
        f.window->update();
        QTest::qWait(50);
        f.hold = true;
        f.hider->cancel();
        f.resume.release();
        REQUIRE(QTest::qWaitFor(
            [&f]() {
                return f.held.tryAcquire();
            },
            kTimeoutMs));
        f.resume.release();
    }

    SECTION("a later hide calls only its own callback")
    {
        int second = 0;
        f.hider->hide([&second]() {
            ++second;
        });
        f.resume.release();
        REQUIRE(QTest::qWaitFor(
            [&second]() {
                return second > 0;
            },
            kTimeoutMs));
        QTest::qWait(50);
        CHECK(first == 0);
        CHECK(second == 1);
    }
}

TEST_CASE("The window may be destroyed while a hide is pending", "[window-hider]")
{
    Fixture f;
    f.holdFrame();
    bool hidden = false;
    f.hider->hide([&hidden]() {
        hidden = true;
    });
    f.resume.release();
    f.window.reset();
    QTest::qWait(50);
    CHECK_FALSE(hidden);
}

TEST_CASE("A hidden window reports back at once", "[window-hider]")
{
    Fixture f;
    f.hider->hide();
    REQUIRE(QTest::qWaitFor(
        [&f]() {
            return !f.window->isVisible();
        },
        kTimeoutMs));
    bool hidden = false;
    f.hider->hide([&hidden]() {
        hidden = true;
    });
    CHECK(hidden);
}

TEST_CASE("An animating window is hidden between frames every time", "[window-hider]")
{
    Fixture f;
    QObject::connect(f.window.get(), &QQuickWindow::afterAnimating, f.window.get(), [&f]() {
        QMetaObject::invokeMethod(f.window.get(), &QQuickWindow::update, Qt::QueuedConnection);
    });
    // Slow frames: a hide at a random moment nearly always falls into one.
    QObject::connect(
        f.window.get(),
        &QQuickWindow::afterRendering,
        f.window.get(),
        []() {
            QThread::msleep(8);
        },
        Qt::DirectConnection);
    for (int i = 0; i < 20; ++i) {
        f.window->update();
        QTest::qWait(20 + i);
        f.hider->hide();
        REQUIRE(QTest::qWaitFor(
            [&f]() {
                return !f.window->isVisible();
            },
            kTimeoutMs));
        REQUIRE_FALSE(f.hiddenInFrame);
        f.showWindow();
    }
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    qputenv("QSG_RENDER_LOOP", "threaded");
    QGuiApplication application(argc, argv);
    return Catch::Session().run(argc, argv);
}
