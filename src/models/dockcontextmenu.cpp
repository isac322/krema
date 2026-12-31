// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockcontextmenu.h"

#include "backgroundapps.h"
#include "desktopactions.h"
#include "dockactions.h"
#include "dockitemsource.h"
#include "dockmodel.h"
#include "minimizedwindows.h"
#include "notificationtracker.h"
#include "platform/waylanddockplatform.h"
#include "recentfiles.h"
#include "trashundo.h"
#include "utils/plaintexterrors.h"
#include "windowactions.h"

#include <KLocalizedString>

#include <QApplication>
#include <QCursor>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QMenu>
#include <QUrl>
#include <QUuid>
#include <QWindow>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace krema
{

DockContextMenu *DockContextMenu::s_pending = nullptr;

DockContextMenu::DockContextMenu(DockModel *model, DockActions *actions, NotificationTracker *tracker, MenuLayout *layout, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_actions(actions)
    , m_tracker(tracker)
    , m_layout(layout)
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
    QAction *header = menu->addAction(menuText(title, menu->fontMetrics()));
    header->setEnabled(false);
    QFont boldFont = header->font();
    boldFont.setBold(true);
    header->setFont(boldFont);
    return menu;
}

/// Title of the recent files and text of the entry that forgets them.
std::pair<QString, QString> recentFilesTexts(RecentKind kind)
{
    switch (kind) {
    case RecentKind::Downloads:
        return {i18nc("@title:group for section of menu items", "Recent Downloads"), i18nc("@action:inmenu", "Forget Recent Downloads")};
    case RecentKind::Connections:
        return {i18nc("@title:group for section of menu items", "Recent Connections"), i18nc("@action:inmenu", "Forget Recent Connections")};
    case RecentKind::Places:
        return {i18nc("@title:group for section of menu items", "Recent Places"), i18nc("@action:inmenu", "Forget Recent Places")};
    case RecentKind::Files:
        break;
    }
    return {i18nc("@title:group for section of menu items", "Recent Files"), i18nc("@action:inmenu", "Forget Recent Files")};
}

} // namespace

void DockContextMenu::showForTask(int index)
{
    if (index >= 0 && index == m_model->trashIndex()) {
        showForTrash();
        return;
    }

    const auto extra = m_model->extraAt(index);
    const auto *minimized = m_model->minimizedWindows();
    if (extra && extra.source == minimized && !minimized->isShown(minimized->key(extra.row))) {
        showForDock(); // the empty place of a window that is open again
        return;
    }
    if (extra && extra.source->launcherUrl(extra.row).isEmpty()) {
        showForExtra(index);
        return;
    }
    const QModelIndex idx = extra ? m_model->items()->index(index, 0) : m_model->taskModelIndex(index);
    if (!idx.isValid()) {
        return;
    }

    // Group parents report their first window's launcher URL.
    const QUrl launcherUrl = idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    // Rows change while the menu is open, so no action keeps the index.
    const App app{
        .item = index,
        .task = idx,
        .isWindow = idx.data(tasks::roles().IsWindow).toBool(),
        .pinned = m_model->isPinned(index),
        .windows = itemWindowIds(m_model, index),
        .launcherUrl = launcherUrl,
        .service = launcherService(launcherUrl),
    };
    QMenu *menu = createMenu(idx.data(Qt::DisplayRole).toString());
    const QList<Part> parts = addEntries(menu, app);

    if (extra.source == m_model->backgroundApps()) {
        // Before popup(), which closes the preview: its hold may be the only one.
        m_model->backgroundApps()->hold(menu, launcherUrl);
        connect(menu, &QMenu::aboutToHide, m_model->backgroundApps(), [menu, apps = m_model->backgroundApps()] {
            apps->hold(menu, {});
        });
    }
    popup(
        menu,
        QCursor::pos(),
        [this, windows = app.windows, launcherUrl, id = m_model->itemId(index)]() {
            const int item = m_model->findItem(windows, launcherUrl, id);
            // A pinned app keeps its item when its last window closes, but the menu
            // is about the window.
            return item >= 0 && (windows.isEmpty() || !m_model->windowIds(item).isEmpty());
        },
        [this, menu, parts, service = app.service](const Step &next) {
            addRecentFiles(menu, parts, service, next);
        });
}

