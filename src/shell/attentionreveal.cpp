// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "attentionreveal.h"

#include <QLoggingCategory>

#include <algorithm>
#include <chrono>

Q_LOGGING_CATEGORY(lcAttentionReveal, "krema.shell.attentionreveal", QtInfoMsg)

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

QStringList AttentionReveal::pendingApps() const
{
    return m_pendingApps;
}

void AttentionReveal::setDuration(int ms)
{
    if (m_durationTimer.interval() == ms) {
        return;
    }
    const bool wasUntilCleared = isUntilCleared();
    if (ms == 0) {
        m_durationTimer.stop();
    }
    // Restarts a running timer with the new time.
    m_durationTimer.setInterval(ms);
    if (ms == 0) {
        dropExpired();
        apply(true);
    } else if (wasUntilCleared) {
        startDuration();
    }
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
        const Entry known = m_entries.value(task.key);
        Entry entry = known;

        if (task.demanding && !known.demanding) {
            entry.seen = false;
            started = true;
            if (!m_inhibited && !known.repeatWindow.hasExpired()) {
                m_repeating = true;
            }
        } else if (!task.demanding && known.demanding) {
            entry.repeatWindow.setRemainingTime(kRepeatWindow);
        }
        entry.demanding = task.demanding;

        // Sources that are gone are forgotten; a new one starts at its first count.
        entry.unread.clear();
        for (auto it = task.unread.cbegin(); it != task.unread.cend(); ++it) {
            Unread unread = known.unread.value(it.key(), Unread{.count = it.value()});
            if (task.active) {
                // The user is in the app: its notifications are seen.
                unread.pending = false;
            } else if (it.value() > unread.count) {
                // Older messages may have been read since the pending ones came in.
                if (!unread.pending || unread.count < unread.baseline) {
                    unread.baseline = unread.count;
                    unread.pending = true;
                }
                started = true;
            }
            unread.count = it.value();
            entry.unread.insert(it.key(), unread);
        }

        entries.insert(task.key, entry);
    }

    m_entries = std::move(entries);
    if (isUntilCleared() || m_inhibited) {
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

bool AttentionReveal::Entry::isPending() const
{
    return (demanding && !seen) || std::any_of(unread.cbegin(), unread.cend(), [](const Unread &source) {
               return source.pending;
           });
}

bool AttentionReveal::isUntilCleared() const
{
    return m_durationTimer.interval() == 0;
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
        for (Unread &source : entry.unread) {
            source.pending = source.pending && source.count > source.baseline;
        }
    }
}

void AttentionReveal::markAllSeen()
{
    for (Entry &entry : m_entries) {
        entry.seen = true;
        for (Unread &source : entry.unread) {
            source.pending = false;
        }
    }
}

void AttentionReveal::startDuration()
{
    if (!isUntilCleared() && !m_inhibited && hasPending()) {
        m_durationTimer.start();
    }
}

void AttentionReveal::apply(bool linger)
{
    QStringList pendingApps;
    if (!m_inhibited) {
        for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
            if (it->isPending()) {
                pendingApps.append(it.key());
            }
        }
        pendingApps.sort();
    }
    if (m_pendingApps != pendingApps) {
        m_pendingApps = pendingApps;
        Q_EMIT pendingAppsChanged();
    }

    if (!m_pendingApps.isEmpty()) {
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
