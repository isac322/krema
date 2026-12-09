// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockitemsmodel.h"

#include "recentappsmodel.h"
#include "sectionitemsmodel.h"
#include "taskbackend.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QMetaObject>
#include <QSet>
#include <QUrl>

#include <algorithm>

namespace krema
{

namespace
{
int resolveTaskRole(const QAbstractItemModel *tasks, const QByteArray &pascalName, const QByteArray &camelName, int fallbackRole)
{
    if (!tasks) {
        return -1;
    }
    const QHash<int, QByteArray> names = tasks->roleNames();
    int role = names.key(pascalName, -1);
    if (role < 0) {
        role = names.key(camelName, -1);
    }
    return role >= 0 ? role : fallbackRole;
}
} // namespace

DockItemsModel::DockItemsModel(QAbstractItemModel *tasks, QAbstractItemModel *recents, QAbstractItemModel *sections, QObject *parent)
    : QAbstractListModel(parent)
    , m_tasks(tasks)
    , m_recents(recents)
    , m_sections(sections)
{
    m_unifiedActive = isUnifiedMiddleMode();
    for (QAbstractItemModel *source : {tasks, recents, sections}) {
        if (source) {
            connectSource(source);
        }
    }
    if (m_tasks && m_tasks->metaObject()->indexOfSignal("launcherListChanged()") >= 0) {
        tasks::connectSignal(m_tasks, "launcherListChanged", this, [this]() {
            if (m_unifiedActive) {
                rebuildUnified();
            }
        });
    }
    if (m_recents && m_recents->metaObject()->indexOfSignal("enabledChanged()") >= 0) {
        tasks::connectSignal(m_recents, "enabledChanged", this, [this]() {
            syncUnifiedMode();
        });
    }
    if (m_recents && m_recents->metaObject()->indexOfSignal("excludedAppsChanged()") >= 0) {
        tasks::connectSignal(m_recents, "excludedAppsChanged", this, [this]() {
            if (m_unifiedActive) {
                rebuildUnified();
            }
        });
    }
    if (m_unifiedActive) {
        m_rebuilding = true;
        m_entries = buildUnifiedEntries();
        m_rebuilding = false;
    }
    m_lastTaskCount = taskCount();
    m_lastRecentCount = recentCount();
    m_lastSectionCount = sectionCount();
}

bool DockItemsModel::isUnifiedMiddleMode() const
{
    return m_recents && m_recents->property("enabled").toBool();
}

int DockItemsModel::taskCount() const
{
    if (m_unifiedActive) {
        return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) {
            return e.source == Source::Tasks;
        }));
    }
    return m_tasks ? m_tasks->rowCount() : 0;
}

int DockItemsModel::recentCount() const
{
    if (m_unifiedActive) {
        return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) {
            return e.source == Source::Recents;
        }));
    }
    return m_recents ? m_recents->rowCount() : 0;
}

int DockItemsModel::pinnedCount() const
{
    if (!m_unifiedActive) {
        return -1;
    }
    return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) {
        return e.source == Source::Tasks && e.isPinned;
    }));
}

int DockItemsModel::sectionCount() const
{
    if (m_unifiedActive) {
        return static_cast<int>(std::count_if(m_entries.cbegin(), m_entries.cend(), [](const Entry &e) {
            return e.source == Source::Sections;
        }));
    }
    return m_sections ? m_sections->rowCount() : 0;
}

int DockItemsModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return m_unifiedActive ? static_cast<int>(m_entries.size()) : (taskCount() + recentCount() + sectionCount());
}

bool DockItemsModel::isTaskRow(int row) const
{
    if (row < 0 || row >= rowCount()) {
        return false;
    }
    if (m_unifiedActive) {
        return m_entries.at(row).source == Source::Tasks;
    }
    return row < taskCount();
}

int DockItemsModel::taskRow(int row) const
{
    if (!isTaskRow(row)) {
        return -1;
    }
    return m_unifiedActive ? m_entries.at(row).sourceRow : row;
}

int DockItemsModel::dockRowForTask(int taskRow) const
{
    if (taskRow < 0 || !m_tasks || taskRow >= m_tasks->rowCount()) {
        return -1;
    }
    if (!m_unifiedActive) {
        return taskRow;
    }
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).source == Source::Tasks && m_entries.at(i).sourceRow == taskRow) {
            return i;
        }
    }
    return -1;
}

