// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "recentappsmodel.h"

#include <algorithm>

#include "sectionitemsmodel.h"
#include "taskbackend.h"

#include <KIO/ApplicationLauncherJob>
#include <KLocalizedString>
#include <KService>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSet>

namespace krema
{

namespace
{
KService::Ptr serviceFor(const QUrl &url)
{
    if (url.scheme() == QLatin1String("applications")) {
        return KService::serviceByMenuId(url.path());
    }
    if (url.isLocalFile() && url.path().endsWith(QLatin1String(".desktop"))) {
        if (KService::Ptr byPath = KService::serviceByDesktopPath(url.toLocalFile())) {
            return byPath;
        }
        if (KService::Ptr byMenuId = KService::serviceByMenuId(QFileInfo(url.toLocalFile()).fileName())) {
            if (QFileInfo(byMenuId->entryPath()).canonicalFilePath() == QFileInfo(url.toLocalFile()).canonicalFilePath()) {
                return byMenuId;
            }
        }
        return KService::Ptr(new KService(url.toLocalFile()));
    }
    return {};
}

QString normalizeAppPattern(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.startsWith(QLatin1String("applications:"))) {
        s = s.mid(13);
    } else if (s.startsWith(QLatin1String("file:"))) {
        s = QFileInfo(QUrl(s).toLocalFile()).fileName();
    } else if (s.contains(QLatin1Char('/'))) {
        s = QFileInfo(s).fileName();
    }
    if (s.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
        s.chop(8);
    }
    return s.trimmed();
}

QVariantMap menuEntry(const QString &id, const QString &text, const QString &icon)
{
    return {{QStringLiteral("id"), id}, {QStringLiteral("text"), text}, {QStringLiteral("icon"), icon}};
}

QVariantMap menuSeparator()
{
    return {{QStringLiteral("separator"), true}};
}
} // namespace

RecentAppsModel::RecentAppsModel(QAbstractItemModel *tasks, QObject *parent)
    : QAbstractListModel(parent)
    , m_tasks(tasks)
{
    if (!m_tasks) {
        return;
    }
    connect(m_tasks, &QAbstractItemModel::rowsRemoved, this, &RecentAppsModel::syncFromTasks);
    connect(m_tasks, &QAbstractItemModel::rowsInserted, this, &RecentAppsModel::syncFromTasks);
    connect(m_tasks, &QAbstractItemModel::modelReset, this, &RecentAppsModel::syncFromTasks);
    // Only changes that can start, end or rename an app matter (not titles,
    // activity or geometry, which change all the time).
    connect(m_tasks, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &, const QModelIndex &, const QList<int> &changed) {
        const auto &r = tasks::roles();
        const QList<int> relevant{r.LauncherUrlWithoutIcon, r.IsWindow, r.IsLauncher, r.IsStartup, r.AppId, r.AppPid};
        if (changed.isEmpty() || std::any_of(changed.cbegin(), changed.cend(), [&relevant](int role) {
                return relevant.contains(role);
            })) {
            syncFromTasks();
        }
    });
    tasks::connectSignal(m_tasks, "launcherListChanged", this, [this]() {
        syncFromTasks();
    });
    syncFromTasks();
}

int RecentAppsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant RecentAppsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Entry &entry = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case SectionItemsModel::SectionTitleRole:
        return entry.name;
    case SectionItemsModel::ItemKindRole:
        return static_cast<int>(SectionItemsModel::RecentApp);
    case SectionItemsModel::SectionIconRole:
        return entry.iconName;
    case SectionItemsModel::SectionUrlRole:
        return entry.url;
    default:
        return {};
    }
}

QHash<int, QByteArray> RecentAppsModel::roleNames() const
{
    return {
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {SectionItemsModel::ItemKindRole, QByteArrayLiteral("ItemKind")},
        {SectionItemsModel::SectionTitleRole, QByteArrayLiteral("SectionTitle")},
        {SectionItemsModel::SectionIconRole, QByteArrayLiteral("SectionIcon")},
        {SectionItemsModel::SectionUrlRole, QByteArrayLiteral("SectionUrl")},
    };
}