QList<DockContextMenu::Part> DockContextMenu::addEntries(QMenu *menu, const App &app)
{
    QList<Part> parts;
    const QStringList groups = m_layout->shownGroups();
    for (const QString &group : groups) {
        const qsizetype start = menu->actions().size();
        int cluster = 0;
        QMenu *more = nullptr;
        const QStringList entries = m_layout->shownEntries(group);
        for (const QString &entry : entries) {
            if (!m_layout->isInline(entry)) {
                if (!more) {
                    more = new QMenu(MenuLayout::moreText(), menu);
                    more->setIcon(QIcon::fromTheme(MenuLayout::moreIcon()));
                }
                addEntry(more, entry, app);
                continue;
            }
            const qsizetype before = menu->actions().size();
            addEntry(menu, entry, app);
            if (menu->actions().size() == before) {
                continue;
            }
            if (before > start && MenuLayout::cluster(entry) != cluster) {
                menu->insertSeparator(menu->actions().at(before));
            }
            cluster = MenuLayout::cluster(entry);
        }
        if (more && !more->isEmpty()) {
            menu->addMenu(more);
        }
        parts.append({.shown = {.group = group, .endsApart = cluster != 0}, .first = menu->actions().value(start), .title = MenuLayout::menuTitle(group)});
    }
    return parts;
}

void DockContextMenu::addEntry(QMenu *menu, const QString &entry, const App &app)
{
    const auto add = [this, menu, &entry](auto action) {
        return menu->addAction(QIcon::fromTheme(MenuLayout::entryIcon(entry)), MenuLayout::entryText(entry), this, std::move(action));
    };
    if (entry == u"app-actions"_s) {
        addDesktopActions(menu, app.launcherUrl);
    } else if (entry == u"pin"_s) {
        addPinAction(menu, app.pinned, app.launcherUrl);
    } else if (const auto own = m_layout->own(entry)) {
        addOwnEntry(menu, *own, app);
    } else if (app.item < 0) {
        return; // the others are about a dock item
    } else if (entry == u"mute"_s) {
        addMuteAction(menu, app.windows, app.launcherUrl);
    } else if (entry == u"new-window"_s) {
        // Plasma hides it for applications with a single window, and for launchers,
        // where Krema has always had it.
        if (!app.isWindow || tasks::roles().CanLaunchNewInstance < 0 || app.task.data(tasks::roles().CanLaunchNewInstance).toBool()) {
            add([this, windows = app.windows, isExtra = bool(m_model->extraAt(app.item)), launcherUrl = app.launcherUrl] {
                if (isExtra) {
                    launchApplication(launcherUrl);
                } else {
                    m_actions->newInstance(m_model->findItem(windows, launcherUrl));
                }
            });
        }
    } else if (entry == u"clear-notifications"_s) {
        // Only when badges are present
        const QString appId = m_model->appId(app.item);
        if (m_tracker && !appId.isEmpty() && m_tracker->unreadCount(appId) > 0) {
            add([this, appId] {
                m_tracker->clearUnreadNotifications(appId);
            });
        }
    } else if (entry == u"remove-recent"_s || entry == u"never-keep"_s) {
        if (const auto extra = m_model->extraAt(app.item)) {
            extra.source->addAction(menu, extra.row, entry);
        }
    } else if (entry == u"settings"_s) {
        addSettingsAction(menu);
    } else if (!app.isWindow) {
        return; // the others are about windows
    } else if (entry == u"window-list"_s) {
        addWindowList(menu, m_model, app.windows);
    } else if (entry == u"move-to-desktop"_s) {
        addDesktopMenu(menu, m_model, app.windows);
    } else if (entry == u"activities"_s) {
        addActivityMenu(menu, m_model, app.windows);
    } else if (entry == u"close-windows"_s) {
        QAction *close = add([this, windows = app.windows] {
            closeWindows(m_model, windows);
        });
        if (app.task.data(tasks::roles().IsGroupParent).toBool()) {
            close->setText(MenuLayout::entryText(entry, true));
        }
        close->setEnabled(tasks::roles().IsClosable < 0 || app.task.data(tasks::roles().IsClosable).toBool());
    } else {
        addWindowAction(menu, m_model, app.windows, entry);
    }
}

