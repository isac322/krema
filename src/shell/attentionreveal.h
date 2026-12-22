// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "models/attentiontracker.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace krema
{

/**
 * Decides when hidden docks are shown because an app wants attention.
 *
 * Fed with the attention state of every task; `revealing` is true while the
 * docks must be held shown. The docks show the same tasks, so one instance
 * serves all of them.
 *
 * An app starts an attention when it begins demanding it or when one of its
 * unread counts grows while its window is not active. The attention ends when it is
 * cleared, when it has been shown for the configured time (Hold::Duration), or
 * when the user hides the dock (dismiss()).
 */
class AttentionReveal : public QObject
{
    Q_OBJECT

public:
    /// Values of the AttentionRevealHold setting.
    enum class Hold {
        Duration = 0, ///< Show the dock for a fixed time per attention
        UntilCleared = 1, ///< Show the dock until every attention is cleared
    };

    explicit AttentionReveal(QObject *parent = nullptr);

    [[nodiscard]] bool isRevealing() const;

    /// Keys of the apps the docks are revealed for (TaskAttention::keyFor()).
    [[nodiscard]] QStringList pendingApps() const;

    void setHold(Hold hold);
    void setDuration(int ms);

    /// Do Not Disturb: nothing is revealed; what is still pending afterwards is.
    void setInhibited(bool inhibited);

    /// The current state of every task in the dock.
    void update(const QList<TaskAttention> &tasks);

    /// Forget everything (the feature was switched off).
    void reset();

    /// The user hid the dock: treat all current attention as seen.
    void dismiss();

Q_SIGNALS:
    void revealingChanged();
    void pendingAppsChanged();

private:
    /// One unread count of an app.
    struct Unread {
        int count = 0;
        /// Count before the unseen notifications came in.
        int baseline = 0;
        bool pending = false;
    };

    struct Entry {
        bool demanding = false;
        /// The current demand was already shown or dismissed.
        bool seen = false;
        QHash<QString, Unread> unread;
        /// Runs after a demand was cleared; a new one before it ends is a repeat.
        QDeadlineTimer repeatWindow{0};

        [[nodiscard]] bool isPending() const;
    };

    [[nodiscard]] bool hasPending() const;
    /// Forget notifications that are gone again. Only a running reveal with a
    /// set time outlives them.
    void dropExpired();
    void markAllSeen();
    void startDuration();
    /// Reveal or stop revealing for the current entries. @p linger keeps the
    /// dock shown a moment longer when nothing is pending anymore.
    void apply(bool linger);
    void setRevealing(bool revealing);

    QHash<QString, Entry> m_entries;
    Hold m_hold = Hold::Duration;
    bool m_inhibited = false;
    bool m_revealing = false;
    QStringList m_pendingApps;
    /// An app cleared and repeated its demand; reset when the reveal ends.
    bool m_repeating = false;
    QTimer m_durationTimer;
    QTimer m_lingerTimer;
};

} // namespace krema