bool RecentAppsModel::enabled() const
{
    return m_enabled;
}

void RecentAppsModel::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (m_enabled) {
        while (m_closed.size() > m_maximum) {
            m_closed.removeFirst();
        }
        for (qsizetype i = m_closed.size() - 1; i >= 0; --i) {
            const QString &key = m_closed.at(i);
            const QUrl u(key);
            if (u.isValid() && !isPinned(u) && !isExcluded(u) && !m_sectionOrder.contains(key)) {
                m_sectionOrder.prepend(key);
            }
        }
        syncFromTasks();
    } else {
        rebuild();
    }
    Q_EMIT enabledChanged();
}

int RecentAppsModel::maximum() const
{
    return m_maximum;
}

void RecentAppsModel::setMaximum(int maximum)
{
    maximum = std::max(0, maximum);
    if (m_maximum == maximum) {
        return;
    }
    m_maximum = maximum;
    if (m_enabled) {
        auto closedCount = [this]() {
            int count = 0;
            for (const QString &key : std::as_const(m_sectionOrder)) {
                if (!m_runningKeys.contains(key)) {
                    ++count;
                }
            }
            return count;
        };
        while (closedCount() > m_maximum) {
            int oldestClosed = -1;
            for (int i = 0; i < m_sectionOrder.size(); ++i) {
                if (!m_runningKeys.contains(m_sectionOrder.at(i))) {
                    oldestClosed = i;
                    break;
                }
            }
            if (oldestClosed < 0) {
                break;
            }
            m_sectionOrder.removeAt(oldestClosed);
        }
        syncFromTasks();
    } else {
        bool closedChanged = false;
        while (m_closed.size() > m_maximum) {
            m_closed.removeFirst();
            closedChanged = true;
        }
        rebuild();
        if (closedChanged) {
            Q_EMIT closedAppsChanged();
        }
    }
    Q_EMIT maximumChanged();
}

QStringList RecentAppsModel::closedApps() const
{
    return m_closed;
}

void RecentAppsModel::setClosedApps(const QStringList &urls)
{
    QStringList cleaned;
    for (const QString &raw : urls) {
        const QUrl url(raw);
        const QUrl canon = canonicalUrl(url);
        const QString item = canon.isValid() ? canon.toString() : raw;
        if (!item.isEmpty() && !cleaned.contains(item)) {
            cleaned.append(item);
        }
    }
    if (m_closed == cleaned) {
        return;
    }
    if (m_enabled) {
        while (cleaned.size() > m_maximum) {
            cleaned.removeFirst();
        }
        QStringList nextOrder;
        for (const QString &item : std::as_const(cleaned)) {
            if (!nextOrder.contains(item)) {
                nextOrder.append(item);
            }
        }
        for (const QString &key : std::as_const(m_sectionOrder)) {
            if (m_runningKeys.contains(key) && !nextOrder.contains(key)) {
                nextOrder.append(key);
            }
        }
        while (nextOrder.size() > m_maximum) {
            int oldestClosed = -1;
            for (int i = 0; i < nextOrder.size(); ++i) {
                if (!m_runningKeys.contains(nextOrder.at(i))) {
                    oldestClosed = i;
                    break;
                }
            }
            if (oldestClosed < 0) {
                break;
            }
            nextOrder.removeAt(oldestClosed);
        }
        m_sectionOrder = std::move(nextOrder);
        // Let syncFromTasks() update m_closed and emit closedAppsChanged() if needed.
        syncFromTasks();
        return;
    }
    m_closed = cleaned;
    rebuild();
    Q_EMIT closedAppsChanged();
}

