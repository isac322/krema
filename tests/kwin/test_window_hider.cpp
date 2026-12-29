// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// WindowHider unmaps a Qt Quick window only between two frames and never makes
// the GUI thread wait for the render thread.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "shell/windowhider.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QGuiApplication>
#include <QQuickWindow>
#include <QRunnable>
#include <QSemaphore>
#include <QTest>
#include <QThread>
#include <qpa/qplatformwindow.h>
#include <qpa/qwindowsysteminterface.h>

#include <atomic>
#include <memory>
#include <utility>

using krema::WindowHider;

namespace
{
using krema::test::kTimeoutMs;

/// A window whose frames can be held in the render thread.
///
/// Only the GUI thread can let a held frame go, so it must never wait for one.
/// Qt makes it wait for the frame in progress when it draws the next one, and
/// until the end of a frame that it draws for an expose event. Those come at any
/// time: KWin configures the window, or was slow to answer the last frame.
struct Fixture : QObject {
    std::unique_ptr<QQuickWindow> window = std::make_unique<QQuickWindow>();
    WindowHider *hider = new WindowHider(window.get());
    std::atomic<bool> threaded = false;
    std::atomic<bool> inFrame = false;
    bool hold = false; // the next frame to begin
    bool holding = false; // set while the GUI thread waits for the frame to begin
    bool drawLater = false;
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
                holding = std::exchange(hold, false);
                m_holdThis = holding;
            },
            Qt::DirectConnection);
        QObject::connect(
            window.get(),
            &QQuickWindow::afterRendering,
            window.get(),
            [this]() {
                if (std::exchange(m_holdThis, false)) {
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
        window->installEventFilter(this); // sees events before the hider
        window->resize(200, 100);
        showWindow();
        if (!threaded) {
            SKIP("Qt Quick renders on the GUI thread");
        }
    }

    ~Fixture() override
    {
        hold = false;
        letGo();
        window.reset();
    }

    /// Let the held frame go on.
    void letGo()
    {
        holding = false;
        resume.release();
        if (std::exchange(drawLater, false) && window) {
            window->update();
        }
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // Not the updates during a hide: the hider has to hold those back.
        if (holding && (event->type() == QEvent::Expose || (event->type() == QEvent::UpdateRequest && !hider->isPending()))) {
            drawLater = true;
            return true;
        }
        if (event->type() == QEvent::Expose && std::exchange(hold, false)) {
            // Hold the frame after this one.
            QMetaObject::invokeMethod(this, &Fixture::requestHold, Qt::QueuedConnection);
        }
        return QObject::eventFilter(watched, event);
    }

    void showWindow()
    {
        window->show();
        REQUIRE(QTest::qWaitForWindowExposed(window.get(), kTimeoutMs));
        // KWin configures the window again to activate it, and Qt draws a frame
        // for that. While another frame is held it would block the GUI thread
        // for good. KWin may also leave the window inactive.
        (void)QTest::qWaitForWindowActive(window.get(), 1000);
        // Let the frames of the new surface pass.
        QTest::qWait(100);
    }

    void requestHold()
    {
        hold = true;
        window->update();
    }

    void holdFrame()
    {
        requestHold();
        waitForHeldFrame();
        // Qt takes the window for hidden while KWin is slow. The hider need not
        // wait for a frame then.
        while (!window->isExposed()) {
            letGo();
            requestHold();
            waitForHeldFrame();
        }
    }

    void waitForHeldFrame()
    {
        REQUIRE(QTest::qWaitFor(
            [this]() {
                return held.tryAcquire();
            },
            kTimeoutMs));
    }

private:
    bool m_holdThis = false; // render thread only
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

    f.letGo();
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
        f.letGo();
        QTest::qWait(200);
        CHECK(f.window->isVisible());
        CHECK(first == 0);

        // Rendering goes on.
        f.holdFrame();
        f.letGo();
    }

    SECTION("a frame asked for meanwhile is drawn")
    {
        f.hider->hide();
        f.window->update();
        QTest::qWait(50);
        f.hold = true;
        f.hider->cancel();
        f.letGo();
        REQUIRE(QTest::qWaitFor(
            [&f]() {
                return f.held.tryAcquire();
            },
            kTimeoutMs));
        f.letGo();
    }

    SECTION("a later hide calls only its own callback")
    {
        int second = 0;
        f.hider->hide([&second]() {
            ++second;
        });
        f.letGo();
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
    f.letGo();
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

TEST_CASE("A late expose event does not draw on the next surface", "[window-hider]")
{
    Fixture f;
    QWindow *window = f.window.get();
    std::atomic<bool> early = false;
    std::atomic<int> frames = 0;
    QObject::connect(
        f.window.get(),
        &QQuickWindow::beforeSynchronizing,
        window,
        [&] {
            early = early || !window->handle()->isExposed();
            ++frames;
        },
        Qt::DirectConnection);
    // Sees events before the hider.
    struct : QObject {
        bool late = false;
        bool eventFilter(QObject *watched, QEvent *event) override
        {
            auto *window = static_cast<QWindow *>(watched);
            late = late || (event->type() == QEvent::Expose && window->isExposed() && !window->handle()->isExposed());
            return false;
        }
    } spy;
    window->installEventFilter(&spy);

    f.hider->hide([&] {
        window->show();
        frames = 0;
    });
    // Qt sends an expose event from the render thread at the end of a frame
    // that a configure came into. The GUI thread finds it together with the
    // end of the hide.
    QSemaphore queued;
    f.window->scheduleRenderJob(QRunnable::create([&] {
                                    QWindowSystemInterface::handleExposeEvent(window, QRect(QPoint(), window->size()));
                                    queued.release();
                                }),
                                QQuickWindow::NoStage);
    REQUIRE(queued.tryAcquire(1, kTimeoutMs));

    REQUIRE(QTest::qWaitFor(
        [&] {
            return frames > 0;
        },
        kTimeoutMs));
    REQUIRE(spy.late); // else this tests nothing
    CHECK_FALSE(early);
    CHECK(window->isExposed());
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    qputenv("QSG_RENDER_LOOP", "threaded");
    QGuiApplication application(argc, argv);
    return Catch::Session().run(argc, argv);
}
