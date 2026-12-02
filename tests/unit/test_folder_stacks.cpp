// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include <catch2/catch_test_macros.hpp>

#include "models/foldercontentsmodel.h"
#include "models/sectionitemsmodel.h"
#include "models/taskbackend.h"

#include <KFileItem>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QStandardItemModel>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

namespace
{
void ensureApplication()
{
    if (QCoreApplication::instance()) {
        return;
    }
    static int argc = 1;
    static char appName[] = "krema-unit-tests";
    static char *argv[] = {appName, nullptr};
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Kept alive for the whole process, like the other unit tests' app.
    new QGuiApplication(argc, argv);
}

KFileItem makeFile(const QDir &dir, const QString &name, const QDateTime &modified)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("x");
    file.flush(); // a later flush would reset the modification time
    REQUIRE(file.setFileTime(modified, QFileDevice::FileModificationTime));
    file.close();
    return KFileItem(QUrl::fromLocalFile(path));
}

QStringList names(const KFileItemList &items)
{
    QStringList result;
    for (const KFileItem &item : items) {
        result.append(item.text());
    }
    return result;
}
} // namespace

TEST_CASE("Folder stacks sort like the macOS Dock", "[folders]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());
    const QDateTime base = QDateTime::currentDateTime().addDays(-10);
    KFileItemList items{
        makeFile(dir, QStringLiteral("b report.txt"), base.addDays(1)),
        makeFile(dir, QStringLiteral("a photo.png"), base.addDays(3)),
        makeFile(dir, QStringLiteral("c notes 10.txt"), base.addDays(2)),
        makeFile(dir, QStringLiteral("c notes 9.txt"), base),
    };

    SECTION("Name ascends, with numbers in natural order")
    {
        krema::FolderContentsModel::sortItems(items, krema::FolderContentsModel::SortByName);
        INFO("order: " << names(items).join(u" | "_s).toStdString());
        REQUIRE(names(items) == QStringList{u"a photo.png"_s, u"b report.txt"_s, u"c notes 9.txt"_s, u"c notes 10.txt"_s});
    }

    SECTION("Date Modified puts the newest first")
    {
        krema::FolderContentsModel::sortItems(items, krema::FolderContentsModel::SortByDateModified);
        INFO("order: " << names(items).join(u" | "_s).toStdString() << " t0=" << items.first().time(KFileItem::ModificationTime).toString().toStdString());
        REQUIRE(names(items) == QStringList{u"a photo.png"_s, u"c notes 10.txt"_s, u"b report.txt"_s, u"c notes 9.txt"_s});
    }

    SECTION("Kind groups by type, then by name")
    {
        krema::FolderContentsModel::sortItems(items, krema::FolderContentsModel::SortByKind);
        const QStringList sorted = names(items);
        // The PNG's kind ("PNG image") sorts apart from the three text files,
        // which stay in name order among themselves.
        const qsizetype png = sorted.indexOf(u"a photo.png"_s);
        REQUIRE((png == 0 || png == 3));
        QStringList texts = sorted;
        texts.removeAt(png);
        REQUIRE(texts == QStringList{u"b report.txt"_s, u"c notes 9.txt"_s, u"c notes 10.txt"_s});
    }
}

TEST_CASE("Folder stack settings round-trip and follow the menu", "[folders]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QUrl url = QUrl::fromLocalFile(tmp.path());

    krema::SectionItemsModel model;
    const QString entry = krema::SectionItemsModel::folderEntry(url, 3, 0, 1);
    model.setFolders({entry});
    REQUIRE(model.folders() == QStringList{entry});
    REQUIRE(model.rowCount() == 1);
    REQUIRE(model.kind(0) == krema::SectionItemsModel::Folder);
    REQUIRE(model.folderContents(0) != nullptr);

    int changes = 0;
    QObject::connect(&model, &krema::SectionItemsModel::foldersChanged, [&]() {
        ++changes;
    });

    // macOS numbering: arrangement 1 = Name, displayas 1 = Folder, showas 2 = Grid.
    model.triggerMenuEntry(0, u"sort:1"_s);
    model.triggerMenuEntry(0, u"display:1"_s);
    model.triggerMenuEntry(0, u"view:2"_s);
    REQUIRE(changes == 3);
    REQUIRE(model.folders() == QStringList{krema::SectionItemsModel::folderEntry(url, 1, 1, 2)});
    REQUIRE(model.data(model.index(0, 0), krema::SectionItemsModel::SectionFolderDisplayRole).toInt() == krema::SectionItemsModel::DisplayAsFolder);

    // Adding the same folder again is a no-op; removing empties the section.
    model.addFolder(url);
    REQUIRE(model.folders().size() == 1);
    model.triggerMenuEntry(0, u"remove"_s);
    REQUIRE(model.folders().isEmpty());
    REQUIRE(model.rowCount() == 0);
}

