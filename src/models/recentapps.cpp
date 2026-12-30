// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "recentapps.h"

#include "config/menulayout.h"
#include "desktopactions.h"
#include "taskbackend.h"

#include <KApplicationTrader>
#include <KLocalizedString>
#include <KSycoca>

#include <QGuiApplication>
#include <QIcon>
#include <QMenu>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace krema
{

namespace
{

const QLatin1StringView kScheme("applications:");
const QLatin1StringView kSuffix(".desktop");

} // namespace

QStringList RecentApps::launchersOf(const QModelIndex &task) const
{
    const auto &roles = tasks::roles();
    QStringList launchers;
    if (const KService::Ptr service = launcherService(task.data(roles.LauncherUrlWithoutIcon).toUrl()); service && !service->menuId().isEmpty()) {
        launchers.append(kScheme + service->menuId());
        if (service->noDisplay()) {
            launchers.prepend(visibleLauncher(service));
        }
    }
    // A launcher such as preferred://browser only tells its application here.
    if (const QString id = task.data(roles.AppId).toString(); !id.isEmpty()) {
        launchers.append(kScheme + id + kSuffix);
    }
    return launchers;
}

QString RecentApps::visibleLauncher(const KService::Ptr &hidden) const
{
    const auto known = m_visible.constFind(hidden->menuId());
    if (known != m_visible.cend()) {
        return *known;
    }
    const auto program = [](const KService &service) {
        return service.exec().section(u' ', 0, 0);
    };
    const auto services = KApplicationTrader::query([&](const KService::Ptr &service) {
        return !service->noDisplay() && service->icon() == hidden->icon()
            && (program(*service) == program(*hidden) || hidden->desktopEntryName().startsWith(service->desktopEntryName()));
    });
    return *m_visible.insert(hidden->menuId(), services.isEmpty() ? QString() : kScheme + services.constFirst()->menuId());
}

RecentApps::RecentApps(QAbstractItemModel *tasks, const DockItemSource *background, QObject *parent)
    : DockItemSource(parent)
    , m_tasks(tasks)
    , m_background(background)
{
    watch(tasks);
    if (background) {
        connect(background, &QAbstractItemModel::rowsInserted, this, &RecentApps::update);
        connect(background, &QAbstractItemModel::rowsRemoved, this, &RecentApps::update);
    }
    // Applications were installed, removed or renamed. Queued: the task model
    // reads its services again first.
    connect(
        KSycoca::self(),
        &KSycoca::databaseChanged,
        this,
        [this] {
            m_visible.clear();
            update();
        },
        Qt::QueuedConnection);
}

void RecentApps::watch(QAbstractItemModel *tasks)
{
    const auto notify = [this, tasks] {
        onTasksChanged(tasks);
    };
    connect(tasks, &QAbstractItemModel::rowsInserted, this, notify);
    connect(tasks, &QAbstractItemModel::rowsRemoved, this, notify);
    connect(tasks, &QAbstractItemModel::modelReset, this, notify);
    connect(tasks, &QAbstractItemModel::dataChanged, this, [notify](const QModelIndex &, const QModelIndex &, const QList<int> &changed) {
        const auto &roles = tasks::roles();
        // Not for titles and the like, which change all the time.
        if (changed.isEmpty() || std::ranges::any_of(changed, [&roles](int role) {
                return role == roles.LauncherUrlWithoutIcon || role == roles.AppId || role == roles.IsWindow || role == roles.WinIdList;
            })) {
            notify();
        }
    });
}

void RecentApps::onTasksChanged(const QAbstractItemModel *tasks)
{
    if (!m_allTasks || tasks == m_allTasks) {
        update();
        return;
    }
    // m_allTasks hears of the same windows after m_tasks and must not be read
    // before that. It then calls for an update itself; this one is for changes
    // of m_tasks alone, such as another desktop.
    if (!m_updateQueued) {
        m_updateQueued = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_updateQueued = false;
                update();
            },
            Qt::QueuedConnection);
    }
}

void RecentApps::setAllTasks(QAbstractItemModel *tasks)
{
    m_allTasks = tasks;
    if (tasks) {
        watch(tasks);
    }
    update();
}

