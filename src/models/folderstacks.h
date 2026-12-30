// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockitemsource.h"
#include "foldercontents.h"
#include "utils/fileid.h"

#include <QHash>
#include <QList>
#include <QStringList>

#include <functional>
#include <optional>

namespace KIO
{
class CopyJob;
}

namespace krema
{

/**
 * The folders and single files that the user put into the dock.
 *
 * Their entries are kept as strings, the DockFolders setting: the URL, then
 * what differs from the default, separated by spaces:
 *     file:///home/me/Downloads view=grid sort=modified
 *     file:///home/me/notes.txt file
 *
 * An entry stays until the user removes it, also while its drive is not
 * mounted, and nothing here looks at the disk in the GUI thread.
 */
class FolderStacks : public DockItemSource
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// The entries for Settings: key(), name, icon, isFolder, view and entry, which
    /// is the text in DockFolders.
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    /// False inside a Flatpak, which has no access to the user's files.
    Q_PROPERTY(bool available READ isAvailable CONSTANT)

public:
    enum class View {
        Automatic, ///< a fan while everything fits into one, else a grid
        Fan,
        Grid,
        List,
    };

    static constexpr int IsFolderRole = Qt::UserRole + 0x1020; ///< false for a single file

    /// More at once are taken for a mistake: each would have to be removed again.
    static constexpr int MaxAdded = 10;

    explicit FolderStacks(QObject *parent = nullptr);

    [[nodiscard]] static bool isAvailable();

    [[nodiscard]] QStringList entries() const;
    void setEntries(const QStringList &entries);
    /// Ask for the icons that are not known yet, one after the other: entries
    /// on a dead mount must not take all threads. Until this is called, which is
    /// once a dock can be seen, nothing touches the entries.
    void lookUpIcons();
    /// What entries() would be with @p url added at the end, or with another
    /// view of the folder at @p row. For Settings.
    Q_INVOKABLE QStringList withUrl(const QUrl &url, bool isFolder) const;
    Q_INVOKABLE QStringList withView(int row, int view) const;

    /// Put @p urls in front of the entry at @p row. What is there already moves.
    Q_INVOKABLE void add(const QList<QUrl> &urls, int row);
    /// Files were dropped on the folder with this key(): move them into it, or
    /// copy them with @p copy or when they are on another drive. Never replaces
    /// a file without asking.
    Q_INVOKABLE void drop(const QString &key, const QList<QUrl> &urls, bool copy);

    /// A file about to be moved.
    struct Origin {
        FileId file;
        FileId folder;
    };
    /// Let the user undo what @p job puts into the folder with this key(), which
    /// is on a local disk. Call before the job starts. @p origins names by path
    /// what is moved. Of a job that does anything but rename these, or that
    /// puts a file where it cannot be identified, nothing can be undone.
    void follow(KIO::CopyJob *job, const QString &key, const QHash<QString, Origin> &origins = {});
    /// Names the drop on this folder that can be undone now, 0 if there is none.
    [[nodiscard]] quint64 undoableDrop(const QString &key) const;
    /// Undo the drop @p id, if it is still the latest and its files are still
    /// the ones that were dropped.
    void undo(quint64 id);

    [[nodiscard]] int count() const;
    [[nodiscard]] QVariantList items() const;
    /// Row of the entry with this key(), or -1.
    [[nodiscard]] int rowOf(const QString &key) const;
    [[nodiscard]] QString path(int row) const;
    [[nodiscard]] View view(int row) const;
    [[nodiscard]] FolderSort sort(int row) const;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString kind() const override;
    [[nodiscard]] Section section() const override;
    [[nodiscard]] QString key(int row) const override;
    [[nodiscard]] QString iconName(int row) const override;
    [[nodiscard]] bool opensPopup(int row) const override;
    bool open(int row) override;
    void addActions(QMenu *menu, int row) override;
    [[nodiscard]] bool isMovable() const override;
    bool move(int from, int to) override;
    [[nodiscard]] bool isRemovable() const override;
    void remove(int row) override;

Q_SIGNALS:
    void countChanged();
    void itemsChanged();
    /// The user changed the entries on the dock.
    void entriesChanged();
    /// Nothing was undone, and the user was told why.
    void undoRefused();

private:
    struct Transfer {
        QString from; ///< empty if it was copied: nothing goes back there
        FileId home; ///< the folder of @a from
        QString to;
        FileId file;
        qint64 modified = 0; ///< modifiedAt(); 0 unless it is a copied file
    };
    struct Drop {
        quint64 id = 0;
        QString key;
        QList<Transfer> files;
    };
    struct Entry {
        QUrl url;
        bool isFolder = true;
        View view = View::Automatic;
        FolderSort sort = FolderSort::Name;
        QString iconName;
        bool iconKnown = false;

        [[nodiscard]] QString toString() const;
        [[nodiscard]] static Entry fromString(const QString &text);
    };

    void apply(const QList<Entry> &entries);
    [[nodiscard]] int rowOf(const QUrl &url) const;
    void change(const QString &key, const std::function<void(Entry &)> &how);

    QList<Entry> m_entries;
    bool m_mayLookUp = false;
    bool m_lookingUp = false;
    int m_silent = 0; ///< look-ups that got no answer
    /// The last drop, which KIO can undo.
    Drop m_drop;
};

} // namespace krema
