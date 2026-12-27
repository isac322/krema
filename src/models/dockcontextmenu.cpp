// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockcontextmenu.h"

#include "backgroundapps.h"
#include "desktopactions.h"
#include "dockactions.h"
#include "dockitemsource.h"
#include "dockmodel.h"
#include "notificationtracker.h"
#include "platform/waylanddockplatform.h"
#include "trashundo.h"

#include <KLocalizedString>

#include <QApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QMenu>
#include <QUrl>
#include <QWindow>

namespace krema
{

DockContextMenu *DockContextMenu::s_pending = nullptr;

DockContextMenu::DockContextMenu(DockModel *model, DockActions *actions, NotificationTracker *tracker, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_actions(actions)
    , m_tracker(tracker)
{
}

DockContextMenu::~DockContextMenu()
{
    dropPending();
}

namespace
{

QMenu *createMenu(const QString &title)
{
    auto *menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);

    // Item name header (disabled, bold)
    QAction *header = menu->addAction(title);
    header->setEnabled(false);
    QFont boldFont = header->font();
    boldFont.setBold(true);
    header->setFont(boldFont);

    menu->addSeparator();
    return menu;
}

} // namespace

void DockContextMenu::showForTask(int index)
{
    if (index >= 0 && index == m_model->trashIndex()) {
        showForTrash();
        return;
    }

    const auto extra = m_model->extraAt(index);
    if (extra && extra.source->launcherUrl(extra.row).isEmpty()) {
        showForExtra(index);
        return;
    }
    const QModelIndex idx = extra ? m_model->items()->index(index, 0) : m_model->taskModelIndex(index);
    if (!idx.isValid()) {
        return;
    }

    const bool isWindow = idx.data(tasks::roles().IsWindow).toBool();

    QMenu *menu = createMenu(idx.data(Qt::DisplayRole).toString());
    // Group parents report their first window's launcher URL.
    const QUrl launcherUrl = idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    addDesktopActions(menu, launcherUrl);
    // Rows change while the menu is open, so no action keeps the index.
    addPinAction(menu, m_model->isPinned(index), launcherUrl);

    // New Instance
    const QVariantList windows = m_model->windowIds(index);
    menu->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:inmenu", "New Instance"), this, [this, windows, extra, launcherUrl]() {
        if (extra) {
            launchApplication(launcherUrl);
        } else {
            m_actions->newInstance(m_model->findItem(windows, launcherUrl));
        }
    });

    // Clear Notifications (only when badges are present)
    if (m_tracker != nullptr) {
        const QString appId = m_model->appId(index);
        if (!appId.isEmpty() && m_tracker->unreadCount(appId) > 0) {
            menu->addAction(QIcon::fromTheme(QStringLiteral("edit-clear-history")), i18nc("@action:inmenu", "Clear Notifications"), this, [this, appId]() {
                m_tracker->clearUnreadNotifications(appId);
            });
        }
    }

    // Close (only for running windows)
    if (isWindow) {
        menu->addSeparator();
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-close")), i18nc("@action:inmenu", "Close"), this, [this, windows]() {
            m_actions->closeTask(m_model->findItem(windows, {}));
        });
    }

    if (extra) {
        extra.source->addActions(menu, extra.row);
    }
    addSettingsAction(menu);
    if (extra.source == m_model->backgroundApps()) {
        // Before popup(), which closes the preview: its hold may be the only one.
        m_model->backgroundApps()->hold(menu, launcherUrl);
        connect(menu, &QMenu::aboutToHide, m_model->backgroundApps(), [menu, apps = m_model->backgroundApps()] {
            apps->hold(menu, {});
        });
    }
    popup(menu, QCursor::pos(), [this, windows, launcherUrl, id = m_model->itemId(index)]() {
        const int item = m_model->findItem(windows, launcherUrl, id);
        // A pinned app keeps its item when its last window closes, but the menu
        // is about the window.
        return item >= 0 && (windows.isEmpty() || !m_model->windowIds(item).isEmpty());
    });
}

void DockContextMenu::addSettingsAction(QMenu *menu)
{
    // Icons cover most of the dock, so its empty space alone is hard to hit.
    // Named after Krema, as the other entries are about the item.
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18nc("@action:inmenu", "Krema Settings..."), this, [this]() {
        Q_EMIT settingsRequested();
    });
}

void DockContextMenu::showForExtra(int index)
{
    const auto extra = m_model->extraAt(index);
    QMenu *menu = createMenu(m_model->items()->index(index, 0).data().toString());
    extra.source->addActions(menu, extra.row);
    addSettingsAction(menu);
    popup(menu, QCursor::pos(), [this, id = m_model->itemId(index)]() {
        return m_model->findItem({}, {}, id) >= 0;
    });
}

void DockContextMenu::showForTrash()
{
    TrashManager *trash = m_model->trash();
    QMenu *menu = createMenu(i18nc("@title:menu", "Trash"));

    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18nc("@action:inmenu", "Open"), trash, &TrashManager::openTrash);

    QAction *empty = menu->addAction(QIcon::fromTheme(QStringLiteral("trash-empty")), i18nc("@action:inmenu", "Empty Trash"), trash, &TrashManager::emptyTrash);
    empty->setEnabled(!trash->isEmpty());

    if (const quint64 drop = trash->undo()->current()) {
        menu->addSeparator();
        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-undo")), trash->undo()->text(), trash, [trash, drop]() {
            trash->undo()->undo(drop);
        });
    }

    addSettingsAction(menu);
    popup(menu, QCursor::pos(), [this]() {
        return m_model->trashIndex() >= 0;
    });
}

