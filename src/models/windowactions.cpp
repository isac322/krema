// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "windowactions.h"

#include "dockmodel.h"

#include <KLocalizedString>

#include <QActionGroup>
#include <QFontMetrics>
#include <QIcon>
#include <QMenu>
#include <QPersistentModelIndex>
#include <QRect>
#include <QTimer>

#include <algorithm>
#include <chrono>

namespace krema
{

namespace
{

QModelIndex taskOf(const DockModel *model, const QVariantList &windows)
{
    return model->taskModelIndex(model->findItem(windows, {}));
}

/// The windows of @p task: its children, or itself when it is no group.
QModelIndexList windowsOf(const DockModel *model, const QModelIndex &task)
{
    QModelIndexList result;
    const int count = model->tasks().rowCount(task);
    for (int i = 0; i < count; ++i) {
        result.append(model->tasks().makeModelIndex(task.row(), i));
    }
    if (result.isEmpty() && task.isValid()) {
        result.append(task);
    }
    return result;
}

/// Those of @p ids that are still open, lowest first. A window that joined
/// their group later is not among them. Persistent, as requests may move rows.
QList<QPersistentModelIndex> openWindows(const DockModel *model, const QVariantList &ids)
{
    QList<QPersistentModelIndex> result;
    const int count = model->tasks().rowCount();
    for (int row = 0; row < count; ++row) {
        for (const QModelIndex &window : windowsOf(model, model->tasks().index(row, 0))) {
            const QVariantList own = window.data(tasks::roles().WinIdList).toList();
            if (std::ranges::any_of(own, [&ids](const QVariant &id) {
                    return ids.contains(id);
                })) {
                result.append(window);
            }
        }
    }
    std::ranges::stable_sort(result, {}, [](const QPersistentModelIndex &window) {
        return window.data(tasks::roles().StackingOrder).toInt();
    });
    return result;
}

/// Run @p request(tasks, window) for each of @p ids that is still open.
template<typename Request>
void forOpenWindows(const DockModel *model, const QVariantList &ids, Request request)
{
    const auto windows = openWindows(model, ids);
    for (const QPersistentModelIndex &window : windows) {
        if (window.isValid()) {
            request(model->tasks(), QModelIndex(window));
        }
    }
}

/// The same when @p action is chosen.
template<typename Request>
void onChosen(QAction *action, DockModel *model, const QVariantList &ids, Request request)
{
    QObject::connect(action, &QAction::triggered, model, [model, ids, request] {
        forOpenWindows(model, ids, request);
    });
}

/// Move @p ids to a desktop made for them. The first window asks KWin for it;
/// each one asking would make a desktop of its own.
void moveToNewDesktop(DockModel *model, const QVariantList &ids)
{
    QObject *info = model->virtualDesktopInfo();
    const auto windows = openWindows(model, ids);
    if (windows.isEmpty()) {
        return;
    }
    const auto desktops = [info] {
        return info->property("desktopIds").toList();
    };
    auto *request = new QObject(model);
    tasks::connectNotify(info, "desktopIds", request, [model, ids, request, desktops, before = desktops()] {
        const QVariantList now = desktops();
        const auto created = std::ranges::find_if(now, [&before](const QVariant &id) {
            return !before.contains(id);
        });
        if (created == now.end()) {
            return;
        }
        forOpenWindows(model, ids, [desktop = *created](const tasks::TasksModel &tasks, const QModelIndex &window) {
            tasks.requestVirtualDesktops(window, {desktop});
        });
        request->deleteLater();
    });
    // KWin makes none beyond its limit. A desktop added later is not for these.
    QTimer::singleShot(std::chrono::seconds(3), request, &QObject::deleteLater);
    model->tasks().requestNewVirtualDesktop(windows.constFirst());
}

QAction *addChoice(QMenu *menu, QActionGroup *group, const QString &text, bool checked)
{
    QAction *action = menu->addAction(text);
    action->setCheckable(true);
    action->setChecked(checked);
    if (group) {
        action->setActionGroup(group);
    }
    return action;
}

/// The desktop shown on the screen of @p window. Plasma 6.8 and later can show
/// another one on each screen.
QVariant currentDesktopFor(QObject *desktops, const QModelIndex &window)
{
    if (desktops->metaObject()->indexOfMethod("currentDesktopByScreenGeometry(QRect)") >= 0) {
        QVariant desktop;
        QMetaObject::invokeMethod(desktops, "currentDesktopByScreenGeometry", qReturnArg(desktop), window.data(tasks::roles().ScreenGeometry).toRect());
        return desktop;
    }
    return desktops->property("currentDesktop");
}

} // namespace

QString menuText(const QString &text, const QFontMetrics &metrics)
{
    // Plasma's LayoutMetrics.maximumContextMenuTextWidth()
    QString result = metrics.elidedText(text.simplified(), Qt::ElideRight, metrics.height() * 28);
    return result.replace(QLatin1Char('&'), QLatin1String("&&"));
}

QVariantList itemWindowIds(const DockModel *model, int index)
{
    // The list of a group can lag behind its children.
    QVariantList ids = model->windowIds(index);
    for (const QModelIndex &window : windowsOf(model, model->taskModelIndex(index))) {
        const QVariantList own = window.data(tasks::roles().WinIdList).toList();
        for (const QVariant &id : own) {
            if (!ids.contains(id)) {
                ids.append(id);
            }
        }
    }
    return ids;
}

void closeWindows(const DockModel *model, const QVariantList &windows)
{
    forOpenWindows(model, windows, [](const tasks::TasksModel &tasks, const QModelIndex &window) {
        tasks.requestClose(window);
    });
}

std::optional<QStringList> withActivity(QStringList own, const QString &id, bool everywhere)
{
    if ((own.isEmpty() && !everywhere) || own.contains(id)) {
        return std::nullopt;
    }
    own.append(id);
    return own;
}

std::optional<QStringList> withoutActivity(QStringList own, const QString &id, bool onlyThere)
{
    if (!own.removeAll(id) || (own.isEmpty() && !onlyThere)) {
        return std::nullopt;
    }
    return own;
}

bool addWindowList(QMenu *menu, DockModel *model, const QVariantList &windows)
{
    const QModelIndex task = taskOf(model, windows);
    if (!task.data(tasks::roles().IsGroupParent).toBool()) {
        return false;
    }

    menu->addSection(i18nc("@title:group for section of menu items", "Windows"));
    const QModelIndexList children = windowsOf(model, task);
    // A submenu for one or two entries is not worth it, as for Plasma's places.
    const qsizetype shown = children.size() > 7 ? 5 : children.size();
    QMenu *target = menu;
    for (qsizetype i = 0; i < children.size(); ++i) {
        if (i == shown) {
            const int rest = static_cast<int>(children.size() - shown);
            target = menu->addMenu(QIcon::fromTheme(QStringLiteral("view-more-symbolic")),
                                   i18ncp("@item:inmenu opens a submenu with the other windows", "%1 More Window", "%1 More Windows", rest));
        }
        const QModelIndex &child = children.at(i);
        QString text = menuText(child.data(Qt::DisplayRole).toString(), menu->fontMetrics());
        if (child.data(tasks::roles().IsMinimized).toBool()) {
            text = i18nc("@item:inmenu %1 is a window title", "%1 (Minimized)", text);
        }
        QAction *action = target->addAction(child.data(Qt::DecorationRole).value<QIcon>(), text);
        if (child.data(tasks::roles().IsActive).toBool()) {
            QFont font = action->font();
            font.setBold(true);
            action->setFont(font);
        }
        const QVariantList id = child.data(tasks::roles().WinIdList).toList();
        onChosen(action, model, id, [](const tasks::TasksModel &tasks, const QModelIndex &window) {
            tasks.requestActivate(window);
        });
    }
    return true;
}

void addDesktopMenu(QMenu *menu, DockModel *model, const QVariantList &windows)
{
    const QModelIndex task = taskOf(model, windows);
    QObject *info = model->virtualDesktopInfo();
    const QVariantList ids = info ? info->property("desktopIds").toList() : QVariantList();
    if (ids.size() < 2 || !task.data(tasks::roles().IsVirtualDesktopsChangeable).toBool()) {
        return;
    }
    const QStringList names = info->property("desktopNames").toStringList();
    const QVariantList current = task.data(tasks::roles().VirtualDesktops).toList();
    const bool onAll = task.data(tasks::roles().IsOnAllVirtualDesktops).toBool();

    QMenu *submenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("virtual-desktops")), i18nc("@action:inmenu", "Move to &Desktop"));
    QAction *toCurrent = submenu->addAction(i18nc("@action:inmenu", "Move &To Current Desktop"));
    const QModelIndexList all = windowsOf(model, task);
    toCurrent->setEnabled(std::ranges::any_of(all, [info](const QModelIndex &window) {
        return !window.data(tasks::roles().IsOnAllVirtualDesktops).toBool()
            && !window.data(tasks::roles().VirtualDesktops).toList().contains(currentDesktopFor(info, window));
    }));
    onChosen(toCurrent, model, windows, [info](const tasks::TasksModel &tasks, const QModelIndex &window) {
        tasks.requestVirtualDesktops(window, {currentDesktopFor(info, window)});
    });

    auto *group = new QActionGroup(submenu);
    group->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    onChosen(addChoice(submenu, group, i18nc("@action:inmenu", "&All Desktops"), onAll),
             model,
             windows,
             [](const tasks::TasksModel &tasks, const QModelIndex &task) {
                 tasks.requestVirtualDesktops(task, {});
             });
    submenu->addSeparator();
    for (qsizetype i = 0; i < ids.size(); ++i) {
        const QString name = menuText(names.value(i), menu->fontMetrics());
        onChosen(addChoice(submenu, group, name, !onAll && current.contains(ids.at(i))),
                 model,
                 windows,
                 [id = ids.at(i)](const tasks::TasksModel &tasks, const QModelIndex &task) {
                     tasks.requestVirtualDesktops(task, {id});
                 });
    }
    submenu->addSeparator();
    QAction *toNew = submenu->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:inmenu", "&New Desktop"));
    QObject::connect(toNew, &QAction::triggered, model, [model, windows] {
        moveToNewDesktop(model, windows);
    });
}

