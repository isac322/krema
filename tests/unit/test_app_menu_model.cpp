// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// AppMenuModel against a private XDG tree: KSycoca builds its database from it
// on first use, so every case runs in a process of its own (ownprocess.h).

#include "ownprocess.h"

#include "models/appmenumodel.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <KSycoca>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>

#include <memory>

using krema::AppMenuModel;

namespace
{

void writeFile(const QString &path, const QByteArray &contents)
{
    REQUIRE(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    REQUIRE(file.write(contents) == contents.size());
}

QStringList rows(const AppMenuModel &model)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(); ++row) {
        names << model.index(row).data().toString();
    }
    return names;
}

QStringList categoryNames(const AppMenuModel &model)
{
    QStringList names;
    const auto categories = model.categories();
    for (const QVariant &category : categories) {
        names << category.toMap().value(QStringLiteral("name")).toString();
    }
    return names;
}

class Fixture
{
public:
    Fixture()
    {
        REQUIRE(m_dir.isValid());
        qputenv("LC_ALL", "C.UTF-8");
        qunsetenv("LANGUAGE");
        qunsetenv("XDG_MENU_PREFIX");
        qputenv("XDG_CURRENT_DESKTOP", "KDE");
        qputenv("XDG_DATA_HOME", path("data").toLocal8Bit());
        qputenv("XDG_DATA_DIRS", path("data-dir").toLocal8Bit());
        qputenv("XDG_CONFIG_HOME", path("config").toLocal8Bit());
        qputenv("XDG_CONFIG_DIRS", path("config-dir").toLocal8Bit());
        qputenv("XDG_CACHE_HOME", path("cache").toLocal8Bit());
        REQUIRE(QDir().mkpath(path("cache")));

        addApp("org.example.painter", "Painter", "Categories=Graphics;\nGenericName=Image Editor\nKeywords=raster;bitmap;\n");
        addApp("org.example.viewer", "image viewer", "Categories=Graphics;\n");
        addApp("org.example.browser", "Browser", "Categories=Network;\nExec=krema-web %u\n");
        addApp("org.example.cafe", "Café Finder", "Categories=Network;\n");
        addApp("org.example.dolphin", "돌핀", "Categories=Network;\n");
        addApp("org.example.loose", "Loose", "");
        addApp("org.example.removed", "Removed", "Categories=Graphics;\n");
        addApp("org.example.nodisplay", "Internal", "Categories=Graphics;\nNoDisplay=true\n");
        addApp("org.example.gnome", "Foreign", "Categories=Graphics;\nOnlyShowIn=GNOME;\n");
        // KMenuEdit moves a deleted entry to the ".hidden" menu.
        writeFile(path("config-dir/menus/applications.menu"), R"(<!DOCTYPE Menu PUBLIC "-//freedesktop//DTD Menu 1.0//EN"
 "http://www.freedesktop.org/standards/menu-spec/1.0/menu.dtd">
<Menu><Name>Applications</Name><DefaultAppDirs/><DefaultDirectoryDirs/>
<Menu><Name>Web</Name><Include><Category>Network</Category></Include></Menu>
<Menu><Name>Art</Name>
 <Menu><Name>Nested</Name><Include><Category>Graphics</Category></Include>
  <Exclude><Filename>org.example.removed.desktop</Filename></Exclude></Menu></Menu>
<Menu><Name>Empty</Name><Include><Category>Game</Category></Include></Menu>
<Menu><Name>.hidden</Name><Include><Filename>org.example.removed.desktop</Filename></Include></Menu>
</Menu>)");
        if (!QCoreApplication::instance()) {
            static int argc = 1;
            static char name[] = "krema-app-menu-test";
            static char *argv[] = {name, nullptr};
            m_app = std::make_unique<QCoreApplication>(argc, argv);
        }
    }

    void addApp(const char *id, const char *name, const QByteArray &extra)
    {
        const QByteArray exec = extra.contains("Exec=") ? QByteArray() : QByteArray("Exec=true\n");
        writeFile(path("data-dir/applications/") + QLatin1String(id) + QLatin1String(".desktop"),
                  QByteArray("[Desktop Entry]\nType=Application\nName=") + name + "\n" + exec + extra);
    }

    QString path(const char *relative) const
    {
        return m_dir.path() + QLatin1Char('/') + QLatin1String(relative);
    }

private:
    QTemporaryDir m_dir;
    std::unique_ptr<QCoreApplication> m_app;
};

} // namespace

TEST_CASE("The app menu lists the menu-visible applications by name", "[appmenu][sycoca]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    Fixture fixture;
    AppMenuModel model;
    REQUIRE(model.rowCount() == 0);
    model.ensureLoaded();
    // Without NoDisplay, other desktops' and removed applications, with the
    // application no category claims.
    REQUIRE(rows(model)
            == QStringList{QStringLiteral("Browser"),
                           QStringLiteral("Café Finder"),
                           QStringLiteral("image viewer"),
                           QStringLiteral("Loose"),
                           QStringLiteral("Painter"),
                           QStringLiteral("돌핀")});
}

