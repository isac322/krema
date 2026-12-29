// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "config/menulayout.h"
#include "coreapplication.h"
#include "krema.h"
#include "scopedconfighome.h"
#include "shell/settingshistory.h"

#include <QSet>
#include <QSignalSpy>

#include <catch2/catch_test_macros.hpp>

using namespace Qt::StringLiterals;
using krema::MenuLayout;

namespace
{

struct Fixture {
    std::unique_ptr<QCoreApplication> application = createCoreApplicationIfNeeded();
    ScopedConfigHome home;
    KremaSettings settings;
    MenuLayout &layout = *MenuLayout::of(&settings);

    /// The rows as short texts: "-" a separator, "[…]" a title, "> a b" a submenu.
    static QStringList rows(const QVariantList &picture)
    {
        QStringList texts;
        for (const QVariant &value : picture) {
            const QVariantMap row = value.toMap();
            const QString kind = row.value(u"kind"_s).toString();
            if (kind == u"separator"_s) {
                texts.append(u"-"_s);
            } else if (kind == u"section"_s) {
                texts.append(u'[' + row.value(u"text"_s).toString() + u']');
            } else if (row.contains(u"more"_s)) {
                QStringList under{u">"_s};
                for (const QVariant &entry : row.value(u"more"_s).toList()) {
                    under.append(entry.toMap().value(u"entry"_s).toString());
                }
                texts.append(under.join(u' '));
            } else if (kind == u"entry"_s) {
                texts.append(row.value(u"entry"_s).toString());
            }
        }
        return texts;
    }

    [[nodiscard]] QStringList groupIds() const
    {
        QStringList ids;
        for (const QVariant &group : layout.groups()) {
            ids.append(group.toMap().value(u"id"_s).toString());
        }
        return ids;
    }
};

const QStringList kWindowActions{u"move"_s,
                                 u"resize"_s,
                                 u"maximize"_s,
                                 u"minimize"_s,
                                 u"keep-above"_s,
                                 u"keep-below"_s,
                                 u"fullscreen"_s,
                                 u"no-border"_s,
                                 u"hide-from-screencast"_s};

} // namespace

TEST_CASE_METHOD(Fixture, "The default menu has its groups in order, told apart by titles and separators", "[menu-layout]")
{
    settings.setMenuRecentCount(2);
    CHECK(rows(layout.picture())
          == QStringList{u"[Windows]"_s,
                         u"window-list"_s,
                         u"window-list"_s,
                         u"[Recent Files]"_s,
                         u"recent-files"_s,
                         u"recent-files"_s,
                         u"-"_s,
                         u"forget-recent"_s,
                         u"[Actions]"_s,
                         u"app-actions"_s,
                         u"mute"_s,
                         u"-"_s,
                         u"new-window"_s,
                         u"move-to-desktop"_s,
                         u"activities"_s,
                         u"pin"_s,
                         u"-"_s,
                         u"remove-recent"_s,
                         u"never-keep"_s,
                         u"-"_s,
                         u"> "_s + kWindowActions.join(u' '),
                         u"clear-notifications"_s,
                         u"-"_s,
                         u"settings"_s,
                         u"-"_s,
                         u"close-windows"_s});
}

TEST_CASE_METHOD(Fixture, "Without what is for closed apps, the picture is the menu of a running app", "[menu-layout]")
{
    settings.setMenuRecentCount(1);
    const auto running = [this] {
        QVariantList picture = layout.picture();
        picture.removeIf([](const QVariant &row) {
            return row.toMap().value(u"closedApp"_s).toBool();
        });
        return rows(picture);
    };
    const QStringList all = running();
    const qsizetype pin = all.indexOf(u"pin"_s);
    CHECK(all.at(pin + 1).startsWith(u"> move"_s));
    // No separator stays behind when they come first either.
    layout.moveEntry(u"pin"_s, 2);
    CHECK(running() == all);
    // A group never loses its last row, by which it is selected.
    layout.setEnabled(u"pin"_s, false);
    CHECK(running().contains(u"remove-recent"_s));
}

TEST_CASE_METHOD(Fixture, "The picture says what the menu of that app says", "[menu-layout]")
{
    const auto textOf = [this](const QString &launcher, const QString &group) {
        return layout.picture({group}, {{u"launcher"_s, launcher}}).constLast().toMap().value(u"text"_s).toString();
    };
    settings.setPinnedLaunchers({u"applications:a.desktop"_s});
    layout.setEnabled(u"remove-recent"_s, false);
    layout.setEnabled(u"never-keep"_s, false);
    CHECK(textOf(u"applications:a.desktop"_s, u"dock"_s) == u"Unpin from Dock"_s);
    CHECK(textOf(u"applications:b.desktop"_s, u"dock"_s) == u"Pin to Dock"_s);
    // It has two windows.
    CHECK(textOf({}, u"close"_s) == u"Close All"_s);
}

