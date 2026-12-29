// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "menulayout.h"

#include "krema.h"
#include "models/desktopactions.h"
#include "models/taskbackend.h"

#include <KIconDialog>
#include <KLazyLocalizedString>
#include <KLocalizedString>
#include <KShell>

#include <QJsonDocument>
#include <QJsonObject>
#include <QWindow>
#include <QtQml>

#include <algorithm>
#include <iterator>

using namespace Qt::StringLiterals;

namespace krema
{

namespace
{

struct Group {
    QLatin1StringView id;
    KLazyLocalizedString title;
    QLatin1StringView icon;
    KLazyLocalizedString note;
    /// Has its title in the menu, too.
    bool titled = false;
    bool separatorBefore = false;
    bool separatorAfter = false;
};

struct Entry {
    QLatin1StringView id;
    QLatin1StringView group;
    KLazyLocalizedString text;
    QLatin1StringView icon;
    KLazyLocalizedString note;
    int cluster = 0;
    bool closedApp = false; ///< only for an app without a window
    bool underMore = false;
    /// Role that tells whether the running Plasma has it; null if all have.
    int tasks::Roles::*needs = nullptr;
    KLazyLocalizedString otherText = {};
    QLatin1StringView otherIcon = {};
};

// In the order of Plasma's task manager (ContextMenu.qml); it has neither the
// list of windows nor the notifications.
const Group kGroups[] = {
    {.id = "windows"_L1,
     .title = kli18nc("@title:group for section of menu items", "Windows"),
     .icon = "window-duplicate"_L1,
     .note = kli18nc("@info when a menu entry appears", "With several windows"),
     .titled = true},
    {.id = "recent"_L1,
     .title = kli18nc("@title:group for section of menu items", "Recent Files"),
     .icon = "document-open-recent"_L1,
     .note = kli18nc("@info when a menu entry appears", "When the app has opened files"),
     .titled = true},
    {.id = "actions"_L1,
     .title = kli18nc("@title:group part of a menu", "App Actions"),
     .icon = "system-run"_L1,
     .note = kli18nc("@info when a menu entry appears", "When the app has any")},
    {.id = "sound"_L1,
     .title = kli18nc("@title:group part of a menu", "Sound"),
     .icon = "audio-volume-high"_L1,
     .note = kli18nc("@info when a menu entry appears", "While it plays sound"),
     .separatorAfter = true},
    {.id = "window"_L1, .title = kli18nc("@title:group part of a menu", "Window"), .icon = "window-new"_L1, .note = {}},
    {.id = "dock"_L1, .title = kli18nc("@title:group part of a menu", "Dock"), .icon = "window-pin"_L1, .note = {}},
    {.id = "more"_L1,
     .title = kli18nc("@title:group part of a menu", "Window Actions"),
     .icon = "view-more-symbolic"_L1,
     .note = kli18nc("@info when a menu entry appears", "While it has a window")},
    {.id = "notifications"_L1,
     .title = kli18nc("@title:group part of a menu", "Notifications"),
     .icon = "notifications"_L1,
     .note = kli18nc("@info when a menu entry appears", "With unread notifications")},
    {.id = "own"_L1,
     .title = kli18nc("@title:group part of a menu", "Your Own"),
     .icon = "list-add"_L1,
     .note = {},
     .separatorBefore = true,
     .separatorAfter = true},
    {.id = "krema"_L1,
     .title = kli18nc("@title:group part of a menu", "Krema Settings"),
     .icon = "configure"_L1,
     .note = kli18nc("@info", "Settings also open from empty dock space"),
     .separatorBefore = true,
     .separatorAfter = true},
    {.id = "close"_L1,
     .title = kli18nc("@title:group part of a menu", "Close"),
     .icon = "window-close"_L1,
     .note = kli18nc("@info when a menu entry appears", "While it has a window"),
     .separatorBefore = true,
     .separatorAfter = true},
};

const Entry kEntries[] = {
    {.id = "window-list"_L1,
     .group = "windows"_L1,
     .text = kli18nc("@item:inmenu", "Windows of the App"),
     .icon = "window-duplicate"_L1,
     .note = kli18nc("@info when a menu entry appears", "With several windows")},
    {.id = "recent-files"_L1,
     .group = "recent"_L1,
     .text = kli18nc("@item:inmenu", "Recent Files"),
     .icon = "document-open-recent"_L1,
     .note = kli18nc("@info when a menu entry appears", "When the app has opened files")},
    {.id = "forget-recent"_L1,
     .group = "recent"_L1,
     .text = kli18nc("@action:inmenu", "Forget Recent Files"),
     .icon = "edit-clear-history"_L1,
     .note = kli18nc("@info when a menu entry appears", "When the app has opened files"),
     .cluster = 1},
    {.id = "app-actions"_L1,
     .group = "actions"_L1,
     .text = kli18nc("@item:inmenu", "Actions of the App"),
     .icon = "system-run"_L1,
     .note = kli18nc("@info when a menu entry appears", "When the app has any")},
    {.id = "mute"_L1,
     .group = "sound"_L1,
     .text = kli18nc("@option:check inmenu, no separate unmute action", "Mute"),
     .icon = "audio-volume-muted"_L1,
     .note = kli18nc("@info when a menu entry appears", "While it plays sound")},
    {.id = "new-window"_L1, .group = "window"_L1, .text = kli18nc("@action:inmenu", "Open New Window"), .icon = "window-new"_L1, .note = {}},
    {.id = "move-to-desktop"_L1,
     .group = "window"_L1,
     .text = kli18nc("@action:inmenu", "Move to &Desktop"),
     .icon = "virtual-desktops"_L1,
     .note = kli18nc("@info when a menu entry appears", "With several desktops")},
    {.id = "activities"_L1,
     .group = "window"_L1,
     .text = kli18nc("@action:inmenu", "Show in &Activities"),
     .icon = "activities"_L1,
     .note = kli18nc("@info when a menu entry appears", "With several activities")},
    {.id = "pin"_L1,
     .group = "dock"_L1,
     .text = kli18nc("@action:inmenu", "Pin to Dock"),
     .icon = "window-pin"_L1,
     .note = {},
     .otherText = kli18nc("@action:inmenu", "Unpin from Dock"),
     .otherIcon = "window-unpin"_L1},
    {.id = "remove-recent"_L1,
     .group = "dock"_L1,
     .text = kli18nc("@action:inmenu", "Remove from Dock"),
     .icon = "list-remove"_L1,
     .note = kli18nc("@info when a menu entry appears", "For recently closed apps"),
     .cluster = 1,
     .closedApp = true},
    {.id = "never-keep"_L1,
     .group = "dock"_L1,
     .text = kli18nc("@action:inmenu", "Never Keep This App"),
     .icon = "view-hidden"_L1,
     .note = kli18nc("@info when a menu entry appears", "For recently closed apps"),
     .cluster = 1,
     .closedApp = true},
    {.id = "move"_L1, .group = "more"_L1, .text = kli18nc("@action:inmenu", "&Move"), .icon = "transform-move"_L1, .note = {}, .underMore = true},
    {.id = "resize"_L1, .group = "more"_L1, .text = kli18nc("@action:inmenu", "Re&size"), .icon = "transform-scale"_L1, .note = {}, .underMore = true},
    {.id = "maximize"_L1, .group = "more"_L1, .text = kli18nc("@action:inmenu", "Ma&ximize"), .icon = "window-maximize"_L1, .note = {}, .underMore = true},
    {.id = "minimize"_L1, .group = "more"_L1, .text = kli18nc("@action:inmenu", "Mi&nimize"), .icon = "window-minimize"_L1, .note = {}, .underMore = true},
    {.id = "keep-above"_L1,
     .group = "more"_L1,
     .text = kli18nc("@action:inmenu", "Keep &Above Others"),
     .icon = "window-keep-above"_L1,
     .note = {},
     .underMore = true},
    {.id = "keep-below"_L1,
     .group = "more"_L1,
     .text = kli18nc("@action:inmenu", "Keep &Below Others"),
     .icon = "window-keep-below"_L1,
     .note = {},
     .underMore = true},
    {.id = "fullscreen"_L1, .group = "more"_L1, .text = kli18nc("@action:inmenu", "&Fullscreen"), .icon = "view-fullscreen"_L1, .note = {}, .underMore = true},
    {.id = "no-border"_L1,
     .group = "more"_L1,
     .text = kli18nc("@action:inmenu", "&No Titlebar and Frame"),
     .icon = "edit-none-border"_L1,
     .note = {},
     .underMore = true,
     .needs = &tasks::Roles::CanSetNoBorder},
    {.id = "hide-from-screencast"_L1,
     .group = "more"_L1,
     .text = kli18nc("@action:inmenu", "&Hide from Screencast"),
     .icon = "view-private"_L1,
     .note = {},
     .underMore = true,
     .needs = &tasks::Roles::IsExcludedFromCapture},
    {.id = "clear-notifications"_L1,
     .group = "notifications"_L1,
     .text = kli18nc("@action:inmenu", "Clear Notifications"),
     .icon = "edit-clear-history"_L1,
     .note = kli18nc("@info when a menu entry appears", "With unread notifications")},
    {.id = "settings"_L1,
     .group = "krema"_L1,
     .text = kli18nc("@action:inmenu", "Krema Settings..."),
     .icon = "configure"_L1,
     .note = kli18nc("@info", "Settings also open from empty dock space")},
    {.id = "close-windows"_L1,
     .group = "close"_L1,
     .text = kli18nc("@action:inmenu", "&Close"),
     .icon = "window-close"_L1,
     .note = kli18nc("@info when a menu entry appears", "While it has a window"),
     .otherText = kli18nc("@action:inmenu", "&Close All")},
};

constexpr auto kOwnGroup = "own"_L1;
constexpr auto kOwnPrefix = "own-"_L1;

struct Preset {
    QLatin1StringView id;
    KLazyLocalizedString title;
    KLazyLocalizedString description;
    QStringList hidden;
};

const QList<Preset> &kPresets()
{
    static const QList<Preset> list{
        {"krema"_L1, kli18nc("@option:radio a preset of the menu", "Krema"), kli18nc("@info", "Everything, with your windows and recent files on top"), {}},
        // New window, pin, Krema Settings and close
        {"short"_L1,
         kli18nc("@option:radio a preset of the menu", "Short"),
         kli18nc("@info", "Only the essentials"),
         {u"windows"_s,
          u"recent"_s,
          u"actions"_s,
          u"sound"_s,
          u"more"_s,
          u"notifications"_s,
          u"move-to-desktop"_s,
          u"activities"_s,
          u"remove-recent"_s,
          u"never-keep"_s}},
        // What Plasma's task manager lacks
        {"plasma"_L1,
         kli18nc("@option:radio a preset of the menu", "Like Plasma"),
         kli18nc("@info", "The entries of Plasma's task manager"),
         {u"windows"_s, u"notifications"_s, u"remove-recent"_s, u"never-keep"_s}},
    };
    return list;
}

const Group *groupOf(const QString &id)
{
    const auto it = std::ranges::find(kGroups, id, &Group::id);
    return it == std::end(kGroups) ? nullptr : it;
}

const Entry *entryOf(const QString &id)
{
    const auto it = std::ranges::find(kEntries, id, &Entry::id);
    return it == std::end(kEntries) ? nullptr : it;
}

QString plain(const KLazyLocalizedString &text)
{
    return text.isEmpty() ? QString() : KLocalizedString::removeAcceleratorMarker(text.toString());
}

bool isForClosedApp(const QString &id)
{
    const Entry *entry = entryOf(id);
    return entry && entry->closedApp;
}

QStringList defaultGroups()
{
    QStringList ids;
    for (const Group &group : kGroups) {
        ids.append(group.id);
    }
    return ids;
}

QStringList defaultEntries(const QString &group)
{
    QStringList ids;
    for (const Entry &entry : kEntries) {
        if (entry.group == group) {
            ids.append(entry.id);
        }
    }
    return ids;
}

/// @p groups as in the settings: the default is empty.
QStringList stored(const QStringList &groups)
{
    return groups == defaultGroups() ? QStringList() : groups;
}

/// @p stored with every id of @p known: a missing one goes behind the one it
/// follows by default.
QStringList completed(QStringList stored, const QStringList &known)
{
    stored.removeDuplicates();
    for (qsizetype i = 0; i < known.size(); ++i) {
        if (!stored.contains(known.at(i))) {
            stored.insert(i == 0 ? 0 : stored.indexOf(known.at(i - 1)) + 1, known.at(i));
        }
    }
    return stored;
}

/// Move @p id within @p ids to @p index among the ones that @p counts.
template<typename Counts>
void moveTo(QStringList &ids, const QString &id, int index, Counts counts)
{
    ids.removeAll(id);
    qsizetype at = 0;
    for (; at < ids.size(); ++at) {
        if (counts(ids.at(at)) && index-- <= 0) {
            break;
        }
    }
    ids.insert(at, id);
}

QVariantMap ownToMap(const OwnEntry &own)
{
    return {
        {u"id"_s, own.id},
        {u"name"_s, own.name},
        {u"icon"_s, own.icon},
        {u"launcher"_s, own.launcher.toString()},
        {u"command"_s, own.command},
    };
}

OwnEntry ownFromMap(const QString &id, const QVariantMap &map)
{
    return {
        .id = id,
        .name = map.value(u"name"_s).toString().simplified(),
        .icon = map.value(u"icon"_s).toString(),
        .launcher = QUrl(map.value(u"launcher"_s).toString()),
        .command = map.value(u"command"_s).toString().trimmed(),
    };
}

QString ownToText(const OwnEntry &own)
{
    return QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(ownToMap(own))).toJson(QJsonDocument::Compact));
}

