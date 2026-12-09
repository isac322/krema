// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KFileItem>

#include <QAbstractListModel>
#include <QUrl>

class KCoreDirLister;

namespace krema
{

/**
 * Live, sorted contents of one folder shown as a dock stack (macOS Dock
 * stacks): the source of the stack icon and of the fan/grid/list views.
 *
 * Sort orders use the macOS Dock's numbering (com.apple.dock "arrangement").
 */
class FolderContentsModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url NOTIFY urlChanged)
    Q_PROPERTY(int sortOrder READ sortOrder WRITE setSortOrder NOTIFY sortOrderChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum SortOrder {
        SortByName = 1,
        SortByDateAdded = 2, ///< Approximated by the time the entry last changed (moved/renamed in)
        SortByDateModified = 3,
        SortByDateCreated = 4,
        SortByKind = 5,
    };
    Q_ENUM(SortOrder)

    enum Roles {
        IconNameRole = Qt::UserRole + 6000,
        UrlRole,
        IsDirRole,
        MimeCommentRole,
    };
    Q_ENUM(Roles)

    explicit FolderContentsModel(const QUrl &url, QObject *parent = nullptr);
    ~FolderContentsModel() override;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QUrl url() const;
    [[nodiscard]] int sortOrder() const;
    void setSortOrder(int order);
    [[nodiscard]] int count() const;

    /// Icon names of the first @p n items in sort order (the stack icon).
    Q_INVOKABLE QStringList topIconNames(int n) const;
    /// URLs of the first @p n items for previews; empty for folders (they
    /// show their icon).
    Q_INVOKABLE QStringList topPreviewUrls(int n) const;
    /// Open the item at @p row with its default application.
    Q_INVOKABLE void openItem(int row) const;
    /// URL of the item at @p row.
    Q_INVOKABLE QUrl itemUrl(int row) const;

    /// Sort @p items in place for @p order (exposed for tests).
    static void sortItems(KFileItemList &items, int order);

Q_SIGNALS:
    void urlChanged();
    void sortOrderChanged();
    void countChanged();
    /// Items were added, removed, renamed or re-sorted.
    void contentsChanged();

private:
    void resort();
    void onItemsAdded(const QUrl &directory, const KFileItemList &items);
    void onItemsDeleted(const KFileItemList &items);
    void onItemsRefreshed(const QList<QPair<KFileItem, KFileItem>> &items);
    void onCleared();

    QUrl m_url;
    int m_sortOrder = SortByName;
    KCoreDirLister *m_lister = nullptr;
    KFileItemList m_items;
};

} // namespace krema
