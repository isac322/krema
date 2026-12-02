// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockactions.h"

#include "dockmodel.h"

#include <KApplicationTrader>
#include <KService>

#include <QDateTime>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QTimer>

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
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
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
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (idx.isValid()) {
        tasksModel.requestNewInstance(idx);
        Q_EMIT taskLaunching(index);
    }
}

void DockActions::closeTask(int index)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (idx.isValid()) {
        tasksModel.requestClose(idx);
    }
}

void DockActions::togglePinned(int index)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (!idx.isValid()) {
        return;
    }

    const QUrl launcherUrl = idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    if (launcherUrl.isValid()) {
        if (tasksModel.launcherPosition(launcherUrl) != -1) {
            tasksModel.requestRemoveLauncher(launcherUrl);
            Q_EMIT pinnedLaunchersChanged();
        } else {
            addLauncher(launcherUrl);
        }
    }
}

namespace
{

// Child of the group at @p index to enter when none of its windows is active,
// following Plasma's task manager group-top behavior: the most recently
// activated window, else the topmost in the stacking order, else the first child.
int entryChild(const tasks::TasksModel &tasksModel, int index, int childCount)
{
    int best = -1;
    QDateTime bestActivated;
    for (int i = 0; i < childCount; ++i) {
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
    for (int i = 0; i < childCount; ++i) {
        bool ok = false;
        const int stacking = tasksModel.makeModelIndex(index, i).data(tasks::roles().StackingOrder).toInt(&ok);
        if (ok && stacking > bestStacking) {
            bestStacking = stacking;
            best = i;
        }
    }
    return best >= 0 ? best : 0;
}

} // namespace

void DockActions::activateOrMinimize(int index)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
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
        const QModelIndex child = tasksModel.makeModelIndex(index, i);
        if (child.isValid() && child.data(tasks::roles().IsWindow).toBool() && !child.data(tasks::roles().IsGroupParent).toBool()
            && child.data(tasks::roles().IsActive).toBool()) {
            activeChild = i;
            break;
        }
    }

    if (activeChild < 0) {
        const int target = entryChild(tasksModel, index, childCount);
        if (target < 0 || target >= childCount) {
            return;
        }
        const QModelIndex targetIdx = tasksModel.makeModelIndex(index, target);
        if (targetIdx.isValid() && targetIdx.data(tasks::roles().IsWindow).toBool() && !targetIdx.data(tasks::roles().IsGroupParent).toBool()) {
            tasksModel.requestActivate(targetIdx);
        }
        return;
    }

    const QModelIndex activeIdx = tasksModel.makeModelIndex(index, activeChild);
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
    const QModelIndex idx = tasksModel.index(index, 0);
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
        const QModelIndex child = tasksModel.makeModelIndex(index, i);
        if (child.data(tasks::roles().IsActive).toBool()) {
            activeChild = i;
            break;
        }
    }

    // Cycle to next/previous child. Entering a group whose windows are all
    // inactive lands on the window the user left, in either wheel direction;
    // only moves within the group follow the direction.
    int target;
    if (activeChild < 0) {
        target = entryChild(tasksModel, index, childCount);
    } else {
        target = forward ? (activeChild + 1) % childCount : (activeChild - 1 + childCount) % childCount;
    }

    const QModelIndex targetIdx = tasksModel.makeModelIndex(index, target);
    if (targetIdx.isValid()) {
        tasksModel.requestActivate(targetIdx);
    }
}

bool DockActions::moveTask(int fromIndex, int toIndex)
{
    const auto tasksModel = m_model->tasks();
    if (fromIndex == toIndex) {
        return false;
    }
    if (fromIndex < 0 || fromIndex >= tasksModel.rowCount()) {
        return false;
    }
    if (toIndex < 0 || toIndex >= tasksModel.rowCount()) {
        return false;
    }

    if (m_model->separateLaunchers()) {
        // Clamp a cross-zone drop to the nearest task in the source zone.
        // Query membership rather than a cached boundary so a pending
        // pin/unpin reconciliation cannot accidentally cross the boundary.
        const bool pinned = m_model->isPinned(fromIndex);
        const int step = toIndex > fromIndex ? -1 : 1;
        while (toIndex != fromIndex && m_model->isPinned(toIndex) != pinned) {
            toIndex += step;
        }
        if (fromIndex == toIndex) {
            return false;
        }
    }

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

// Resolve a launcher URL (.desktop path or applications: URL) to the canonical
// applications:<menuId> URL known to Plasma's service database.
QUrl resolveLauncherUrl(const QUrl &url)
{
    if (!url.isValid()) {
        return {};
    }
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
        return {};
    }
    return QUrl(QStringLiteral("applications:") + menuId);
}

} // namespace

bool DockActions::pinTaskAt(int index, int position)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (!idx.isValid() || m_model->isPinned(index)) {
        return false;
    }
    return pinUrlAt(idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl(), position);
}

bool DockActions::pinUrlAt(const QUrl &url, int position)
{
    const QUrl resolvedUrl = resolveLauncherUrl(url);
    if (!resolvedUrl.isValid()) {
        return false;
    }
    const auto existing = m_model->tasks();
    if (existing.launcherPosition(resolvedUrl) != -1 || (url != resolvedUrl && existing.launcherPosition(url) != -1)) {
        return false;
    }
    if (!addLauncher(url)) {
        return false;
    }
    // The pinned task joins the pinned apps once the model has re-sorted:
    // then move it where it was dropped. Compare both raw and canonicalized
    // URLs so file:// and applications: forms match reliably. Try immediately
    // first so the dock does not linger in the unpinned zone for an extra frame.
    auto tryMovePinned = [this, url, resolvedUrl, position]() -> bool {
        const auto model = m_model->tasks();
        for (int row = 0; row < model.rowCount(); ++row) {
            if (!m_model->isPinned(row)) {
                continue;
            }
            const QUrl rowUrl = model.index(row, 0).data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
            if (rowUrl == url || rowUrl == resolvedUrl || resolveLauncherUrl(rowUrl) == resolvedUrl) {
                if (row != position) {
                    moveTask(row, position);
                }
                return true;
            }
        }
        return false;
    };
    if (!tryMovePinned()) {
        QTimer::singleShot(0, this, tryMovePinned);
    }
    return true;
}

bool DockActions::addLauncher(const QUrl &url)
{
    if (!url.isValid()) {
        return false;
    }
    const QUrl resolvedUrl = resolveLauncherUrl(url);
    if (!resolvedUrl.isValid()) {
        qCWarning(lcModel) << "Refusing to pin launcher unknown to the service database:" << url;
        return false;
    }

    const bool ok = m_model->tasks().requestAddLauncher(resolvedUrl);
    if (ok) {
        Q_EMIT pinnedLaunchersChanged();
    }
    return ok;
}

bool DockActions::removeLauncher(int index)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (!idx.isValid()) {
        return false;
    }

    const QUrl url = idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    if (!url.isValid()) {
        return false;
    }

    const bool ok = tasksModel.requestRemoveLauncher(url);
    if (ok) {
        Q_EMIT pinnedLaunchersChanged();
    }
    return ok;
}

void DockActions::openUrlsWithTask(int index, const QList<QUrl> &urls)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (!idx.isValid() || urls.isEmpty()) {
        return;
    }
    tasksModel.requestOpenUrls(idx, urls);
}

} // namespace krema