bool isUsable(const OwnEntry &own)
{
    return !own.name.isEmpty() && !(own.launcher.isEmpty() && own.command.isEmpty());
}

QVariantMap mapFromText(const QString &text)
{
    return QJsonDocument::fromJson(text.toUtf8()).object().toVariantMap();
}

std::optional<OwnEntry> ownFromText(const QString &text)
{
    const QVariantMap map = mapFromText(text);
    const QString id = map.value(u"id"_s).toString();
    if (!id.startsWith(kOwnPrefix)) {
        return std::nullopt;
    }
    const OwnEntry own = ownFromMap(id, map);
    return isUsable(own) ? std::optional(own) : std::nullopt;
}

// Private use characters, which KShell takes for ordinary text. The braces of
// the tokens would count as shell syntax.
constexpr QChar kAppMark(0xE000);
constexpr QChar kProcessMark(0xE001);

QStringList split(QString command, KShell::Errors *error)
{
    command.remove(kAppMark).remove(kProcessMark);
    command.replace(MenuLayout::appToken(), QString(kAppMark)).replace(MenuLayout::processToken(), QString(kProcessMark));
    return KShell::splitArgs(command, KShell::TildeExpand | KShell::AbortOnMeta, error);
}

// Which program runs is the user's choice, never that of an app's name.
bool namesProgram(const QStringList &arguments)
{
    return !arguments.first().contains(kAppMark) && !arguments.first().contains(kProcessMark);
}

} // namespace

