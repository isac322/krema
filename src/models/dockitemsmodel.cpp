// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockitemsmodel.h"

#include "dockitemsource.h"
#include "folderstacks.h"
#include "minimizedwindows.h"
#include "taskbackend.h"
#include "trashmanager.h"

#include <KLocalizedString>

#include <QIcon>

#include <algorithm>
#include <limits>
#include <utility>

namespace krema
{

DockItemsModel::DockItemsModel(QAbstractItemModel *tasksModel, QAbstractItemModel *background, const TrashManager *trash, QObject *parent)
    : QAbstractListModel(parent)
    , m_tasksModel(tasksModel)
    , m_trash(trash)
{
    connect(m_trash, &TrashManager::emptyChanged, this, [this]() {
        if (const int row = trashIndex(); row >= 0) {
            Q_EMIT dataChanged(index(row), index(row), {Qt::DecorationRole});
        }
    });

    addSource(background);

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
            Q_EMIT dataChanged(index(itemRow(first)), index(itemRow(m_trashRow - 1)), roles);
            Q_EMIT dataChanged(index(itemRow(m_trashRow)), index(itemRow(last)), roles);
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
        const int row = openPlaces(first + offset, last - first + 1, true);
        m_vacancies.clear();
        beginInsertRows({}, row, row + last - first);
    });
    connect(m_tasksModel, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &parent) {
        if (parent.isValid()) {
            return;
        }
        const bool moved = std::exchange(m_trashRow, m_pendingTrashRow) != m_pendingTrashRow;
        applyPlaces();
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
        const int firstBase = baseRow(itemRow(first));
        const int lastBase = baseRow(itemRow(last));
        takePlacedOut(firstBase, lastBase);
        for (Placed &item : m_placed) {
            item.pending = item.place > lastBase ? item.place - (last - first + 1) : item.place;
        }
        m_vacancies.clear();
        for (int row = first; m_placedSource && row <= last; ++row) {
            if (const QStringList keys = m_placedSource->successorKeys(m_tasksModel->index(row, 0)); !keys.isEmpty()) {
                m_vacancies.append({.keys = keys, .row = itemRow(first)});
            }
        }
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
        applyPlaces();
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
        applyPlaces();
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
        m_vacancies.clear();
        Q_EMIT layoutChanged({}, hint);
    });

    connect(m_tasksModel, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        beginResetModel();
        for (Placed &item : m_placed) {
            item.pending = item.place < lastPlace() ? item.place : std::numeric_limits<int>::max();
        }
    });
    connect(m_tasksModel, &QAbstractItemModel::modelReset, this, [this]() {
        const int previous = m_trashRow;
        if (m_trashRow >= 0) {
            const int count = m_tasksModel->rowCount();
            m_trashRow = m_keepLast ? count : std::min(m_trashRow, count);
        }
        for (Placed &item : m_placed) {
            item.place = std::min(item.pending, lastPlace()); // behind all tasks it stays there
        }
        m_vacancies.clear();
        endResetModel();
        if (m_trashRow != previous) {
            Q_EMIT trashIndexChanged();
        }
    });
}

void DockItemsModel::addSource(QAbstractItemModel *source)
{
    m_sources.append(source);

    connect(source, &QAbstractItemModel::rowsAboutToBeInserted, this, [this, source](const QModelIndex &, int first, int last) {
        // Placed items are among the running apps, never behind the rest.
        const auto *items = qobject_cast<const DockItemSource *>(source);
        const bool isRest = items && items->section() == DockItemSource::Section::Rest;
        const int row = openPlaces(extraBaseRow(source, first), last - first + 1, !isRest);
        m_vacancies.clear();
        beginInsertRows({}, row, row + last - first);
    });
    connect(source, &QAbstractItemModel::rowsAboutToBeRemoved, this, [this, source](const QModelIndex &, int first, int last) {
        m_vacancies.clear();
        const int lastBase = extraBaseRow(source, last);
        takePlacedOut(extraBaseRow(source, first), lastBase);
        for (Placed &item : m_placed) {
            item.pending = item.place > lastBase ? item.place - (last - first + 1) : item.place;
        }
        beginRemoveRows({}, extraItemRow(source, first), extraItemRow(source, last));
    });
    const auto trashShifted = [this] {
        if (m_trashRow >= 0 && m_keepLast) {
            Q_EMIT trashIndexChanged();
        }
    };
    connect(source, &QAbstractItemModel::rowsInserted, this, [this, trashShifted] {
        applyPlaces();
        endInsertRows();
        trashShifted();
    });
    connect(source, &QAbstractItemModel::rowsRemoved, this, [this, trashShifted] {
        applyPlaces();
        endRemoveRows();
        trashShifted();
    });
    connect(source,
            &QAbstractItemModel::rowsAboutToBeMoved,
            this,
            [this, source](const QModelIndex &, int first, int last, const QModelIndex &, int destination) {
                beginMoveRows({}, extraItemRow(source, first), extraItemRow(source, last), {}, extraItemRow(source, destination));
            });
    connect(source, &QAbstractItemModel::rowsMoved, this, [this] {
        endMoveRows();
    });
    connect(source,
            &QAbstractItemModel::dataChanged,
            this,
            [this, source](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles) {
                Q_EMIT dataChanged(index(extraItemRow(source, topLeft.row())), index(extraItemRow(source, bottomRight.row())), roles);
            });
}