void RecentApps::setEnabled(bool enabled)
{
    if (m_enabled != enabled) {
        m_enabled = enabled;
        m_running.clear();
        m_starting.clear();
        const bool forgets = !enabled && !m_apps.isEmpty();
        if (forgets) {
            m_apps.clear();
        }
        update();
        if (forgets) {
            Q_EMIT appsChanged();
        }
    }
}

void RecentApps::setLimit(int limit)
{
    m_limit = limit;
    update();
}

void RecentApps::setExcluded(const QStringList &launchers)
{
    m_excluded = launchers;
    update();
}

QStringList RecentApps::apps() const
{
    return m_apps;
}

void RecentApps::setApps(const QStringList &launchers)
{
    m_apps = launchers;
    update();
}

void RecentApps::holdRows(bool hold)
{
    m_holds += hold ? 1 : -1;
    if (m_holds == 0 && std::exchange(m_updateHeld, false)) {
        update();
    }
}

void RecentApps::update()
{
    if (m_holds > 0) {
        m_updateHeld = true;
        return;
    }
    if (!m_enabled) {
        refreshRows({}, {});
        return;
    }
    const auto &roles = tasks::roles();
    QHash<QString, QStringList> running;
    QSet<QString> windows;
    QSet<QString> shown; // with a task in the dock
    QSet<QString> starting;
    QSet<QString> open; // with a window or a pinned launcher
    for (const QAbstractItemModel *tasks : {m_tasks, m_allTasks}) {
        for (int row = 0; tasks && row < tasks->rowCount(); ++row) {
            const QModelIndex task = tasks->index(row, 0);
            const QStringList launchers = launchersOf(task);
            const QSet<QString> names(launchers.cbegin(), launchers.cend());
            if (tasks == m_tasks) {
                shown += names;
            }
            (task.data(roles.IsStartup).toBool() ? starting : open) += names;
            if (task.data(roles.IsWindow).toBool()) {
                const auto name = std::ranges::find_if(launchers, [this](const QString &launcher) {
                    return !resolve(launcher).launcher.isEmpty();
                });
                QStringList &ids = running[name == launchers.cend() ? QString() : *name];
                for (const QVariant &id : task.data(roles.WinIdList).toList()) {
                    ids.append(id.toString());
                    windows.insert(ids.constLast());
                }
            }
        }
    }

    const QStringList before = m_apps;
    m_apps.removeIf([this, &open](const QString &launcher) {
        return open.contains(launcher) || m_excluded.contains(launcher);
    });
    const tasks::TasksModel launchers(m_tasks);
    for (const auto &[launcher, ids] : std::as_const(m_running).asKeyValueRange()) {
        // A window that is still there belongs to another application now.
        const bool closed = !open.contains(launcher) && std::ranges::none_of(ids, [&windows](const QString &id) {
            return windows.contains(id);
        });
        // Its pinned launcher may come back only after this.
        if (closed && launchers.launcherPosition(QUrl(launcher)) == -1 && !resolve(launcher).launcher.isEmpty()) {
            m_apps.removeAll(launcher);
            m_apps.append(launcher);
            m_apps.remove(0, std::max<qsizetype>(0, m_apps.size() - m_limit));
        }
    }
    m_running = running;

    // The window came before its startup notification left the place of the
    // item. The item goes back there and gives the place to the window.
    const QSet<QString> started = m_starting - starting;
    m_starting &= starting;
    for (const QString &launcher : started) {
        const App app = resolve(launcher);
        if (shown.contains(launcher) && !app.launcher.isEmpty() && !std::ranges::contains(m_rows, launcher, &App::launcher)) {
            addRow(app);
        }
    }

    QSet<QString> elsewhere = open - shown;
    for (int row = 0; m_background && row < m_background->rowCount(); ++row) {
        elsewhere.insert(m_background->launcherUrl(row).toString());
    }
    refreshRows(shown, elsewhere);
    if (m_apps != before) {
        Q_EMIT appsChanged();
    }
}

