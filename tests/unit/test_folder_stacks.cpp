// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "models/foldercontents.h"
#include "models/folderstacks.h"
#include "models/openpath.h"
#include "utils/offthread.h"
#include "waitlimit.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <KIO/CopyJob>

#include <QAbstractItemModelTester>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>

#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

// In front of the one of the C library, also for Qt: disks that are hard to get.
namespace
{
std::atomic_bool s_noBirthTime = false;
std::atomic_bool s_stalled = false; ///< paths with "stalled" in them do not answer
std::atomic_bool s_waiting = false; ///< somebody waits for such a path
}
extern "C" __attribute__((visibility("default"))) int
statx(int dir, const char *__restrict path, int flags, unsigned int mask, struct statx *__restrict info) noexcept
{
    // Of an "unreachable" link only what is behind it does not answer.
    while (s_stalled && path && (std::strstr(path, "stalled") || (std::strstr(path, "unreachable") && !(flags & AT_SYMLINK_NOFOLLOW)))) {
        s_waiting = true;
        ::usleep(1000);
    }
    const int result = static_cast<int>(::syscall(SYS_statx, dir, path, flags, mask, info));
    if (result == 0 && s_noBirthTime) {
        info->stx_mask &= ~STATX_BTIME;
    }
    return result;
}
using krema::FileId;
using krema::FolderContents;
using krema::FolderListing;
using krema::FolderSort;
using krema::FolderStacks;
using krema::test::kTimeoutMs;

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

struct Folder {
    // Not in /tmp for sure, but on one drive in any case.
    QTemporaryDir dir;