bool DockItemsModel::isRecentRow(int row) const
{
    if (row < 0 || row >= rowCount()) {
        return false;
    }
    if (m_unifiedActive) {
        return m_entries.at(row).source == Source::Recents;
    }
    return row >= taskCount() && row < taskCount() + recentCount();
}

int DockItemsModel::recentRow(int row) const
{
    if (!isRecentRow(row)) {
        return -1;
    }
    return m_unifiedActive ? m_entries.at(row).sourceRow : (row - taskCount());
}

bool DockItemsModel::isSectionRow(int row) const
{
    if (row < 0 || row >= rowCount()) {
        return false;
    }
    if (m_unifiedActive) {
        return m_entries.at(row).source == Source::Sections;
    }
    return row >= taskCount() + recentCount() && row < rowCount();
}

int DockItemsModel::sectionRow(int row) const
{
    if (!isSectionRow(row)) {
        return -1;
    }
    return m_unifiedActive ? m_entries.at(row).sourceRow : (row - taskCount() - recentCount());
}

std::pair<QAbstractItemModel *, int> DockItemsModel::sourceRow(int row) const
{
    if (m_unifiedActive) {
        const Entry &entry = m_entries.at(row);
        switch (entry.source) {
        case Source::Tasks:
            return {m_tasks, entry.sourceRow};
        case Source::Recents:
            return {m_recents, entry.sourceRow};
        case Source::Sections:
            return {m_sections, entry.sourceRow};
        }
    }
    const int tasks = taskCount();
    if (row < tasks) {
        return {m_tasks, row};
    }
    const int recents = recentCount();
    if (row < tasks + recents) {
        return {m_recents, row - tasks};
    }
    return {m_sections, row - tasks - recents};
}

QVariant DockItemsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const auto [source, row] = sourceRow(index.row());
    return source ? source->data(source->index(row, 0), role) : QVariant();
}

QHash<int, QByteArray> DockItemsModel::roleNames() const
{
    QHash<int, QByteArray> names;
    if (m_tasks) {
        names = m_tasks->roleNames();
    }
    for (const QAbstractItemModel *source : {m_recents.data(), m_sections.data()}) {
        if (!source) {
            continue;
        }
        const QHash<int, QByteArray> extraNames = source->roleNames();
        for (auto it = extraNames.cbegin(); it != extraNames.cend(); ++it) {
            names.insert(it.key(), it.value());
        }
    }
    return names;
}

int DockItemsModel::offsetOf(const QAbstractItemModel *source) const
{
    if (source == m_tasks) {
        return 0;
    }
    if (source == m_recents) {
        return taskCount();
    }
    return taskCount() + recentCount();
}

int DockItemsModel::taskUrlRole() const
{
    return resolveTaskRole(m_tasks,
                           QByteArrayLiteral("LauncherUrlWithoutIcon"),
                           QByteArrayLiteral("launcherUrlWithoutIcon"),
                           tasks::roles().LauncherUrlWithoutIcon);
}

int DockItemsModel::taskAppIdRole() const
{
    return resolveTaskRole(m_tasks, QByteArrayLiteral("AppId"), QByteArrayLiteral("appId"), tasks::roles().AppId);
}

int DockItemsModel::taskAppPidRole() const
{
    return resolveTaskRole(m_tasks, QByteArrayLiteral("AppPid"), QByteArrayLiteral("appPid"), tasks::roles().AppPid);
}

int DockItemsModel::taskPinnedRole() const
{
    return resolveTaskRole(m_tasks, QByteArrayLiteral("IsLauncher"), QByteArrayLiteral("isLauncher"), tasks::roles().IsLauncher);
}

bool DockItemsModel::isTaskRowPinned(int row, const QUrl &url) const
{
    if (!m_tasks || row < 0 || row >= m_tasks->rowCount()) {
        return false;
    }
    if (url.isValid() && m_tasks->metaObject()->indexOfMethod("launcherPosition(QUrl)") >= 0) {
        return tasks::TasksModel(m_tasks).launcherPosition(url) != -1;
    }
    const int pinnedRole = taskPinnedRole();
    return pinnedRole >= 0 && m_tasks->index(row, 0).data(pinnedRole).toBool();
}