TEST_CASE_METHOD(Fixture, "A menu without anything keeps Krema Settings", "[menu-layout]")
{
    for (const QString &id : groupIds()) {
        layout.setEnabled(id, false);
    }
    CHECK(layout.shownGroups().isEmpty());
    CHECK(rows(layout.picture()) == QStringList{u"-"_s, u"settings"_s});
    // A card still shows what its group has.
    CHECK(rows(layout.picture({u"sound"_s})) == QStringList{u"-"_s, u"mute"_s});
}

TEST_CASE_METHOD(Fixture, "Ids of another version are kept and take no place", "[menu-layout]")
{
    settings.setMenuGroups({u"future"_s, u"close"_s, u"windows"_s});
    settings.setMenuHidden({u"future-entry"_s});
    // The others stand behind the one they follow by default.
    CHECK(groupIds().first(3) == QStringList{u"close"_s, u"windows"_s, u"recent"_s});
    CHECK(groupIds().size() == 11);

    layout.moveGroup(u"windows"_s, 0);
    CHECK(groupIds().first(2) == QStringList{u"windows"_s, u"close"_s});
    layout.applyPreset(u"short"_s);
    CHECK(layout.preset() == u"short"_s);
    CHECK(settings.menuGroups().contains(u"future"_s));
    CHECK(settings.menuHidden().contains(u"future-entry"_s));
}

TEST_CASE_METHOD(Fixture, "Moving there and back stores nothing", "[menu-layout]")
{
    layout.moveGroup(u"close"_s, 0);
    CHECK(groupIds().constFirst() == u"close"_s);
    layout.moveGroup(u"close"_s, 10);
    CHECK(settings.menuGroups().isEmpty());

    layout.moveEntry(u"activities"_s, 0);
    CHECK(layout.shownEntries(u"window"_s) == QStringList{u"activities"_s, u"new-window"_s, u"move-to-desktop"_s});
    CHECK(layout.preset().isEmpty());
    layout.moveEntry(u"activities"_s, 2);
    CHECK(settings.menuOrder().isEmpty());
    CHECK(layout.preset() == u"krema"_s);
}

TEST_CASE_METHOD(Fixture, "An entry leaves More in one change", "[menu-layout]")
{
    QSignalSpy changed(&layout, &MenuLayout::changed);
    layout.moveEntry(u"maximize"_s, 0, u"menu"_s);
    CHECK(changed.count() == 1);
    CHECK(layout.isInline(u"maximize"_s));
    CHECK(rows(layout.picture({u"more"_s})).at(1) == u"maximize"_s);
    CHECK(rows(layout.picture({u"more"_s})).at(2) == u"> move resize minimize keep-above keep-below fullscreen no-border hide-from-screencast"_s);
    layout.setPlace(u"maximize"_s, u"more"_s);
    CHECK_FALSE(layout.isInline(u"maximize"_s));
    // Only window actions can be there.
    layout.setPlace(u"pin"_s, u"more"_s);
    CHECK(layout.isInline(u"pin"_s));
}

TEST_CASE_METHOD(Fixture, "Switching a group on shows something", "[menu-layout]")
{
    layout.setEnabled(u"new-window"_s, false);
    layout.setEnabled(u"window"_s, false);
    layout.setEnabled(u"window"_s, true);
    CHECK(layout.shownEntries(u"window"_s) == QStringList{u"move-to-desktop"_s, u"activities"_s});

    layout.setEnabled(u"move-to-desktop"_s, false);
    layout.setEnabled(u"activities"_s, false);
    CHECK_FALSE(layout.shownGroups().contains(u"window"_s));
    layout.setEnabled(u"window"_s, true);
    CHECK(layout.shownEntries(u"window"_s).size() == 3);

    // An entry of a group that is off comes alone.
    layout.setEnabled(u"window"_s, false);
    layout.setEnabled(u"activities"_s, true);
    CHECK(layout.shownEntries(u"window"_s) == QStringList{u"activities"_s});
}

TEST_CASE_METHOD(Fixture, "A preset replaces everything but own entries", "[menu-layout]")
{
    const QString id = layout.addOwn({{u"name"_s, u"Mine"_s}, {u"command"_s, u"true"_s}});
    CHECK(layout.preset() == u"krema"_s);
    layout.moveGroup(u"close"_s, 0);
    settings.setMenuRecentCount(9);
    for (const QVariant &value : layout.presets()) {
        const QString preset = value.toMap().value(u"id"_s).toString();
        layout.applyPreset(preset);
        CHECK(layout.preset() == preset);
        CHECK(layout.shownEntries(u"own"_s) == QStringList{id});
    }
    layout.applyPreset(u"short"_s);
    CHECK(rows(layout.presetPicture(u"short"_s)) == QStringList{u"-"_s, u"new-window"_s, u"pin"_s, u"-"_s, u"settings"_s, u"-"_s, u"close-windows"_s});
}