    [[nodiscard]] QString path(const QString &name = {}) const
    {
        const QString root = QDir(dir.path()).canonicalPath();
        return name.isEmpty() ? root : root + u'/' + name;
    }
    [[nodiscard]] QUrl url(const QString &name = {}) const
    {
        return QUrl::fromLocalFile(path(name));
    }
    void write(const QString &name, const QByteArray &data = "x", int daysOld = 0) const
    {
        QFile file(path(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(data);
        REQUIRE(file.flush());
        REQUIRE(file.setFileTime(QDateTime::currentDateTime().addDays(-daysOld), QFileDevice::FileModificationTime));
    }
    void mkdir(const QString &name) const
    {
        REQUIRE(QDir().mkpath(path(name)));
    }
    [[nodiscard]] bool has(const QString &name) const
    {
        return QFile::exists(path(name));
    }
    [[nodiscard]] QByteArray read(const QString &name) const
    {
        QFile file(path(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
};

QStringList names(const QAbstractItemModel &model)
{
    QStringList result;
    for (int row = 0; row < model.rowCount(); ++row) {
        result.append(model.index(row, 0).data().toString());
    }
    return result;
}

QStringList namesBy(const Folder &folder, FolderSort sort)
{
    QStringList result;
    for (const krema::FolderEntry &entry : krema::readFolder(folder.path(), sort).entries) {
        result.append(entry.name);
    }
    return result;
}

bool shows(const FolderContents &contents, const QStringList &expected)
{
    return QTest::qWaitFor(
        [&]() {
            return !contents.isLoading() && names(contents) == expected;
        },
        10000);
}

} // namespace

TEST_CASE("A folder is listed in the chosen order without hidden files", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u"file 10.txt"_s, "aaaa", 1);
    folder.write(u"file 9.txt"_s, "aa", 3);
    folder.write(u"Beta.png"_s, "a", 2);
    folder.write(u".hidden"_s);
    folder.mkdir(u"zoo"_s);

    CHECK(namesBy(folder, FolderSort::Name) == QStringList{u"zoo"_s, u"Beta.png"_s, u"file 9.txt"_s, u"file 10.txt"_s});
    CHECK(namesBy(folder, FolderSort::Size) == QStringList{u"zoo"_s, u"file 10.txt"_s, u"file 9.txt"_s, u"Beta.png"_s});
    // Dates mix folders and files: the newest is what one looks for.
    CHECK(namesBy(folder, FolderSort::Modified) == QStringList{u"zoo"_s, u"file 10.txt"_s, u"Beta.png"_s, u"file 9.txt"_s});
    CHECK(namesBy(folder, FolderSort::Type).first() == u"zoo"_s);
}

TEST_CASE("A folder that is not there is told from an empty one", "[stacks]")
{
    guiApplication();
    const Folder folder;
    CHECK(krema::readFolder(folder.path(), FolderSort::Name).state == FolderListing::State::Ready);
    CHECK(krema::readFolder(folder.path(u"gone"_s), FolderSort::Name).state == FolderListing::State::Missing);
}

TEST_CASE("Only files with content on a local disk get a preview", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u"a.png"_s);
    folder.write(u"empty.png"_s, "");
    folder.mkdir(u"dir"_s);
    const auto listing = krema::readFolder(folder.path(), FolderSort::Name);
    REQUIRE(listing.entries.size() == 3);
    CHECK_FALSE(listing.entries.at(0).previewable);
    CHECK(listing.entries.at(1).previewable);
    CHECK_FALSE(listing.entries.at(2).previewable);
}

TEST_CASE("An open folder follows its changes and keeps the rows that stay", "[stacks]")
{
    guiApplication();
    const Folder folder;
    for (const QString &name : {u"b"_s, u"d"_s, u"f"_s}) {
        folder.write(name);
    }
    FolderContents contents;
    const QAbstractItemModelTester tester(&contents, QAbstractItemModelTester::FailureReportingMode::Fatal);
    contents.open(folder.path(), FolderSort::Name);
    REQUIRE(shows(contents, {u"b"_s, u"d"_s, u"f"_s}));

    const QPersistentModelIndex d = contents.index(1);
    folder.write(u"a"_s);
    folder.write(u"c"_s);
    folder.write(u"g"_s);
    REQUIRE(QFile::remove(folder.path(u"b"_s)));
    REQUIRE(shows(contents, {u"a"_s, u"c"_s, u"d"_s, u"f"_s, u"g"_s}));
    CHECK(d.isValid());
    CHECK(d.row() == 2);

    REQUIRE(QDir(folder.path()).removeRecursively());
    REQUIRE(QTest::qWaitFor([&]() {
        return !contents.problem().isEmpty();
    }));
    CHECK(contents.rowCount() == 0);
}

TEST_CASE("Subfolders are entered and left", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.mkdir(u"one"_s);
    folder.mkdir(u"two/inner"_s);
    folder.write(u"file"_s);
    FolderContents contents;
    QSignalSpy entered(&contents, &FolderContents::entered);
    contents.open(folder.path(), FolderSort::Name);
    REQUIRE(shows(contents, {u"one"_s, u"two"_s, u"file"_s}));

    contents.enter(2); // a file
    CHECK(contents.depth() == 0);
    contents.enter(1);
    REQUIRE(shows(contents, {u"inner"_s}));
    CHECK(contents.title() == u"two"_s);
    CHECK(contents.entryPath(0) == folder.path(u"two/inner"_s));

    REQUIRE(contents.back());
    REQUIRE(shows(contents, {u"one"_s, u"two"_s, u"file"_s}));
    CHECK(entered.last().first().toInt() == 1); // the folder just left
    CHECK_FALSE(contents.back());

    // Again before the subfolder is there: its rows are not shown yet.
    contents.enter(1);
    contents.enter(1);
    REQUIRE(shows(contents, {u"inner"_s}));
    CHECK(contents.depth() == 1);
    REQUIRE(contents.back());
    REQUIRE(shows(contents, {u"one"_s, u"two"_s, u"file"_s}));

    contents.clear();
    CHECK(contents.rowCount() == 0);
}

TEST_CASE("Names that Qt cannot spell are left out", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u"file"_s);
    // Both read as the same replacement character.
    for (const char *name : {"\xff", "\xfe"}) {
        const QByteArray path = QFile::encodeName(folder.path()) + '/' + name;
        FILE *raw = ::fopen(path.constData(), "w");
        REQUIRE(raw);
        ::fclose(raw);
    }
    CHECK(namesBy(folder, FolderSort::Name) == QStringList{u"file"_s});
}

TEST_CASE("An icon that is an image and not from the theme is not used", "[stacks]")
{
    guiApplication();
    const Folder folder;
    const QByteArray icon = GENERATE(QByteArray("/mnt/nas/picture.png"), QByteArray("./picture.png"), QByteArray("file:///mnt/nas/picture.png"));
    CAPTURE(icon.toStdString());
    folder.mkdir(u"dir"_s);
    folder.write(u"dir/.directory"_s, "[Desktop Entry]\nIcon=" + icon + "\n");
    folder.write(u"app.desktop"_s, "[Desktop Entry]\nType=Application\nName=App\nExec=true\nIcon=" + icon + "\n");
    CHECK(krema::readFolder(folder.path(), FolderSort::Name).entries.at(0).iconName == u"inode-directory");

    const auto isThemeIcon = [](const QString &name) {
        return !name.isEmpty() && !name.contains(u'/') && !name.contains(u':');
    };
    FolderStacks added;
    added.add({folder.url(u"dir"_s), folder.url(u"app.desktop"_s)}, 0);
    REQUIRE(QTest::qWaitFor([&]() {
        return added.count() == 2;
    }));
    CHECK(added.iconName(0) == u"inode-directory");
    CHECK(isThemeIcon(added.iconName(1)));

    // Kept from the last time.
    FolderStacks saved;
    saved.setEntries(added.entries());
    saved.lookUpIcons();
    REQUIRE(QTest::qWaitFor([&]() {
        return saved.iconName(0) != u"folder" && saved.iconName(1) != u"unknown";
    }));
    CHECK(saved.iconName(0) == u"inode-directory");
    CHECK(isThemeIcon(saved.iconName(1)));
}

TEST_CASE("Only the file that was dragged is dropped", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u"file"_s);
    const FileId dragged = *FileId::at(folder.path(u"file"_s));
    QObject context;
    int acted = 0;
    const auto act = [&acted]() {
        ++acted;
    };
    krema::withUnchanged(&context, folder.path(u"file"_s), dragged, act);
    REQUIRE(QTest::qWaitFor([&]() {
        return acted == 1;
    }));