void DockItemsModel::setPlacedSource(DockItemSource *source)
{
    m_placedSource = source;

    connect(source, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &, int first, int last) {
        for (int row = first; row <= last; ++row) {
            const int end = lastPlace();
            const int endRow = end + static_cast<int>(std::ranges::count_if(m_placed, [end](const Placed &item) {
                                   return item.place <= end;
                               }));
            const auto vacancy = std::ranges::find_if(m_vacancies, [key = m_placedSource->key(row)](const Vacancy &vacancy) {
                return vacancy.keys.contains(key);
            });
            const int to = vacancy == m_vacancies.end() ? endRow : std::min(vacancy->row, endRow);
            if (vacancy != m_vacancies.end()) {
                m_vacancies.erase(vacancy);
            }
            for (Vacancy &other : m_vacancies) {
                other.row += to <= other.row ? 1 : 0;
            }
            const int trash = trashIndex();
            beginInsertRows({}, to, to);
            insertPlaced({.item = m_placedSource->index(row, 0)}, to);
            endInsertRows();
            if (trashIndex() != trash) {
                Q_EMIT trashIndexChanged();
            }
        }
    });
    connect(source, &QAbstractItemModel::rowsAboutToBeRemoved, this, [this](const QModelIndex &, int first, int last) {
        for (int row = first; row <= last; ++row) {
            const int from = placedRow(row);
            for (Vacancy &vacancy : m_vacancies) {
                vacancy.row -= from < vacancy.row ? 1 : 0;
            }
            const int trash = trashIndex();
            beginRemoveRows({}, from, from);
            m_placed.removeAt(placedAt(from));
            endRemoveRows();
            if (trashIndex() != trash) {
                Q_EMIT trashIndexChanged();
            }
        }
    });
    connect(source, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles) {
        for (int row = topLeft.row(); row <= bottomRight.row(); ++row) {
            const QModelIndex item = index(placedRow(row));
            Q_EMIT dataChanged(item, item, roles);
        }
    });
}

int DockItemsModel::shownRow(int base) const
{
    return base + static_cast<int>(std::ranges::count_if(m_placed, [base](const Placed &item) {
               return item.place <= base;
           }));
}

int DockItemsModel::baseRow(int item) const
{
    int before = 0;
    while (before < m_placed.size() && m_placed.at(before).place + before < item) {
        ++before;
    }
    return item - before;
}

int DockItemsModel::placedAt(int item) const
{
    for (int i = 0; i < m_placed.size(); ++i) {
        if (m_placed.at(i).place + i == item) {
            return i;
        }
    }
    return -1;
}

int DockItemsModel::placedRow(int row) const
{
    for (int i = 0; i < m_placed.size(); ++i) {
        if (m_placed.at(i).item.row() == row) {
            return m_placed.at(i).place + i;
        }
    }
    return -1;
}

int DockItemsModel::lastPlace() const
{
    int last = taskCount();
    for (const QAbstractItemModel *source : m_sources) {
        const auto *items = qobject_cast<const DockItemSource *>(source);
        if (items && items->section() == DockItemSource::Section::Rest) {
            break;
        }
        last += source->rowCount();
    }
    return m_trashRow >= 0 && !m_keepLast ? last + 1 : last;
}

int DockItemsModel::openPlaces(int base, int count, bool front)
{
    int row = base;
    for (Placed &item : m_placed) {
        const bool behind = item.place > base || (front && item.place == base);
        item.pending = behind ? item.place + count : item.place;
        row += behind ? 0 : 1;
    }
    return row;
}

