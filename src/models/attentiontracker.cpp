// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "attentiontracker.h"

#include "dockmodel.h"
#include "launcherentrytracker.h"
#include "notificationtracker.h"
#include "taskbackend.h"

#include <algorithm>

namespace krema
{

AttentionTracker::AttentionTracker(DockModel *model, LauncherEntryTracker *launcherEntries, NotificationTracker *notifications, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_launcherEntries(launcherEntries)
    , m_notifications(notifications)
{
}

void AttentionTracker::setEnabled(bool enabled)
{
    if (enabled == (m_sources != nullptr)) {
        return;
    }
    if (enabled) {
        connectSources();
        scheduleUpdate();
    } else {
        delete m_sources;
        m_sources = nullptr;
    }
}

void AttentionTracker::connectSources()
{
    m_sources = new QObject(this);
    const auto schedule = [this]() {
        scheduleUpdate();
    };

    const QAbstractItemModel *tasksModel = m_model->tasksModel();
    connect(tasksModel, &QAbstractItemModel::rowsInserted, m_sources, schedule);
    connect(tasksModel, &QAbstractItemModel::rowsRemoved, m_sources, schedule);
    connect(tasksModel, &QAbstractItemModel::modelReset, m_sources, schedule);
    connect(tasksModel, &QAbstractItemModel::dataChanged, m_sources, [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
        const auto &taskRoles = tasks::roles();
        const auto isRelevant = [&taskRoles](int role) {
            return role == taskRoles.IsDemandingAttention || role == taskRoles.IsActive || role == taskRoles.AppId || role == taskRoles.LauncherUrlWithoutIcon;
        };
        if (roles.isEmpty() || std::any_of(roles.cbegin(), roles.cend(), isRelevant)) {
            scheduleUpdate();
        }
    });
    connect(m_model, &DockModel::chatStateRevisionChanged, m_sources, schedule);
    connect(m_launcherEntries, &LauncherEntryTracker::revisionChanged, m_sources, schedule);
    connect(m_notifications, &NotificationTracker::revisionChanged, m_sources, schedule);
}

void AttentionTracker::scheduleUpdate()
{
    if (m_updateQueued) {
        return;
    }
    m_updateQueued = true;
    QMetaObject::invokeMethod(
        this,
        [this]() {
            m_updateQueued = false;
            if (m_sources) {
                Q_EMIT updated(collect());
            }
        },
        Qt::QueuedConnection);
}

QList<TaskAttention> AttentionTracker::collect()
{
    const auto &roles = tasks::roles();
    const auto taskModel = m_model->tasks();
    const int rows = taskModel.rowCount();

    QList<TaskAttention> result;
    result.reserve(rows);
    QSet<QString> unreadable;
    for (int row = 0; row < rows; ++row) {
        const QModelIndex index = taskModel.index(row, 0);
        const QUrl launcherUrl = index.data(roles.LauncherUrlWithoutIcon).toUrl();
        const QString appId = index.data(roles.AppId).toString();

        TaskAttention task;
        task.key = launcherUrl.isEmpty() ? appId : launcherUrl.toString();
        task.active = index.data(roles.IsActive).toBool();
        task.demanding = index.data(roles.IsDemandingAttention).toBool() || m_launcherEntries->urgent(launcherUrl) || m_notifications->sniNeedsAttention(appId);

        // Same precedence as DockItem.qml's _badgeCount.
        bool readable = true;
        if (m_launcherEntries->countVisible(launcherUrl)) {
            task.badgeCount = m_launcherEntries->count(launcherUrl);
        } else if (m_notifications->badgesEnabled(appId)) {
            const int mentions = std::max(m_model->taskChatMentionCount(row), m_notifications->sniChatMentionCount(appId));
            task.badgeCount = mentions > 0 ? mentions : m_notifications->unreadCount(appId);
            readable = !m_notifications->isChatStateLoading(appId);
        } else {
            readable = false;
        }
        if (!readable) {
            unreadable.insert(task.key);
        }
        // The first readable count is the starting point as well.
        task.badgeSettled = readable && !m_unreadable.contains(task.key);

        // Without grouping an app has several rows; they count as one.
        const auto same = std::find_if(result.begin(), result.end(), [&task](const TaskAttention &other) {
            return other.key == task.key;
        });
        if (same == result.end()) {
            result.append(task);
        } else {
            same->demanding |= task.demanding;
            same->active |= task.active;
            same->badgeCount = std::max(same->badgeCount, task.badgeCount);
            same->badgeSettled &= task.badgeSettled;
        }
    }
    m_unreadable = std::move(unreadable);
    return result;
}

} // namespace krema