QString DockItemsModel::taskKey(int row) const
{
    if (!m_tasks || row < 0 || row >= m_tasks->rowCount()) {
        return {};
    }
    const QModelIndex idx = m_tasks->index(row, 0);
    const int urlRole = taskUrlRole();
    const QUrl url = urlRole >= 0 ? idx.data(urlRole).toUrl() : QUrl();
    if (url.isValid()) {
        return url.toString();
    }
    return QStringLiteral("display:") + idx.data(Qt::DisplayRole).toString();
}

int DockItemsModel::dockRowForSource(const QAbstractItemModel *source, int srcRow) const
{
    if (!m_unifiedActive) {
        return srcRow + offsetOf(source);
    }
    Source wanted = Source::Sections;
    if (source == m_tasks) {
        wanted = Source::Tasks;
    } else if (source == m_recents) {
        wanted = Source::Recents;
    }
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).source == wanted && m_entries.at(i).sourceRow == srcRow) {
            return i;
        }
    }
    return -1;
}

QList<DockItemsModel::Entry> DockItemsModel::buildUnifiedEntries()
{
    auto *recentModel = qobject_cast<RecentAppsModel *>(m_recents.data());
    if (recentModel) {
        recentModel->syncFromTasks();
    } else if (m_recents && m_recents->metaObject()->indexOfMethod("syncFromTasks()") >= 0) {
        QMetaObject::invokeMethod(m_recents, "syncFromTasks");
    }

    const auto canonicalize = [](const QUrl &rawUrl) -> QUrl {
        const QUrl out = RecentAppsModel::canonicalUrl(rawUrl);
        return out.isValid() ? out : rawUrl;
    };

    QList<Entry> pinnedEntries;
    QSet<QString> pinnedMiddleKeys;
    QList<Entry> middleCandidates;
    QHash<QString, int> taskOcc;

    if (m_tasks) {
        const int urlRole = taskUrlRole();
        const int appIdRole = taskAppIdRole();
        const int appPidRole = taskAppPidRole();
        const int windowRole = resolveTaskRole(m_tasks, QByteArrayLiteral("IsWindow"), QByteArrayLiteral("isWindow"), tasks::roles().IsWindow);
        const int startupRole = resolveTaskRole(m_tasks, QByteArrayLiteral("IsStartup"), QByteArrayLiteral("isStartup"), tasks::roles().IsStartup);
        for (int row = 0; row < m_tasks->rowCount(); ++row) {
            const QModelIndex idx = m_tasks->index(row, 0);
            const QUrl rawUrl = urlRole >= 0 ? idx.data(urlRole).toUrl() : QUrl();
            const QUrl url = canonicalize(rawUrl);
            const QString appId = appIdRole >= 0 ? idx.data(appIdRole).toString() : QString();
            const bool isOwnProcess = QCoreApplication::instance()
                && ((appPidRole >= 0 && idx.data(appPidRole).toLongLong() == QCoreApplication::applicationPid())
                    || (rawUrl.isLocalFile() && !QCoreApplication::applicationFilePath().isEmpty()
                        && QFileInfo(rawUrl.toLocalFile()).canonicalFilePath() == QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath()));
            const QString base =
                url.isValid() ? url.toString() : (!appId.isEmpty() ? appId : (QStringLiteral("display:") + idx.data(Qt::DisplayRole).toString()));
            const int occ = taskOcc[base]++;
            if (isTaskRowPinned(row, rawUrl) || (url != rawUrl && isTaskRowPinned(row, url))) {
                pinnedMiddleKeys.insert(QStringLiteral("M:") + base + QStringLiteral("#") + QString::number(occ));
                pinnedEntries.append({Source::Tasks, row, true, QStringLiteral("P:") + base + QStringLiteral("#") + QString::number(occ)});
            } else {
                const bool isStartupOnly = (startupRole >= 0 && idx.data(startupRole).toBool()) && (windowRole >= 0 && !idx.data(windowRole).toBool());
                if (isStartupOnly) {
                    continue;
                }
                bool excluded = false;
                if (m_recents) {
                    if (url.isValid() && m_recents->metaObject()->indexOfMethod("isExcluded(QUrl)") >= 0) {
                        QMetaObject::invokeMethod(m_recents, "isExcluded", Q_RETURN_ARG(bool, excluded), Q_ARG(QUrl, url));
                    }
                    if (!excluded && !appId.isEmpty() && m_recents->metaObject()->indexOfMethod("isExcludedAppId(QString)") >= 0) {
                        QMetaObject::invokeMethod(m_recents, "isExcludedAppId", Q_RETURN_ARG(bool, excluded), Q_ARG(QString, appId));
                    }
                    if (!excluded && isOwnProcess && !QGuiApplication::desktopFileName().isEmpty()
                        && m_recents->metaObject()->indexOfMethod("isExcludedAppId(QString)") >= 0) {
                        QMetaObject::invokeMethod(m_recents,
                                                  "isExcludedAppId",
                                                  Q_RETURN_ARG(bool, excluded),
                                                  Q_ARG(QString, QGuiApplication::desktopFileName()));
                    }
                }
                if (!excluded) {
                    const QString mKey = QStringLiteral("M:") + base + QStringLiteral("#") + QString::number(occ);
                    middleCandidates.append({Source::Tasks, row, false, mKey});
                }
            }
        }
    }

    if (m_recents) {
        const int secUrlRole = m_recents->roleNames().key(QByteArrayLiteral("SectionUrl"), SectionItemsModel::SectionUrlRole);
        QSet<QString> runningMiddleKeys;
        for (const Entry &e : middleCandidates) {
            runningMiddleKeys.insert(e.key);
        }
        for (int row = 0; row < m_recents->rowCount(); ++row) {
            const QUrl url = canonicalize(m_recents->index(row, 0).data(secUrlRole).toUrl());
            const QString base = url.isValid() ? url.toString() : (QStringLiteral("recent:") + m_recents->index(row, 0).data(Qt::DisplayRole).toString());
            const QString mKey = QStringLiteral("M:") + base + QStringLiteral("#0");
            if (!runningMiddleKeys.contains(mKey) && !pinnedMiddleKeys.contains(mKey)) {
                middleCandidates.append({Source::Recents, row, false, mKey});
            }
        }
    }

    QHash<QString, Entry> activeMiddle;
    for (const Entry &e : middleCandidates) {
        activeMiddle.insert(e.key, e);
    }

    // When backed by RecentAppsModel, use its single source of truth (sectionOrder)
    // so Section 2 order can never diverge from open/close tracking.
    QStringList nextOrder;
    if (recentModel) {
        const QStringList sectionKeys = recentModel->sectionOrder();
        for (const QString &base : sectionKeys) {
            const QString key = QStringLiteral("M:") + base + QStringLiteral("#0");
            if (!pinnedMiddleKeys.contains(key) && activeMiddle.contains(key) && !nextOrder.contains(key)) {
                nextOrder.append(key);
            }
        }
        for (const Entry &e : middleCandidates) {
            if (!nextOrder.contains(e.key)) {
                nextOrder.append(e.key);
            }
        }
    } else {
        for (const QString &key : std::as_const(m_middleOrder)) {
            if (!pinnedMiddleKeys.contains(key) && activeMiddle.contains(key)) {
                nextOrder.append(key);
            }
        }
        for (const Entry &e : middleCandidates) {
            if (!nextOrder.contains(e.key)) {
                nextOrder.append(e.key);
            }
        }
    }
    m_middleOrder = nextOrder;

    QList<Entry> result = std::move(pinnedEntries);
    for (const QString &key : std::as_const(m_middleOrder)) {
        auto it = activeMiddle.constFind(key);
        if (it != activeMiddle.cend()) {
            result.append(it.value());
        }
    }

    if (m_sections) {
        const int kindRole = m_sections->roleNames().key(QByteArrayLiteral("ItemKind"), SectionItemsModel::ItemKindRole);
        const int urlRole = m_sections->roleNames().key(QByteArrayLiteral("SectionUrl"), SectionItemsModel::SectionUrlRole);
        QHash<QString, int> secOcc;
        for (int row = 0; row < m_sections->rowCount(); ++row) {
            const QModelIndex idx = m_sections->index(row, 0);
            const QString base = QString::number(idx.data(kindRole).toInt()) + QLatin1Char(':') + idx.data(urlRole).toString() + QLatin1Char(':')
                + idx.data(Qt::DisplayRole).toString();
            const int occ = secOcc[base]++;
            result.append({Source::Sections, row, false, QStringLiteral("S:") + base + QStringLiteral("#") + QString::number(occ)});
        }
    }
    return result;
}