QUrl RecentAppsModel::canonicalUrl(const QUrl &url)
{
    if (!url.isValid()) {
        return {};
    }
    if (const KService::Ptr service = serviceFor(url)) {
        if (!service->menuId().isEmpty()) {
            return QUrl(QStringLiteral("applications:") + service->menuId());
        }
    }
    if (url.scheme() == QLatin1String("applications")) {
        return QUrl(QStringLiteral("applications:") + url.path());
    }
    if (url.isLocalFile()) {
        return QUrl::fromLocalFile(url.toLocalFile());
    }
    return url;
}

QStringList RecentAppsModel::sectionOrder() const
{
    return m_sectionOrder;
}

QHash<QString, QString> RecentAppsModel::takePushedOutIcons()
{
    QHash<QString, QString> out;
    out.swap(m_pendingPushedOutIcons);
    return out;
}

QStringList RecentAppsModel::excludedApps() const
{
    return m_excluded;
}

void RecentAppsModel::setExcludedApps(const QStringList &patterns)
{
    QStringList cleaned;
    for (const QString &pattern : patterns) {
        const QString norm = normalizeAppPattern(pattern);
        if (!norm.isEmpty() && !cleaned.contains(norm)) {
            cleaned.append(norm);
        }
    }
    if (m_excluded == cleaned) {
        return;
    }
    m_excluded = cleaned;
    if (m_enabled && m_tasks) {
        syncFromTasks();
    } else {
        rebuild();
    }
    Q_EMIT excludedAppsChanged();
}

bool RecentAppsModel::matchesExcludedPattern(const QString &rawId) const
{
    if (m_excluded.isEmpty()) {
        return false;
    }
    const QString appId = normalizeAppPattern(rawId);
    if (appId.isEmpty()) {
        return false;
    }
    for (const QString &pattern : std::as_const(m_excluded)) {
        const QString normPattern = normalizeAppPattern(pattern);
        if (normPattern.isEmpty()) {
            continue;
        }
        const QRegularExpression re = QRegularExpression::fromWildcard(normPattern, Qt::CaseInsensitive);
        if (re.match(appId).hasMatch()) {
            return true;
        }
    }
    return false;
}

bool RecentAppsModel::isExcluded(const QUrl &url) const
{
    return url.isValid() && matchesExcludedPattern(url.toString());
}

bool RecentAppsModel::isExcludedAppId(const QString &appId) const
{
    return !appId.trimmed().isEmpty() && matchesExcludedPattern(appId);
}

QStringList RecentAppsModel::defaultExcludedApps()
{
    return {
        QStringLiteral("com.bhyoo.krema"),
        QStringLiteral("org.kde.kdialog"),
        QStringLiteral("org.kde.kiod6"),
        QStringLiteral("org.kde.polkit-kde-authentication-agent-1"),
        QStringLiteral("org.kde.kwalletd6"),
        QStringLiteral("org.freedesktop.impl.portal.desktop.kde"),
        QStringLiteral("org.kde.drkonqi"),
        QStringLiteral("org.kde.kaccess"),
        QStringLiteral("org.kde.plasmashell"),
        QStringLiteral("org.kde.ksmserver-logout-greeter"),
        QStringLiteral("org.kde.xwaylandvideobridge"),
        QStringLiteral("kcm_*"),
    };
}

QString RecentAppsModel::appDisplayName(const QString &pattern)
{
    const QString norm = normalizeAppPattern(pattern);
    if (const KService::Ptr service = KService::serviceByMenuId(norm + QLatin1String(".desktop"))) {
        if (!service->name().isEmpty()) {
            return service->name();
        }
    }
    return norm;
}

QString RecentAppsModel::appIconName(const QString &pattern)
{
    const QString norm = normalizeAppPattern(pattern);
    if (const KService::Ptr service = KService::serviceByMenuId(norm + QLatin1String(".desktop"))) {
        if (!service->icon().isEmpty()) {
            return service->icon();
        }
    }
    if (norm.startsWith(QLatin1String("kcm_"), Qt::CaseInsensitive)) {
        return QStringLiteral("preferences-system");
    }
    return QStringLiteral("application-x-executable");
}

