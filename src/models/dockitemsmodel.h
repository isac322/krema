// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPersistentModelIndex>

namespace krema
{

class TrashManager;

/**
 * Everything the dock shows, in visual order: the top-level task rows plus an
 * optional Trash row between two of them.
 *
 * Every source change is forwarded as the matching row change, so delegates
 * (and their animations) survive exactly as if the view used the task model
 * directly. Without a Trash row both models have identical rows.
 */
class DockItemsModel : public QAbstractListModel
{
    Q_OBJECT

public:
    /// True for the Trash row, false for tasks. Far above the task model's roles.
    static constexpr int IsTrashRole = Qt::UserRole + 0x1000;

    DockItemsModel(QAbstractItemModel *tasksModel, const TrashManager *trash, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Row of Trash, which equals the number of tasks before it; -1 when hidden.
    [[nodiscard]] int trashRow() const;
    /// Place Trash after the first @p row tasks (-1 hides it). With
    /// @p keepLast, tasks appended later stay in front of it.
    void setTrashRow(int row, bool keepLast);

    /// Task row behind the item at @p row, or -1 for Trash and invalid rows.
    [[nodiscard]] int taskRow(int row) const;
    /// Item row of the task at @p taskRow.
    [[nodiscard]] int itemRow(int taskRow) const;

Q_SIGNALS:
    void trashRowChanged();

private:
    void sourceRowsAboutToBeMoved(const QModelIndex &sourceParent, int first, int last, const QModelIndex &destinationParent, int destination);

    QAbstractItemModel *m_tasksModel;
    const TrashManager *m_trash;
    int m_trashRow = -1;
    bool m_keepLast = false;

    // State between a source model's "about to" signal and its completion.
    int m_pendingTrashRow = -1;
    bool m_resetting = false;
    QModelIndexList m_layoutIndexes;
    QList<QPersistentModelIndex> m_layoutSourceIndexes;
};

} // namespace krema