void DockItemsModel::applyUnifiedEntries(const QList<Entry> &entries)
{
    QStringList wanted;
    wanted.reserve(entries.size());
    for (const Entry &e : entries) {
        wanted.append(e.key);
    }

    QHash<QString, QString> pushedOutIcons;
    if (auto *recentModel = qobject_cast<RecentAppsModel *>(m_recents.data())) {
        pushedOutIcons = recentModel->takePushedOutIcons();
    }

    for (int row = static_cast<int>(m_entries.size()) - 1; row >= 0; --row) {
        const QString &entryKey = m_entries.at(row).key;
        if (!wanted.contains(entryKey)) {
            if (!pushedOutIcons.isEmpty() && entryKey.startsWith(QLatin1String("M:")) && entryKey.endsWith(QLatin1String("#0"))) {
                const QString baseKey = entryKey.mid(2, entryKey.size() - 4);
                const auto it = pushedOutIcons.constFind(baseKey);
                if (it != pushedOutIcons.cend()) {
                    Q_EMIT itemPushedOut(row, it.value());
                }
            }
            beginRemoveRows({}, row, row);
            m_entries.removeAt(row);
            endRemoveRows();
        }
    }
    for (int row = 0; row < entries.size(); ++row) {
        if (row < m_entries.size() && m_entries.at(row).key == wanted.at(row)) {
            continue;
        }
        int from = -1;
        for (int later = row + 1; later < m_entries.size(); ++later) {
            if (m_entries.at(later).key == wanted.at(row)) {
                from = later;
                break;
            }
        }
        if (from >= 0) {
            beginMoveRows({}, from, from, {}, row);
            m_entries.move(from, row);
            endMoveRows();
        } else {
            beginInsertRows({}, row, row);
            m_entries.insert(row, entries.at(row));
            endInsertRows();
        }
    }
    for (int row = 0; row < entries.size(); ++row) {
        const Entry &now = entries.at(row);
        Entry &old = m_entries[row];
        // The source row may hold another item now even when the entry kept
        // its key and row (see markShifted()).
        const bool shifted = now.sourceRow >= m_shiftedFrom.at(static_cast<std::size_t>(now.source));
        if (old.source != now.source || old.sourceRow != now.sourceRow || old.isPinned != now.isPinned || shifted) {
            old = now;
            const QModelIndex idx = index(row, 0);
            Q_EMIT dataChanged(idx, idx);
        }
    }
}