void RecentAppsModel::recordClosed(const QUrl &url)
{
    const QUrl canon = canonicalUrl(url);
    if (!canon.isValid() || isPinned(canon) || isExcluded(canon) || !serviceFor(canon)) {
        return;
    }
    const QString urlStr = canon.toString();
    QStringList updated = m_closed;
    updated.removeAll(urlStr);
    updated.append(urlStr);
    while (updated.size() > m_maximum) {
        updated.removeFirst();
    }
    setClosedApps(updated);
}

void RecentAppsModel::forget(const QUrl &url)
{
    const QString rawStr = url.toString();
    const QString canonStr = canonicalUrl(url).toString();
    m_sectionOrder.removeAll(rawStr);
    if (!canonStr.isEmpty() && canonStr != rawStr) {
        m_sectionOrder.removeAll(canonStr);
    }
    QStringList updated = m_closed;
    const qsizetype removed = updated.removeAll(rawStr) + (!canonStr.isEmpty() && canonStr != rawStr ? updated.removeAll(canonStr) : 0);
    if (removed > 0) {
        setClosedApps(updated);
    } else if (m_enabled) {
        rebuild();
    }
}

void RecentAppsModel::detectWindowAppId()
{
    QDBusInterface kwin(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"), QDBusConnection::sessionBus());
    if (!kwin.isValid()) {
        Q_EMIT windowDetectFailed(i18nc("@info:status", "KWin D-Bus service is unavailable"));
        return;
    }
    auto *watcher = new QDBusPendingCallWatcher(kwin.asyncCall(QStringLiteral("queryWindowInfo")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        call->deleteLater();
        const QDBusPendingReply<QVariantMap> reply = *call;
        if (reply.isError()) {
            Q_EMIT windowDetectFailed(reply.error().message());
            return;
        }
        const QVariantMap info = reply.value();
        QString raw = info.value(QStringLiteral("desktopFile")).toString();
        if (raw.isEmpty()) {
            raw = info.value(QStringLiteral("resourceClass")).toString();
        }
        if (raw.isEmpty()) {
            raw = info.value(QStringLiteral("resourceName")).toString();
        }
        const QString appId = normalizeAppPattern(raw);
        if (appId.isEmpty()) {
            Q_EMIT windowDetectFailed(i18nc("@info:status", "No window application ID detected"));
            return;
        }
        Q_EMIT windowAppIdDetected(appId, info.value(QStringLiteral("caption")).toString());
    });
}

QUrl RecentAppsModel::launcherUrl(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_rows.at(row).url : QUrl();
}

void RecentAppsModel::activate(int row)
{
    const KService::Ptr service = serviceFor(launcherUrl(row));
    if (!service) {
        return;
    }
    auto *job = new KIO::ApplicationLauncherJob(service);
    job->start();
}

QVariantList RecentAppsModel::menuEntries(int row) const
{
    if (row < 0 || row >= m_rows.size()) {
        return {};
    }
    // macOS order for a recent that is not running: Options (Keep in Dock,
    // Remove from Dock), then Open.
    return {
        QVariantMap{{QStringLiteral("header"), m_rows.at(row).name}},
        menuEntry(QStringLiteral("keep"), i18nc("@action:inmenu", "Keep in Dock"), QStringLiteral("window-pin")),
        menuEntry(QStringLiteral("remove"), i18nc("@action:inmenu", "Remove from Dock"), QStringLiteral("list-remove")),
        menuSeparator(),
        menuEntry(QStringLiteral("open"), i18nc("@action:inmenu", "Open"), QStringLiteral("system-run")),
    };
}

void RecentAppsModel::triggerMenuEntry(int row, const QString &id)
{
    const QUrl url = launcherUrl(row);
    if (!url.isValid()) {
        return;
    }
    if (id == QLatin1String("open")) {
        activate(row);
    } else if (id == QLatin1String("remove")) {
        forget(url);
    } else if (id == QLatin1String("keep")) {
        forget(url);
        Q_EMIT pinRequested(url);
    }
}

void RecentAppsModel::syncFromTasks()
{
    QSet<QString> currentRunningSet;
    QStringList currentRunningList;
    if (m_tasks) {
        const auto &roles = tasks::roles();
        const int windowRole = m_tasks->roleNames().key(QByteArrayLiteral("IsWindow"), roles.IsWindow);
        const int launcherRole = m_tasks->roleNames().key(QByteArrayLiteral("IsLauncher"), roles.IsLauncher);
        const int urlRole = m_tasks->roleNames().key(QByteArrayLiteral("LauncherUrlWithoutIcon"), roles.LauncherUrlWithoutIcon);
        const int appIdRole = m_tasks->roleNames().key(QByteArrayLiteral("AppId"), roles.AppId);
        const int appPidRole = m_tasks->roleNames().key(QByteArrayLiteral("AppPid"), roles.AppPid);

        for (int row = 0; row < m_tasks->rowCount(); ++row) {
            const QModelIndex idx = m_tasks->index(row, 0);
            if (launcherRole >= 0 && idx.data(launcherRole).toBool()) {
                continue;
            }
            const bool isWindow = (windowRole < 0) || idx.data(windowRole).toBool();
            if (!isWindow) {
                continue;
            }
            const QUrl rawUrl = urlRole >= 0 ? idx.data(urlRole).toUrl() : QUrl();
            const QUrl canon = canonicalUrl(rawUrl);
            const QString appId = appIdRole >= 0 ? idx.data(appIdRole).toString() : QString();
            const bool isOwnProcess = QCoreApplication::instance()
                && ((appPidRole >= 0 && idx.data(appPidRole).toLongLong() == QCoreApplication::applicationPid())
                    || (rawUrl.isLocalFile() && !QCoreApplication::applicationFilePath().isEmpty()
                        && QFileInfo(rawUrl.toLocalFile()).canonicalFilePath() == QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath()));
            const QString key = canon.isValid() ? canon.toString() : appId;
            if (key.isEmpty() || isPinned(rawUrl) || (canon != rawUrl && isPinned(canon)) || isExcluded(canon) || isExcludedAppId(appId)
                || (isOwnProcess && !QGuiApplication::desktopFileName().isEmpty() && isExcludedAppId(QGuiApplication::desktopFileName()))) {
                continue;
            }
            if (!currentRunningSet.contains(key)) {
                currentRunningSet.insert(key);
                currentRunningList.append(key);
            }
        }
    }

    const int cap = m_enabled ? m_maximum : 0;

    // 1. Prune entries that became pinned or excluded (or empty).
    QStringList prunedOrder;
    for (const QString &key : std::as_const(m_sectionOrder)) {
        if (key.isEmpty()) {
            continue;
        }
        const QUrl u(key);
        if (u.isValid() && (isPinned(u) || isExcluded(u))) {
            continue;
        }
        if (isExcludedAppId(key)) {
            continue;
        }
        if (!prunedOrder.contains(key)) {
            prunedOrder.append(key);
        }
    }
    m_sectionOrder = std::move(prunedOrder);

    // 2. Apps that just closed: remove only when total Section 2 entries exceed cap
    //    (or when the entry lacks a .desktop service); keep in place when at/below cap.
    int idx = 0;
    while (idx < m_sectionOrder.size()) {
        const QString &key = m_sectionOrder.at(idx);
        const bool justClosed = m_runningKeys.contains(key) && !currentRunningSet.contains(key);
        const QUrl u(key);
        const bool canPersistClosed = u.isValid() && serviceFor(u);
        if (justClosed && (m_sectionOrder.size() > cap || !canPersistClosed)) {
            m_sectionOrder.removeAt(idx);
        } else {
            ++idx;
        }
    }

    // 3. Append newly opened running apps to the right; existing ones keep their slot.
    //    When Section 2 already has at least `cap` entries, push out the leftmost
    //    closed app (running apps are skipped and never pushed out).
    for (const QString &key : std::as_const(currentRunningList)) {
        if (!m_sectionOrder.contains(key)) {
            if (m_enabled && m_sectionOrder.size() >= cap) {
                for (int i = 0; i < m_sectionOrder.size(); ++i) {
                    const QString &candidate = m_sectionOrder.at(i);
                    if (!currentRunningSet.contains(candidate)) {
                        const Entry info = entryFor(QUrl(candidate));
                        m_pendingPushedOutIcons.insert(candidate, info.iconName);
                        m_sectionOrder.removeAt(i);
                        Q_EMIT appPushedOut(QUrl(candidate), info.iconName);
                        break;
                    }
                }
            }
            m_sectionOrder.append(key);
        }
    }

    m_runningKeys = std::move(currentRunningSet);

    // 4. Synchronize persisted m_closed with the closed slots in m_sectionOrder (left -> right),
    //    or prune pinned/excluded entries when disabled.
    QStringList nextClosed;
    if (m_enabled) {
        for (const QString &key : std::as_const(m_sectionOrder)) {
            if (!m_runningKeys.contains(key)) {
                const QUrl u(key);
                if (u.isValid() && serviceFor(u)) {
                    nextClosed.append(key);
                }
            }
        }
    } else {
        for (const QString &text : std::as_const(m_closed)) {
            const QUrl u(text);
            if (u.isValid() && !isPinned(u) && !isExcluded(u)) {
                nextClosed.append(text);
            }
        }
    }
    if (nextClosed != m_closed) {
        m_closed = std::move(nextClosed);
        Q_EMIT closedAppsChanged();
    }

    rebuild();
}

bool RecentAppsModel::isPinned(const QUrl &url) const
{
    if (!m_tasks || !url.isValid()) {
        return false;
    }
    const auto tasksModel = tasks::TasksModel(m_tasks);
    if (tasksModel.launcherPosition(url) != -1) {
        return true;
    }
    const QUrl canon = canonicalUrl(url);
    return canon.isValid() && canon != url && tasksModel.launcherPosition(canon) != -1;
}

bool RecentAppsModel::isRunning(const QUrl &url) const
{
    if (!m_tasks || !url.isValid()) {
        return false;
    }
    const QUrl target = canonicalUrl(url);
    const auto &roles = tasks::roles();
    const int windowRole = m_tasks->roleNames().key(QByteArrayLiteral("IsWindow"), roles.IsWindow);
    const int urlRole = m_tasks->roleNames().key(QByteArrayLiteral("LauncherUrlWithoutIcon"), roles.LauncherUrlWithoutIcon);
    for (int row = 0; row < m_tasks->rowCount(); ++row) {
        const QModelIndex idx = m_tasks->index(row, 0);
        const bool isWindow = (windowRole < 0) || idx.data(windowRole).toBool();
        if (isWindow && canonicalUrl(idx.data(urlRole).toUrl()) == target) {
            return true;
        }
    }
    return false;
}

RecentAppsModel::Entry RecentAppsModel::entryFor(const QUrl &url)
{
    const KService::Ptr service = serviceFor(url);
    if (!service) {
        return {};
    }
    return {.url = url, .name = service->name(), .iconName = service->icon()};
}

void RecentAppsModel::rebuild()
{
    QList<Entry> rows;
    if (m_enabled) {
        for (const QString &text : std::as_const(m_closed)) {
            if (rows.size() >= m_maximum) {
                break;
            }
            const QUrl url(text);
            if (isExcluded(url) || isRunning(url) || isPinned(url)) {
                continue;
            }
            Entry entry = entryFor(url);
            if (entry.url.isValid()) {
                rows.append(entry);
            }
        }
    }

    const bool same = rows.size() == m_rows.size() && std::equal(rows.cbegin(), rows.cend(), m_rows.cbegin(), [](const Entry &a, const Entry &b) {
                          return a.url == b.url && a.name == b.name && a.iconName == b.iconName;
                      });
    if (same) {
        return;
    }
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
}

} // namespace krema