    folder.write(u"other"_s);
    REQUIRE(QFile::rename(folder.path(u"file"_s), folder.path(u"away"_s)));
    REQUIRE(QFile::rename(folder.path(u"other"_s), folder.path(u"file"_s)));
    krema::withUnchanged(&context, folder.path(u"file"_s), dragged, act);
    QTest::qWait(300);
    CHECK(acted == 1);
}

TEST_CASE("Typing finds the next name that begins so", "[stacks]")
{
    guiApplication();
    const Folder folder;
    for (const QString &name : {u"alpha"_s, u"Beta"_s, u"bravo"_s, u"zulu"_s}) {
        folder.write(name);
    }
    FolderContents contents;
    contents.open(folder.path(), FolderSort::Name);
    REQUIRE(shows(contents, {u"alpha"_s, u"Beta"_s, u"bravo"_s, u"zulu"_s}));
    CHECK(contents.find(u"b"_s, 0) == 1);
    CHECK(contents.find(u"b"_s, 2) == 2);
    CHECK(contents.find(u"b"_s, 3) == 1);
    CHECK(contents.find(u"x"_s, 0) == -1);
}

TEST_CASE("Dock entries survive the settings file", "[stacks]")
{
    guiApplication();
    FolderStacks stacks;
    const QStringList entries{
        u"file:///home/me/A%20folder,%20100%25%20%C3%A9 view=grid sort=modified"_s,
        u"file:///home/me/plain"_s,
        u"file:///home/me/notes.txt file"_s,
    };
    stacks.setEntries(entries);
    CHECK(stacks.entries() == entries);
    CHECK(names(stacks) == QStringList{u"A folder, 100% é"_s, u"plain"_s, u"notes.txt"_s});
    CHECK(stacks.opensPopup(0));
    CHECK_FALSE(stacks.opensPopup(2));

    // Neither rubbish nor the same folder twice.
    stacks.setEntries({u""_s, u"smb://host/share"_s, u"file://host/tmp"_s, u"file:///tmp/"_s, u"file:///tmp view=list"_s});
    CHECK(stacks.entries() == QStringList{u"file:///tmp"_s});
}

TEST_CASE("Folders are added where they are dropped, moved and removed", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.mkdir(u"one"_s);
    folder.mkdir(u"two"_s);
    folder.write(u"file.txt"_s);
    FolderStacks stacks;
    const QAbstractItemModelTester tester(&stacks, QAbstractItemModelTester::FailureReportingMode::Fatal);
    QSignalSpy changes(&stacks, &FolderStacks::entriesChanged);

    stacks.add({folder.url(u"one"_s), folder.url(u"file.txt"_s)}, 0);
    REQUIRE(changes.wait());
    stacks.add({folder.url(u"two"_s), folder.url(u"gone"_s)}, 1);
    REQUIRE(changes.wait());
    CHECK(names(stacks) == QStringList{u"one"_s, u"two"_s, u"file.txt"_s});
    CHECK_FALSE(stacks.opensPopup(2));

    // One that is there already moves and keeps its view.
    stacks.setEntries(stacks.withView(0, static_cast<int>(FolderStacks::View::List)));
    stacks.add({folder.url(u"one"_s)}, 3);
    REQUIRE(changes.wait());
    CHECK(names(stacks) == QStringList{u"two"_s, u"file.txt"_s, u"one"_s});
    CHECK(stacks.view(2) == FolderStacks::View::List);

    REQUIRE(stacks.move(2, 0));
    CHECK(names(stacks) == QStringList{u"one"_s, u"two"_s, u"file.txt"_s});
    stacks.remove(0);
    CHECK(names(stacks) == QStringList{u"two"_s, u"file.txt"_s});
    CHECK(folder.has(u"one"_s)); // only the entry went
}

