// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "attentionreveal.h"

#include <QLoggingCategory>

#include <algorithm>
#include <chrono>

Q_LOGGING_CATEGORY(lcAttentionReveal, "krema.shell.attentionreveal")

namespace krema
{

using namespace std::chrono_literals;

namespace
{
// Time the dock stays after the last attention was cleared, so that it does not
// vanish the instant the user switches to the app.
constexpr auto kLinger = 1s;
// An app that withdraws and repeats its demand within this time would make the
// dock slide in and out; the dock then stays until the app is quiet this long.
constexpr auto kRepeatWindow = 5s;
} // namespace

AttentionReveal::AttentionReveal(QObject *parent)
    : QObject(parent)
{
    m_durationTimer.setSingleShot(true);
    m_durationTimer.setInterval(5s);
    connect(&m_durationTimer, &QTimer::timeout, this, [this]() {
        // Already cleared: the linger timer ends the reveal.
        if (hasPending()) {
            markAllSeen();
            apply(false);
        }
    });

    m_lingerTimer.setSingleShot(true);
    connect(&m_lingerTimer, &QTimer::timeout, this, [this]() {
        setRevealing(false);
    });
}

bool AttentionReveal::isRevealing() const
{
    return m_revealing;
}

void AttentionReveal::setHold(Hold hold)
{
    if (m_hold == hold) {
        return;
    }
    m_hold = hold;
    if (hold == Hold::Duration) {
        startDuration();
    } else {
        m_durationTimer.stop();
        dropExpired();
        apply(true);
    }
}

void AttentionReveal::setDuration(int ms)
{
    if (m_durationTimer.interval() == ms) {
        return;
    }
    // setInterval() restarts a running timer with the new time.
    m_durationTimer.setInterval(ms);
}

void AttentionReveal::setInhibited(bool inhibited)
{
    if (m_inhibited == inhibited) {
        return;
    }
    m_inhibited = inhibited;
    dropExpired();
    startDuration();
    apply(false);
}

void AttentionReveal::update(const QList<TaskAttention> &tasks)
{
    QHash<QString, Entry> entries;
    entries.reserve(tasks.size());
    bool started = false;

    for (const TaskAttention &task : tasks) {
        const auto known = m_entries.constFind(task.key);
        Entry entry;
        if (known != m_entries.cend()) {
            entry = *known;
        }
        if (known == m_entries.cend() || !task.badgeSettled) {
            // A badge that comes with a new task, or that is still being read
            // from the app, is not news.
            entry.count = task.badgeCount;
        }

        if (task.demanding && !entry.demanding) {
            entry.seen = false;
            started = true;
            if (!m_inhibited && !entry.repeatWindow.hasExpired()) {
                m_repeating = true;
            }
        } else if (!task.demanding && entry.demanding) {
            entry.repeatWindow.setRemainingTime(kRepeatWindow);
        }
        entry.demanding = task.demanding;

        if (task.active) {
            // The user is in the app: its notifications are seen.
            entry.countPending = false;
        } else if (task.badgeCount > entry.count) {
            if (!entry.countPending) {
                entry.baseline = entry.count;
                entry.countPending = true;
            }
            started = true;
        }
        entry.count = task.badgeCount;

        entries.insert(task.key, entry);
    }

    m_entries = std::move(entries);
    if (m_hold == Hold::UntilCleared || m_inhibited) {
        dropExpired();
    }
    if (started) {
        startDuration();
    }
    apply(true);
}

void AttentionReveal::reset()
{
    m_entries.clear();
    apply(false);
}

void AttentionReveal::dismiss()
{
    markAllSeen();
    apply(false);
}

bool AttentionReveal::hasPending() const
{
    return std::any_of(m_entries.cbegin(), m_entries.cend(), [](const Entry &entry) {
        return entry.isPending();
    });
}

void AttentionReveal::dropExpired()
{
    for (Entry &entry : m_entries) {
        if (entry.isExpired()) {
            entry.countPending = false;
        }
    }
}

void AttentionReveal::markAllSeen()
{
    for (Entry &entry : m_entries) {
        entry.seen = true;
        entry.countPending = false;
    }
}

void AttentionReveal::startDuration()
{
    if (m_hold == Hold::Duration && !m_inhibited && hasPending()) {
        m_durationTimer.start();
    }
}

void AttentionReveal::apply(bool linger)
{
    if (!m_inhibited && hasPending()) {
        m_lingerTimer.stop();
        setRevealing(true);
        return;
    }

    m_durationTimer.stop();
    if (!m_revealing) {
        return;
    }
    if (!linger) {
        setRevealing(false);
    } else if (!m_lingerTimer.isActive()) {
        m_lingerTimer.start(m_repeating ? kRepeatWindow : kLinger);
    }
}

void AttentionReveal::setRevealing(bool revealing)
{
    if (!revealing) {
        m_lingerTimer.stop();
        m_repeating = false;
    }
    if (m_revealing == revealing) {
        return;
    }
    m_revealing = revealing;
    qCDebug(lcAttentionReveal) << "Revealing docks for attention:" << revealing;
    Q_EMIT revealingChanged();
}

} // namespace krema