void DockContextMenu::addOwnEntry(QMenu *menu, const OwnEntry &own, const App &app)
{
    const QIcon icon = QIcon::fromTheme(own.icon);
    const QString text = menuText(own.name, menu->fontMetrics());
    if (!own.launcher.isEmpty()) {
        QAction *action = menu->addAction(icon, text, this, [this, launcher = own.launcher] {
            launchApplication(launcher);
            Q_EMIT launched();
        });
        action->setEnabled(bool(launcherService(own.launcher)));
        return;
    }
    QString desktopId;
    if (app.service) {
        desktopId = app.service->menuId().isEmpty() ? QFileInfo(app.service->entryPath()).fileName() : app.service->menuId();
        desktopId.chop(desktopId.endsWith(u".desktop"_s) ? 8 : 0);
    }
    // Of several windows the first in the list, like Plasma for a group.
    const QVariantList window = own.needsProcess() && app.isWindow ? firstWindow(m_model, app.windows) : QVariantList();
    const qint64 pid = window.isEmpty() ? 0 : windowProcess(m_model, window);
    if ((own.needsApp() && desktopId.isEmpty()) || (own.needsProcess() && pid <= 0)) {
        return;
    }
    const auto arguments = own.arguments(desktopId, pid);
    QAction *action = menu->addAction(icon, text, this, [this, arguments, window, pid, name = own.name] {
        // The process may have ended while the menu was open, and its ID may be
        // that of another one now.
        if (pid > 0 && windowProcess(m_model, window) != pid) {
            showPlainTextError(i18nc("@info:status %1 is a menu entry", "\"%1\" was not started: its window has closed.", name));
        } else {
            launchCommand(*arguments);
        }
        Q_EMIT launched();
    });
    action->setEnabled(arguments.has_value());
}

void DockContextMenu::separateParts(QMenu *menu, QList<Part> parts)
{
    parts.removeIf([](const Part &part) {
        return !part.first;
    });
    if (parts.isEmpty()) {
        menu->addSeparator();
        addSettingsAction(menu); // a right click never does nothing
        return;
    }
    if (parts.constFirst().title.isEmpty()) {
        menu->insertSeparator(parts.constFirst().first); // below the name of the app
    }
    QList<MenuLayout::Shown> shown;
    for (const Part &part : std::as_const(parts)) {
        shown.append(part.shown);
    }
    const QList<MenuLayout::Lead> leads = MenuLayout::leads(shown);
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const Part &part = parts.at(i);
        if (leads.at(i) == MenuLayout::Lead::Separator) {
            menu->insertSeparator(part.first);
        } else if (leads.at(i) == MenuLayout::Lead::ActionsTitle) {
            menu->insertSection(part.first, MenuLayout::actionsTitle());
        }
        if (!part.title.isEmpty()) {
            menu->insertSection(part.first, part.title);
        }
    }
}

