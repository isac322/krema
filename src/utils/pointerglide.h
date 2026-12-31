// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractAnimation>

namespace krema
{

/// A position that glides after a moving target and arrives `delay` ms after
/// the target stopped. It speeds up and slows down evenly and keeps its speed
/// when the target moves on, like QML's SmoothedAnimation. That one jumps back
/// when a target turns around to just ahead of it, and overshoots one that
/// turns back past it; this one never moves away from the target or past it.
class PointerGlide : public QAbstractAnimation
{
    Q_OBJECT
    /// Writing it places the position at once and ends a glide.
    Q_PROPERTY(qreal position READ position WRITE setPosition NOTIFY positionChanged)
    /// Setting it to 0 ends a glide at the target.
    Q_PROPERTY(int delay READ delay WRITE setDelay NOTIFY delayChanged)
    /// Under way, and at the target within kArrivingTime.
    Q_PROPERTY(bool arriving READ isArriving NOTIFY arrivingChanged)

public:
    /// About the time from deciding to press to the press itself.
    static constexpr int kArrivingTime = 200;

    using QAbstractAnimation::QAbstractAnimation;

    /// Makes the QML type known. Call it before QML that uses it is loaded.
    static void registerType();

    [[nodiscard]] qreal position() const;
    void setPosition(qreal position);
    [[nodiscard]] int delay() const;
    void setDelay(int delay);
    [[nodiscard]] bool isArriving() const;
    Q_INVOKABLE void moveTo(qreal target);
    /// Moves the position and the target alike; a glide goes on as before.
    Q_INVOKABLE void translate(qreal distance);

    [[nodiscard]] int duration() const override;

Q_SIGNALS:
    void positionChanged();
    void delayChanged();
    void arrivingChanged();

protected:
    void updateCurrentTime(int currentTime) override;

private:
    void updateArriving();

    qreal m_position = 0;
    qreal m_target = 0;
    qreal m_velocity = 0; // per ms
    int m_delay = 0;
    int m_timeLeft = 0;
    int m_lastTime = 0;
    bool m_arriving = false;
};

} // namespace krema