void RecentApps::refreshRows(const QSet<QString> &tasks, const QSet<QString> &elsewhere)
{
    QList<App> wanted;
    for (qsizetype i = m_enabled ? std::max<qsizetype>(0, m_apps.size() - m_limit) : m_apps.size(); i < m_apps.size(); ++i) {
        const QString &launcher = m_apps.at(i);
        if (const App app = resolve(launcher); !app.launcher.isEmpty() && !tasks.contains(launcher) && !elsewhere.contains(launcher)) {
            wanted.append(app);
        }
    }
    for (int row = static_cast<int>(m_rows.size()) - 1; row >= 0; --row) {
        const QString &launcher = m_rows.at(row).launcher;
        const auto app = std::ranges::find(wanted, launcher, &App::launcher);
        if (app == wanted.end()) {
            if (!m_enabled || !tasks.contains(launcher)) {
                removeRow(row);
            }
            continue;
        }
        if (m_rows.at(row) != *app) {
            m_rows[row] = *app;
            Q_EMIT dataChanged(index(row), index(row), {Qt::DisplayRole, Qt::DecorationRole});
        }
        wanted.erase(app);
    }
    for (const App &app : std::as_const(wanted)) {
        addRow(app);
    }
}

void RecentApps::addRow(const App &app)
{
    const int row = static_cast<int>(m_rows.size());
    beginInsertRows({}, row, row);
    m_rows.append(app);
    endInsertRows();
}

RecentApps::App RecentApps::resolve(const QString &launcher) const
{
    const KService::Ptr service = launcherService(QUrl(launcher));
    if (!service || !service->isApplication() || service->noDisplay() || m_excluded.contains(launcher)
        || service->desktopEntryName() == QGuiApplication::desktopFileName()) {
        return {};
    }
    return {.launcher = launcher, .name = service->name(), .icon = service->icon()};
}

int RecentApps::rowForTask(const QModelIndex &task) const
{
    if (m_rows.isEmpty()) {
        return -1;
    }
    const auto row = std::ranges::find_first_of(m_rows, launchersOf(task), {}, &App::launcher);
    return row == m_rows.cend() ? -1 : static_cast<int>(row - m_rows.cbegin());
}

void RecentApps::release(int row, bool isStarting)
{
    if (isStarting) {
        m_starting.insert(key(row));
    }
    removeRow(row);
}

void RecentApps::removeRow(int row)
{
    beginRemoveRows({}, row, row);
    m_rows.removeAt(row);
    endRemoveRows();
}

void RecentApps::forget(const QString &launcher)
{
    if (m_apps.removeAll(launcher) > 0) {
        Q_EMIT appsChanged();
        update();
    }
}

int RecentApps::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant RecentApps::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const int row = index.row();
    const auto &roles = tasks::roles();
    if (role == Qt::DisplayRole || role == roles.AppName) {
        return m_rows.at(row).name;
    }
    if (role == Qt::DecorationRole) {
        return QIcon::fromTheme(m_rows.at(row).icon);
    }
    return {};
}

QString RecentApps::kind() const
{
    return u"recent"_s;
}

DockItemSource::Section RecentApps::section() const
{
    return Section::Running;
}

QString RecentApps::key(int row) const
{
    return m_rows.value(row).launcher;
}

QStringList RecentApps::successorKeys(const QModelIndex &task) const
{
    // Unpinning an app that does not run closes nothing.
    return m_enabled && !task.data(tasks::roles().IsLauncher).toBool() ? launchersOf(task) : QStringList();
}

QString RecentApps::iconName(int row) const
{
    return m_rows.value(row).icon;
}

QUrl RecentApps::launcherUrl(int row) const
{
    return QUrl(key(row));
}

QString RecentApps::appId(int row) const
{
    return key(row).sliced(kScheme.size()).chopped(kSuffix.size());
}

bool RecentApps::open(int row)
{
    launchApplication(launcherUrl(row));
    return true;
}

void RecentApps::addAction(QMenu *menu, int row, const QString &entry)
{
    menu->addAction(QIcon::fromTheme(MenuLayout::entryIcon(entry)), MenuLayout::entryText(entry), this, [this, launcher = key(row), entry] {
        if (entry == u"remove-recent"_s) {
            forget(launcher);
        } else {
            Q_EMIT excludeRequested(launcher);
        }
    });
}

bool RecentApps::isMovable() const
{
    return true;
}

bool RecentApps::isRemovable() const
{
    return true;
}

void RecentApps::remove(int row)
{
    forget(key(row));
}

} // namespace krema