bool OwnEntry::needsApp() const
{
    return launcher.isEmpty() && command.contains(MenuLayout::appToken());
}

bool OwnEntry::needsProcess() const
{
    return launcher.isEmpty() && command.contains(MenuLayout::processToken());
}

std::optional<QStringList> OwnEntry::arguments(const QString &desktopId, qint64 pid) const
{
    KShell::Errors error = KShell::NoError;
    QStringList arguments = split(command, &error);
    if (error != KShell::NoError || arguments.isEmpty() || !namesProgram(arguments)) {
        return std::nullopt;
    }
    for (QString &argument : arguments) {
        // The program would take the app's name for an option.
        if (argument.startsWith(kAppMark) && desktopId.startsWith(u'-')) {
            return std::nullopt;
        }
        argument.replace(kProcessMark, QString::number(pid)).replace(kAppMark, desktopId);
    }
    return arguments;
}

MenuLayout *MenuLayout::of(KremaSettings *settings)
{
    auto *layout = settings->findChild<MenuLayout *>(Qt::FindDirectChildrenOnly);
    return layout ? layout : new MenuLayout(settings);
}

MenuLayout::MenuLayout(KremaSettings *settings)
    : QObject(settings)
    , m_settings(settings)
{
    read();
    const auto update = [this] {
        if (!m_writing) {
            read();
            Q_EMIT changed();
        }
    };
    connect(settings, &KremaSettings::MenuGroupsChanged, this, update);
    connect(settings, &KremaSettings::MenuHiddenChanged, this, update);
    connect(settings, &KremaSettings::MenuOrderChanged, this, update);
    connect(settings, &KremaSettings::MenuInlineChanged, this, update);
    connect(settings, &KremaSettings::MenuRecentCountChanged, this, update);
    connect(settings, &KremaSettings::MenuOwnChanged, this, update);
}

