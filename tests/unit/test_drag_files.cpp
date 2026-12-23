// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "platform/dragfiles.h"

#include <catch2/catch_test_macros.hpp>

#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>

#include <array>
#include <chrono>
#include <filesystem>
#include <thread>
#include <unistd.h>
#include <utility>

using namespace Qt::StringLiterals;
using krema::DragFiles;

namespace
{

/// source/ holds what is dragged, other/ the files its links lead to.
struct Tree {
    QTemporaryDir dir;

    Tree()
    {
        const QDir root(dir.path());
        REQUIRE(root.mkpath(u"source"_s));
        REQUIRE(root.mkpath(u"other/dir"_s));
        for (const QString &file : {u"source/plain.txt"_s, u"other/file.txt"_s, u"other/same.txt"_s}) {
            write(file);
        }
        link(u"other/file.txt"_s, u"source/link.txt"_s);
        link(u"other/same.txt"_s, u"source/same.txt"_s);
        link(u"other/dir"_s, u"source/dirlink"_s);
        link(u"other/gone"_s, u"source/broken"_s);
        link(u"source"_s, u"alias"_s);
    }
    [[nodiscard]] QString path(const QString &name) const
    {
        return QDir(QDir(dir.path()).canonicalPath()).filePath(name);
    }
    [[nodiscard]] QUrl url(const QString &name) const
    {
        return QUrl::fromLocalFile(path(name));
    }
    void write(const QString &name) const
    {
        QFile file(path(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
    }
    void link(const QString &target, const QString &name) const
    {
        REQUIRE(QFile::link(path(target), path(name)));
    }
};

} // namespace

TEST_CASE("A dragged link is matched with the file the portal grants for it", "[dragfiles]")
{
    const Tree t;
    REQUIRE(DragFiles::matches({t.url(u"source/plain.txt"_s)}, {t.path(u"source/plain.txt"_s)}));
    REQUIRE(DragFiles::matches({t.url(u"source/link.txt"_s)}, {t.path(u"other/file.txt"_s)}));
    REQUIRE(DragFiles::matches({t.url(u"source/same.txt"_s)}, {t.path(u"other/same.txt"_s)}));
    REQUIRE(DragFiles::matches({t.url(u"source/dirlink"_s)}, {t.path(u"other/dir"_s)}));
    REQUIRE(DragFiles::matches({t.url(u"source/plain.txt"_s), t.url(u"source/link.txt"_s)}, {t.path(u"source/plain.txt"_s), t.path(u"other/file.txt"_s)}));
    // The same entry through a linked directory.
    REQUIRE(DragFiles::matches({t.url(u"alias/plain.txt"_s)}, {t.path(u"source/plain.txt"_s)}));
}

TEST_CASE("Files the portal did not grant are refused", "[dragfiles]")
{
    const Tree t;
    const QString plain = t.path(u"source/plain.txt"_s);
    REQUIRE_FALSE(DragFiles::matches({t.url(u"other/file.txt"_s)}, {plain}));
    // Same name, another directory: not a link, so another file.
    REQUIRE_FALSE(DragFiles::matches({t.url(u"other/same.txt"_s)}, {t.path(u"source/plain.txt"_s)}));
    REQUIRE_FALSE(DragFiles::matches({t.url(u"source/link.txt"_s)}, {t.path(u"other/same.txt"_s)}));
    REQUIRE_FALSE(DragFiles::matches({t.url(u"source/broken"_s)}, {t.path(u"other/file.txt"_s)}));
    // More or fewer files than listed.
    REQUIRE_FALSE(DragFiles::matches({t.url(u"source/plain.txt"_s)}, {}));
    REQUIRE_FALSE(DragFiles::matches({t.url(u"source/plain.txt"_s)}, {plain, t.path(u"other/file.txt"_s)}));
    REQUIRE_FALSE(DragFiles::matches({t.url(u"source/plain.txt"_s), t.url(u"source/link.txt"_s)}, {plain}));
    REQUIRE_FALSE(DragFiles::matches({QUrl(u"https://example.org/plain.txt"_s)}, {plain}));
}

TEST_CASE("A URI list is read as a whole", "[dragfiles]")
{
    REQUIRE(DragFiles::parseUriList("# note\r\nfile:///a%20b.txt\r\nfile:///c%2541\r\n")
            == QList<QUrl>{QUrl::fromLocalFile(u"/a b.txt"_s), QUrl::fromLocalFile(u"/c%41"_s)});
    // "link/" would be the directory behind the link.
    REQUIRE(DragFiles::parseUriList("file:///dirlink/\n") == QList<QUrl>{QUrl::fromLocalFile(u"/dirlink"_s)});
    REQUIRE(DragFiles::parseUriList("file:///a\r\nsBw2t_zMlT2gNZ\r\n").isEmpty());
    REQUIRE(DragFiles::parseUriList("").isEmpty());
    const QByteArray entry("file:///a\n");
    REQUIRE(DragFiles::parseUriList(entry.repeated(DragFiles::MaxEntries)).size() == DragFiles::MaxEntries);
    REQUIRE(DragFiles::parseUriList(entry.repeated(DragFiles::MaxEntries + 1)).isEmpty());
    // Lines that are no entries count as well: the scan has an end.
    REQUIRE(DragFiles::parseUriList(entry + QByteArray(DragFiles::MaxEntries, '\n')).size() == 1);
    REQUIRE(DragFiles::parseUriList(entry + QByteArray(3 * DragFiles::MaxEntries, '\n')).isEmpty());
}

TEST_CASE("The transfer key is waited for, but not for long", "[dragfiles]")
{
    using namespace std::chrono_literals;
    std::array<int, 2> pipe{};
    REQUIRE(::pipe(pipe.data()) == 0);
    const auto send = [&pipe](const QByteArray &data) {
        REQUIRE(::write(pipe[1], data.constData(), data.size()) == data.size());
    };

    SECTION("It arrives in time")
    {
        std::jthread source([&pipe] {
            std::this_thread::sleep_for(30ms);
            [[maybe_unused]] const auto written = ::write(pipe[1], "key", 3);
            ::close(std::exchange(pipe[1], -1));
        });
        REQUIRE(DragFiles::readKey(pipe[0], QDeadlineTimer(5s)) == "key");
    }
    SECTION("It never arrives, or not all of it")
    {
        QElapsedTimer timer;
        timer.start();
        REQUIRE(DragFiles::readKey(pipe[0], QDeadlineTimer(50ms)).isEmpty());
        send("ke");
        REQUIRE(DragFiles::readKey(pipe[0], QDeadlineTimer(50ms)).isEmpty());
        REQUIRE(timer.elapsed() < 2000);
    }
    SECTION("It is no key")
    {
        send(QByteArray(8192, 'x'));
        REQUIRE(DragFiles::readKey(pipe[0], QDeadlineTimer(5s)).isEmpty());
    }
    SECTION("The source gives up")
    {
        ::close(std::exchange(pipe[1], -1));
        REQUIRE(DragFiles::readKey(pipe[0], QDeadlineTimer(5s)).isEmpty());
    }
    REQUIRE(DragFiles::readKey(-1, QDeadlineTimer(5s)).isEmpty());
    ::close(pipe[0]);
    if (pipe[1] >= 0) {
        ::close(pipe[1]);
    }
}

TEST_CASE("A replaced file is told from the dragged one", "[dragfiles]")
{
    const Tree t;
    const QUrl plain = t.url(u"source/plain.txt"_s);
    const auto before = DragFiles::identity(plain);
    REQUIRE(before);
    REQUIRE(before == DragFiles::identity(plain));
    t.write(u"source/new"_s);
    std::filesystem::rename(t.path(u"source/new"_s).toStdString(), t.path(u"source/plain.txt"_s).toStdString());
    REQUIRE(DragFiles::identity(plain) != before);

    // The link itself, not the file behind it.
    REQUIRE(DragFiles::identity(t.url(u"source/link.txt"_s)) != DragFiles::identity(t.url(u"other/file.txt"_s)));
    REQUIRE(DragFiles::identity(t.url(u"source/broken"_s)));
    REQUIRE_FALSE(DragFiles::identity(t.url(u"other/gone"_s)));
}
