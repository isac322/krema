// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockactions.h"

#include "desktopactions.h"
#include "dockitemsource.h"
#include "dockmodel.h"

#include <KApplicationTrader>
#include <KService>

#include <QDateTime>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QPersistentModelIndex>

Q_DECLARE_LOGGING_CATEGORY(lcModel)

namespace krema
{

DockActions::DockActions(DockModel *model, QObject *parent)
    : QObject(parent)
    , m_model(model)
{
}

void DockActions::activate(int index)
{
    if (index >= 0 && index == m_model->trashIndex()) {
        m_model->trash()->openTrash();
        return;
    }

    if (const auto extra = m_model->extraAt(index)) {
        if (extra.source->opensPopup(extra.row)) {
            Q_EMIT popupRequested(index);
        } else if (extra.source->open(extra.row)) {
            Q_EMIT taskLaunching(index);
        }
        return;
    }
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = m_model->taskModelIndex(index);
    if (!idx.isValid()) {
        return;
    }

    // TaskGroupingProxyModel::requestActivate() ignores group parents, so a
    // click on a grouped app would do nothing. Cycle like the wheel does,
    // which matches Plasma's default grouped-click action ("cycle through
    // grouped tasks"): while a window of the group is active, each click
    // activates the next one in model order, wrapping around. When none is
    // active, the most recently used window of the group is activated.
    if (idx.data(tasks::roles().IsGroupParent).toBool()) {
        cycleWindows(index, true);
        return;
    }

    const bool isLauncher = idx.data(tasks::roles().IsLauncher).toBool();
    const bool isWindow = idx.data(tasks::roles().IsWindow).toBool();

    if (isWindow) {
        tasksModel.requestActivate(idx);
    } else if (isLauncher) {
        tasksModel.requestNewInstance(idx);
        Q_EMIT taskLaunching(index);
    }
}

void DockActions::newInstance(int index)
{
    if (const auto extra = m_model->extraAt(index)) {
        if (const QUrl launcher = extra.source->launcherUrl(extra.row); launcher.isValid()) {
            launchApplication(launcher);
            Q_EMIT taskLaunching(index);
        }
        return;
    }
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = m_model->taskModelIndex(index);
    if (idx.isValid()) {
        tasksModel.requestNewInstance(idx);
        Q_EMIT taskLaunching(index);
    }
}

namespace
{

// Children of the group at @p index that a click or the wheel goes through:
// all, or only the open ones where minimized windows have items of their own.
// That also goes for those a full dock has no item for: what a click does must
// not depend on that.
QList<int> openChildren(const DockModel &model, int index, int childCount)
{
    const auto tasksModel = model.tasks();
    QList<int> all;
    QList<int> open;
    for (int i = 0; i < childCount; ++i) {
        all.append(i);
        if (!model.minimizedWindows()->isEnabled() || !tasksModel.makeModelIndex(index, i).data(tasks::roles().IsMinimized).toBool()) {
            open.append(i);
        }
    }
    return open.isEmpty() ? all : open;
}

// Of @p children of the group at @p index, the one to enter when none of its windows is
// active, following Plasma's task manager group-top behavior: the most recently
// activated window, else the topmost in the stacking order, else the first child.
int entryChild(const tasks::TasksModel &tasksModel, int index, const QList<int> &children)
{
    int best = -1;
    QDateTime bestActivated;
    for (const int i : children) {
        const QDateTime activated = tasksModel.makeModelIndex(index, i).data(tasks::roles().LastActivated).toDateTime();
        if (activated.isValid() && (!bestActivated.isValid() || activated > bestActivated)) {
            bestActivated = activated;
            best = i;
        }
    }
    if (best >= 0) {
        return best;
    }

    int bestStacking = -1;
    for (const int i : children) {
        bool ok = false;
        const int stacking = tasksModel.makeModelIndex(index, i).data(tasks::roles().StackingOrder).toInt(&ok);
        if (ok && stacking > bestStacking) {
            bestStacking = stacking;
            best = i;
        }
    }
    return best >= 0 ? best : children.constFirst();
}

} // namespace

void DockActions::activateOrMinimize(int index)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = m_model->taskModelIndex(index);
    if (!idx.isValid()) {
        return;
    }

