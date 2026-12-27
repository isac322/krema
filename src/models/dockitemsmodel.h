// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPersistentModelIndex>

namespace krema
{

class DockItemSource;
class TrashManager;

/**
 * Everything the dock shows, in visual order: the top-level task rows, then the
 * rows of the added sources, plus an optional Trash row between two tasks or at
 * the end.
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
    /// What a DockItemSource says about its item; not set for tasks and Trash.
    static constexpr int ExtraKindRole = IsTrashRole + 1; ///< kind()
    static constexpr int FaceRole = IsTrashRole + 2; ///< face()
    static constexpr int CanReorderRole = IsTrashRole + 3; ///< isMovable()

    /// @p tasksModel can be null. @p background is the first added source.
    DockItemsModel(QAbstractItemModel *tasksModel, QAbstractItemModel *background, const TrashManager *trash, QObject *parent = nullptr);

    /// Show the rows of @p source, a DockItemSource, behind those of the
    /// sources before it. Its rows are inserted, removed, moved and changed,
    /// never reset. Only before the model is in use.
    void addSource(QAbstractItemModel *source);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Number of tasks before Trash; -1 when hidden.
    [[nodiscard]] int trashRow() const;
    /// Place Trash after the first @p row tasks (-1 hides it). With
    /// @p keepLast, which needs all tasks before it, tasks appended later and
    /// the rows of the sources stay in front of it.
    void setTrashRow(int row, bool keepLast);

    /// Row of Trash in this model; -1 when hidden.
    [[nodiscard]] int trashIndex() const;
    /// Task row behind the item at @p row, or -1 for other items and invalid rows.
    [[nodiscard]] int taskRow(int row) const;
    /// Row in the background players of the item at @p row, or -1.
    [[nodiscard]] int backgroundRow(int row) const;
    /// Added source of an item and the item's row there; null for tasks and Trash.
    struct Extra {
        QAbstractItemModel *source = nullptr;
        int row = -1;
    };
    [[nodiscard]] Extra extraAt(int row) const;
    /// Row of the @p other-th item that is not Trash: the tasks first, then the
    /// rows of the sources.
    [[nodiscard]] int itemRow(int other) const;

Q_SIGNALS:
    void trashIndexChanged();

private:
    [[nodiscard]] int taskCount() const;
    /// Rows of all sources together.
    [[nodiscard]] int extraCount() const;
    /// Row of the item at @p row of @p source, also of one yet to come.
    [[nodiscard]] int extraItemRow(const QAbstractItemModel *source, int row) const;
    /// Place of @p item among the items without Trash, or -1 for Trash and invalid rows.
    [[nodiscard]] int otherRow(int item) const;
    void sourceRowsAboutToBeMoved(const QModelIndex &sourceParent, int first, int last, const QModelIndex &destinationParent, int destination);

    QAbstractItemModel *m_tasksModel;
    QList<QAbstractItemModel *> m_sources; ///< the background players first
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
