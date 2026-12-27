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

TEST_CASE("Only the items of a source carry its roles", "[sources]")
{
    guiApplication();
    Fixture f;
    CHECK(f.items.index(2).data(DockItemsModel::ExtraKindRole) == QStringLiteral("first"));
    CHECK(f.items.index(5).data(DockItemsModel::ExtraKindRole) == QStringLiteral("second"));
    CHECK(f.items.index(2).data(DockItemsModel::CanReorderRole).toBool());
    CHECK_FALSE(f.items.index(0).data(DockItemsModel::ExtraKindRole).isValid());
}