TEST_CASE("App menu categories follow the application menu", "[appmenu][sycoca]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    Fixture fixture;
    AppMenuModel model;
    model.ensureLoaded();
    REQUIRE(categoryNames(model) == QStringList{QStringLiteral("All Applications"), QStringLiteral("Art"), QStringLiteral("Web")});
    // Applications of nested menus count for the top category.
    model.setCategory(1);
    REQUIRE(rows(model) == QStringList{QStringLiteral("image viewer"), QStringLiteral("Painter")});
    model.setCategory(7);
    REQUIRE(model.category() == 1);

    // A search ignores the category, clearing it returns there.
    model.setSearchText(QStringLiteral("browser"));
    REQUIRE(rows(model) == QStringList{QStringLiteral("Browser")});
    model.setSearchText(QString());
    REQUIRE(rows(model).size() == 2);
}

TEST_CASE("App menu search ranks name matches first", "[appmenu][sycoca]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    Fixture fixture;
    AppMenuModel model;
    model.ensureLoaded();
    const auto search = [&model](const char *text) {
        model.setSearchText(QString::fromUtf8(text));
        return rows(model);
    };
    // Name before generic name
    REQUIRE(search("image") == QStringList{QStringLiteral("image viewer"), QStringLiteral("Painter")});
    // Every word has to match, in any field and order
    REQUIRE(search("EDITOR  paint") == QStringList{QStringLiteral("Painter")});
    REQUIRE(search("bitmap") == QStringList{QStringLiteral("Painter")});
    // Executable, accents, unfinished Hangul syllable
    REQUIRE(search("krema-web") == QStringList{QStringLiteral("Browser")});
    REQUIRE(search("cafe") == QStringList{QStringLiteral("Café Finder")});
    REQUIRE(search("도") == QStringList{QStringLiteral("돌핀")});
    REQUIRE(search("nothing like it").isEmpty());
    REQUIRE_FALSE(model.service(0));
}

TEST_CASE("The app menu follows installed and removed applications", "[appmenu][sycoca]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    Fixture fixture;
    AppMenuModel model;
    model.ensureLoaded();
    model.setCategory(2);
    REQUIRE(rows(model).contains(QStringLiteral("Browser")));

    fixture.addApp("org.example.mail", "Mail", "Categories=Network;\n");
    REQUIRE(QFile::remove(fixture.path("data-dir/applications/org.example.browser.desktop")));

    // KSycoca trusts its last look at the directories for 1.5 s.
    QThread::msleep(1600);
    KSycoca::self()->ensureCacheValid();

    // Closed: the change waits for the next open.
    Q_EMIT KSycoca::self()->databaseChanged();
    REQUIRE(rows(model).contains(QStringLiteral("Browser")));

    SECTION("with the next open")
    {
        model.ensureLoaded();
    }
    SECTION("at once while open")
    {
        model.setActive(true);
        Q_EMIT KSycoca::self()->databaseChanged();
    }
    REQUIRE(rows(model) == QStringList{QStringLiteral("Café Finder"), QStringLiteral("Mail"), QStringLiteral("돌핀")});
    REQUIRE(model.category() == 2);
}

TEST_CASE("Every app menu keeps its own search and category", "[appmenu][sycoca]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    Fixture fixture;
    AppMenuModel first;
    first.ensureLoaded();
    AppMenuModel second; // of a dock created later
    second.ensureLoaded();
    const QStringList all = rows(first);
    REQUIRE(rows(second) == all);

    first.setCategory(1);
    REQUIRE(second.category() == 0);
    second.setSearchText(QStringLiteral("browser"));
    REQUIRE(first.searchText().isEmpty());
    REQUIRE(rows(first) == QStringList{QStringLiteral("image viewer"), QStringLiteral("Painter")});

    // Closing one menu leaves the other one following changes.
    first.setActive(true);
    second.setActive(true);
    first.setActive(false);
    fixture.addApp("org.example.browser2", "Browser Two", "Categories=Network;\n");
    QThread::msleep(1600);
    KSycoca::self()->ensureCacheValid();
    Q_EMIT KSycoca::self()->databaseChanged();
    REQUIRE(rows(second) == QStringList{QStringLiteral("Browser"), QStringLiteral("Browser Two")});
}

TEST_CASE("App menu search follows Hangul while it is composed", "[appmenu][sycoca]")
{
    if (krema::test::ranInOwnProcess()) {
        return;
    }
    Fixture fixture;
    fixture.addApp("org.example.calc", "\uacc4\uc0b0\uae30", "Categories=Office;\n");
    fixture.addApp("org.example.screen", "\ud654\uba74 \uc77d\uae30", "Categories=Office;\n");
    AppMenuModel model;
    model.ensureLoaded();

    // What an input method shows after each key.
    const auto [name, states] = GENERATE(table<const char *, QStringList>({
        {"\uacc4\uc0b0\uae30",
         {QStringLiteral("\u3131"),
          QStringLiteral("\uacc4"),
          QStringLiteral("\uacd7"),
          QStringLiteral("\uacc4\uc0ac"),
          QStringLiteral("\uacc4\uc0b0"),
          QStringLiteral("\uacc4\uc0b0\u3131"),
          QStringLiteral("\uacc4\uc0b0\uae30")}},
        {"\ud654\uba74 \uc77d\uae30",
         {QStringLiteral("\u314e"),
          QStringLiteral("\ud638"),
          QStringLiteral("\ud654"),
          QStringLiteral("\ud654\uba74 \uc77d"),
          QStringLiteral("\ud654\uba74 \uc77d\u3131")}},
    }));
    for (const QString &state : states) {
        CAPTURE(state.toStdString());
        model.setSearchText(state);
        REQUIRE(rows(model).contains(QString::fromUtf8(name)));
    }
}
