// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QPersistentModelIndex>
#include <QStringList>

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
 *
 * The items of the placed source are the exception to that order: each stands
 * between any two others and stays there. In the "base" rows below they are
 * left out.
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
    /// Show each row of @p source in a place of its own: that of the task it
    /// succeeds (see DockItemSource::successorKeys), else behind the running
    /// apps. Its rows are inserted, removed and changed, never moved.
    void setPlacedSource(DockItemSource *source);
    /// Move the placed items that are in front of the @p tasks-th task behind it.
    void keepPlacedBehind(int tasks);
    /// Put the item of the placed source at @p from where the one at @p to is.
    void movePlaced(int from, int to);
    /// Rows of the placed items once the item at @p from has moved to @p to.
    [[nodiscard]] QList<int> placedRowsAfterMove(int from, int to) const;
    /// Bring the placed items to these rows, in their order.
    void setPlacedRows(const QList<int> &rows);
    /// Row of the item at @p row of the placed source.
    [[nodiscard]] int placedRow(int row) const;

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

    /// Row of the item at @p row of @p source, also of one yet to come.
    [[nodiscard]] int extraItemRow(const QAbstractItemModel *source, int row) const;

Q_SIGNALS:
    void trashIndexChanged();

private:
    struct Placed {
        QPersistentModelIndex item;
        int place = 0; ///< number of base rows in front of it
        int pending = 0; ///< the same after the running change of a source
    };

    [[nodiscard]] int taskCount() const;
    [[nodiscard]] int trashBaseRow() const;
    /// Row of the base row @p base.
    [[nodiscard]] int shownRow(int base) const;
    /// Base row of the item at @p item, which is no placed one.
    [[nodiscard]] int baseRow(int item) const;
    /// Position in m_placed of the item at @p item, or -1.
    [[nodiscard]] int placedAt(int item) const;
    /// Place behind the last running app.
    [[nodiscard]] int lastPlace() const;
    /// Note the places after @p count base rows come in at @p base, in @p front
    /// of the placed items there or behind them. Returns the first new row.
    [[nodiscard]] int openPlaces(int base, int count, bool front);
    void applyPlaces();
    /// Move the placed items out of a range of base rows, to its end.
    void takePlacedOut(int firstBase, int lastBase);
    void insertPlaced(Placed item, int to);
    /// Rows of all sources together.
    [[nodiscard]] int extraCount() const;
    [[nodiscard]] int extraBaseRow(const QAbstractItemModel *source, int row) const;
    /// Place of @p item among the items without Trash, or -1 for Trash and invalid rows.
    [[nodiscard]] int otherRow(int item) const;
    void sourceRowsAboutToBeMoved(const QModelIndex &sourceParent, int first, int last, const QModelIndex &destinationParent, int destination);

    QAbstractItemModel *m_tasksModel;
    QList<QAbstractItemModel *> m_sources; ///< the background players first
    const TrashManager *m_trash;
    int m_trashRow = -1;
    bool m_keepLast = false;
    /// Where a removed task was, until other rows change.
    struct Vacancy {
        QStringList keys; ///< of the item that may take it
        int row = -1;
    };

    DockItemSource *m_placedSource = nullptr;
    QList<Placed> m_placed; ///< in dock order
    QList<Vacancy> m_vacancies;

    // State between a source model's "about to" signal and its completion.
    int m_pendingTrashRow = -1;
    bool m_resetting = false;
    QModelIndexList m_layoutIndexes;
    QList<QPersistentModelIndex> m_layoutSourceIndexes;
};

} // namespace krema