void DockItemsModel::applyPlaces()
{
    for (Placed &item : m_placed) {
        item.place = item.pending;
    }
}

void DockItemsModel::takePlacedOut(int firstBase, int lastBase)
{
    // From the back, so that they keep their order.
    for (int i = static_cast<int>(m_placed.size()) - 1; i >= 0; --i) {
        if (m_placed.at(i).place > firstBase && m_placed.at(i).place <= lastBase) {
            // Right behind the last of these rows, in front of those already there.
            m_vacancies.clear();
            const int from = m_placed.at(i).place + i;
            beginMoveRows({}, from, from, {}, lastBase + 1 + i + 1);
            m_placed[i].place = lastBase + 1;
            endMoveRows();
        }
    }
}

void DockItemsModel::insertPlaced(Placed item, int to)
{
    int before = 0;
    while (before < m_placed.size() && m_placed.at(before).place + before < to) {
        ++before;
    }
    item.place = to - before;
    m_placed.insert(before, item);
}

void DockItemsModel::movePlaced(int from, int to)
{
    const int at = placedAt(from);
    if (at < 0 || from == to) {
        return;
    }
    m_vacancies.clear();
    const int trash = trashIndex();
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    insertPlaced(m_placed.takeAt(at), to);
    endMoveRows();
    if (trashIndex() != trash) {
        Q_EMIT trashIndexChanged();
    }
}

void DockItemsModel::keepPlacedBehind(int tasks)
{
    if (tasks <= 0) {
        return;
    }
    const int trash = trashIndex();
    takePlacedOut(-1, baseRow(itemRow(tasks - 1)));
    if (trashIndex() != trash) {
        Q_EMIT trashIndexChanged();
    }
}

QList<int> DockItemsModel::placedRowsAfterMove(int from, int to) const
{
    QList<int> rows;
    rows.reserve(m_placed.size());
    for (int i = 0; i < m_placed.size(); ++i) {
        const int row = m_placed.at(i).place + i;
        rows.append(row > from && row <= to ? row - 1 : row < from && row >= to ? row + 1 : row);
    }
    return rows;
}

void DockItemsModel::setPlacedRows(const QList<int> &rows)
{
    // They keep their order when none has to pass another: those that go back
    // start with the last one, the others with the first.
    const int count = static_cast<int>(rows.size());
    for (int i = count - 1; i >= 0; --i) {
        if (const int from = m_placed.at(i).place + i; from < rows.at(i)) {
            movePlaced(from, rows.at(i));
        }
    }
    for (int i = 0; i < count; ++i) {
        if (const int from = m_placed.at(i).place + i; from > rows.at(i)) {
            movePlaced(from, rows.at(i));
        }
    }
}

int DockItemsModel::taskCount() const
{
    return m_tasksModel ? m_tasksModel->rowCount() : 0;
}

int DockItemsModel::extraCount() const
{
    int count = 0;
    for (const QAbstractItemModel *source : m_sources) {
        count += source->rowCount();
    }
    return count;
}

int DockItemsModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return taskCount() + extraCount() + (m_trashRow >= 0 ? 1 : 0) + static_cast<int>(m_placed.size());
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
        const Extra extra = extraAt(index.row());
        if (const auto *source = qobject_cast<const DockItemSource *>(extra.source)) {
            const auto &roles = tasks::roles();
            if (role == ExtraKindRole) {
                return source->kind();
            }
            if (role == FaceRole) {
                return source->face();
            }
            if (role == CanReorderRole) {
                return source->isMovable();
            }
            if (role == roles.LauncherUrlWithoutIcon || role == roles.LauncherUrl) {
                return source->launcherUrl(extra.row);
            }
            if (role == roles.AppId) {
                return source->appId(extra.row);
            }
        }
        return extra.source->index(extra.row, 0).data(role);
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
    names.insert(ExtraKindRole, QByteArrayLiteral("ExtraKind"));
    names.insert(FaceRole, QByteArrayLiteral("Face"));
    names.insert(CanReorderRole, QByteArrayLiteral("CanReorder"));
    names.insert(FolderStacks::IsFolderRole, QByteArrayLiteral("IsFolder"));
    names.insert(MinimizedWindows::PictureRole, QByteArrayLiteral("Picture"));
    names.insert(MinimizedWindows::AppIconRole, QByteArrayLiteral("AppIcon"));
    names.insert(MinimizedWindows::AspectRole, QByteArrayLiteral("Aspect"));
    names.insert(MinimizedWindows::LeavingRole, QByteArrayLiteral("Leaving"));
    return names;
}

