// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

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
    /// Unread counts by source. A source is absent while its count is unknown
    /// or hidden by Plasma's badge settings;
    /// the first known count is not news, only growth after it is.
    QHash<QString, int> unread;
    /// One of the app's windows is the active window.
    bool active = false;

    [[nodiscard]] static QString keyFor(const QUrl &launcherUrl, const QString &appId)
    {
        return launcherUrl.isEmpty() ? appId : launcherUrl.toString();
    }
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
    [[nodiscard]] QList<TaskAttention> collect() const;

    DockModel *m_model;
    LauncherEntryTracker *m_launcherEntries;
    NotificationTracker *m_notifications;
    /// Receiver of all source connections; exists while enabled.
    QObject *m_sources = nullptr;
    bool m_updateQueued = false;
};

} // namespace krema