void DockItemsModel::rebuildUnified()
{
    if (!m_unifiedActive || m_rebuilding) {
        return;
    }
    m_rebuilding = true;
    applyUnifiedEntries(buildUnifiedEntries());
    m_shiftedFrom.fill(NotShifted);
    m_rebuilding = false;
    const int tc = taskCount();
    const int rc = recentCount();
    const int sc = sectionCount();
    if (tc != m_lastTaskCount || rc != m_lastRecentCount || sc != m_lastSectionCount) {
        m_lastTaskCount = tc;
        m_lastRecentCount = rc;
        m_lastSectionCount = sc;
        Q_EMIT countsChanged();
    }
}

void DockItemsModel::markShifted(const QAbstractItemModel *source, int firstRow)
{
    Source which = Source::Sections;
    if (source == m_tasks) {
        which = Source::Tasks;
    } else if (source == m_recents) {
        which = Source::Recents;
    }
    int &from = m_shiftedFrom.at(static_cast<std::size_t>(which));
    from = std::min(from, std::max(0, firstRow));
}

void DockItemsModel::syncUnifiedMode()
{
    const bool next = isUnifiedMiddleMode();
    if (next == m_unifiedActive) {
        return;
    }
    beginResetModel();
    m_unifiedActive = next;
    m_middleOrder.clear();
    m_shiftedFrom.fill(NotShifted);
    if (m_unifiedActive) {
        m_rebuilding = true;
        m_entries = buildUnifiedEntries();
        m_rebuilding = false;
    } else {
        m_entries.clear();
    }
    endResetModel();
    m_lastTaskCount = taskCount();
    m_lastRecentCount = recentCount();
    m_lastSectionCount = sectionCount();
    Q_EMIT countsChanged();
}

