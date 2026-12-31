// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "pointerglide.h"

#include <qqml.h>

#include <algorithm>
#include <cmath>

namespace krema
{

void PointerGlide::registerType()
{
    [[maybe_unused]] static const int typeId = qmlRegisterType<PointerGlide>("com.bhyoo.krema", 1, 0, "PointerGlide");
}

qreal PointerGlide::position() const
{
    return m_position;
}

void PointerGlide::setPosition(qreal position)
{
    stop();
    m_velocity = 0;
    m_target = position;
    updateArriving();
    if (m_position != position) {
        m_position = position;
        Q_EMIT positionChanged();
    }
}

int PointerGlide::delay() const
{
    return m_delay;
}

void PointerGlide::setDelay(int delay)
{
    if (m_delay == delay) {
        return;
    }
    m_delay = delay;
    Q_EMIT delayChanged();
    if (m_delay <= 0 && state() == Running) {
        setPosition(m_target);
    }
}

bool PointerGlide::isArriving() const
{
    return m_arriving;
}

void PointerGlide::moveTo(qreal target)
{
    if (m_delay <= 0) {
        setPosition(target);
        return;
    }
    m_target = target;
    m_timeLeft = m_delay;
    if (state() != Running) {
        m_velocity = 0;
        m_lastTime = 0;
        start();
    }
    updateArriving();
}

void PointerGlide::translate(qreal distance)
{
    m_target += distance;
    m_position += distance;
    Q_EMIT positionChanged();
}

int PointerGlide::duration() const
{
    return -1; // until it has arrived
}

void PointerGlide::updateCurrentTime(int currentTime)
{
    const int elapsed = currentTime - m_lastTime;
    m_lastTime = currentTime;
    if (state() != Running || elapsed <= 0) {
        return;
    }
    if (elapsed >= m_timeLeft) {
        setPosition(m_target);
        return;
    }

    // Even acceleration, then the same deceleration to a stop at the target
    // when the time is up. More speed than a plain deceleration can take off on
    // the way, or speed away from the target, is dropped.
    const qreal direction = m_target < m_position ? -1 : 1;
    const qreal way = std::abs(m_target - m_position);
    const qreal time = m_timeLeft;
    const qreal speed = std::clamp(m_velocity * direction, 0.0, 2 * way / time);
    const qreal rest = way - speed * time / 2;
    const qreal acceleration = way > 0 ? 2 * (rest + std::hypot(rest, speed * time / 2)) / (time * time) : 0;
    const qreal turn = acceleration > 0 ? (time - speed / acceleration) / 2 : 0;

    m_timeLeft -= elapsed;
    const qreal moved = elapsed < turn ? (speed + acceleration * elapsed / 2) * elapsed : way - acceleration * m_timeLeft * m_timeLeft / 2;
    m_velocity = direction * (elapsed < turn ? speed + acceleration * elapsed : acceleration * m_timeLeft);
    updateArriving();
    if (moved > 0) {
        m_position += direction * std::min(moved, way);
        Q_EMIT positionChanged();
    }
}

void PointerGlide::updateArriving()
{
    const bool arriving = state() == Running && m_timeLeft <= kArrivingTime;
    if (m_arriving != arriving) {
        m_arriving = arriving;
        Q_EMIT arrivingChanged();
    }
}

} // namespace krema
