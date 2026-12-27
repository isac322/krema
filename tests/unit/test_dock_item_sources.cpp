// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "models/dockitemsmodel.h"
#include "models/dockitemsource.h"
#include "models/trashmanager.h"

#include <catch2/catch_test_macros.hpp>

#include <QAbstractItemModelTester>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QSignalSpy>
#include <QStringListModel>

using krema::DockItemsModel;
using krema::DockItemSource;

namespace
{

void guiApplication()
{
    static int argc = 1;
    static char appName[] = "krema-unit-tests";
    static char *argv[] = {appName, nullptr};
    qputenv("QT_QPA_PLATFORM", "offscreen");
    if (!qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        new QGuiApplication(argc, argv);
    }
}

// One character per item.
class Letters : public DockItemSource
{
public:
    explicit Letters(const QString &kind)
        : m_kind(kind)
    {
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_letters.size());
    }
    QVariant data(const QModelIndex &index, int role) const override
    {
        return role == Qt::DisplayRole ? key(index.row()) : QVariant();
    }
    QString kind() const override
    {
        return m_kind;
    }
    Section section() const override
    {
        return Section::Rest;
    }
    QStringList successorKeys(const QModelIndex &task) const override
    {
        return {task.data().toString().toLower()};
    }
    QString key(int row) const override
    {
        return m_letters.mid(row, 1);
    }
    QString iconName(int) const override
    {
        return {};
    }
    bool open(int) override
    {
        return false;
    }
    bool isMovable() const override
    {
        return true;
    }
    bool move(int from, int to) override
    {
        if (!beginMoveRows({}, from, from, {}, to > from ? to + 1 : to)) {
            return false;
        }
        const QChar letter = m_letters.at(from);
        m_letters.remove(from, 1).insert(to, letter);
        endMoveRows();
        return true;
    }
    void insert(int row, QChar letter)
    {
        beginInsertRows({}, row, row);
        m_letters.insert(row, letter);
        endInsertRows();
    }
    void remove(int row)
    {
        beginRemoveRows({}, row, row);
        m_letters.remove(row, 1);
        endRemoveRows();
    }

private:
    QString m_kind;
    QString m_letters;
};

struct Fixture {
    Fixture()
        : items(&tasks, &background, &trash)
    {
        items.addSource(&first);
        items.addSource(&second);
        tester = std::make_unique<QAbstractItemModelTester>(&items, QAbstractItemModelTester::FailureReportingMode::Fatal);
        for (const QChar letter : QStringLiteral("xyz")) {
            first.insert(first.rowCount(), letter);
        }
        second.insert(0, QLatin1Char('s'));
    }

    QString order() const
    {
        QString result;
        for (int row = 0; row < items.rowCount(); ++row) {
            result += items.index(row).data(DockItemsModel::IsTrashRole).toBool() ? QStringLiteral("*") : items.index(row).data().toString();
        }
        return result;
    }

    krema::TrashManager trash;
    QStringListModel tasks{{QStringLiteral("A"), QStringLiteral("B")}};
    QStringListModel background;
    Letters first{QStringLiteral("first")};
    Letters second{QStringLiteral("second")};
    DockItemsModel items;
    std::unique_ptr<QAbstractItemModelTester> tester;
};

} // namespace

TEST_CASE("Sources follow the tasks in their order, around Trash", "[sources]")
{
    guiApplication();
    Fixture f;
    CHECK(f.order() == QStringLiteral("ABxyzs"));

    f.items.setTrashRow(1, false);
    CHECK(f.order() == QStringLiteral("A*Bxyzs"));
    CHECK(f.items.extraAt(1).source == nullptr);
    CHECK(f.items.extraAt(2).source == nullptr);
    CHECK(f.items.extraAt(5).source == &f.first);
    CHECK(f.items.extraAt(5).row == 2);
    CHECK(f.items.extraAt(6).source == &f.second);
    CHECK(f.items.extraAt(6).row == 0);
    CHECK(f.items.extraAt(7).source == nullptr);
    CHECK(f.items.backgroundRow(3) == -1);

    QSignalSpy trashShifts(&f.items, &DockItemsModel::trashIndexChanged);
    f.items.setTrashRow(2, true);
    CHECK(f.order() == QStringLiteral("ABxyzs*"));
    f.first.remove(1);
    CHECK(f.order() == QStringLiteral("ABxzs*"));
    CHECK(f.items.trashIndex() == 5);
    CHECK(trashShifts.count() == 2);
    REQUIRE(f.tasks.insertRow(2));
    REQUIRE(f.tasks.setData(f.tasks.index(2), QStringLiteral("C")));
    CHECK(f.order() == QStringLiteral("ABCxzs*"));
}

TEST_CASE("A source moves and changes its own rows", "[sources]")
{
    guiApplication();
    Fixture f;
    f.items.setTrashRow(0, false);
    const QPersistentModelIndex x = f.items.index(3);
    REQUIRE(x.data() == QStringLiteral("x"));

    REQUIRE(f.first.move(0, 2));
    CHECK(f.order() == QStringLiteral("*AByzxs"));
    CHECK(x.row() == 5);
    REQUIRE(f.first.move(2, 0));
    CHECK(f.order() == QStringLiteral("*ABxyzs"));

    QSignalSpy changes(&f.items, &QAbstractItemModel::dataChanged);
    Q_EMIT f.second.dataChanged(f.second.index(0), f.second.index(0), {Qt::DecorationRole});
    REQUIRE(changes.count() == 1);
    CHECK(changes.first().at(0).toModelIndex().row() == 6);
}