void DockItemsModel::connectSource(QAbstractItemModel *source)
{
    // Only top-level changes are mirrored; window-group children are not rows
    // here. The section offset is read in the AboutToBe* handlers, before the
    // source applies its change, as begin*Rows() requires.
    connect(source, &QAbstractItemModel::rowsAboutToBeInserted, this, [this, source](const QModelIndex &parent, int first, int last) {
        if (parent.isValid() || m_unifiedActive) {
            return;
        }
        const int offset = offsetOf(source);
        beginInsertRows({}, first + offset, last + offset);
    });
    connect(source, &QAbstractItemModel::rowsInserted, this, [this, source](const QModelIndex &parent, int first) {
        if (parent.isValid()) {
            return;
        }
        if (m_unifiedActive) {
            markShifted(source, first);
            rebuildUnified();
            return;
        }
        endInsertRows();
        Q_EMIT countsChanged();
    });
    connect(source, &QAbstractItemModel::rowsAboutToBeRemoved, this, [this, source](const QModelIndex &parent, int first, int last) {
        if (parent.isValid() || m_unifiedActive) {
            return;
        }
        const int offset = offsetOf(source);
        beginRemoveRows({}, first + offset, last + offset);
    });
    connect(source, &QAbstractItemModel::rowsRemoved, this, [this, source](const QModelIndex &parent, int first) {
        if (parent.isValid()) {
            return;
        }
        if (m_unifiedActive) {
            markShifted(source, first);
            rebuildUnified();
            return;
        }
        endRemoveRows();
        Q_EMIT countsChanged();
    });
    connect(source,
            &QAbstractItemModel::rowsAboutToBeMoved,
            this,
            [this, source](const QModelIndex &srcParent, int first, int last, const QModelIndex &dstParent, int dest) {
                if (srcParent.isValid() || dstParent.isValid() || m_unifiedActive) {
                    return;
                }
                const int offset = offsetOf(source);
                beginMoveRows({}, first + offset, last + offset, {}, dest + offset);
            });
    connect(source, &QAbstractItemModel::rowsMoved, this, [this, source](const QModelIndex &srcParent, int first, int, const QModelIndex &dstParent, int dest) {
        if (srcParent.isValid() || dstParent.isValid()) {
            return;
        }
        if (m_unifiedActive) {
            markShifted(source, std::min(first, dest));
            rebuildUnified();
            return;
        }
        endMoveRows();
    });
    connect(source,
            &QAbstractItemModel::dataChanged,
            this,
            [this, source](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles) {
                if (topLeft.parent().isValid()) {
                    return;
                }
                if (m_unifiedActive) {
                    if (source == m_tasks) {
                        const int urlRole = taskUrlRole();
                        const int appIdRole = taskAppIdRole();
                        const int appPidRole = taskAppPidRole();
                        const int pinnedRole = taskPinnedRole();
                        if (roles.isEmpty() || roles.contains(urlRole) || (appIdRole >= 0 && roles.contains(appIdRole))
                            || (appPidRole >= 0 && roles.contains(appPidRole)) || (pinnedRole >= 0 && roles.contains(pinnedRole))) {
                            rebuildUnified();
                        }
                    }
                    for (int r = topLeft.row(); r <= bottomRight.row(); ++r) {
                        const int dockRow = dockRowForSource(source, r);
                        if (dockRow >= 0) {
                            const QModelIndex idx = index(dockRow, 0);
                            Q_EMIT dataChanged(idx, idx, roles);
                        }
                    }
                    return;
                }
                const int offset = offsetOf(source);
                Q_EMIT dataChanged(index(topLeft.row() + offset, 0), index(bottomRight.row() + offset, 0), roles);
            });
    connect(source, &QAbstractItemModel::layoutAboutToBeChanged, this, [this](const QList<QPersistentModelIndex> &parents) {
        if ((!parents.isEmpty() && parents.first().isValid()) || m_unifiedActive) {
            return;
        }
        Q_EMIT layoutAboutToBeChanged();
    });
    connect(source, &QAbstractItemModel::layoutChanged, this, [this, source](const QList<QPersistentModelIndex> &parents) {
        if (!parents.isEmpty() && parents.first().isValid()) {
            return;
        }
        if (m_unifiedActive) {
            markShifted(source, 0);
            rebuildUnified();
            return;
        }
        Q_EMIT layoutChanged();
    });
    connect(source, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        if (m_unifiedActive) {
            return;
        }
        beginResetModel();
    });
    connect(source, &QAbstractItemModel::modelReset, this, [this, source]() {
        if (m_unifiedActive) {
            markShifted(source, 0);
            rebuildUnified();
            return;
        }
        endResetModel();
        Q_EMIT countsChanged();
    });
}

} // namespace krema
