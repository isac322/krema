// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "foldercontentsmodel.h"

#include <KCoreDirLister>
#include <KIO/OpenUrlJob>

#include <QCollator>
#include <QFileInfo>
#include <QLocale>

#include <algorithm>

namespace krema
{

namespace
{
/// "Date Added" has no Linux equivalent; the entry's status-change time
/// moves when a file is downloaded, moved or renamed into the folder, which
/// is what the macOS attribute tracks in practice.
QDateTime addedTime(const KFileItem &item)
{
    const QString path = item.localPath();
    if (!path.isEmpty()) {
        const QDateTime changed = QFileInfo(path).metadataChangeTime();
        if (changed.isValid()) {
            return changed;
        }
    }
    return item.time(KFileItem::ModificationTime);
}
} // namespace

FolderContentsModel::FolderContentsModel(const QUrl &url, QObject *parent)
    : QAbstractListModel(parent)
    , m_url(url)
    , m_lister(new KCoreDirLister(this))
{
    m_lister->setAutoUpdate(true);
    connect(m_lister, &KCoreDirLister::itemsAdded, this, &FolderContentsModel::onItemsAdded);
    connect(m_lister, &KCoreDirLister::itemsDeleted, this, &FolderContentsModel::onItemsDeleted);
    connect(m_lister, &KCoreDirLister::refreshItems, this, &FolderContentsModel::onItemsRefreshed);
    connect(m_lister, qOverload<>(&KCoreDirLister::clear), this, &FolderContentsModel::onCleared);
    m_lister->openUrl(m_url);
}

FolderContentsModel::~FolderContentsModel() = default;

int FolderContentsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant FolderContentsModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const KFileItem &item = m_items.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return item.text();
    case IconNameRole:
        return item.iconName();
    case UrlRole:
        return item.url();
    case IsDirRole:
        return item.isDir();
    case MimeCommentRole:
        return item.mimeComment();
    default:
        return {};
    }
}

QHash<int, QByteArray> FolderContentsModel::roleNames() const
{
    return {
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {IconNameRole, QByteArrayLiteral("iconName")},
        {UrlRole, QByteArrayLiteral("url")},
        {IsDirRole, QByteArrayLiteral("isDir")},
        {MimeCommentRole, QByteArrayLiteral("mimeComment")},
    };
}

QUrl FolderContentsModel::url() const
{
    return m_url;
}

int FolderContentsModel::sortOrder() const
{
    return m_sortOrder;
}

void FolderContentsModel::setSortOrder(int order)
{
    if (order < SortByName || order > SortByKind) {
        order = SortByName;
    }
    if (m_sortOrder == order) {
        return;
    }
    m_sortOrder = order;
    resort();
    Q_EMIT sortOrderChanged();
}

int FolderContentsModel::count() const
{
    return static_cast<int>(m_items.size());
}

QStringList FolderContentsModel::topIconNames(int n) const
{
    QStringList names;
    for (int i = 0; i < std::min<qsizetype>(n, m_items.size()); ++i) {
        names.append(m_items.at(i).iconName());
    }
    return names;
}

QStringList FolderContentsModel::topPreviewUrls(int n) const
{
    QStringList urls;
    for (int i = 0; i < std::min<qsizetype>(n, m_items.size()); ++i) {
        const KFileItem &item = m_items.at(i);
        urls.append(item.isDir() ? QString() : item.url().toString());
    }
    return urls;
}

QUrl FolderContentsModel::itemUrl(int row) const
{
    return row >= 0 && row < m_items.size() ? m_items.at(row).url() : QUrl();
}

void FolderContentsModel::openItem(int row) const
{
    const QUrl url = itemUrl(row);
    if (!url.isValid()) {
        return;
    }
    auto *job = new KIO::OpenUrlJob(url);
    job->start();
}

void FolderContentsModel::sortItems(KFileItemList &items, int order)
{
    // Natural order (as Dolphin sorts): "file 9" before "file 10". The bare C
    // locale cannot collate numerically, so it falls back to English.
    QLocale locale;
    if (locale.language() == QLocale::C) {
        locale = QLocale(QLocale::English, QLocale::UnitedStates);
    }
    QCollator collator(locale);
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    const auto byName = [&collator](const KFileItem &a, const KFileItem &b) {
        return collator.compare(a.text(), b.text()) < 0;
    };
    // macOS Dock stacks: names ascend, dates are newest first, kinds group by
    // their description and then by name.
    switch (order) {
    case SortByDateAdded:
        std::stable_sort(items.begin(), items.end(), [](const KFileItem &a, const KFileItem &b) {
            return addedTime(a) > addedTime(b);
        });
        break;
    case SortByDateModified:
        std::stable_sort(items.begin(), items.end(), [](const KFileItem &a, const KFileItem &b) {
            return a.time(KFileItem::ModificationTime) > b.time(KFileItem::ModificationTime);
        });
        break;
    case SortByDateCreated:
        std::stable_sort(items.begin(), items.end(), [](const KFileItem &a, const KFileItem &b) {
            return a.time(KFileItem::CreationTime) > b.time(KFileItem::CreationTime);
        });
        break;
    case SortByKind:
        std::stable_sort(items.begin(), items.end(), [&](const KFileItem &a, const KFileItem &b) {
            const int kind = collator.compare(a.mimeComment(), b.mimeComment());
            return kind != 0 ? kind < 0 : byName(a, b);
        });
        break;
    case SortByName:
    default:
        std::stable_sort(items.begin(), items.end(), byName);
        break;
    }
}

void FolderContentsModel::resort()
{
    beginResetModel();
    sortItems(m_items, m_sortOrder);
    endResetModel();
    Q_EMIT countChanged();
    Q_EMIT contentsChanged();
}

void FolderContentsModel::onItemsAdded(const QUrl &, const KFileItemList &items)
{
    m_items.append(items);
    resort();
}

void FolderContentsModel::onItemsDeleted(const KFileItemList &items)
{
    for (const KFileItem &item : items) {
        m_items.removeAll(item);
    }
    resort();
}

void FolderContentsModel::onItemsRefreshed(const QList<QPair<KFileItem, KFileItem>> &items)
{
    for (const auto &[oldItem, newItem] : items) {
        const qsizetype at = m_items.indexOf(oldItem);
        if (at >= 0) {
            m_items[at] = newItem;
        }
    }
    resort();
}

void FolderContentsModel::onCleared()
{
    m_items.clear();
    resort();
}

} // namespace krema
