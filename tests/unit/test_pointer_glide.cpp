// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "utils/pointerglide.h"

#include <QCoreApplication>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

using krema::PointerGlide;

namespace
{

/// Plays a glide frame by frame against a pointer path, without real time.
class Player
{
public:
    Player(int delay, int hz)
        : m_hz(hz)
    {
        if (!QCoreApplication::instance()) {
            static int argc = 1;
            static char name[] = "test";
            static char *argv[] = {name, nullptr};
            m_app = std::make_unique<QCoreApplication>(argc, argv);
        }
        glide.setDelay(delay);
    }

    struct Frame {
        qreal position;
        qreal pointer;
    };

    /// @p pointer gives the place at a time in ms; it moves every @p event ms.
    std::vector<Frame> play(int ms, int event, const std::function<qreal(int)> &pointer)
    {
        std::vector<Frame> frames;
        for (int end = m_time + ms; m_time < end; ++m_time) {
            if (m_time % event == 0 && pointer(m_time) != m_target) {
                m_target = pointer(m_time);
                if (glide.state() != QAbstractAnimation::Running) {
                    m_start = m_time;
                }
                glide.moveTo(m_target);
            }
            if (m_time * m_hz / 1000 != (m_time + 1) * m_hz / 1000) {
                if (glide.state() == QAbstractAnimation::Running) {
                    glide.setCurrentTime(m_time - m_start);
                }
                frames.push_back({glide.position(), m_target});
            }
        }
        return frames;
    }

    PointerGlide glide;

private:
    std::unique_ptr<QCoreApplication> m_app;
    qreal m_target = 0;
    int m_hz;
    int m_time = 0;
    int m_start = 0;
};

/// Farthest a frame went away from the pointer of that frame, or past it.
qreal wrongWay(const std::vector<Player::Frame> &frames, qreal position)
{
    qreal worst = 0;
    for (const auto &frame : frames) {
        const qreal way = frame.pointer - position;
        const qreal step = frame.position - position;
        worst = std::max({worst, way >= 0 ? -step : step, std::abs(step) - std::abs(way)});
        position = frame.position;
    }
    return worst;
}

} // namespace

TEST_CASE("A glide arrives when the delay is over and then rests", "[glide]")
{
    const int delay = GENERATE(70, 1000);
    const int hz = GENERATE(60, 144);
    Player player(delay, hz);
    const auto frames = player.play(delay * 2, 1, [](int) {
        return 400.0;
    });
    CHECK(wrongWay(frames, 0) < 1e-6);
    const auto arrival = std::ranges::find(frames, 400.0, &Player::Frame::position) - frames.begin();
    CHECK(std::abs(arrival * 1000.0 / hz - delay) < 2000.0 / hz);
    CHECK(player.glide.state() == QAbstractAnimation::Stopped);
}

TEST_CASE("A glide ends at the target when the delay is turned off", "[glide]")
{
    const int delay = GENERATE(70, 1000);
    Player player(delay, 60);
    player.play(delay / 2, 1, [](int) {
        return 400.0;
    });
    REQUIRE(player.glide.position() < 390);
    player.glide.setDelay(0);
    CHECK(player.glide.position() == 400.0);
    CHECK(player.glide.state() == QAbstractAnimation::Stopped);
    CHECK_FALSE(player.glide.isArriving());
}

TEST_CASE("A glide goes on as before when all of it is moved", "[glide]")
{
    const int delay = GENERATE(70, 1000);
    const auto pointer = [](int) {
        return 400.0;
    };
    Player moved(delay, 60);
    Player still(delay, 60);
    moved.play(delay / 2, 1, pointer);
    still.play(delay / 2, 1, pointer);
    REQUIRE(moved.glide.position() < 390);
    moved.glide.translate(-30);
    CHECK(moved.glide.position() == Catch::Approx(still.glide.position() - 30));
    const auto frames = moved.play(delay, 1, pointer);
    const auto expected = still.play(delay, 1, pointer);
    REQUIRE(frames.size() == expected.size());
    for (std::size_t i = 0; i < frames.size(); ++i) {
        CHECK(frames.at(i).position == Catch::Approx(expected.at(i).position - 30));
    }
}

TEST_CASE("A glide after a steady pointer has a steady speed", "[glide]")
{
    const int delay = GENERATE(70, 1000);
    const int hz = GENERATE(60, 144);
    const int event = GENERATE(1, 2, 8);
    CAPTURE(delay, hz, event);
    constexpr qreal speed = 0.7; // px per ms
    Player player(delay, hz);
    const auto frames = player.play(delay * 6 + 200, event, [](int time) {
        return speed * time;
    });
    CHECK(wrongWay(frames, 0) < 1e-6);
    // Frames are whole milliseconds long here: compare over three of them.
    for (std::size_t i = frames.size() / 2; i + 3 < frames.size(); ++i) {
        const qreal per = (frames.at(i + 3).position - frames.at(i).position) * hz / 3000;
        CHECK(per == Catch::Approx(speed).epsilon(0.1));
    }
    // Half the delay behind, as a glide of even acceleration is.
    const qreal lag = (frames.back().pointer - frames.back().position) / speed;
    CHECK(lag == Catch::Approx(delay / 2.0).margin(20));
}

TEST_CASE("A glide never moves away from a pointer that turns back, or past it", "[glide]")
{
    const int delay = GENERATE(70, 1000);
    const int hz = GENERATE(60, 144);
    const qreal ahead = GENERATE(300.0, 100.0, 20.0, 1.0, 0.0, -1.0, -20.0, -300.0);
    const qreal back = GENERATE(0.0, 1.0); // at once, or as fast as it came
    CAPTURE(delay, hz, ahead, back);
    Player player(delay, hz);
    auto frames = player.play(delay * 3 / 2, 2, [](int time) {
        return 1.0 * time;
    });
    CHECK(wrongWay(frames, 0) < 1e-6);
    const qreal turn = player.glide.position();
    const qreal from = back > 0 ? frames.back().pointer : turn + ahead;
    const int start = delay * 3 / 2;
    frames = player.play(delay * 4 + 400, 2, [&](int time) {
        const qreal way = turn + ahead - from;
        return from + std::clamp<qreal>(way, -(time - start), time - start);
    });
    CHECK(wrongWay(frames, turn) < 1e-6);
    CHECK(std::abs(frames.back().position - turn - ahead) < 1e-6);
}
