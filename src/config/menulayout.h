// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

class KremaSettings;
class QWindow;

namespace krema
{

/// An entry the user made: it starts an application or a command.
struct OwnEntry {
    QString id;
    QString name;
    QString icon;
    QUrl launcher; ///< of an application; the command counts when it is empty
    QString command;

    [[nodiscard]] bool needsApp() const;
    [[nodiscard]] bool needsProcess() const;
    /// Program and arguments of the command for the application @p desktopId
    /// running as @p pid. The tokens are replaced within an argument, so a value
    /// never becomes a second one. Nothing if the command cannot be split.
    [[nodiscard]] std::optional<QStringList> arguments(const QString &desktopId, qint64 pid) const;

    bool operator==(const OwnEntry &) const = default;
};

/**
 * What the menu of an application contains, and in which order.
 *
 * The one definition of the groups and entries: ids, texts, icons, notes and
 * defaults. DockContextMenu builds the menu from it, and Settings draws and
 * changes it. Ids are stable ASCII words, unique among groups and entries.
 *
 * Stored in the Menu* settings, which hold only what differs from the default.
 * Ids that this version does not know stay there and are ignored.
 */
class MenuLayout : public QObject
{
    Q_OBJECT

    /// All groups in menu order, also those that are off:
    /// {id, title, icon, note, enabled, entries: [{id, text, icon, note, enabled,
    /// place: "menu"|"more"|"" (no choice), own: {id, name, icon, launcher, command}?}]}.
    /// A note says when the entry appears, empty for always. A group is enabled
    /// when at least one of its entries can show.
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    /// Id of the preset the menu equals, or empty. Own entries are part of none.
    Q_PROPERTY(QString preset READ preset NOTIFY changed)
    /// {id, title, description} of each preset.
    Q_PROPERTY(QVariantList presets READ presets CONSTANT)
    /// Files listed as recent, 1 to 10.
    Q_PROPERTY(int recentCount READ recentCount WRITE setRecentCount NOTIFY changed)
    /// Stand for the desktop ID and the process ID of the application in the
    /// command of an own entry.
    Q_PROPERTY(QString appToken READ appToken CONSTANT)
    Q_PROPERTY(QString processToken READ processToken CONSTANT)

public:
    /// What stands in front of a group in the menu.
    enum class Lead {
        Nothing,
        Separator,
        ActionsTitle, ///< tells the entries from the titled lists above
    };
    struct Shown {
        QString group;
        bool endsApart = false; ///< its last entries are set apart from its first
    };

    /// The layout of @p settings, created with the first call and owned by it.
    [[nodiscard]] static MenuLayout *of(KremaSettings *settings);

    [[nodiscard]] QVariantList groups() const;
    [[nodiscard]] QString preset() const;
    [[nodiscard]] QVariantList presets() const;
    [[nodiscard]] static QString appToken();
    [[nodiscard]] static QString processToken();

    /// What Restore Defaults stores for the setting @p key: the default with the
    /// ids of other versions and the state of own entries. Null for other keys.
    [[nodiscard]] QVariant defaultValue(const QString &key) const;

    /// Ids of the enabled groups and, for one of them, its enabled entries.
    [[nodiscard]] QStringList shownGroups() const;
    [[nodiscard]] QStringList shownEntries(const QString &group) const;
    [[nodiscard]] bool isShown(const QString &entry) const;
    /// The entry stands in the menu itself, not under "More".
    [[nodiscard]] bool isInline(const QString &entry) const;
    [[nodiscard]] int recentCount() const;
    void setRecentCount(int count);
    [[nodiscard]] std::optional<OwnEntry> own(const QString &id) const;

    /// Text of an entry as in the menu, with its mnemonic. @p other is the one
    /// that "pin" has for a pinned app and "close-windows" for several windows.
    [[nodiscard]] static QString entryText(const QString &entry, bool other = false);
    [[nodiscard]] static QString entryIcon(const QString &entry, bool other = false);
    /// The submenu of the entries that are not inline.
    [[nodiscard]] static QString moreText();
    [[nodiscard]] static QString moreIcon();
    /// Title above a group in the menu, empty for most.
    [[nodiscard]] static QString menuTitle(const QString &group);
    [[nodiscard]] static QString actionsTitle();
    /// Entries of one group with different numbers have a separator between them.
    [[nodiscard]] static int cluster(const QString &entry);
    /// Leads of the groups of a menu that have something to show.
    [[nodiscard]] static QList<Lead> leads(const QList<Shown> &groups);