TEST_CASE("Files dropped on a folder move within a drive, and copy with Ctrl", "[stacks]")
{
    guiApplication();
    QStandardPaths::setTestModeEnabled(true);
    const Folder folder;
    folder.mkdir(u"target/inside"_s);
    folder.mkdir(u"target/own"_s);
    folder.write(u"moved.txt"_s, "moved");
    folder.write(u"copied.txt"_s, "copied");
    folder.write(u"target/own.txt"_s, "own");
    FolderStacks stacks;
    stacks.setEntries({folder.url(u"target"_s).toString(QUrl::FullyEncoded)});
    const QString key = stacks.key(0);

    stacks.drop(key, {folder.url(u"moved.txt"_s)}, false);
    REQUIRE(QTest::qWaitFor([&]() {
        return folder.read(u"target/moved.txt"_s) == "moved" && !folder.has(u"moved.txt"_s);
    }));
    stacks.drop(key, {folder.url(u"copied.txt"_s)}, true);
    REQUIRE(QTest::qWaitFor([&]() {
        return folder.read(u"target/copied.txt"_s) == "copied";
    }));
    CHECK(folder.has(u"copied.txt"_s));

    // What is in the folder already stays as it is.
    stacks.drop(key, {folder.url(u"target/own.txt"_s)}, false);
    stacks.drop(key, {folder.url(u"target/own.txt"_s)}, true);
    // An unknown folder takes nothing.
    stacks.drop(u"file:///elsewhere"_s, {folder.url(u"copied.txt"_s)}, false);
    QTest::qWait(500);
    CHECK(folder.read(u"target/own.txt"_s) == "own");
    CHECK(folder.has(u"copied.txt"_s));
    CHECK(QDir(folder.path(u"target"_s)).entryList(QDir::Files).size() == 3);
    QStandardPaths::setTestModeEnabled(false);
}

TEST_CASE("A folder that does not answer holds one thread, whatever is dropped on it", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.mkdir(u"stalled"_s);
    folder.mkdir(u"fine"_s);
    FolderStacks stacks;
    stacks.setEntries({folder.url(u"stalled"_s).toString(QUrl::FullyEncoded), folder.url(u"fine"_s).toString(QUrl::FullyEncoded)});
    REQUIRE(QTest::qWaitFor([]() {
        return krema::offThreadRunning == 0;
    }));
    s_stalled = true;
    for (int i = 0; i < krema::MaxOffThread; ++i) {
        const QString name = QString::number(i);
        folder.write(name);
        stacks.drop(stacks.key(0), {folder.url(name)}, true);
    }
    CHECK(krema::offThreadRunning == 1);
    folder.write(u"file"_s);
    stacks.drop(stacks.key(1), {folder.url(u"file"_s)}, true);
    CHECK(QTest::qWaitFor([&]() {
        return folder.has(u"fine/file"_s);
    }));
    s_stalled = false;
    CHECK(QTest::qWaitFor([]() {
        return krema::offThreadRunning == 0;
    }));
}