TEST_CASE_METHOD(Fixture, "Own entries are stored, and those of another version stay", "[menu-layout]")
{
    const QString foreign = u"{\"id\":\"own-1\",\"later\":true}"_s;
    settings.setMenuOwn({foreign, u"no JSON"_s});
    CHECK(layout.shownEntries(u"own"_s).isEmpty());

    CHECK(layout.addOwn({{u"name"_s, u" "_s}, {u"command"_s, u"true"_s}}).isEmpty());
    CHECK(layout.addOwn({{u"name"_s, u"Nothing"_s}}).isEmpty());
    const QString first = layout.addOwn({{u"name"_s, u"First"_s}, {u"icon"_s, u"go-up"_s}, {u"command"_s, u"echo \"a, b\" {pid}"_s}});
    const QString second = layout.addOwn({{u"name"_s, u"Second"_s}, {u"launcher"_s, u"applications:org.kde.kate.desktop"_s}});
    CHECK(first != u"own-1"_s);
    layout.moveEntry(second, 0);

    // Through the file.
    settings.save();
    KremaSettings restarted;
    const MenuLayout &stored = *MenuLayout::of(&restarted);
    CHECK(stored.shownEntries(u"own"_s) == QStringList{second, first});
    REQUIRE(stored.own(first));
    CHECK(stored.own(first)->command == u"echo \"a, b\" {pid}"_s);
    CHECK(stored.own(second)->launcher == QUrl(u"applications:org.kde.kate.desktop"_s));

    layout.changeOwn(first, {{u"name"_s, u"Changed"_s}, {u"command"_s, u"true"_s}});
    CHECK(layout.own(first)->name == u"Changed"_s);
    layout.removeOwn(first);
    layout.removeOwn(second);
    CHECK(settings.menuOwn() == QStringList{foreign, u"no JSON"_s});
}

TEST_CASE_METHOD(Fixture, "Switching another group leaves own entries alone", "[menu-layout]")
{
    const QString first = layout.addOwn({{u"name"_s, u"First"_s}, {u"command"_s, u"true"_s}});
    const QString second = layout.addOwn({{u"name"_s, u"Second"_s}, {u"command"_s, u"true"_s}});
    layout.setEnabled(second, false);
    layout.setEnabled(u"own"_s, false);
    layout.setEnabled(u"sound"_s, false);
    layout.setEnabled(u"sound"_s, true);
    CHECK_FALSE(layout.shownGroups().contains(u"own"_s));
    layout.setEnabled(u"own"_s, true);
    CHECK(layout.shownEntries(u"own"_s) == QStringList{first});
}

TEST_CASE_METHOD(Fixture, "A new entry never takes the ID of a stored one", "[menu-layout]")
{
    settings.setMenuOwn({uR"({"id":"own-\u0031","name":"Old","command":"true"})"_s});
    REQUIRE(layout.own(u"own-1"_s));
    CHECK(layout.addOwn({{u"name"_s, u"New"_s}, {u"command"_s, u"true"_s}}) == u"own-2"_s);
    CHECK(layout.shownEntries(u"own"_s).size() == 2);
}

TEST_CASE_METHOD(Fixture, "Restore Defaults keeps what is not part of the default", "[menu-layout]")
{
    const QStringList keys{u"MenuGroups"_s, u"MenuHidden"_s, u"MenuOrder"_s, u"MenuInline"_s, u"MenuRecentCount"_s};
    settings.setMenuGroups({u"close"_s, u"future"_s});
    settings.setMenuInline({u"future-entry"_s});
    const QString own = layout.addOwn({{u"name"_s, u"Mine"_s}, {u"command"_s, u"true"_s}});
    layout.setEnabled(own, false);
    layout.setEnabled(u"sound"_s, false);
    settings.setMenuRecentCount(9);
    krema::SettingsHistory history(&settings);
    history.start();
    const QStringList before = settings.menuGroups();
    CHECK_FALSE(history.isDefault(keys));

    history.restoreDefaults(keys);
    CHECK(history.isDefault(keys));
    CHECK(layout.preset() == u"krema"_s);
    CHECK(settings.menuGroups().contains(u"future"_s));
    CHECK(settings.menuInline() == QStringList{u"future-entry"_s});
    CHECK(settings.menuHidden() == QStringList{own});

    history.undo();
    CHECK(settings.menuGroups() == before);
    CHECK(settings.menuRecentCount() == 9);
    CHECK(history.undoKeys().isEmpty());
}