void MenuLayout::read()
{
    m_state = {
        .groups = completed(m_settings->menuGroups(), defaultGroups()),
        .hidden = m_settings->menuHidden(),
        .order = m_settings->menuOrder(),
        .inlined = m_settings->menuInline(),
        .own = {},
        .recentCount = m_settings->menuRecentCount(),
    };
    m_ownRaw = m_settings->menuOwn();
    for (const QString &text : std::as_const(m_ownRaw)) {
        const auto own = ownFromText(text);
        if (own && std::ranges::find(m_state.own, own->id, &OwnEntry::id) == m_state.own.end()) {
            m_state.own.append(*own);
        }
    }
}

void MenuLayout::write(const State &state)
{
    Q_EMIT aboutToEdit();
    const bool ownChanged = state.own != m_state.own;
    // Before the signals of the settings, whose receivers ask for it.
    m_state = state;
    m_writing = true;
    m_settings->setMenuGroups(stored(state.groups));
    m_settings->setMenuHidden(state.hidden);
    m_settings->setMenuOrder(state.order);
    m_settings->setMenuInline(state.inlined);
    m_settings->setMenuRecentCount(state.recentCount);
    if (ownChanged) {
        QStringList raw;
        for (const OwnEntry &own : state.own) {
            raw.append(ownToText(own));
        }
        for (const QString &text : std::as_const(m_ownRaw)) {
            if (!ownFromText(text)) {
                raw.append(text); // of a later version
            }
        }
        m_settings->setMenuOwn(raw);
    }
    m_writing = false;
    read();
    Q_EMIT changed();
    Q_EMIT edited();
}

QStringList MenuLayout::State::entries(const QString &group) const
{
    QStringList ids;
    if (group == kOwnGroup) {
        for (const OwnEntry &entry : own) {
            ids.append(entry.id);
        }
        return ids;
    }
    const QStringList known = defaultEntries(group);
    for (const QString &id : order) {
        if (known.contains(id)) {
            ids.append(id);
        }
    }
    return completed(ids, known);
}

QStringList MenuLayout::State::shownEntries(const QString &group) const
{
    QStringList ids = entries(group);
    ids.removeIf([this](const QString &id) {
        return hidden.contains(id);
    });
    return ids;
}

QStringList MenuLayout::State::shownGroups() const
{
    QStringList ids = groups;
    ids.removeIf([this](const QString &id) {
        return !groupOf(id) || hidden.contains(id) || shownEntries(id).isEmpty();
    });
    return ids;
}

bool MenuLayout::State::isInline(const QString &entry) const
{
    const Entry *known = entryOf(entry);
    return !known || !known->underMore || inlined.contains(entry);
}

std::optional<OwnEntry> MenuLayout::State::ownEntry(const QString &id) const
{
    const auto it = std::ranges::find(own, id, &OwnEntry::id);
    return it == own.end() ? std::nullopt : std::optional(*it);
}