    const bool isWindow = idx.data(tasks::roles().IsWindow).toBool();
    if (!isWindow) {
        activate(index);
        return;
    }

    if (!idx.data(tasks::roles().IsGroupParent).toBool()) {
        const bool isActive = idx.data(tasks::roles().IsActive).toBool();
        const bool isMinimized = idx.data(tasks::roles().IsMinimized).toBool();
        const bool isMinimizable = idx.data(tasks::roles().IsMinimizable).toBool();
        if (isActive && !isMinimized && isMinimizable) {
            tasksModel.requestToggleMinimized(idx);
        } else {
            activate(index);
        }
        return;
    }

    const int childCount = tasksModel.rowCount(idx);
    if (childCount <= 0) {
        return;
    }

    int activeChild = -1;
    for (int i = 0; i < childCount; ++i) {
        const QModelIndex child = tasksModel.makeModelIndex(idx.row(), i);
        if (child.isValid() && child.data(tasks::roles().IsWindow).toBool() && !child.data(tasks::roles().IsGroupParent).toBool()
            && child.data(tasks::roles().IsActive).toBool()) {
            activeChild = i;
            break;
        }
    }

    if (activeChild < 0) {
        const int target = entryChild(tasksModel, idx.row(), openChildren(*m_model, idx.row(), childCount));
        if (target < 0 || target >= childCount) {
            return;
        }
        const QModelIndex targetIdx = tasksModel.makeModelIndex(idx.row(), target);
        if (targetIdx.isValid() && targetIdx.data(tasks::roles().IsWindow).toBool() && !targetIdx.data(tasks::roles().IsGroupParent).toBool()) {
            tasksModel.requestActivate(targetIdx);
        }
        return;
    }

    const QModelIndex activeIdx = tasksModel.makeModelIndex(idx.row(), activeChild);
    if (!activeIdx.isValid() || !activeIdx.data(tasks::roles().IsWindow).toBool() || activeIdx.data(tasks::roles().IsGroupParent).toBool()) {
        return;
    }

    const bool isMinimized = activeIdx.data(tasks::roles().IsMinimized).toBool();
    const bool isMinimizable = activeIdx.data(tasks::roles().IsMinimizable).toBool();
    if (!isMinimized && isMinimizable) {
        tasksModel.requestToggleMinimized(activeIdx);
    } else {
        tasksModel.requestActivate(activeIdx);
    }
}

void DockActions::cycleWindows(int index, bool forward)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = m_model->taskModelIndex(index);
    if (!idx.isValid()) {
        return;
    }

    const bool isWindow = idx.data(tasks::roles().IsWindow).toBool();
    if (!isWindow) {
        return;
    }

    const int childCount = tasksModel.rowCount(idx);
    if (childCount <= 1) {
        // Single window or non-grouped: just activate/focus it
        tasksModel.requestActivate(idx);
        return;
    }

    // Find the currently active child window
    int activeChild = -1;
    for (int i = 0; i < childCount; ++i) {
        const QModelIndex child = tasksModel.makeModelIndex(idx.row(), i);
        if (child.data(tasks::roles().IsActive).toBool()) {
            activeChild = i;
            break;
        }
    }

    // Cycle to next/previous child. Entering a group whose windows are all
    // inactive lands on the window the user left, in either wheel direction;
    // only moves within the group follow the direction.
    const QList<int> children = openChildren(*m_model, idx.row(), childCount);
    int target;
    if (activeChild < 0) {
        target = entryChild(tasksModel, idx.row(), children);
    } else {
        const auto count = children.size();
        const auto active = children.indexOf(activeChild);
        target = children.at((active + (forward ? 1 : count - 1)) % count);
    }

    const QModelIndex targetIdx = tasksModel.makeModelIndex(idx.row(), target);
    if (targetIdx.isValid()) {
        tasksModel.requestActivate(targetIdx);
    }
}