void addActivityMenu(QMenu *menu, DockModel *model, const QVariantList &windows)
{
    QObject *info = model->activityInfo();
    QStringList running;
    if (!info || !QMetaObject::invokeMethod(info, "runningActivities", qReturnArg(running)) || running.size() < 2) {
        return;
    }
    const auto text = [info](const char *method, const QString &id) {
        QString result;
        QMetaObject::invokeMethod(info, method, qReturnArg(result), id);
        return result;
    };
    const auto activitiesOf = [](const QModelIndex &task) {
        return task.data(tasks::roles().Activities).toStringList();
    };
    const QString currentActivity = info->property("currentActivity").toString();
    const QStringList current = activitiesOf(taskOf(model, windows)); // empty: on all

    QMenu *submenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("activities")), i18nc("@action:inmenu", "Show in &Activities"));
    QAction *addToCurrent = submenu->addAction(i18nc("@action:inmenu", "Add To Current Activity"));
    addToCurrent->setEnabled(!current.isEmpty() && !current.contains(currentActivity));
    // Each window keeps the other activities it is on.
    onChosen(addToCurrent, model, windows, [activitiesOf, currentActivity](const tasks::TasksModel &tasks, const QModelIndex &window) {
        if (const auto activities = withActivity(activitiesOf(window), currentActivity, false)) {
            tasks.requestActivities(window, *activities);
        }
    });

    QAction *all = addChoice(submenu, nullptr, i18nc("@action:inmenu", "All Activities"), current.isEmpty());
    onChosen(all, model, windows, [all = current.isEmpty(), currentActivity](const tasks::TasksModel &tasks, const QModelIndex &task) {
        tasks.requestActivities(task, all ? QStringList{currentActivity} : QStringList());
    });
    submenu->addSeparator();
    for (const QString &id : std::as_const(running)) {
        QAction *action = addChoice(submenu, nullptr, menuText(text("activityName", id), menu->fontMetrics()), current.contains(id));
        action->setIcon(QIcon::fromTheme(text("activityIcon", id)));
        onChosen(action,
                 model,
                 windows,
                 [activitiesOf, id, remove = current.contains(id), onlyThere = current == QStringList{id}, everywhere = current.isEmpty()](
                     const tasks::TasksModel &tasks,
                     const QModelIndex &window) {
                     const QStringList own = activitiesOf(window);
                     if (const auto activities = remove ? withoutActivity(own, id, onlyThere) : withActivity(own, id, everywhere)) {
                         tasks.requestActivities(window, *activities);
                     }
                 });
    }
    submenu->addSeparator();
    for (const QString &id : std::as_const(running)) {
        if (current == QStringList{id}) {
            continue; // it is there and nowhere else
        }
        const QString name = menuText(text("activityName", id), menu->fontMetrics());
        onChosen(submenu->addAction(QIcon::fromTheme(text("activityIcon", id)), i18nc("@action:inmenu %1 is an activity", "Move to %1", name)),
                 model,
                 windows,
                 [id](const tasks::TasksModel &tasks, const QModelIndex &task) {
                     tasks.requestActivities(task, {id});
                 });
    }
}