QStringList MenuLayout::State::signature() const
{
    QStringList parts;
    const QStringList shown = shownGroups();
    for (const QString &group : shown) {
        if (group == kOwnGroup) {
            continue;
        }
        // The submenu stands behind the entries outside of it.
        QStringList under;
        const QStringList ids = shownEntries(group);
        for (const QString &id : ids) {
            (isInline(id) ? parts : under).append(id);
        }
        if (!under.isEmpty()) {
            parts << u"more"_s << under;
        }
        if (group == u"recent"_s && ids.contains(u"recent-files"_s)) {
            parts.append(QString::number(recentCount));
        }
    }
    return parts;
}

QStringList MenuLayout::shownGroups() const
{
    return m_state.shownGroups();
}

QStringList MenuLayout::shownEntries(const QString &group) const
{
    return m_state.hidden.contains(group) ? QStringList() : m_state.shownEntries(group);
}

bool MenuLayout::isShown(const QString &entry) const
{
    const Entry *known = entryOf(entry);
    return known && !m_state.hidden.contains(entry) && !m_state.hidden.contains(known->group);
}

bool MenuLayout::isInline(const QString &entry) const
{
    return m_state.isInline(entry);
}

int MenuLayout::recentCount() const
{
    return m_state.recentCount;
}

void MenuLayout::setRecentCount(int count)
{
    m_settings->setMenuRecentCount(count);
}

std::optional<OwnEntry> MenuLayout::own(const QString &id) const
{
    return m_state.ownEntry(id);
}

QVariantList MenuLayout::groups() const
{
    QVariantList groups;
    for (const QString &id : m_state.groups) {
        const Group *group = groupOf(id);
        if (!group) {
            continue;
        }
        QVariantList entries;
        const QStringList ids = m_state.entries(id);
        for (const QString &entryId : ids) {
            QVariantMap map{{u"id"_s, entryId}, {u"enabled"_s, !m_state.hidden.contains(entryId)}, {u"place"_s, QString()}};
            if (const Entry *entry = entryOf(entryId)) {
                const bool missing = entry->needs && tasks::roles().*(entry->needs) < 0;
                map.insert(u"text"_s, plain(entry->text));
                map.insert(u"icon"_s, QString(entry->icon));
                map.insert(u"note"_s, missing ? i18nc("@info of a menu entry", "Not in this version of Plasma") : plain(entry->note));
                if (entry->underMore) {
                    map.insert(u"place"_s, m_state.isInline(entryId) ? u"menu"_s : u"more"_s);
                }
            } else if (const auto own = m_state.ownEntry(entryId)) {
                map.insert(u"text"_s, own->name);
                map.insert(u"icon"_s, own->icon);
                map.insert(u"note"_s,
                           own->needsProcess() ? i18nc("@info when a menu entry appears", "While it has a window; with several, for the first one")
                                               : QString());
                map.insert(u"own"_s, ownToMap(*own));
            }
            entries.append(map);
        }
        groups.append(QVariantMap{
            {u"id"_s, id},
            {u"title"_s, plain(group->title)},
            {u"icon"_s, QString(group->icon)},
            {u"note"_s, plain(group->note)},
            {u"enabled"_s, !shownEntries(id).isEmpty()},
            {u"entries"_s, entries},
        });
    }
    return groups;
}

MenuLayout::State MenuLayout::presetState(const QStringList &hidden) const
{
    State state{
        .groups = defaultGroups(),
        .hidden = hidden,
        .order = {},
        .inlined = {},
        .own = m_state.own,
        .recentCount = m_settings->defaultMenuRecentCountValue(),
    };
    const auto keep = [](const QStringList &from, QStringList &to, auto isPart) {
        std::ranges::copy_if(from, std::back_inserter(to), [&isPart](const QString &id) {
            return !isPart(id);
        });
    };
    keep(m_state.groups, state.groups, groupOf);
    keep(m_state.hidden, state.hidden, [](const QString &id) {
        return id != kOwnGroup && (groupOf(id) || entryOf(id));
    });
    keep(m_state.order, state.order, entryOf);
    keep(m_state.inlined, state.inlined, entryOf);
    return state;
}

QString MenuLayout::preset() const
{
    const QStringList current = m_state.signature();
    for (const Preset &preset : kPresets()) {
        if (presetState(preset.hidden).signature() == current) {
            return preset.id;
        }
    }
    return {};
}

QVariantList MenuLayout::presets() const
{
    QVariantList list;
    for (const Preset &preset : kPresets()) {
        list.append(QVariantMap{{u"id"_s, QString(preset.id)}, {u"title"_s, preset.title.toString()}, {u"description"_s, preset.description.toString()}});
    }
    return list;
}

void MenuLayout::applyPreset(const QString &id)
{
    const auto preset = std::ranges::find(kPresets(), id, &Preset::id);
    if (preset == kPresets().end()) {
        return;
    }
    write(presetState(preset->hidden));
}

QVariant MenuLayout::defaultValue(const QString &key) const
{
    const State state = presetState({});
    if (key == "MenuGroups"_L1) {
        return stored(state.groups);
    }
    if (key == "MenuHidden"_L1) {
        return state.hidden;
    }
    if (key == "MenuOrder"_L1) {
        return state.order;
    }
    return key == "MenuInline"_L1 ? QVariant(state.inlined) : QVariant();
}