void DockContextMenu::showForApplication(const KService::Ptr &service, QWindow *parentWindow, const QPoint &pos)
{
    const QUrl launcherUrl(QStringLiteral("applications:") + service->menuId());
    const bool pinned = m_model->tasks().launcherPosition(launcherUrl) != -1;

    QMenu *menu = createMenu(service->name());
    addDesktopActions(menu, launcherUrl);
    addPinAction(menu, pinned, launcherUrl);

    // The popup belongs to the window the application was picked in.
    menu->winId();
    menu->windowHandle()->setTransientParent(parentWindow);
    popup(menu, pos);
}

void DockContextMenu::addDesktopActions(QMenu *menu, const QUrl &launcherUrl)
{
    // Desktop entry actions (e.g. "New Private Window"), placed like Plasma's
    // task manager. Each action is captured by value together with its
    // KService, so it launches the right application even if task rows change
    // while the menu is open.
    const QList<KServiceAction> appActions = desktopActions(launcherUrl);
    if (appActions.isEmpty()) {
        return;
    }
    for (const KServiceAction &action : appActions) {
        if (action.isSeparator()) {
            menu->addSeparator();
            continue;
        }
        // Desktop files use plain text; '&' is not a mnemonic marker.
        QString text = action.text();
        text.replace(QLatin1Char('&'), QLatin1String("&&"));
        menu->addAction(QIcon::fromTheme(action.icon()), text, this, [this, action]() {
            launchDesktopAction(action);
            Q_EMIT desktopActionLaunched();
        });
    }
    menu->addSeparator();
}

void DockContextMenu::addPinAction(QMenu *menu, bool pinned, const QUrl &launcherUrl)
{
    if (pinned) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-unpin")), i18nc("@action:inmenu", "Unpin from Dock"), this, [this, launcherUrl]() {
            m_actions->removeLauncher(launcherUrl);
        });
    } else {
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-pin")), i18nc("@action:inmenu", "Pin to Dock"), this, [this, launcherUrl]() {
            m_actions->addLauncher(launcherUrl);
        });
    }
}

void DockContextMenu::showForDock()
{
    auto *menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18nc("@action:inmenu", "Settings..."), this, [this]() {
        Q_EMIT settingsRequested();
    });

    // Standard KDE actions
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("help-about")), i18nc("@action:inmenu", "About Krema"), this, [this]() {
        Q_EMIT aboutRequested();
    });
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), i18nc("@action:inmenu", "Quit Krema"), qApp, &QApplication::quit);
    popup(menu, QCursor::pos());
}

void DockContextMenu::popup(QMenu *menu, const QPoint &pos, const std::function<bool()> &isCurrent)
{
    // Open before popup(): the popup grab makes QtWayland send the dock a
    // synthetic leave, which QML must already see as part of the menu hold.
    // Also drives the interaction lock (dock stays visible while menu is open).
    setOpen(true);
    connect(menu, &QMenu::aboutToHide, this, [this]() {
        setOpen(false);
    });

    if (s_pending == this) {
        dropPending(); // replaced: stays open
    } else {
        cancelAnyPending();
    }
    const QWindow *focus = QGuiApplication::focusWindow();
    if (!focus || focus->isVisible()) {
        menu->popup(pos);
        return;
    }
    // A window that is off the screen still counts as focused: the app menu,
    // closed by the press of this very click. Qt is about to hear that the
    // application is inactive, and then closes every popup. Let that pass.
    m_pendingMenu = menu;
    s_pending = this;
    qApp->installEventFilter(this);
    // Not called once the menu is deleted, which dropPending() does.
    afterCompositorCaughtUp(menu, [this, menu, pos, isCurrent]() {
        if (isCurrent && !isCurrent()) {
            cancelPending();
            return;
        }
        m_pendingMenu = nullptr;
        dropPending();
        menu->popup(pos);
    });
}

void DockContextMenu::dropPending()
{
    if (s_pending != this) {
        return;
    }
    s_pending = nullptr;
    qApp->removeEventFilter(this);
    delete m_pendingMenu;
}

void DockContextMenu::cancelPending()
{
    if (s_pending == this) {
        dropPending();
        setOpen(false);
    }
}

void DockContextMenu::cancelAnyPending()
{
    if (s_pending) {
        s_pending->cancelPending();
    }
}

bool DockContextMenu::eventFilter(QObject *watched, QEvent *event)
{
    // Installed while a menu is pending. The user has moved on: a menu would
    // cover the result, and while it counts as open the dock does not follow
    // the pointer. Seen here before any window, of whichever dock, gets it.
    switch (event->type()) {
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent *>(event)->isAutoRepeat()) {
            break; // the key that asked for the menu is still down
        }
        [[fallthrough]];
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::TouchBegin:
    case QEvent::TabletPress:
        if (watched->isWindowType()) { // not passed on by a window to its items
            cancelPending();
        }
        break;
    default:
        break;
    }
    return false;
}

bool DockContextMenu::isOpen() const
{
    return m_open;
}

void DockContextMenu::setOpen(bool open)
{
    if (m_open == open) {
        return;
    }
    m_open = open;
    Q_EMIT openChanged();
}

} // namespace krema