TEST_CASE_METHOD(Fixture, "A hidden own entry is no change to restore", "[menu-layout]")
{
    const QString own = layout.addOwn({{u"name"_s, u"Mine"_s}, {u"command"_s, u"true"_s}});
    krema::SettingsHistory history(&settings);
    history.start();
    // What the button of the page reads, as soon as it is told of a change.
    bool isDefault = false;
    QObject::connect(&history, &krema::SettingsHistory::revisionChanged, &history, [&] {
        isDefault = history.isDefault({u"MenuGroups"_s, u"MenuHidden"_s});
    });
    layout.setEnabled(own, false);
    CHECK(isDefault);
    layout.setEnabled(u"sound"_s, false);
    CHECK_FALSE(isDefault);
}

TEST_CASE_METHOD(Fixture, "A group without an entry is pictured as it comes back", "[menu-layout]")
{
    layout.setEnabled(u"new-window"_s, false);
    CHECK_FALSE(rows(layout.picture({u"window"_s})).contains(u"new-window"_s));
    layout.setEnabled(u"move-to-desktop"_s, false);
    layout.setEnabled(u"activities"_s, false);
    const QStringList card = rows(layout.picture({u"window"_s}));
    CHECK(card == QStringList{u"-"_s, u"new-window"_s, u"move-to-desktop"_s, u"activities"_s});
    CHECK_FALSE(rows(layout.picture()).contains(u"new-window"_s));
    layout.setEnabled(u"window"_s, true);
    CHECK(rows(layout.picture({u"window"_s})) == card);
}

TEST_CASE_METHOD(Fixture, "Two quick changes of the menu are two steps of Undo", "[menu-layout]")
{
    krema::SettingsHistory history(&settings);
    history.start();
    settings.setIconSize(settings.iconSize() + 8);
    layout.applyPreset(u"short"_s);
    layout.setEnabled(u"sound"_s, true);
    history.undo();
    CHECK(layout.preset() == u"short"_s);
    history.undo();
    CHECK(layout.preset() == u"krema"_s);
    CHECK(history.undoKeys() == QStringList{u"IconSize"_s});
}

TEST_CASE_METHOD(Fixture, "Every row of the picture has its own key", "[menu-layout]")
{
    QSet<QString> keys;
    const QVariantList picture = layout.picture({u"windows"_s, u"actions"_s, u"recent"_s, u"sound"_s, u"dock"_s, u"close"_s});
    for (const QVariant &row : picture) {
        keys.insert(row.toMap().value(u"key"_s).toString());
    }
    CHECK(rows(picture).count(u"[Actions]"_s) == 2);
    CHECK(keys.size() == picture.size());
}

TEST_CASE("The tokens of a command never become more than a part of an argument", "[menu-layout]")
{
    const krema::OwnEntry own{.id = {}, .name = {}, .icon = {}, .launcher = {}, .command = u"tool --app={app} '{pid} x' {pid}"_s};
    CHECK(own.needsApp());
    CHECK(own.needsProcess());
    CHECK(own.arguments(u"a b;'$(c) {pid}"_s, 42) == QStringList{u"tool"_s, u"--app=a b;'$(c) {pid}"_s, u"42 x"_s, u"42"_s});
}

TEST_CASE_METHOD(Fixture, "The name of an app is neither the program nor an option of a command", "[menu-layout]")
{
    const auto run = [](const QString &command, const QString &desktopId) {
        return krema::OwnEntry{.id = {}, .name = {}, .icon = {}, .launcher = {}, .command = command}.arguments(desktopId, 42);
    };
    for (const QString &command : {u"{app}"_s, u"{app} --version"_s, u"/opt/{app}/run"_s, u"{pid}"_s}) {
        CAPTURE(command.toStdString());
        CHECK_FALSE(run(command, u"true"_s));
        CHECK_FALSE(layout.commandError(command).isEmpty());
    }
    CHECK_FALSE(run(u"echo {app}"_s, u"-n"_s));
    CHECK(run(u"echo --app={app}"_s, u"-n"_s) == QStringList{u"echo"_s, u"--app=-n"_s});
    CHECK(run(u"echo {app}"_s, u"org.kde.kate"_s) == QStringList{u"echo"_s, u"org.kde.kate"_s});
}

TEST_CASE_METHOD(Fixture, "A command that needs a shell is refused", "[menu-layout]")
{
    CHECK(layout.commandError(u"kill {pid}"_s).isEmpty());
    CHECK(layout.commandError(u"sh -c 'a | b > \"$HOME\"'"_s).isEmpty());
    CHECK_FALSE(layout.commandError(u"  "_s).isEmpty());
    CHECK_FALSE(layout.commandError(u"echo 'open"_s).isEmpty());
    CHECK_FALSE(layout.commandError(u"a | b"_s).isEmpty());
    CHECK_FALSE(layout.commandError(u"echo $HOME"_s).isEmpty());
}
