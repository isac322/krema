// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockitemsmodel.h"

#include "backgroundapps.h"
#include "trashmanager.h"

#include <KLocalizedString>

#include <QIcon>

#include <algorithm>
#include <utility>

namespace krema
{

DockItemsModel::DockItemsModel(QAbstractItemModel *tasksModel, QAbstractItemModel *background, const TrashManager *trash, QObject *parent)
    : QAbstractListModel(parent)
    , m_tasksModel(tasksModel)
    , m_background(background)
    , m_trash(trash)
{
    connect(m_trash, &TrashManager::emptyChanged, this, [this]() {
        if (const int row = trashIndex(); row >= 0) {
            Q_EMIT dataChanged(index(row), index(row), {Qt::DecorationRole});
        }
    });

    connect(m_background, &QAbstractItemModel::rowsAboutToBeInserted, this, [this](const QModelIndex &, int first, int last) {
        beginInsertRows({}, backgroundItemRow(first), backgroundItemRow(last));
    });
    connect(m_background, &QAbstractItemModel::rowsAboutToBeRemoved, this, [this](const QModelIndex &, int first, int last) {
        beginRemoveRows({}, backgroundItemRow(first), backgroundItemRow(last));
    });
    const auto trashShifted = [this] {
        if (m_trashRow >= 0 && m_keepLast) {
            Q_EMIT trashIndexChanged();
        }
    };
    connect(m_background, &QAbstractItemModel::rowsInserted, this, [this, trashShifted] {
        endInsertRows();
        trashShifted();
    });
    connect(m_background, &QAbstractItemModel::rowsRemoved, this, [this, trashShifted] {
        endRemoveRows();
        trashShifted();
    });

    if (!m_tasksModel) {
        return;
    }

    connect(m_tasksModel, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles) {
        if (topLeft.parent().isValid()) {
            return;
        }
        const int first = topLeft.row();
        const int last = bottomRight.row();
        if (m_trashRow > first && m_trashRow <= last) {
            Q_EMIT dataChanged(index(first), index(m_trashRow - 1), roles);
            Q_EMIT dataChanged(index(m_trashRow + 1), index(last + 1), roles);
        } else {
            Q_EMIT dataChanged(index(itemRow(first)), index(itemRow(last)), roles);
        }
    });

    connect(m_tasksModel, &QAbstractItemModel::rowsAboutToBeInserted, this, [this](const QModelIndex &parent, int first, int last) {
        if (parent.isValid()) {
            return;
        }
        // A row inserted exactly at Trash goes in front only when Trash has to
        // stay the last item.
        const bool before = m_trashRow >= 0 && (first < m_trashRow || (first == m_trashRow && m_keepLast));
        const int offset = m_trashRow >= 0 && !before ? 1 : 0;
        m_pendingTrashRow = before ? m_trashRow + last - first + 1 : m_trashRow;
        beginInsertRows({}, first + offset, last + offset);
    });
    connect(m_tasksModel, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &parent) {
        if (parent.isValid()) {
            return;
        }
        const bool moved = std::exchange(m_trashRow, m_pendingTrashRow) != m_pendingTrashRow;
        endInsertRows();
        if (moved) {
            Q_EMIT trashIndexChanged();
        }
    });

    connect(m_tasksModel, &QAbstractItemModel::rowsAboutToBeRemoved, this, [this](const QModelIndex &parent, int first, int last) {
        if (parent.isValid()) {
            return;
        }
        m_pendingTrashRow = m_trashRow > first ? std::max(first, m_trashRow - (last - first + 1)) : m_trashRow;
        // Rows on both sides of Trash are not one range here.
        m_resetting = m_trashRow > first && m_trashRow <= last;
        if (m_resetting) {
            beginResetModel();
        } else {
            beginRemoveRows({}, itemRow(first), itemRow(last));
        }
    });
    connect(m_tasksModel, &QAbstractItemModel::rowsRemoved, this, [this](const QModelIndex &parent) {
        if (parent.isValid()) {
            return;
        }
        const bool moved = std::exchange(m_trashRow, m_pendingTrashRow) != m_pendingTrashRow;
        if (std::exchange(m_resetting, false)) {
            endResetModel();
        } else {
            endRemoveRows();
        }
        if (moved) {
            Q_EMIT trashIndexChanged();
        }
    });

    connect(m_tasksModel, &QAbstractItemModel::rowsAboutToBeMoved, this, &DockItemsModel::sourceRowsAboutToBeMoved);
    connect(m_tasksModel, &QAbstractItemModel::rowsMoved, this, [this](const QModelIndex &parent) {
        if (parent.isValid()) {
            return;
        }
        const bool moved = std::exchange(m_trashRow, m_pendingTrashRow) != m_pendingTrashRow;
        if (std::exchange(m_resetting, false)) {
            endResetModel();
        } else {
            endMoveRows();
        }
        if (moved) {
            Q_EMIT trashIndexChanged();
        }
    });

    connect(m_tasksModel,
            &QAbstractItemModel::layoutAboutToBeChanged,
            this,
            [this](const QList<QPersistentModelIndex> &, QAbstractItemModel::LayoutChangeHint hint) {
                Q_EMIT layoutAboutToBeChanged({}, hint);
                m_layoutIndexes = persistentIndexList();
                for (const QModelIndex &index : std::as_const(m_layoutIndexes)) {
                    m_layoutSourceIndexes.append(m_tasksModel->index(taskRow(index.row()), 0));
                }
            });
    connect(m_tasksModel, &QAbstractItemModel::layoutChanged, this, [this](const QList<QPersistentModelIndex> &, QAbstractItemModel::LayoutChangeHint hint) {
        QModelIndexList changed;
        changed.reserve(m_layoutIndexes.size());
        for (qsizetype i = 0; i < m_layoutIndexes.size(); ++i) {
            const QModelIndex &old = m_layoutIndexes.at(i);
            const QPersistentModelIndex &source = m_layoutSourceIndexes.at(i);
            changed.append(taskRow(old.row()) < 0 ? old : source.isValid() ? index(itemRow(source.row())) : QModelIndex());
        }
        changePersistentIndexList(m_layoutIndexes, changed);
        m_layoutIndexes.clear();
        m_layoutSourceIndexes.clear();
        Q_EMIT layoutChanged({}, hint);
    });

    connect(m_tasksModel, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        beginResetModel();
    });
    connect(m_tasksModel, &QAbstractItemModel::modelReset, this, [this]() {
        const int previous = m_trashRow;
        if (m_trashRow >= 0) {
            const int count = m_tasksModel->rowCount();
            m_trashRow = m_keepLast ? count : std::min(m_trashRow, count);
        }
        endResetModel();
        if (m_trashRow != previous) {
            Q_EMIT trashIndexChanged();
        }
    });
}

