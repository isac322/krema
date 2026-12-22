// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

namespace krema
{

class DockModel;
class LauncherEntryTracker;
class NotificationTracker;

/// Attention state of one app in the dock.
struct TaskAttention {
    /// Identifies the app across model resets and launcher/window changes.
    QString key;
    /// Window demands attention, urgent launcher entry or tray NeedsAttention.
    bool demanding = false;
    /// The count DockItem.qml shows as a badge.
    int badgeCount = 0;
    /// False while badgeCount is still being read from the app or was hidden
    /// until now: such a count says nothing about new notifications.
    bool badgeSettled = true;
    /// One of the app's windows is the active window.
    bool active = false;
};

/**
 * Collects the attention state of all dock tasks from the same sources as
 * DockItem.qml: the task model, the LauncherEntry API, tray items, chat state
 * and unread notifications.
 *
 * Idle until enabled; then event-driven, with bursts merged into one update.
 */
class AttentionTracker : public QObject
{
    Q_OBJECT

public:
    AttentionTracker(DockModel *model, LauncherEntryTracker *launcherEntries, NotificationTracker *notifications, QObject *parent = nullptr);

    void setEnabled(bool enabled);

Q_SIGNALS:
    void updated(const QList<krema::TaskAttention> &tasks);

private:
    void connectSources();
    void scheduleUpdate();
    [[nodiscard]] QList<TaskAttention> collect();

    DockModel *m_model;
    LauncherEntryTracker *m_launcherEntries;
    NotificationTracker *m_notifications;
    /// Receiver of all source connections; exists while enabled.
    QObject *m_sources = nullptr;
    bool m_updateQueued = false;
    /// Tasks whose badge count was not readable in the last update.
    QSet<QString> m_unreadable;
};

} // namespace krema
