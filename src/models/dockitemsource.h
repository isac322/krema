// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QUrl>

class QMenu;

namespace krema
{

/**
 * Dock items that are no tasks, one row each, behind the tasks of the dock.
 *
 * DockModel lists its sources in dock order. The dock reads Qt::DisplayRole
 * (tooltip and accessible name), Qt::DecorationRole (its change reloads
 * iconName()) and any role of the Plasma task model a source wants to answer;
 * the launcher and AppId roles come from launcherUrl() and appId().
 *
 * A source reports inserted, removed, moved and changed rows. It never resets
 * and never changes its layout, so that delegates survive.
 */
class DockItemSource : public QAbstractListModel
{
    Q_OBJECT

public:
    /// Where the items stand: among the running apps, or behind all apps with Trash.
    enum class Section {
        Running,
        Rest,
    };

    using QAbstractListModel::QAbstractListModel;

    /// Names the kind of all its items, such as "background".
    [[nodiscard]] virtual QString kind() const = 0;
    [[nodiscard]] virtual Section section() const = 0;
    /// Names the item at @p row among those of this source, for as long as it exists.
    [[nodiscard]] virtual QString key(int row) const = 0;

    /// Theme name, or a key registered with TaskIconProvider.
    [[nodiscard]] virtual QString iconName(int row) const = 0;
    /// QML file drawn in place of the icon (see DockIcon.face); empty for none.
    [[nodiscard]] virtual QUrl face() const
    {
        return {};
    }

    /// Launcher of the installed application the item stands for. Such an item
    /// gets the menu of an app and hands its place in the dock's selection to
    /// the task of that app. Empty for everything else.
    [[nodiscard]] virtual QUrl launcherUrl([[maybe_unused]] int row) const
    {
        return {};
    }
    /// Desktop entry name of that application, for its badges.
    [[nodiscard]] virtual QString appId([[maybe_unused]] int row) const
    {
        return {};
    }

    /// Click or Enter. True when it launched an application, which the item then shows.
    virtual bool open(int row) = 0;
    /// Whether a click opens a popup of the clicked dock instead, see
    /// DockActions::popupRequested().
    [[nodiscard]] virtual bool opensPopup([[maybe_unused]] int row) const
    {
        return false;
    }
    /// Add everything that the context menu of the item offers. Only asked of
    /// an item without a launcher; the user's MenuLayout is for applications.
    virtual void addActions([[maybe_unused]] QMenu *menu, [[maybe_unused]] int row)
    {
    }
    /// Add the item's own @p entry of MenuLayout to its context menu. Rows change
    /// while the menu is open: its actions must keep the key, never @p row.
    virtual void addAction([[maybe_unused]] QMenu *menu, [[maybe_unused]] int row, [[maybe_unused]] const QString &entry)
    {
    }

    /// Keys of the item that takes the place of @p task when that is removed, by
    /// the names the task goes by. Empty for none. Only asked of the source of
    /// placed items (see DockItemsModel).
    [[nodiscard]] virtual QStringList successorKeys([[maybe_unused]] const QModelIndex &task) const
    {
        return {};
    }

    /// Whether dragging an item off the dock removes it, as remove() does.
    [[nodiscard]] virtual bool isRemovable() const
    {
        return false;
    }
    virtual void remove([[maybe_unused]] int row)
    {
    }

    /// Whether the user orders the items by dragging, among themselves only.
    [[nodiscard]] virtual bool isMovable() const
    {
        return false;
    }
    /// Put the item at @p from where the one at @p to is. True when it moved.
    virtual bool move([[maybe_unused]] int from, [[maybe_unused]] int to)
    {
        return false;
    }
};

} // namespace krema