TEST_CASE("Folders and files are added, moved and removed in the dock", "[folders]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());
    REQUIRE(dir.mkdir(u"a"_s));
    REQUIRE(dir.mkdir(u"b"_s));
    makeFile(dir, u"note.txt"_s, QDateTime::currentDateTime());
    const QUrl a = QUrl::fromLocalFile(dir.filePath(u"a"_s));
    const QUrl b = QUrl::fromLocalFile(dir.filePath(u"b"_s));
    const QUrl note = QUrl::fromLocalFile(dir.filePath(u"note.txt"_s));

    krema::SectionItemsModel model;
    model.insertUrls(0, {a, b});
    REQUIRE(model.entryCount() == 2);
    REQUIRE(model.kind(0) == krema::SectionItemsModel::Folder);

    SECTION("A file becomes a file tile where it was dropped")
    {
        model.insertUrls(1, {note});
        REQUIRE(model.entryCount() == 3);
        REQUIRE(model.kind(1) == krema::SectionItemsModel::File);
        REQUIRE(model.isEntry(1));
        REQUIRE(model.folderContents(1) == nullptr);
        REQUIRE_FALSE(model.acceptsDrop(1)); // files do not take drops; folders do
        REQUIRE(model.acceptsDrop(0));
    }

    SECTION("Dropping an item already in the dock moves it")
    {
        model.insertUrls(0, {b});
        REQUIRE(model.entryCount() == 2);
        REQUIRE(model.data(model.index(0, 0), krema::SectionItemsModel::SectionUrlRole).toUrl() == b);
    }

    SECTION("Reordering and removing")
    {
        model.moveEntry(0, 1);
        REQUIRE(model.rowCount() == 2); // moved, not duplicated
        REQUIRE(model.data(model.index(0, 0), krema::SectionItemsModel::SectionUrlRole).toUrl() == b);
        REQUIRE(model.data(model.index(1, 0), krema::SectionItemsModel::SectionUrlRole).toUrl() == a);
        model.removeEntry(0);
        REQUIRE(model.entryCount() == 1);
        REQUIRE(model.data(model.index(0, 0), krema::SectionItemsModel::SectionUrlRole).toUrl() == a);
    }

    SECTION("A file that no longer exists is not kept")
    {
        QStringList entries = model.folders();
        entries.append(krema::SectionItemsModel::folderEntry(QUrl::fromLocalFile(dir.filePath(u"gone.txt"_s)), 1, 0, 0, true));
        model.setFolders(entries);
        REQUIRE(model.entryCount() == 2);
    }

    SECTION("A folder that is unavailable (an unmounted drive) is kept")
    {
        QStringList entries = model.folders();
        entries.append(krema::SectionItemsModel::folderEntry(QUrl::fromLocalFile(dir.filePath(u"unmounted"_s))));
        model.setFolders(entries);
        REQUIRE(model.entryCount() == 3);
        REQUIRE(model.kind(2) == krema::SectionItemsModel::Folder);
    }
}

TEST_CASE("Files dropped on a folder move within a drive, else copy", "[folders]")
{
    ensureApplication();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QDir dir(tmp.path());
    REQUIRE(dir.mkdir(u"target"_s));
    const QUrl folder = QUrl::fromLocalFile(dir.filePath(u"target"_s));
    makeFile(dir, u"x.txt"_s, QDateTime::currentDateTime());
    const QList<QUrl> local{QUrl::fromLocalFile(dir.filePath(u"x.txt"_s))};
    REQUIRE(krema::SectionItemsModel::dropMoves(local, folder, false));
    REQUIRE_FALSE(krema::SectionItemsModel::dropMoves(local, folder, true)); // Ctrl copies
    REQUIRE_FALSE(krema::SectionItemsModel::dropMoves({QUrl(u"https://example.org/x.txt"_s)}, folder, false));
}

TEST_CASE("All minimized windows keep live PipeWire streams", "[folders]")
{
    ensureApplication();
    if (!krema::tasks::Backend::instance().ensureLoaded()) {
        SKIP("org.kde.taskmanager QML plugin not installed in this environment");
    }

    const auto &r = krema::tasks::roles();
    QStandardItemModel tasks;
    for (int i = 0; i < 6; ++i) {
        auto *item = new QStandardItem(QStringLiteral("Win %1").arg(i));
        item->setData(true, r.IsWindow);
        item->setData(true, r.IsMinimized);
        item->setData(QVariantList{QStringLiteral("win-%1").arg(i)}, r.WinIdList);
        item->setData(QRect(0, 0, 800, 600), r.Geometry);
        tasks.appendRow(item);
    }

    krema::SectionItemsModel section;
    section.setTasksModel(&tasks);
    section.setShowMinimizedWindows(true);
    REQUIRE(section.rowCount() == 6);

    for (int row = 0; row < 6; ++row) {
        REQUIRE(section.data(section.index(row, 0), krema::SectionItemsModel::SectionStreamActiveRole).toBool());
    }

    tasks.item(5)->setData(false, r.IsMinimized);
    QCoreApplication::processEvents();
    REQUIRE(section.rowCount() == 5);
    for (int row = 0; row < 5; ++row) {
        REQUIRE(section.data(section.index(row, 0), krema::SectionItemsModel::SectionStreamActiveRole).toBool());
    }
}