bool DockActions::moveTask(int fromIndex, int toIndex)
{
    const bool ok = m_model->moveTask(fromIndex, toIndex);
    if (ok) {
        Q_EMIT pinnedLaunchersChanged();
    }
    return ok;
}

namespace
{

// Menu id of the installed application behind a local .desktop file, or an
// empty string when none matches. Menus hand out the symlink target (e.g.
// /usr/lib/libreoffice/share/xdg/writer.desktop) instead of the entry in the
// application directories (libreoffice-writer.desktop), so compare resolved paths.
QString menuIdForDesktopFile(const QUrl &url)
{
    if (!url.isLocalFile()) {
        return {};
    }
    const QString target = QFileInfo(url.toLocalFile()).canonicalFilePath();
    if (target.isEmpty()) {
        return {};
    }
    const auto services = KApplicationTrader::query([&target](const KService::Ptr &service) {
        return QFileInfo(service->entryPath()).canonicalFilePath() == target;
    });
    for (const KService::Ptr &service : services) {
        const QString menuId = service->menuId();
        if (!menuId.isEmpty()) {
            return menuId;
        }
    }
    return {};
}

}

bool DockActions::addLauncher(const QUrl &url)
{
    if (!url.isValid()) {
        return false;
    }

    // Resolve the URL to a canonical applications: menu ID. Local .desktop
    // files are accepted only when they are an installed service entry, so a
    // copy outside the application directories (or a menu symlink such as
    // LibreOffice's writer.desktop) maps to its real menu ID.
    QString menuId;
    if (url.isLocalFile()) {
        menuId = menuIdForDesktopFile(url);
    } else if (url.scheme() == QLatin1String("applications")) {
        const QString id = url.path();
        KService::Ptr service = KService::serviceByStorageId(id);
        if (!service) {
            service = KService::serviceByDesktopName(id);
        }
        if (service) {
            menuId = service->menuId();
        }
    }

    // requestAddLauncher() dereferences the service without a null check, so
    // only pass menu IDs the service database resolves to themselves.
    const KService::Ptr service = menuId.isEmpty() ? KService::Ptr() : KService::serviceByMenuId(menuId);
    if (!service || service->menuId() != menuId) {
        qCWarning(lcModel) << "Refusing to pin launcher unknown to the service database:" << url;
        return false;
    }
    const QUrl resolvedUrl = QUrl(QStringLiteral("applications:") + menuId);

    const bool ok = m_model->addLauncher(resolvedUrl);
    if (ok) {
        Q_EMIT pinnedLaunchersChanged();
    }
    return ok;
}

bool DockActions::removeLauncher(const QUrl &url)
{
    const bool ok = url.isValid() && m_model->tasks().requestRemoveLauncher(url);
    if (ok) {
        Q_EMIT pinnedLaunchersChanged();
    }
    return ok;
}

void DockActions::removeItem(int index)
{
    if (const auto extra = m_model->extraAt(index)) {
        extra.source->remove(extra.row);
    }
}

void DockActions::openUrlsWithTask(int index, const QList<QUrl> &urls)
{
    // Called from a drop handler. Starting an application can run a nested
    // event loop, where the end of the drag would free what Qt Quick still uses
    // to deliver the drop. Start after the delivery.
    const QPersistentModelIndex task = m_model->taskModelIndex(index);
    if (!task.isValid() || urls.isEmpty()) {
        return;
    }
    QMetaObject::invokeMethod(
        this,
        [this, task, urls] {
            if (task.isValid()) {
                m_model->tasks().requestOpenUrls(task, urls);
            }
        },
        Qt::QueuedConnection);
}

} // namespace krema