void addMoreMenu(QMenu *menu, DockModel *model, const QVariantList &windows)
{
    const QModelIndex task = taskOf(model, windows);
    const auto &roles = tasks::roles();
    QMenu *submenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("view-more-symbolic")), i18nc("@item:inmenu opens submenu", "More"));

    using Request = void (tasks::TasksModel::*)(const QModelIndex &) const;
    const auto add = [&](const char *icon, const QString &text, Request request) {
        QAction *action = submenu->addAction(QIcon::fromTheme(QLatin1String(icon)), text);
        onChosen(action, model, windows, [request](const tasks::TasksModel &tasks, const QModelIndex &task) {
            (tasks.*request)(task);
        });
        return action;
    };
    // A role that the running Plasma does not know is -1.
    const auto addToggle = [&](const char *icon, const QString &text, Request request, int state, int possible) {
        QAction *action = submenu->addAction(QIcon::fromTheme(QLatin1String(icon)), text);
        const bool checked = task.data(state).toBool();
        action->setCheckable(true);
        action->setChecked(checked);
        action->setEnabled(possible < 0 || task.data(possible).toBool());
        // The windows of a group may differ; all get what the entry offers.
        onChosen(action, model, windows, [request, state, checked](const tasks::TasksModel &tasks, const QModelIndex &window) {
            if (window.data(state).toBool() == checked) {
                (tasks.*request)(window);
            }
        });
    };

    using Tasks = tasks::TasksModel;
    add("transform-move", i18nc("@action:inmenu", "&Move"), &Tasks::requestMove)->setEnabled(task.data(roles.IsMovable).toBool());
    add("transform-scale", i18nc("@action:inmenu", "Re&size"), &Tasks::requestResize)->setEnabled(task.data(roles.IsResizable).toBool());
    addToggle("window-maximize", i18nc("@action:inmenu", "Ma&ximize"), &Tasks::requestToggleMaximized, roles.IsMaximized, roles.IsMaximizable);
    addToggle("window-minimize", i18nc("@action:inmenu", "Mi&nimize"), &Tasks::requestToggleMinimized, roles.IsMinimized, roles.IsMinimizable);
    addToggle("window-keep-above", i18nc("@action:inmenu", "Keep &Above Others"), &Tasks::requestToggleKeepAbove, roles.IsKeepAbove, -1);
    addToggle("window-keep-below", i18nc("@action:inmenu", "Keep &Below Others"), &Tasks::requestToggleKeepBelow, roles.IsKeepBelow, -1);
    addToggle("view-fullscreen", i18nc("@action:inmenu", "&Fullscreen"), &Tasks::requestToggleFullScreen, roles.IsFullScreen, roles.IsFullScreenable);
    if (roles.CanSetNoBorder >= 0) {
        addToggle("edit-none-border",
                  i18nc("@action:inmenu", "&No Titlebar and Frame"),
                  &Tasks::requestToggleNoBorder,
                  roles.HasNoBorder,
                  roles.CanSetNoBorder);
    }
    if (roles.IsExcludedFromCapture >= 0) {
        addToggle("view-private", i18nc("@action:inmenu", "&Hide from Screencast"), &Tasks::requestToggleExcludeFromCapture, roles.IsExcludedFromCapture, -1);
    }
}

} // namespace krema