void MenuLayout::setEnabled(const QString &id, bool on)
{
    const bool isGroup = groupOf(id);
    const Entry *entry = entryOf(id);
    if (!isGroup && !entry && !m_state.ownEntry(id)) {
        return;
    }
    State state = m_state;
    state.hidden.removeAll(id);
    if (!on) {
        state.hidden.append(id);
    } else if (isGroup) {
        // It comes back with something in it.
        if (const QStringList entries = state.entries(id); state.shownEntries(id).isEmpty()) {
            state.hidden.removeIf([&entries](const QString &hidden) {
                return entries.contains(hidden);
            });
        }
    } else if (const QString group = entry ? QString(entry->group) : QString(kOwnGroup); state.hidden.contains(group)) {
        // Switching on one entry of a group that is off shows only that one.
        const QStringList entries = state.entries(group);
        for (const QString &other : entries) {
            if (other != id && !state.hidden.contains(other)) {
                state.hidden.append(other);
            }
        }
        state.hidden.removeAll(group);
    }
    write(state);
}

void MenuLayout::moveGroup(const QString &id, int index)
{
    if (!groupOf(id)) {
        return;
    }
    State state = m_state;
    moveTo(state.groups, id, index, groupOf);
    write(state);
}

void MenuLayout::moveEntry(const QString &id, int index, const QString &place)
{
    State state = m_state;
    if (const auto own = state.ownEntry(id)) {
        state.own.removeIf([&id](const OwnEntry &entry) {
            return entry.id == id;
        });
        state.own.insert(std::clamp<qsizetype>(index, 0, state.own.size()), *own);
        write(state);
        return;
    }
    const Entry *entry = entryOf(id);
    if (!entry) {
        return;
    }
    QStringList entries = state.entries(entry->group);
    moveTo(entries, id, index, entryOf);
    state.order.removeIf([&entries](const QString &other) {
        return entries.contains(other);
    });
    if (entries != defaultEntries(entry->group)) {
        state.order += entries;
    }
    if (entry->underMore && !place.isEmpty()) {
        state.inlined.removeAll(id);
        if (place == u"menu"_s) {
            state.inlined.append(id);
        }
    }
    write(state);
}

void MenuLayout::setPlace(const QString &id, const QString &place)
{
    if (const Entry *entry = entryOf(id)) {
        moveEntry(id, static_cast<int>(m_state.entries(entry->group).indexOf(id)), place);
    }
}

QString MenuLayout::addOwn(const QVariantMap &entry)
{
    State state = m_state;
    // Not one of an entry that this version cannot read.
    QStringList taken;
    for (const QString &text : std::as_const(m_ownRaw)) {
        taken.append(mapFromText(text).value(u"id"_s).toString());
    }
    int number = 1;
    while (taken.contains(kOwnPrefix + QString::number(number))) {
        ++number;
    }
    const OwnEntry own = ownFromMap(kOwnPrefix + QString::number(number), entry);
    if (!isUsable(own)) {
        return {};
    }
    state.own.append(own);
    state.hidden.removeAll(own.id);
    state.hidden.removeAll(kOwnGroup);
    write(state);
    return own.id;
}

void MenuLayout::changeOwn(const QString &id, const QVariantMap &entry)
{
    State state = m_state;
    const auto it = std::ranges::find(state.own, id, &OwnEntry::id);
    const OwnEntry own = ownFromMap(id, entry);
    if (it != state.own.end() && isUsable(own)) {
        *it = own;
        write(state);
    }
}

void MenuLayout::removeOwn(const QString &id)
{
    State state = m_state;
    state.own.removeIf([&id](const OwnEntry &entry) {
        return entry.id == id;
    });
    state.hidden.removeAll(id);
    write(state);
}

QString MenuLayout::commandError(const QString &command) const
{
    KShell::Errors error = KShell::NoError;
    const QStringList arguments = split(command, &error);
    switch (error) {
    case KShell::BadQuoting:
        return i18nc("@info:status of a command that the user types", "A quotation mark is not closed.");
    case KShell::FoundMeta:
        return i18nc("@info:status of a command that the user types", "Shell syntax such as | > & or * does not work here. Quote it to use it as text.");
    case KShell::NoError:
        break;
    }
    if (arguments.isEmpty()) {
        return i18nc("@info:status of a command that the user types", "Type a command.");
    }
    return namesProgram(arguments) ? QString() : i18nc("@info:status of a command that the user types", "Start with the name of a program.");
}

void MenuLayout::chooseIcon(const QString &current, QWindow *window)
{
    auto *dialog = new KIconDialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setup(KIconLoader::Desktop, KIconLoader::Application);
    dialog->setSelectedIcon(current);
    connect(dialog, &KIconDialog::newIconName, this, [this](const QString &name) {
        if (!name.isEmpty()) {
            Q_EMIT iconChosen(name);
        }
    });
    if (window) {
        dialog->winId();
        dialog->windowHandle()->setTransientParent(window);
        dialog->setWindowModality(Qt::WindowModal);
        connect(window, &QObject::destroyed, dialog, &QObject::deleteLater);
    }
    dialog->show();
}

