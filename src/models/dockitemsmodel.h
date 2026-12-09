// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QStringList>

#include <array>
#include <limits>
#include <utility>

namespace krema
{

/**
 * Flat list of every dock row: pinned apps first, then unpinned running and
 * recently closed apps, then the trailing section's rows (folders, minimized
 * windows, Trash).
 *
 * When unified middle-section mode is off (neither SeparateLaunchers nor
 * ShowRecentApps), row i < taskCount maps directly to task row i. When unified
 * middle-section mode is on, unpinned running tasks and recently closed apps
 * share a stable middle order, so callers map rows through isTaskRow(),
 * taskRow(), dockRowForTask(), isRecentRow(), recentRow(), isSectionRow(), and
 * sectionRow(). Child rows (window groups) are not exposed; delegates reach
 * them through DockModel::taskModelIndex().
 *
 * Task rows report ItemKind 0; recents and section rows report their own kind.
 */
class DockItemsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int taskCount READ taskCount NOTIFY countsChanged)
    Q_PROPERTY(int recentCount READ recentCount NOTIFY countsChanged)
    Q_PROPERTY(int sectionCount READ sectionCount NOTIFY countsChanged)
    /// Pinned rows at the start (unified middle-section mode), else -1.
    Q_PROPERTY(int pinnedCount READ pinnedCount NOTIFY countsChanged)

public:
    /// @p recents may be null (no recents rows).
    DockItemsModel(QAbstractItemModel *tasks, QAbstractItemModel *recents, QAbstractItemModel *sections, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int taskCount() const;
    [[nodiscard]] int recentCount() const;
    [[nodiscard]] int sectionCount() const;
    [[nodiscard]] int pinnedCount() const;

    /// True when dock row @p row is a task-manager row (pinned or running).
    Q_INVOKABLE bool isTaskRow(int row) const;
    /// Task-model row of dock row @p row, or -1.
    Q_INVOKABLE int taskRow(int row) const;
    /// Dock row of task-model row @p taskRow, or -1.
    Q_INVOKABLE int dockRowForTask(int taskRow) const;

    /// True when dock row @p row is a recently closed app.
    Q_INVOKABLE bool isRecentRow(int row) const;
    /// Recents-model row of dock row @p row, or -1.
    Q_INVOKABLE int recentRow(int row) const;
    /// True when dock row @p row belongs to the trailing section.
    Q_INVOKABLE bool isSectionRow(int row) const;
    /// Section-model row of dock row @p row, or -1.
    Q_INVOKABLE int sectionRow(int row) const;

Q_SIGNALS:
    void countsChanged();
    /// Emitted right before removing @p row when a closed Section 2 app is pushed out.
    void itemPushedOut(int row, const QString &iconName);

private:
    enum class Source {
        Tasks,
        Recents,
        Sections,
    };
    struct Entry {
        Source source = Source::Tasks;
        int sourceRow = -1;
        bool isPinned = false;
        QString key;
    };

    void connectSource(QAbstractItemModel *source);
    [[nodiscard]] int offsetOf(const QAbstractItemModel *source) const;
    [[nodiscard]] bool isUnifiedMiddleMode() const;
    [[nodiscard]] int taskUrlRole() const;
    [[nodiscard]] int taskAppIdRole() const;
    [[nodiscard]] int taskAppPidRole() const;
    [[nodiscard]] int taskPinnedRole() const;
    [[nodiscard]] bool isTaskRowPinned(int taskRow, const QUrl &url) const;
    [[nodiscard]] QString taskKey(int taskRow) const;
    [[nodiscard]] QList<Entry> buildUnifiedEntries();
    void applyUnifiedEntries(const QList<Entry> &entries);
    void rebuildUnified();
    void syncUnifiedMode();
    /// Unified mode: a structural change in @p source (rows inserted,
    /// removed or moved, a layout change, a reset) may have put another item
    /// at @p firstRow and after it, under an unchanged entry key and row (a
    /// pinned launcher replaced by its window): the next rebuild refreshes
    /// those entries.
    void markShifted(const QAbstractItemModel *source, int firstRow);
    [[nodiscard]] int dockRowForSource(const QAbstractItemModel *source, int srcRow) const;

    /// The source model holding dock row @p row and its row there.
    [[nodiscard]] std::pair<QAbstractItemModel *, int> sourceRow(int row) const;

    QPointer<QAbstractItemModel> m_tasks;
    QPointer<QAbstractItemModel> m_recents;
    QPointer<QAbstractItemModel> m_sections;
    QList<Entry> m_entries;
    QStringList m_middleOrder;
    bool m_unifiedActive = false;
    bool m_rebuilding = false;
    static constexpr int NotShifted = std::numeric_limits<int>::max();
    /// Per Source, the first source row markShifted() reported since the
    /// last rebuild.
    std::array<int, 3> m_shiftedFrom{NotShifted, NotShifted, NotShifted};
    int m_lastTaskCount = 0;
    int m_lastRecentCount = 0;
    int m_lastSectionCount = 0;
};

} // namespace krema
