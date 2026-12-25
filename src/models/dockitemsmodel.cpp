// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockitemsmodel.h"

#include "trashmanager.h"

#include <KLocalizedString>

#include <QIcon>

#include <algorithm>
#include <utility>

namespace krema
{

DockItemsModel::DockItemsModel(QAbstractItemModel *tasksModel, const TrashManager *trash, QObject *parent)
    : QAbstractListModel(parent)
    , m_tasksModel(tasksModel)
    , m_trash(trash)
{
    connect(m_trash, &TrashManager::emptyChanged, this, [this]() {
        if (m_trashRow >= 0) {
            Q_EMIT dataChanged(index(m_trashRow), index(m_trashRow), {Qt::DecorationRole});
        }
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
            Q_EMIT trashRowChanged();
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
            Q_EMIT trashRowChanged();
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
            Q_EMIT trashRowChanged();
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
            changed.append(old.row() == m_trashRow ? old : source.isValid() ? index(itemRow(source.row())) : QModelIndex());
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
            Q_EMIT trashRowChanged();
        }
    });
}

int DockItemsModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return (m_tasksModel ? m_tasksModel->rowCount() : 0) + (m_trashRow >= 0 ? 1 : 0);
}

QVariant DockItemsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) {
        return {};
    }
    const bool isTrash = index.row() == m_trashRow;
    if (role == IsTrashRole) {
        return isTrash;
    }
    if (!isTrash) {
        return m_tasksModel->index(taskRow(index.row()), 0).data(role);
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
    return names;
}

int DockItemsModel::trashRow() const
{
    return m_trashRow;
}

void DockItemsModel::setTrashRow(int row, bool keepLast)
{
    m_keepLast = keepLast;
    if (row == m_trashRow) {
        return;
    }
    if (m_trashRow < 0) {
        beginInsertRows({}, row, row);
        m_trashRow = row;
        endInsertRows();
    } else if (row < 0) {
        beginRemoveRows({}, m_trashRow, m_trashRow);
        m_trashRow = -1;
        endRemoveRows();
    } else {
        beginMoveRows({}, m_trashRow, m_trashRow, {}, row > m_trashRow ? row + 1 : row);
        m_trashRow = row;
        endMoveRows();
    }
    Q_EMIT trashRowChanged();
}

int DockItemsModel::taskRow(int row) const
{
    if (row < 0 || row >= rowCount() || row == m_trashRow) {
        return -1;
    }
    return m_trashRow >= 0 && row > m_trashRow ? row - 1 : row;
}

int DockItemsModel::itemRow(int taskRow) const
{
    return m_trashRow >= 0 && taskRow >= m_trashRow ? taskRow + 1 : taskRow;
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
