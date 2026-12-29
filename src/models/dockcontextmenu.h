// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "config/menulayout.h"

#include <KService>
#include <QMenu>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>

#include <functional>

class QWindow;

namespace krema
{

class DockModel;
class DockActions;
class NotificationTracker;

/**
 * Context menus for dock items and empty dock space.
 *
 * Separated from DockModel to isolate UI-level menu construction
 * and its associated signals (settings, about, visibility tracking).
 */
class DockContextMenu : public QObject
{
    Q_OBJECT

    /// True from the request to show the menu, just before it pops up, until
    /// it starts hiding. QML holds the dock's hover state while open, so it must
    /// already be true when QtWayland synthesizes the popup-grab leave for the
    /// dock window.
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)

public:
    explicit DockContextMenu(DockModel *model, DockActions *actions, NotificationTracker *tracker, MenuLayout *layout, QObject *parent = nullptr);
    ~DockContextMenu() override;

    /// Show the native context menu for the item (task or Trash) at @p index.
    Q_INVOKABLE void showForTask(int index);

    /// Show dock-wide actions from empty dock space, including Quit Krema.
    Q_INVOKABLE void showForDock();

    /// Desktop actions and pin state of an installed application, at the global
    /// position @p pos over @p parentWindow (the app menu).
    void showForApplication(const KService::Ptr &service, QWindow *parentWindow, const QPoint &pos);

    [[nodiscard]] bool isOpen() const;

    /// Drop a menu that was requested but is not on the screen yet.
    void cancelPending();
    /// The same for whichever dock has one.
    static void cancelAnyPending();

    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void settingsRequested();
    void aboutRequested();
    void openChanged();
    /// An entry that starts something else was chosen.
    void launched();

private:
    DockModel *m_model;
    DockActions *m_actions;
    NotificationTracker *m_tracker;
    MenuLayout *m_layout;
    bool m_open = false;
    QPointer<QMenu> m_pendingMenu; // waits for its recent files or a focus change
    static DockContextMenu *s_pending; // the one with a pending menu

    /// The application a menu is about.
    struct App {
        int item = -1; ///< in the dock; -1 in the app menu
        QModelIndex task;
        bool isWindow = false;
        bool pinned = false;
        QVariantList windows;
        QUrl launcherUrl;
        KService::Ptr service;
    };
    /// A group of MenuLayout in the menu.
    struct Part {
        MenuLayout::Shown shown;
        QAction *first = nullptr; ///< null while the group is empty
        QString title;
    };

    void setOpen(bool open);
    /// Add what the layout has for @p app, without what tells the groups apart.
    /// Recent files are missing: they take a moment.
    QList<Part> addEntries(QMenu *menu, const App &app);
    /// Add nothing if @p app has no use for @p entry.
    void addEntry(QMenu *menu, const QString &entry, const App &app);
    void addOwnEntry(QMenu *menu, const OwnEntry &own, const App &app);
    void separateParts(QMenu *menu, QList<Part> parts);
    void addDesktopActions(QMenu *menu, const QUrl &launcherUrl);
    void addPinAction(QMenu *menu, bool pinned, const QUrl &launcherUrl);
    void showForTrash();
    /// Menu of an item that stands for no application.
    void showForExtra(int index);
    void addSettingsAction(QMenu *menu);
    using Step = std::function<void()>;
    /// @p isCurrent tells whether what the menu is about still exists. @p fill
    /// adds entries that take a moment and then calls its argument.
    void popup(QMenu *menu, const QPoint &pos, const std::function<bool()> &isCurrent = {}, const std::function<void(const Step &)> &fill = {});
    /// Add what the application @p service used last, complete the menu, then call @p next.
    void addRecentFiles(QMenu *menu, const QList<Part> &parts, const KService::Ptr &service, const Step &next);
    void addMuteAction(QMenu *menu, const QVariantList &windows, const QUrl &launcherUrl);
    void dropPending();
};

} // namespace krema