TEST_CASE("Undo takes back the drop it was offered for, and nothing else", "[stacks]")
{
    guiApplication();
    QStandardPaths::setTestModeEnabled(true);
    const Folder folder;
    folder.mkdir(u"one"_s);
    folder.mkdir(u"two"_s);
    folder.write(u"first.txt"_s, "first");
    folder.write(u"second.txt"_s, "second");
    folder.write(u"two/first.txt"_s, "taken");
    FolderStacks stacks;
    stacks.setEntries({folder.url(u"one"_s).toString(QUrl::FullyEncoded), folder.url(u"two"_s).toString(QUrl::FullyEncoded)});
    const QString one = stacks.key(0);
    const QString two = stacks.key(1);
    const auto undoable = [&stacks](const QString &key) {
        return QTest::qWaitFor([&]() {
            return stacks.undoableDrop(key) != 0;
        });
    };
    // Runs as after "Skip All" in KDE's dialog.
    const auto copySkipping = [&](const QList<QUrl> &urls) {
        KIO::CopyJob *job = KIO::copy(urls, folder.url(u"two"_s), KIO::HideProgressInfo);
        job->setAutoSkip(true);
        QSignalSpy finished(job, &KJob::result);
        stacks.follow(job, two);
        REQUIRE(finished.wait());
        QTest::qWait(200); // the files are looked at in another thread
    };

    stacks.drop(one, {folder.url(u"first.txt"_s)}, true);
    REQUIRE(undoable(one));
    const quint64 first = stacks.undoableDrop(one);

    SECTION("a drop of which everything was skipped is none")
    {
        copySkipping({folder.url(u"first.txt"_s)});
        CHECK(stacks.undoableDrop(two) == 0);
        CHECK(stacks.undoableDrop(one) == first);
        stacks.undo(first);
        CHECK(QTest::qWaitFor([&]() {
            return !folder.has(u"one/first.txt"_s);
        }));
        CHECK(folder.read(u"two/first.txt"_s) == "taken");
    }

    SECTION("the finished part of a drop can be undone")
    {
        copySkipping({folder.url(u"second.txt"_s), folder.url(u"first.txt"_s)});
        REQUIRE(folder.has(u"two/second.txt"_s));
        REQUIRE(stacks.undoableDrop(two) != 0);
        stacks.undo(stacks.undoableDrop(two));
        CHECK(QTest::qWaitFor([&]() {
            return !folder.has(u"two/second.txt"_s);
        }));
        CHECK(folder.read(u"two/first.txt"_s) == "taken");
    }

    SECTION("an offer made before another drop does nothing")
    {
        stacks.drop(two, {folder.url(u"second.txt"_s)}, true);
        REQUIRE(undoable(two));
        CHECK(stacks.undoableDrop(one) == 0);
        stacks.undo(first);
        QTest::qWait(500);
        CHECK(folder.has(u"one/first.txt"_s));
        CHECK(folder.has(u"two/second.txt"_s));
    }

    SECTION("another file that took the name stays")
    {
        stacks.drop(two, {folder.url(u"second.txt"_s)}, false);
        REQUIRE(undoable(two));
        folder.write(u"other"_s, "other");
        REQUIRE(QFile::remove(folder.path(u"two/second.txt"_s)));
        REQUIRE(QFile::rename(folder.path(u"other"_s), folder.path(u"two/second.txt"_s)));
        stacks.undo(stacks.undoableDrop(two));
        QTest::qWait(500);
        CHECK(folder.read(u"two/second.txt"_s) == "other");
        CHECK(!folder.has(u"second.txt"_s));
    }

    SECTION("a moved file goes back, unless its place is taken")
    {
        stacks.drop(two, {folder.url(u"second.txt"_s)}, false);
        REQUIRE(undoable(two));
        folder.write(u"second.txt"_s, "new");
        const quint64 drop = stacks.undoableDrop(two);
        stacks.undo(drop);
        QTest::qWait(500);
        CHECK(folder.read(u"second.txt"_s) == "new");
        REQUIRE(QFile::remove(folder.path(u"second.txt"_s)));
        stacks.undo(drop);
        CHECK(QTest::qWaitFor([&]() {
            return folder.read(u"second.txt"_s) == "second" && !folder.has(u"two/second.txt"_s);
        }));
    }

    SECTION("a file replaced before the rest has arrived is not taken for the dropped one")
    {
        folder.write(u"third.txt"_s, "third");
        const auto origin = [&folder](const QString &name) {
            return FolderStacks::Origin{.file = *FileId::at(folder.path(name)), .folder = *FileId::ofFolder(folder.path())};
        };
        KIO::CopyJob *job = KIO::move({folder.url(u"second.txt"_s), folder.url(u"third.txt"_s)}, folder.url(u"two"_s), KIO::HideProgressInfo);
        stacks.follow(job, two, {{folder.path(u"second.txt"_s), origin(u"second.txt"_s)}, {folder.path(u"third.txt"_s), origin(u"third.txt"_s)}});
        QObject::connect(job, &KIO::CopyJob::copyingDone, job, [&folder](KIO::Job *, const QUrl &, const QUrl &to) {
            if (to.fileName() == u"second.txt") {
                folder.write(u"other"_s, "other");
                CHECK(QFile::remove(to.toLocalFile()));
                CHECK(QFile::rename(folder.path(u"other"_s), to.toLocalFile()));
            }
        });
        QSignalSpy finished(job, &KJob::result);
        REQUIRE(finished.wait());
        stacks.undo(stacks.undoableDrop(two));
        QTest::qWait(500);
        CHECK(folder.read(u"two/second.txt"_s) == "other");
        CHECK(folder.has(u"two/third.txt"_s));
        CHECK(!folder.has(u"second.txt"_s));
    }

    // KIO would ask in the middle, and then go on by name.
    SECTION("a copy that was changed stays, and so do the others")
    {
        folder.write(u"third.txt"_s, "third");
        stacks.drop(two, {folder.url(u"second.txt"_s), folder.url(u"third.txt"_s)}, true);
        REQUIRE(undoable(two));
        folder.write(u"two/third.txt"_s, "changed");
        QSignalSpy refused(&stacks, &FolderStacks::undoRefused);
        stacks.undo(stacks.undoableDrop(two));
        REQUIRE(refused.wait());
        CHECK(folder.read(u"two/third.txt"_s) == "changed");
        CHECK(folder.has(u"two/second.txt"_s));
    }

    SECTION("nothing on a disk that does not tell files apart")
    {
        s_noBirthTime = true;
        const bool copies = GENERATE(false, true);
        CAPTURE(copies);
        stacks.drop(two, {folder.url(u"second.txt"_s)}, copies);
        REQUIRE(QTest::qWaitFor([&]() {
            return folder.has(u"two/second.txt"_s);
        }));
        QTest::qWait(300);
        CHECK(stacks.undoableDrop(two) == 0);
        s_noBirthTime = false;
    }

    SECTION("nothing on a disk that keeps the time in steps of two seconds")
    {
        {
            QFile file(folder.path(u"second.txt"_s));
            REQUIRE(file.open(QIODevice::ReadWrite));
            REQUIRE(file.setFileTime(QDateTime::fromSecsSinceEpoch(1'700'000'001), QFileDevice::FileModificationTime));
        }
        KIO::CopyJob *job = KIO::copy({folder.url(u"second.txt"_s)}, folder.url(u"two"_s), KIO::HideProgressInfo);
        // As FAT does. KIO's undo would take the difference for a change.
        QObject::connect(job, &KIO::CopyJob::copyingDone, job, [](KIO::Job *, const QUrl &, const QUrl &to) {
            const std::array<timespec, 2> times{timespec{.tv_sec = 0, .tv_nsec = UTIME_OMIT}, timespec{.tv_sec = 1'700'000'000, .tv_nsec = 0}};
            CHECK(::utimensat(AT_FDCWD, QFile::encodeName(to.toLocalFile()).constData(), times.data(), 0) == 0);
        });
        QSignalSpy finished(job, &KJob::result);
        stacks.follow(job, two);
        REQUIRE(finished.wait());
        CHECK(stacks.undoableDrop(two) == 0);
    }

    SECTION("a copied folder is removed again, but not one that was there")
    {
        folder.mkdir(u"tree/inner"_s);
        folder.write(u"tree/inner/file"_s);
        const bool wasThere = GENERATE(false, true);
        CAPTURE(wasThere);
        if (wasThere) {
            folder.mkdir(u"two/tree/inner"_s);
            QTest::qWait(50);
        }
        // As after "Write Into All" in KDE's dialog.
        KIO::CopyJob *job = KIO::copy({folder.url(u"tree"_s)}, folder.url(u"two"_s), KIO::HideProgressInfo);
        job->setWriteIntoExistingDirectories(true);
        QSignalSpy finished(job, &KJob::result);
        stacks.follow(job, two);
        REQUIRE(finished.wait());
        REQUIRE(folder.has(u"two/tree/inner/file"_s));
        REQUIRE((stacks.undoableDrop(two) != 0) != wasThere);
        if (!wasThere) {
            stacks.undo(stacks.undoableDrop(two));
            CHECK(QTest::qWaitFor([&]() {
                return !folder.has(u"two/tree"_s);
            }));
        }
    }

    SECTION("a file that took the place of a copied link stays")
    {
        folder.mkdir(u"tree/inner"_s);
        REQUIRE(QFile::link(u"nowhere"_s, folder.path(u"tree/inner/link"_s)));
        stacks.drop(two, {folder.url(u"tree"_s)}, true);
        REQUIRE(undoable(two));
        REQUIRE(QFile::remove(folder.path(u"two/tree/inner/link"_s)));
        folder.write(u"two/tree/inner/link"_s, "mine");
        stacks.undo(stacks.undoableDrop(two));
        QTest::qWait(500);
        CHECK(folder.read(u"two/tree/inner/link"_s) == "mine");
    }

    SECTION("a moved file does not go into another folder of the old name")
    {
        folder.mkdir(u"home"_s);
        folder.write(u"home/moved.txt"_s, "moved");
        stacks.drop(two, {folder.url(u"home/moved.txt"_s)}, false);
        REQUIRE(undoable(two));
        REQUIRE(QFile::rename(folder.path(u"home"_s), folder.path(u"away"_s)));
        folder.mkdir(u"home"_s);
        stacks.undo(stacks.undoableDrop(two));
        QTest::qWait(500);
        CHECK(folder.has(u"two/moved.txt"_s));
        CHECK(!folder.has(u"home/moved.txt"_s));
    }

    SECTION("nor into another folder that a link leads to by then")
    {
        folder.mkdir(u"home"_s);
        folder.write(u"home/moved.txt"_s, "moved");
        const QString link = folder.path(u"link"_s);
        REQUIRE(QFile::link(folder.path(u"home"_s), link));
        stacks.drop(two, {QUrl::fromLocalFile(link + u"/moved.txt"_s)}, false);
        REQUIRE(undoable(two));
        const quint64 drop = stacks.undoableDrop(two);
        // The link itself stays; what is behind it does not.
        REQUIRE(QFile::rename(folder.path(u"home"_s), folder.path(u"away"_s)));
        folder.mkdir(u"home"_s);
        QSignalSpy refused(&stacks, &FolderStacks::undoRefused);
        stacks.undo(drop);
        REQUIRE(refused.wait());
        CHECK(folder.has(u"two/moved.txt"_s));
        CHECK(!folder.has(u"home/moved.txt"_s));

        REQUIRE(QDir(folder.path(u"home"_s)).removeRecursively());
        REQUIRE(QFile::rename(folder.path(u"away"_s), folder.path(u"home"_s)));
        stacks.undo(drop);
        CHECK(QTest::qWaitFor([&]() {
            return folder.read(u"home/moved.txt"_s) == "moved";
        }));
    }
    QStandardPaths::setTestModeEnabled(false);
}

TEST_CASE("Listing follows no links and reads only files and folders", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.mkdir(u"dir"_s);
    folder.write(u"file.txt"_s);
    REQUIRE(QFile::link(folder.path(u"dir"_s), folder.path(u"link"_s)));
    REQUIRE(::mkfifo(QFile::encodeName(folder.path(u"pipe"_s)).constData(), 0600) == 0);
    const FolderListing listing = krema::readFolder(folder.path(), FolderSort::Name);
    REQUIRE(listing.entries.size() == 3); // no pipe: reading it does not end
    CHECK(listing.entries.at(0).isDir);
    const auto &link = listing.entries.at(2);
    CHECK(link.name == u"link");
    CHECK(link.isLink);
    CHECK_FALSE(link.isDir);
    CHECK_FALSE(link.previewable);

    folder.write(u"dir/inside"_s);
    FolderContents contents;
    contents.open(folder.path(), FolderSort::Name);
    // Once it is known where it leads, it is among the folders.
    REQUIRE(shows(contents, {u"dir"_s, u"link"_s, u"file.txt"_s}));
    CHECK(contents.isDir(1));
    contents.enter(1);
    CHECK(shows(contents, {u"inside"_s}));
}

TEST_CASE("A link to a folder is shown as one", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.mkdir(u"dir"_s);
    folder.write(u"file.txt"_s);
    REQUIRE(QFile::link(folder.path(u"dir"_s), folder.path(u"to dir"_s)));
    REQUIRE(QFile::link(folder.path(u"file.txt"_s), folder.path(u"to file"_s)));
    REQUIRE(QFile::link(folder.path(u"gone"_s), folder.path(u"to nothing"_s)));

    FolderContents contents;
    const QAbstractItemModelTester tester(&contents, QAbstractItemModelTester::FailureReportingMode::Fatal);
    contents.open(folder.path(), GENERATE(FolderSort::Name, FolderSort::Type));
    CHECK(QTest::qWaitFor(
        [&]() {
            return names(contents) == QStringList{u"dir"_s, u"to dir"_s, u"file.txt"_s, u"to file"_s, u"to nothing"_s};
        },
        kTimeoutMs));
    CHECK(contents.at(1).iconName == u"inode-directory"_s);
    CHECK(contents.isDir(1));
    CHECK_FALSE(contents.isDir(3));
    CHECK_FALSE(contents.isDir(4));

    // It leads to a file from now on.
    REQUIRE(QFile::remove(folder.path(u"to dir"_s)));
    REQUIRE(QFile::link(folder.path(u"file.txt"_s), folder.path(u"to dir"_s)));
    CHECK(QTest::qWaitFor(
        [&]() {
            return contents.count() == 5 && names(contents).at(0) == u"dir"_s && !contents.isDir(1);
        },
        kTimeoutMs));
}

TEST_CASE("A link that does not answer does not hold up its folder", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.mkdir(u"dir"_s);
    folder.write(u"file.txt"_s);
    REQUIRE(QFile::link(folder.path(u"dir"_s), folder.path(u"unreachable"_s)));
    const QStringList asListed{u"dir"_s, u"file.txt"_s, u"unreachable"_s};
    REQUIRE(QTest::qWaitFor(
        []() {
            return krema::offThreadRunning == 0;
        },
        kTimeoutMs));

    FolderContents contents;
    s_stalled = true;
    for (int i = 0; i < krema::MaxOffThread + 2; ++i) {
        contents.open(folder.path(), FolderSort::Name);
        const bool shown = QTest::qWaitFor(
            [&]() {
                return !contents.isLoading();
            },
            kTimeoutMs);
        CHECK(shown);
        CHECK(names(contents) == asListed);
    }
    CHECK(krema::offThreadRunning == 1); // however often it was opened
    contents.clear();
    s_stalled = false;
    REQUIRE(QTest::qWaitFor(
        []() {
            return krema::offThreadRunning == 0;
        },
        kTimeoutMs));

    // The drive is back.
    contents.open(folder.path(), FolderSort::Name);
    CHECK(QTest::qWaitFor(
        [&]() {
            return names(contents) == QStringList{u"dir"_s, u"unreachable"_s, u"file.txt"_s};
        },
        kTimeoutMs));
}

TEST_CASE("A huge folder is cut, and a scan nobody waits for stops", "[stacks]")
{
    guiApplication();
    const Folder folder;
    for (int i = 0; i < krema::MaxFolderEntries; ++i) {
        folder.write(QString::number(i), {});
    }
    CHECK_FALSE(krema::readFolder(folder.path(), FolderSort::Name).cut);
    folder.write(u"one more"_s);
    const FolderListing listing = krema::readFolder(folder.path(), FolderSort::Name);
    CHECK(listing.cut);
    CHECK(listing.entries.size() == krema::MaxFolderEntries);

    const std::atomic_bool stop = true;
    CHECK(krema::readFolder(folder.path(), FolderSort::Name, &stop).entries.isEmpty());
}

// How long it takes from a change until the folder is read again. A slow machine
// makes that longer, never shorter, so only the least time is checked.
TEST_CASE("A folder that changes all the time is read less and less often", "[stacks]")
{
    guiApplication();
    const Folder folder;
    FolderContents contents;
    QElapsedTimer sinceRead;
    QObject::connect(&contents, &FolderContents::changed, &contents, [&]() {
        sinceRead.start();
    });
    contents.open(folder.path(), FolderSort::Name);
    REQUIRE(shows(contents, {}));
    qint64 pause = 250;
    for (int i = 1; i <= 3; ++i) {
        QElapsedTimer sinceChange;
        sinceChange.start();
        folder.write(QString::number(i));
        QCoreApplication::processEvents(); // the change is noticed
        // On a machine that stood still, the folder did not change for a while.
        pause = sinceRead.elapsed() < pause ? 2 * pause : 250;
        CAPTURE(i, pause);
        REQUIRE(QTest::qWaitFor(
            [&]() {
                return contents.count() == i;
            },
            30000));
        CHECK(sinceChange.elapsed() > pause * 9 / 10); // timers can be 5 % early
    }
}

TEST_CASE("A folder that changes while it is read is read less and less often, too", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u"stalled"_s);
    FolderContents contents;
    contents.open(folder.path(), FolderSort::Name);
    REQUIRE(shows(contents, {u"stalled"_s}));
    const auto release = qScopeGuard([] {
        s_stalled = false;
    });
    // Before the next read can start: every read waits until it is let go.
    const auto hold = [] {
        s_waiting = false;
        s_stalled = true;
    };
    QObject::connect(&contents, &FolderContents::changed, &contents, hold);
    const auto isRead = [] {
        return QTest::qWaitFor(
            []() {
                return s_waiting.load();
            },
            30000);
    };
    hold();
    folder.write(u"0"_s);
    REQUIRE(isRead());
    for (const int pause : {500, 1000}) {
        CAPTURE(pause);
        QTest::qSleep(100); // so the read before is longer ago than the pause, however early the timer was
        QElapsedTimer sinceChange;
        sinceChange.start();
        folder.write(QString::number(pause));
        QCoreApplication::processEvents(); // the change is noticed
        s_stalled = false;
        const int count = contents.count();
        REQUIRE(QTest::qWaitFor(
            [&]() {
                return contents.count() > count;
            },
            30000));
        REQUIRE(isRead());
        CHECK(sinceChange.elapsed() > pause * 9 / 10);
    }
}

TEST_CASE("A file is known by more than its name and row", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u"b"_s);
    folder.write(u"c"_s);
    FolderContents contents;
    contents.open(folder.path(), FolderSort::Name);
    REQUIRE(shows(contents, {u"b"_s, u"c"_s}));
    const QString b = contents.token(0);
    const QString c = contents.token(1);
    folder.write(u"a"_s);
    folder.write(u"other"_s, "other");
    REQUIRE(QFile::remove(folder.path(u"c"_s)));
    REQUIRE(QFile::rename(folder.path(u"other"_s), folder.path(u"c"_s)));
    REQUIRE(shows(contents, {u"a"_s, u"b"_s, u"c"_s}));
    CHECK(contents.rowOf(b) == 1);
    CHECK(contents.rowOf(c) == -1);
    CHECK(contents.token(3).isEmpty());
    CHECK(contents.rowOf({}) == -1);
}

TEST_CASE("Saved entries are not touched before the dock is there", "[stacks]")
{
    guiApplication();
    const Folder folder;
    folder.write(u".directory"_s, "[Desktop Entry]\nIcon=folder-music\n");
    FolderStacks stacks;
    stacks.setEntries({folder.url().toString(QUrl::FullyEncoded)});
    QTest::qWait(300);
    CHECK(stacks.iconName(0) == u"folder");
    stacks.lookUpIcons();
    CHECK(QTest::qWaitFor([&]() {
        return stacks.iconName(0) == u"folder-music";
    }));
}