QString MenuLayout::entryText(const QString &entry, bool other)
{
    const Entry *known = entryOf(entry);
    if (!known) {
        return {};
    }
    return (other && !known->otherText.isEmpty() ? known->otherText : known->text).toString();
}

QString MenuLayout::entryIcon(const QString &entry, bool other)
{
    const Entry *known = entryOf(entry);
    if (!known) {
        return {};
    }
    return other && !known->otherIcon.isEmpty() ? known->otherIcon : known->icon;
}

QString MenuLayout::moreText()
{
    return i18nc("@item:inmenu opens submenu", "More");
}

QString MenuLayout::moreIcon()
{
    return u"view-more-symbolic"_s;
}

QString MenuLayout::menuTitle(const QString &group)
{
    const Group *known = groupOf(group);
    return known && known->titled ? known->title.toString() : QString();
}

QString MenuLayout::actionsTitle()
{
    return i18nc("@title:group for section of menu items", "Actions");
}

int MenuLayout::cluster(const QString &entry)
{
    const Entry *known = entryOf(entry);
    return known ? known->cluster : 0;
}

QList<MenuLayout::Lead> MenuLayout::leads(const QList<Shown> &groups)
{
    QList<Lead> leads;
    const Shown *previous = nullptr;
    for (const Shown &shown : groups) {
        const Group *group = groupOf(shown.group);
        const Group *before = previous ? groupOf(previous->group) : nullptr;
        if (group->titled || !before) {
            leads.append(Lead::Nothing); // the first follows the name of the app
        } else if (group->separatorBefore || before->separatorAfter || (previous->endsApart && !before->titled)) {
            leads.append(Lead::Separator);
        } else {
            leads.append(before->titled ? Lead::ActionsTitle : Lead::Nothing);
        }
        previous = &shown;
    }
    return leads;
}

