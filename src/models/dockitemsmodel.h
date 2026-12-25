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
 * Everything the dock shows, in visual order: the top-level task rows, then the
 * applications that play in the background, plus an optional Trash row between
 * two tasks or at the end.
 *
 * Every source change is forwarded as the matching row change, so delegates
 * (and their animations) survive exactly as if the view used the task model
 * directly. Without the other rows both models have identical rows.
 */
class DockItemsModel : public QAbstractListModel
{
    Q_OBJECT

public:
    /// True for the Trash row, false for the others. Far above the task model's roles.
    static constexpr int IsTrashRole = Qt::UserRole + 0x1000;

    /// @p tasksModel can be null; the rows of @p background are only inserted
    /// and removed.
    DockItemsModel(QAbstractItemModel *tasksModel, QAbstractItemModel *background, const TrashManager *trash, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Number of tasks before Trash; -1 when hidden.
    [[nodiscard]] int trashRow() const;
    /// Place Trash after the first @p row tasks (-1 hides it). With
    /// @p keepLast, which needs all tasks before it, tasks appended later and
    /// background players stay in front of it.
    void setTrashRow(int row, bool keepLast);

    /// Row of Trash in this model; -1 when hidden.
    [[nodiscard]] int trashIndex() const;
    /// Task row behind the item at @p row, or -1 for other items and invalid rows.
    [[nodiscard]] int taskRow(int row) const;
    /// Row in the background players of the item at @p row, or -1.
    [[nodiscard]] int backgroundRow(int row) const;
    /// Row of the @p app-th application, which is not Trash: the tasks first,
    /// then the background players.
    [[nodiscard]] int itemRow(int app) const;

Q_SIGNALS:
    void trashIndexChanged();

private:
    [[nodiscard]] int taskCount() const;
    /// Row of the background player at @p row, also of one yet to come.
    [[nodiscard]] int backgroundItemRow(int row) const;
    /// Place of @p item among the applications, or -1 for Trash and invalid rows.
    [[nodiscard]] int appRow(int item) const;
    void sourceRowsAboutToBeMoved(const QModelIndex &sourceParent, int first, int last, const QModelIndex &destinationParent, int destination);

    QAbstractItemModel *m_tasksModel;
    QAbstractItemModel *m_background;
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