    /// Switch a group or an entry. A group whose entries are all off gets them
    /// back when it is switched on.
    Q_INVOKABLE void setEnabled(const QString &id, bool on);
    /// Put a group or an entry at @p index of `groups` or of its group's
    /// `entries`, counted without it. An entry can change its @p place, too.
    Q_INVOKABLE void moveGroup(const QString &id, int index);
    Q_INVOKABLE void moveEntry(const QString &id, int index, const QString &place = {});
    /// @p place: "menu" or "more", for the entries that have a place.
    Q_INVOKABLE void setPlace(const QString &id, const QString &place);
    Q_INVOKABLE void applyPreset(const QString &id);

    /// @p entry: {name, icon, launcher or command}. Returns the new id.
    Q_INVOKABLE QString addOwn(const QVariantMap &entry);
    Q_INVOKABLE void changeOwn(const QString &id, const QVariantMap &entry);
    Q_INVOKABLE void removeOwn(const QString &id);
    /// Why @p command cannot be used, empty if it can.
    Q_INVOKABLE [[nodiscard]] QString commandError(const QString &command) const;
    /// Let the user pick an icon in a dialog above @p window; see iconChosen().
    Q_INVOKABLE void chooseIcon(const QString &current, QWindow *window);

    /**
     * The menu as a picture, for the application @p app ({name, icon, launcher}).
     * With @p groups it has exactly these groups in this order, also those that
     * are off; without, those of the menu. Entries that are off are left out,
     * unless a group has no others: it then shows what switching it on brings back.
     *
     * A row is {key, kind, group, entry, text, icon, checkable, checked, bold,
     * submenu, sample, closedApp, more}. kind is "title" (the application), "section",
     * "separator" or "entry"; more holds the rows of the submenu "More". A row
     * keeps its key in every order. Separators between groups and the section
     * "Actions" belong to none. sample marks a row that is one of several alike,
     * closedApp one that never shows together with a window, unless its group has
     * nothing else to show.
     */
    Q_INVOKABLE [[nodiscard]] QVariantList picture(const QStringList &groups = {}, const QVariantMap &app = {}) const;
    /// The same for a preset, without own entries.
    Q_INVOKABLE [[nodiscard]] QVariantList presetPicture(const QString &id, const QVariantMap &app = {}) const;

Q_SIGNALS:
    void changed();
    /// Around a change by one of the functions above, for its step in Undo.
    void aboutToEdit();
    void edited();
    void iconChosen(const QString &name);

private:
    struct State {
        /// Entries of @p group in order, also those that are off.
        [[nodiscard]] QStringList entries(const QString &group) const;
        [[nodiscard]] QStringList shownEntries(const QString &group) const;
        [[nodiscard]] QStringList shownGroups() const;
        [[nodiscard]] bool isInline(const QString &entry) const;
        [[nodiscard]] std::optional<OwnEntry> ownEntry(const QString &id) const;
        /// Equal for two menus that show the same, own entries aside.
        [[nodiscard]] QStringList signature() const;

        QStringList groups; ///< in order, with unknown ids
        QStringList hidden;
        QStringList order;
        QStringList inlined;
        QList<OwnEntry> own;
        int recentCount = 0;
    };

    explicit MenuLayout(KremaSettings *settings);

    /// Everything on but @p hidden. Keeps own entries and ids of other versions.
    [[nodiscard]] State presetState(const QStringList &hidden) const;
    [[nodiscard]] QVariantList picture(const State &state, QStringList groups, const QVariantMap &app) const;
    void read();
    /// Store @p state and report it as one change.
    void write(const State &state);

    KremaSettings *m_settings;
    State m_state;
    QStringList m_ownRaw; ///< stored own entries, also those that cannot be read
    bool m_writing = false;
};

/// Makes the layout of @p settings available to QML, as the singleton `MenuLayout`.
void registerMenuLayout(KremaSettings *settings);

} // namespace krema