void DockContextMenu::addRecentFiles(QMenu *menu, const QList<Part> &parts, const KService::Ptr &service, const Step &next)
{
    const QObject *activities = m_model->activityInfo();
    const QString activity = activities ? activities->property("currentActivity").toString() : QString();
    const QStringList entries = m_layout->shownEntries(u"recent"_s);
    // The null UUID stands for an activity manager that does not run.
    if (entries.isEmpty() || !service || QUuid(activity).isNull() || !hasRecentFiles()) {
        separateParts(menu, parts);
        next();
        return;
    }
    // The name the activity history knows the application by.
    const QString agent = QFileInfo(service->entryPath()).completeBaseName();
    const auto show = [this, menu = QPointer(menu), parts = parts, entries, service, agent, activity, next](const QList<RecentFile> &files) mutable {
        if (!menu || m_pendingMenu != menu) {
            return; // the user has moved on
        }
        if (!files.isEmpty()) {
            const auto part = std::ranges::find(parts, u"recent"_s, [](const Part &part) {
                return part.shown.group;
            });
            const auto following = std::find_if(part, parts.end(), [](const Part &part) {
                return part.first;
            });
            QAction *const before = following == parts.end() ? nullptr : following->first;
            const auto insert = [menu = menu.data(), before, &part](const QIcon &icon, const QString &text) {
                auto *action = new QAction(icon, text, menu);
                menu->insertAction(before, action);
                if (!part->first) {
                    part->first = action;
                }
                return action;
            };
            const RecentKind kind = kindOf(files);
            const auto [title, forget] = recentFilesTexts(kind);
            part->title = title;
            for (const QString &entry : std::as_const(entries)) {
                if (part->first) {
                    menu->insertSeparator(before);
                }
                if (entry == u"recent-files"_s) {
                    for (const RecentFile &file : files) {
                        connect(insert(QIcon::fromTheme(file.icon), menuText(file.name, menu->fontMetrics())),
                                &QAction::triggered,
                                this,
                                [this, file, service] {
                                    openRecentFile(this, file, service);
                                });
                    }
                } else {
                    connect(insert(QIcon::fromTheme(MenuLayout::entryIcon(entry)), forget), &QAction::triggered, this, [agent, activity, kind] {
                        forgetRecentFiles(agent, activity, kind);
                    });
                }
            }
            part->shown.endsApart = MenuLayout::cluster(entries.constLast()) != 0;
        }
        separateParts(menu, parts);
        next();
    };
    findRecentFiles(this, agent, activity, m_layout->recentCount(), show);
}

void DockContextMenu::addMuteAction(QMenu *menu, const QVariantList &windows, const QUrl &launcherUrl)
{
    AppMedia *media = m_model->media();
    if (!media->hasAudio(windows, launcherUrl)) {
        return;
    }
    QAction *mute = menu->addAction(QIcon::fromTheme(MenuLayout::entryIcon(u"mute"_s)), MenuLayout::entryText(u"mute"_s));
    mute->setCheckable(true);
    mute->setChecked(media->isMuted(windows, launcherUrl));
    connect(mute, &QAction::toggled, media, [media, windows, launcherUrl](bool muted) {
        if (media->isMuted(windows, launcherUrl) != muted) {
            media->toggleMute(windows, launcherUrl);
        }
    });
}

void DockContextMenu::addSettingsAction(QMenu *menu)
{
    // Icons cover most of the dock, so its empty space alone is hard to hit.
    // Named after Krema, as the other entries are about the item.
    menu->addAction(QIcon::fromTheme(MenuLayout::entryIcon(u"settings"_s)), MenuLayout::entryText(u"settings"_s), this, [this]() {
        Q_EMIT settingsRequested();
    });
}

void DockContextMenu::showForExtra(int index)
{
    const auto extra = m_model->extraAt(index);
    QMenu *menu = createMenu(m_model->items()->index(index, 0).data().toString());
    menu->addSeparator();
    extra.source->addActions(menu, extra.row);
    menu->addSeparator();
    addSettingsAction(menu);
    popup(menu, QCursor::pos(), [this, id = m_model->itemId(index)]() {
        return m_model->findItem({}, {}, id) >= 0;
    });
}