int DockItemsModel::trashRow() const
{
    return m_trashRow;
}

void DockItemsModel::setTrashRow(int row, bool keepLast)
{
    const int fromBase = trashBaseRow();
    const int toBase = row >= 0 && keepLast ? row + extraCount() : row;
    const auto place = [this, row, keepLast] {
        m_trashRow = row;
        m_keepLast = keepLast;
        applyPlaces();
    };
    int to = toBase;
    for (Placed &item : m_placed) {
        item.pending = item.place;
        if (fromBase == toBase) {
            continue;
        }
        if (fromBase >= 0 && item.pending > fromBase) {
            --item.pending;
        }
        if (toBase >= 0 && item.pending > toBase) {
            ++item.pending;
        } else if (toBase >= 0) {
            ++to;
        }
    }
    if (fromBase == toBase) {
        place();
        return;
    }
    m_vacancies.clear();
    const int from = trashIndex();
    if (from < 0) {
        beginInsertRows({}, to, to);
        place();
        endInsertRows();
    } else if (to < 0) {
        beginRemoveRows({}, from, from);
        place();
        endRemoveRows();
    } else if (from == to) {
        place();
        return;
    } else {
        beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
        place();
        endMoveRows();
    }
    Q_EMIT trashIndexChanged();
}

int DockItemsModel::trashBaseRow() const
{
    return m_trashRow >= 0 && m_keepLast ? m_trashRow + extraCount() : m_trashRow;
}

int DockItemsModel::trashIndex() const
{
    const int base = trashBaseRow();
    return base < 0 ? -1 : shownRow(base);
}

int DockItemsModel::otherRow(int item) const
{
    if (item < 0 || item >= rowCount() || placedAt(item) >= 0) {
        return -1;
    }
    const int base = baseRow(item);
    const int trash = trashBaseRow();
    if (trash < 0 || base < trash) {
        return base;
    }
    return base == trash ? -1 : base - 1;
}

int DockItemsModel::taskRow(int row) const
{
    const int other = otherRow(row);
    return other < taskCount() ? other : -1;
}

int DockItemsModel::backgroundRow(int row) const
{
    const Extra extra = extraAt(row);
    return extra.source == m_sources.constFirst() ? extra.row : -1;
}

DockItemsModel::Extra DockItemsModel::extraAt(int row) const
{
    if (const int placed = placedAt(row); placed >= 0) {
        return {.source = m_placedSource, .row = m_placed.at(placed).item.row()};
    }
    int rest = otherRow(row) - taskCount();
    if (rest < 0) {
        return {};
    }
    for (QAbstractItemModel *source : m_sources) {
        const int count = source->rowCount();
        if (rest < count) {
            return {.source = source, .row = rest};
        }
        rest -= count;
    }
    return {};
}

int DockItemsModel::itemRow(int other) const
{
    const int trash = trashBaseRow();
    return shownRow(trash >= 0 && other >= trash ? other + 1 : other);
}

int DockItemsModel::extraItemRow(const QAbstractItemModel *source, int row) const
{
    return shownRow(extraBaseRow(source, row));
}

int DockItemsModel::extraBaseRow(const QAbstractItemModel *source, int row) const
{
    int before = taskCount() + (m_trashRow >= 0 && !m_keepLast ? 1 : 0);
    for (const QAbstractItemModel *other : m_sources) {
        if (other == source) {
            break;
        }
        before += other->rowCount();
    }
    return before + row;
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
    const int firstBase = baseRow(itemRow(first));
    const int lastBase = baseRow(itemRow(last));
    takePlacedOut(firstBase, lastBase);
    // A placed item between the block and its target gives way.
    const bool back = target > lastBase;
    int row = target;
    for (Placed &item : m_placed) {
        item.pending = item.place;
        if (!m_resetting && back && item.place > lastBase && item.place < target) {
            item.pending -= count;
        } else if (!m_resetting && !back && item.place > target && item.place <= firstBase) {
            item.pending += count;
        }
        row += item.place < target || (!back && item.place == target) ? 1 : 0;
    }
    if (m_resetting) {
        // The moved block itself spans Trash (never a single task).
        m_pendingTrashRow = m_trashRow;
        beginResetModel();
        return;
    }
    beginMoveRows({}, itemRow(first), itemRow(last), {}, row);
}

} // namespace krema