int DockItemsModel::taskCount() const
{
    return m_tasksModel ? m_tasksModel->rowCount() : 0;
}

int DockItemsModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return taskCount() + m_background->rowCount() + (m_trashRow >= 0 ? 1 : 0);
}

QVariant DockItemsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return {};
    }
    const bool isTrash = index.row() == trashIndex();
    if (role == IsTrashRole) {
        return isTrash;
    }
    if (const int row = taskRow(index.row()); row >= 0) {
        return m_tasksModel->index(row, 0).data(role);
    }
    if (!isTrash) {
        return m_background->index(backgroundRow(index.row()), 0).data(role);
    }
    switch (role) {
    case Qt::DisplayRole:
        return i18nc("@label dock item", "Trash");
    case Qt::DecorationRole:
        return QIcon::fromTheme(m_trash->iconName());
    default:
        return {};
    }
}

QHash<int, QByteArray> DockItemsModel::roleNames() const
{
    QHash<int, QByteArray> names = m_tasksModel ? m_tasksModel->roleNames() : QAbstractListModel::roleNames();
    names.insert(IsTrashRole, QByteArrayLiteral("IsTrash"));
    names.insert(BackgroundApps::IsBackgroundRole, QByteArrayLiteral("IsBackground"));
    return names;
}

int DockItemsModel::trashRow() const
{
    return m_trashRow;
}

void DockItemsModel::setTrashRow(int row, bool keepLast)
{
    const int from = trashIndex();
    const int to = row >= 0 && keepLast ? row + m_background->rowCount() : row;
    const auto place = [this, row, keepLast] {
        m_trashRow = row;
        m_keepLast = keepLast;
    };
    if (from == to) {
        place();
        return;
    }
    if (from < 0) {
        beginInsertRows({}, to, to);
        place();
        endInsertRows();
    } else if (to < 0) {
        beginRemoveRows({}, from, from);
        place();
        endRemoveRows();
    } else {
        beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
        place();
        endMoveRows();
    }
    Q_EMIT trashIndexChanged();
}

int DockItemsModel::trashIndex() const
{
    return m_trashRow >= 0 && m_keepLast ? m_trashRow + m_background->rowCount() : m_trashRow;
}

int DockItemsModel::appRow(int item) const
{
    if (item < 0 || item >= rowCount()) {
        return -1;
    }
    const int trash = trashIndex();
    if (trash < 0 || item < trash) {
        return item;
    }
    return item == trash ? -1 : item - 1;
}

int DockItemsModel::taskRow(int row) const
{
    const int app = appRow(row);
    return app < taskCount() ? app : -1;
}

int DockItemsModel::backgroundRow(int row) const
{
    return std::max(appRow(row) - taskCount(), -1);
}

int DockItemsModel::itemRow(int app) const
{
    const int trash = trashIndex();
    return trash >= 0 && app >= trash ? app + 1 : app;
}

int DockItemsModel::backgroundItemRow(int row) const
{
    return taskCount() + (m_trashRow >= 0 && !m_keepLast ? 1 : 0) + row;
}

void DockItemsModel::sourceRowsAboutToBeMoved(const QModelIndex &sourceParent, int first, int last, const QModelIndex &destinationParent, int destination)
{
    if (sourceParent.isValid() || destinationParent.isValid()) {
        return;
    }
    const int count = last - first + 1;
    // Trash keeps its neighbours: it only shifts when rows cross it. Rows
    // moved up to Trash stay on the side they came from.
    m_pendingTrashRow = m_trashRow;
    int target = destination;
    if (m_trashRow >= 0) {
        const bool fromBefore = first < m_trashRow;
        const bool toBefore = destination < m_trashRow || (destination == m_trashRow && fromBefore);
        if (fromBefore && !toBefore) {
            m_pendingTrashRow -= count;
        } else if (!fromBefore && toBefore) {
            m_pendingTrashRow += count;
        }
        target += toBefore ? 0 : 1;
    }
    m_resetting = m_trashRow > first && m_trashRow <= last;
    if (m_resetting) {
        // The moved block itself spans Trash (never a single task).
        m_pendingTrashRow = m_trashRow;
        beginResetModel();
        return;
    }
    beginMoveRows({}, itemRow(first), itemRow(last), {}, target);
}

} // namespace krema
