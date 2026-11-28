// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QUrl>

namespace krema
{

/**
 * Dock Section 2 (recent and running unpinned apps), mirroring the macOS Dock.
 *
 * Section 2 maintains a single chronological list (@c m_sectionOrder, ordered
 * left -> right) with recent-keep count @c maximum:
 * - Opening an unpinned app already in Section 2 keeps its exact slot and
 *   marks it running.
 * - Opening a brand-new unpinned app appends it on the right; if Section 2
 *   already has at least @c maximum entries, the leftmost closed app is pushed
 *   out (running apps are never pushed out).
 * - Closing an app when total Section 2 entries exceed @c maximum removes only
 *   that app; when total entries are at or below @c maximum, it stays in place
 *   as closed.
 */
class RecentAppsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(int maximum READ maximum WRITE setMaximum NOTIFY maximumChanged)
    Q_PROPERTY(QStringList closedApps READ closedApps WRITE setClosedApps NOTIFY closedAppsChanged)
    Q_PROPERTY(QStringList excludedApps READ excludedApps WRITE setExcludedApps NOTIFY excludedAppsChanged)

public:
    /// @p tasks is the dock's task model (DockModel::tasksModel()).
    explicit RecentAppsModel(QAbstractItemModel *tasks, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool enabled() const;
    void setEnabled(bool enabled);
    [[nodiscard]] int maximum() const;
    void setMaximum(int maximum);

    /// Launcher URLs of recent apps, older -> newer, capped at @c maximum.
    [[nodiscard]] QStringList closedApps() const;
    void setClosedApps(const QStringList &urls);

    /// Application IDs or wildcard patterns excluded from the recent apps section.
    [[nodiscard]] QStringList excludedApps() const;
    void setExcludedApps(const QStringList &patterns);

    Q_INVOKABLE bool isExcluded(const QUrl &url) const;
    Q_INVOKABLE bool isExcludedAppId(const QString &appId) const;
    static QUrl canonicalUrl(const QUrl &url);
    [[nodiscard]] QStringList sectionOrder() const;
    Q_INVOKABLE static QStringList defaultExcludedApps();
    Q_INVOKABLE static QString appDisplayName(const QString &pattern);
    Q_INVOKABLE static QString appIconName(const QString &pattern);

    /// Launch the app of @p row.
    Q_INVOKABLE void activate(int row);
    /// Launcher URL of @p row.
    Q_INVOKABLE QUrl launcherUrl(int row) const;

    /// Context menu entries for @p row (see DockContextMenu::showEntries).
    Q_INVOKABLE QVariantList menuEntries(int row) const;
    /// Run the context menu entry @p id for @p row.
    Q_INVOKABLE void triggerMenuEntry(int row, const QString &id);

    /// Forget @p url (e.g. after it was pinned).
    Q_INVOKABLE void forget(const QUrl &url);

    /// Ask KWin for the next clicked window's desktop/class ID (async).
    Q_INVOKABLE void detectWindowAppId();

    /// Synchronize recent-apps state synchronously with the current task model.
    Q_INVOKABLE void syncFromTasks();

    /// Consume keys (and icon names) of closed apps pushed out by newly launched apps.
    [[nodiscard]] QHash<QString, QString> takePushedOutIcons();

    /// Record that the app of @p url was closed (appended as newest, capped at @c maximum).
    void recordClosed(const QUrl &url);

Q_SIGNALS:
    void enabledChanged();
    void maximumChanged();
    void closedAppsChanged();
    void excludedAppsChanged();
    void windowAppIdDetected(const QString &appId, const QString &caption);
    void windowDetectFailed(const QString &reason);
    /// The user chose "Keep in Dock" for @p url.
    void pinRequested(const QUrl &url);
    /// A closed app was pushed out of Section 2 by a newly launched app.
    void appPushedOut(const QUrl &url, const QString &iconName);

private:
    struct Entry {
        QUrl url;
        QString name;
        QString iconName;
    };

    void rebuild();
    [[nodiscard]] bool isRunning(const QUrl &url) const;
    [[nodiscard]] bool isPinned(const QUrl &url) const;
    [[nodiscard]] bool matchesExcludedPattern(const QString &rawId) const;
    [[nodiscard]] static Entry entryFor(const QUrl &url);

    QPointer<QAbstractItemModel> m_tasks;
    QStringList m_sectionOrder;
    QStringList m_closed;
    QStringList m_excluded;
    QList<Entry> m_rows;
    QSet<QString> m_runningKeys;
    QHash<QString, QString> m_pendingPushedOutIcons;
    bool m_enabled = false;
    int m_maximum = 3;
};

} // namespace krema