void DockContextMenu::showForTrash()
{
    TrashManager *trash = m_model->trash();
    QMenu *menu = createMenu(i18nc("@title:menu", "Trash"));
    menu->addSeparator();

    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), i18nc("@action:inmenu", "Open"), trash, &TrashManager::openTrash);

    QAction *empty = menu->addAction(QIcon::fromTheme(QStringLiteral("trash-empty")), i18nc("@action:inmenu", "Empty Trash"), trash, &TrashManager::emptyTrash);
    empty->setEnabled(!trash->isEmpty());

    if (const quint64 drop = trash->undo()->current()) {
        menu->addSeparator();
        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-undo")), trash->undo()->text(), trash, [trash, drop]() {
            trash->undo()->undo(drop);
        });
    }

    menu->addSeparator();
    addSettingsAction(menu);
    popup(menu, QCursor::pos(), [this]() {
        return m_model->trashIndex() >= 0;
    });
}

void DockContextMenu::showForApplication(const KService::Ptr &service, QWindow *parentWindow, const QPoint &pos)
{
    const QUrl launcherUrl(QStringLiteral("applications:") + service->menuId());

    QMenu *menu = createMenu(service->name());
    App app;
    app.pinned = m_model->tasks().launcherPosition(launcherUrl) != -1;
    app.launcherUrl = launcherUrl;
    app.service = service;
    QList<Part> parts = addEntries(menu, app);
    parts.removeIf([](const Part &part) {
        return !part.first;
    });
    // Few enough to set all of them apart.
    for (const Part &part : std::as_const(parts)) {
        menu->insertSeparator(part.first);
    }
    if (parts.isEmpty()) {
        menu->addSeparator();
        addSettingsAction(menu);
    }

    // The popup belongs to the window the application was picked in.
    menu->ensurePolished(); // see popup()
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
            Q_EMIT launched();
        });
    }
}

void DockContextMenu::addPinAction(QMenu *menu, bool pinned, const QUrl &launcherUrl)
{
    menu->addAction(QIcon::fromTheme(MenuLayout::entryIcon(u"pin"_s, pinned)), MenuLayout::entryText(u"pin"_s, pinned), this, [this, pinned, launcherUrl] {
        if (pinned) {
            m_actions->removeLauncher(launcherUrl);
        } else {
            m_actions->addLauncher(launcherUrl);
        }
    });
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

void DockContextMenu::popup(QMenu *menu, const QPoint &pos, const std::function<bool()> &isCurrent, const std::function<void(const Step &)> &fill)
{
    // Qt only lets the compositor slide a context menu into the screen. At the
    // edge a dock sits on, that puts it over the icon, wherever the pointer is.
    // Flipped to the other side of the pointer it opens there: the sum is
    // xdg_positioner's slide_x, slide_y, flip_x and flip_y.
    // Styles like Breeze make the menu translucent for its round corners. Only
    // a window created after that has an alpha channel, else they are black.
    menu->ensurePolished();
    menu->winId();
    menu->windowHandle()->setProperty("_q_waylandPopupConstraintAdjustment", 1u | 2u | 4u | 8u);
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
    m_pendingMenu = menu;
    s_pending = this;
    qApp->installEventFilter(this);

    // Neither runs once the menu is deleted, which dropPending() does.
    const Step show = [this, menu, pos, isCurrent]() {
        if (isCurrent && !isCurrent()) {
            cancelPending();
            return;
        }
        m_pendingMenu = nullptr;
        dropPending();
        menu->popup(pos);
    };
    const Step showOnceFocusSettled = [menu, show]() {
        const QWindow *focus = QGuiApplication::focusWindow();
        if (!focus || focus->isVisible()) {
            show();
            return;
        }
        // A window that is off the screen still counts as focused: the app menu,
        // closed by the press of this very click. Qt is about to hear that the
        // application is inactive, and then closes every popup. Let that pass.
        afterCompositorCaughtUp(menu, show);
    };
    if (fill) {
        fill(showOnceFocusSettled);
    } else {
        showOnceFocusSettled();
    }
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