QVariantList MenuLayout::picture(const State &state, QStringList groups, const QVariantMap &app) const
{
    const bool wholeMenu = groups.isEmpty();
    if (wholeMenu) {
        groups = state.shownGroups();
    }
    const QString appName = app.value(u"name"_s).toString();
    const auto row = [](const QString &key, const QString &kind, const QString &group, const QString &entry, const QString &text, const QString &icon) {
        return QVariantMap{{u"key"_s, key}, {u"kind"_s, kind}, {u"group"_s, group}, {u"entry"_s, entry}, {u"text"_s, text}, {u"icon"_s, icon}};
    };
    const auto separator = [&row](const QString &key, bool closedApp = false) {
        QVariantMap map = row(u"separator:"_s + key, u"separator"_s, {}, {}, {}, {});
        map.insert(u"closedApp"_s, closedApp);
        return map;
    };
    const bool pinned = m_settings->pinnedLaunchers().contains(app.value(u"launcher"_s).toString());
    const auto standard = [&row, pinned](const QString &group, const QString &entry) {
        const bool other = entry != u"pin"_s || pinned; // the example has two windows
        return row(entry, u"entry"_s, group, entry, KLocalizedString::removeAcceleratorMarker(entryText(entry, other)), entryIcon(entry, other));
    };

    // The rows of one entry: some stand for a list.
    const auto rowsOf = [&](const QString &group, const QString &entry) {
        QVariantList rows;
        const auto sample = [&](int i, const QString &key, const QString &text, const QString &icon) {
            QVariantMap map = row(key + u':' + QString::number(i), u"entry"_s, group, entry, text, icon);
            map.insert(u"sample"_s, true);
            return map;
        };
        if (entry == u"window-list"_s) {
            const QString icon = app.value(u"icon"_s).toString();
            for (int i = 0; i < 2; ++i) {
                QVariantMap map =
                    sample(i, u"window"_s, i18nc("@item title of an example window: document and application", "Document %1 — %2", i + 1, appName), icon);
                map.insert(u"bold"_s, i == 1);
                rows.append(map);
            }
        } else if (entry == u"recent-files"_s) {
            const std::pair<QString, QString> files[] = {
                {i18nc("@item name of an example file", "Shopping list.txt"), u"text-plain"_s},
                {i18nc("@item name of an example file", "Travel plan.odt"), u"application-vnd.oasis.opendocument.text"_s},
                {i18nc("@item name of an example file", "Budget.ods"), u"application-vnd.oasis.opendocument.spreadsheet"_s},
                {i18nc("@item name of an example file", "Mountains.jpg"), u"image-jpeg"_s},
                {i18nc("@item name of an example file", "Invoice.pdf"), u"application-pdf"_s},
                {i18nc("@item name of an example file", "Notes.md"), u"text-markdown"_s},
                {i18nc("@item name of an example file", "Talk.odp"), u"application-vnd.oasis.opendocument.presentation"_s},
                {i18nc("@item name of an example file", "Logo.svg"), u"image-svg+xml"_s},
                {i18nc("@item name of an example file", "Contacts.csv"), u"text-csv"_s},
                {i18nc("@item name of an example file", "Recipe.html"), u"text-html"_s},
            };
            for (int i = 0; i < std::min<int>(state.recentCount, std::size(files)); ++i) {
                rows.append(sample(i, u"file"_s, files[i].first, files[i].second));
            }
        } else if (entry == u"app-actions"_s) {
            const QList<KServiceAction> actions = desktopActions(QUrl(app.value(u"launcher"_s).toString()));
            for (const KServiceAction &action : actions) {
                if (action.isSeparator()) {
                    QVariantMap map = separator(u"action:"_s + QString::number(rows.size()));
                    map.insert(u"group"_s, group);
                    map.insert(u"sample"_s, true);
                    rows.append(map);
                } else {
                    rows.append(sample(static_cast<int>(rows.size()), u"action"_s, action.text(), action.icon()));
                }
            }
            if (rows.isEmpty()) {
                rows.append(sample(0, u"action"_s, i18nc("@action:inmenu example of what an application offers", "New Document"), u"document-new"_s));
            }
        } else if (const auto own = state.ownEntry(entry)) {
            rows.append(row(entry, u"entry"_s, group, entry, own->name, own->icon));
        } else {
            QVariantMap map = standard(group, entry);
            map.insert(u"checkable"_s, entry == u"mute"_s);
            map.insert(u"submenu"_s, entry == u"move-to-desktop"_s || entry == u"activities"_s);
            rows.append(map);
        }
        return rows;
    };

    QList<QVariantList> contents;
    QList<Shown> shown;
    QList<Shown> shownOpen; // while the app has a window
    for (const QString &group : std::as_const(groups)) {
        QStringList entries = groupOf(group) ? state.shownEntries(group) : QStringList();
        if (entries.isEmpty() && groupOf(group)) {
            entries = state.entries(group); // as setEnabled() brings it back
        }
        if (entries.isEmpty()) {
            continue;
        }
        QVariantList rows;
        QVariantList more;
        // With nothing else in it, the group shows them: it has to have a row.
        const bool hasOthers = !std::ranges::all_of(entries, isForClosedApp);
        int last = cluster(entries.constFirst());
        bool lastClosed = false;
        for (const QString &entry : entries) {
            if (!state.isInline(entry)) {
                more.append(standard(group, entry));
                continue;
            }
            const bool closed = hasOthers && isForClosedApp(entry);
            if (cluster(entry) != last) {
                last = cluster(entry);
                rows.append(separator(entry, closed || lastClosed));
            }
            lastClosed = closed;
            QVariantList added = rowsOf(group, entry);
            if (closed) {
                for (QVariant &value : added) {
                    QVariantMap map = value.toMap();
                    map.insert(u"closedApp"_s, true);
                    value = map;
                }
            }
            rows += added;
        }
        if (!more.isEmpty()) {
            QVariantMap map = row(u"more"_s, u"entry"_s, group, {}, moreText(), moreIcon());
            map.insert(u"submenu"_s, true);
            map.insert(u"more"_s, more);
            rows.append(map);
        }
        contents.append(rows);
        shown.append({.group = group, .endsApart = last != 0});
        shownOpen.append({.group = group, .endsApart = last != 0 && !lastClosed});
    }

    if (wholeMenu && shown.isEmpty()) {
        contents.append(QVariantList{standard(u"krema"_s, u"settings"_s)});
        shown.append({.group = u"krema"_s});
        shownOpen = shown;
    }

    QVariantList rows{row(u"title"_s, u"title"_s, {}, {}, appName, {})};
    const QList<Lead> leading = leads(shown);
    const QList<Lead> leadingOpen = leads(shownOpen);
    for (qsizetype i = 0; i < shown.size(); ++i) {
        const QString &group = shown.at(i).group;
        if (i == 0 && !groupOf(group)->titled) {
            rows.append(separator(u"title"_s));
        } else if (leading.at(i) == Lead::Separator) {
            rows.append(separator(group, leadingOpen.at(i) != Lead::Separator));
        } else if (leading.at(i) == Lead::ActionsTitle) {
            rows.append(row(u"section:actions:"_s + group, u"section"_s, {}, {}, actionsTitle(), {}));
        }
        if (const QString title = menuTitle(group); !title.isEmpty()) {
            rows.append(row(u"section:"_s + group, u"section"_s, group, {}, title, {}));
        }
        rows += contents.at(i);
    }
    return rows;
}

QVariantList MenuLayout::picture(const QStringList &groups, const QVariantMap &app) const
{
    return picture(m_state, groups, app);
}

QVariantList MenuLayout::presetPicture(const QString &id, const QVariantMap &app) const
{
    const auto preset = std::ranges::find(kPresets(), id, &Preset::id);
    if (preset == kPresets().end()) {
        return {};
    }
    State state = presetState(preset->hidden);
    state.own.clear();
    return picture(state, {}, app);
}

QString MenuLayout::appToken()
{
    return u"{app}"_s;
}

QString MenuLayout::processToken()
{
    return u"{pid}"_s;
}

void registerMenuLayout(KremaSettings *settings)
{
    auto *layout = MenuLayout::of(settings);
    qmlRegisterSingletonType<MenuLayout>("com.bhyoo.krema", 1, 0, "MenuLayout", [layout](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(layout, QQmlEngine::CppOwnership);
        return layout;
    });
}

} // namespace krema
