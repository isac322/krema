// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KService>
#include <QMenu>
#include <QObject>
#include <QPointer>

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

    /// Show the native context menu for the item (task or Trash) at @p index.
    Q_INVOKABLE void showForTask(int index);

    /// Show dock-wide actions from empty dock space, including Quit Krema.
    Q_INVOKABLE void showForDock();

    /// Desktop actions and pin state of an installed application, at the global
    /// position @p pos over @p parentWindow (the app menu).
    void showForApplication(const KService::Ptr &service, QWindow *parentWindow, const QPoint &pos);

    [[nodiscard]] bool isOpen() const;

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
    QPointer<QMenu> m_pendingMenu; // waits for a focus change before it is shown

    void setOpen(bool open);
    void addDesktopActions(QMenu *menu, const QUrl &launcherUrl);
    void addPinAction(QMenu *menu, bool pinned, const QUrl &launcherUrl);
    void showForTrash();
    void addSettingsAction(QMenu *menu);
    void popup(QMenu *menu, const QPoint &pos);
};

} // namespace krema