TEST_CASE("Placed items stand among the tasks", "[sources]")
{
    guiApplication();
    Fixture f;
    Letters placed{QStringLiteral("placed")};
    f.items.setPlacedSource(&placed);
    f.tasks.setStringList({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});

    // In the place of the task that closed, else behind the running ones.
    f.tasks.removeRow(1);
    placed.insert(0, QLatin1Char('b'));
    CHECK(f.order() == QStringLiteral("AbCxyzs"));
    placed.insert(1, QLatin1Char('d'));
    CHECK(f.order() == QStringLiteral("AbCdxyzs"));
    CHECK(f.items.extraAt(1).source == &placed);
    CHECK(f.items.taskRow(1) == -1);
    CHECK(f.items.taskRow(2) == 1);
    CHECK(f.items.extraAt(4).source == &f.first);
    CHECK(f.items.placedRow(1) == 3);

    // New tasks and new items of the sources come in around them.
    REQUIRE(f.tasks.insertRow(2));
    REQUIRE(f.tasks.setData(f.tasks.index(2), QStringLiteral("E")));
    f.first.insert(0, QLatin1Char('w'));
    CHECK(f.order() == QStringLiteral("AbCEdwxyzs"));

    f.items.setTrashRow(1, false);
    CHECK(f.order() == QStringLiteral("Ab*CEdwxyzs"));
    f.items.setTrashRow(3, true);
    CHECK(f.order() == QStringLiteral("AbCEdwxyzs*"));

    // A dragged task takes them along the way it was shown.
    const QList<int> rows = f.items.placedRowsAfterMove(0, 3);
    f.tasks.setStringList({QStringLiteral("C"), QStringLiteral("E"), QStringLiteral("A")});
    f.items.setPlacedRows(rows);
    CHECK(f.order() == QStringLiteral("bCEAdwxyzs*"));
    f.items.movePlaced(0, 2);
    CHECK(f.order() == QStringLiteral("CEbAdwxyzs*"));

    // Neighbors keep their order.
    placed.insert(2, QLatin1Char('e'));
    f.items.movePlaced(5, 3);
    REQUIRE(f.order() == QStringLiteral("CEbeAdwxyzs*"));
    f.items.setPlacedRows({3, 4, 5});
    CHECK(f.order() == QStringLiteral("CEAbedwxyzs*"));
    f.items.setPlacedRows({0, 1, 5});
    CHECK(f.order() == QStringLiteral("beCEAdwxyzs*"));
    f.items.setPlacedRows({2, 3, 5});
    CHECK(f.order() == QStringLiteral("CEbeAdwxyzs*"));
    placed.remove(2);

    // Rows around one leave in a single range, without a reset.
    QSignalSpy resets(&f.items, &QAbstractItemModel::modelReset);
    REQUIRE(f.tasks.removeRows(0, 3));
    CHECK(f.order() == QStringLiteral("bdwxyzs*"));
    CHECK(resets.isEmpty());
    placed.remove(0);
    CHECK(f.order() == QStringLiteral("dwxyzs*"));
    f.items.setTrashRow(-1, false);
    CHECK(f.order() == QStringLiteral("dwxyzs"));
    // The tasks of a new session come in front.
    f.tasks.setStringList({QStringLiteral("A"), QStringLiteral("B")});
    CHECK(f.order() == QStringLiteral("ABdwxyzs"));
}

TEST_CASE("A placed item takes only the place of its own task", "[sources]")
{
    guiApplication();
    Fixture f;
    Letters placed{QStringLiteral("placed")};
    f.items.setPlacedSource(&placed);
    f.tasks.setStringList({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    f.tasks.removeRow(0);
    placed.insert(0, QLatin1Char('a'));
    REQUIRE(f.order() == QStringLiteral("aBCxyzs"));

    // An older item in front of it leaves first.
    f.tasks.removeRow(0);
    placed.remove(0);
    placed.insert(0, QLatin1Char('b'));
    CHECK(f.order() == QStringLiteral("bCxyzs"));

    // The place of another task is none.
    f.tasks.setStringList({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    placed.remove(0);
    f.tasks.removeRow(0);
    placed.insert(0, QLatin1Char('q'));
    CHECK(f.order() == QStringLiteral("BCqxyzs"));

    // Nor is one that is long gone.
    f.tasks.insertRow(0);
    f.tasks.setData(f.tasks.index(0), QStringLiteral("D"));
    placed.insert(1, QLatin1Char('a'));
    CHECK(f.order() == QStringLiteral("DBCqaxyzs"));

    f.tasks.setStringList({QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")});
    f.items.movePlaced(3, 1);
    f.items.movePlaced(4, 2);
    REQUIRE(f.order() == QStringLiteral("AqaBCxyzs"));
    f.items.keepPlacedBehind(2);
    CHECK(f.order() == QStringLiteral("ABqaCxyzs"));
}

TEST_CASE("Only the items of a source carry its roles", "[sources]")
{
    guiApplication();
    Fixture f;
    CHECK(f.items.index(2).data(DockItemsModel::ExtraKindRole) == QStringLiteral("first"));
    CHECK(f.items.index(5).data(DockItemsModel::ExtraKindRole) == QStringLiteral("second"));
    CHECK(f.items.index(2).data(DockItemsModel::CanReorderRole).toBool());
    CHECK_FALSE(f.items.index(0).data(DockItemsModel::ExtraKindRole).isValid());
}
