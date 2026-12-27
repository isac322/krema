// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KService>
#include <QMenu>
#include <QObject>
#include <QPointer>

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
    explicit DockContextMenu(DockModel *model, DockActions *actions, NotificationTracker *tracker, QObject *parent = nullptr);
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
    void desktopActionLaunched();

private:
    DockModel *m_model;
    DockActions *m_actions;
    NotificationTracker *m_tracker;
    bool m_open = false;
    QPointer<QMenu> m_pendingMenu; // waits for its recent files or a focus change
    static DockContextMenu *s_pending; // the one with a pending menu

    void setOpen(bool open);
    void addDesktopActions(QMenu *menu, const QUrl &launcherUrl);
    void addPinAction(QMenu *menu, bool pinned, const QUrl &launcherUrl);
    void showForTrash();
    /// Menu of an item that stands for no application: its source fills it.
    void showForExtra(int index);
    void addSettingsAction(QMenu *menu);
    using Step = std::function<void()>;
    /// @p isCurrent tells whether what the menu is about still exists. @p fill
    /// adds entries that take a moment and then calls its argument.
    void popup(QMenu *menu, const QPoint &pos, const std::function<bool()> &isCurrent = {}, const std::function<void(const Step &)> &fill = {});
    /// List what the application @p service used last above @p actionsTitle, then call @p next.
    void addRecentFiles(QMenu *menu, QAction *actionsTitle, const KService::Ptr &service, const Step &next);
    void addMuteAction(QMenu *menu, const QVariantList &windows, const QUrl &launcherUrl);
    void dropPending();
};

} // namespace krema
