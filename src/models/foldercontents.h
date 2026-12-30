// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "utils/fileid.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <atomic>
#include <memory>

class QSocketNotifier;

namespace krema
{

/// How the entries of a folder are ordered. Folders come first, except by date.
enum class FolderSort {
    Name,
    Modified, ///< newest first
    Created, ///< newest first
    Type,
    Size, ///< largest first
};

/// What a folder popup shows of one entry.
struct FolderEntry {
    QString name;
    QString iconName;
    QString mimeType;
    QString type; ///< for people
    qint64 size = 0;
    qint64 modified = 0; ///< ms since the epoch
    qint64 created = 0;
    FileId id;
    bool isDir = false;
    /// readFolder() does not look where it leads. FolderContents does later, and
    /// sets isDir as well if that is a folder.
    bool isLink = false;
    /// A preview may be made: a file on a disk of this computer. As in Dolphin,
    /// none are made of files that have to come over the network first, and none
    /// of links, which can lead there.
    bool previewable = false;

    bool operator==(const FolderEntry &) const = default;
};

struct FolderListing {
    enum class State {
        Ready,
        Missing,
        Denied,
    };
    State state = State::Ready;
    QList<FolderEntry> entries;
    bool cut = false; ///< there are more
};

/// Theme icon of the file or folder @p path, which exists. The user or whoever
/// made the folder can name an image instead; the dock would load that itself, and
/// wait for whatever it is, so then it is the icon of the type. Slow on a slow mount.
[[nodiscard]] QString themeIconFor(const QString &path);

/// Name of the folder @p path for people.
[[nodiscard]] QString folderName(const QString &path);

/// More in one popup are of no use to anyone.
inline constexpr int MaxFolderEntries = 5000;

/// The visible files and folders in @p path, at most MaxFolderEntries. Follows no
/// links. Slow on a slow mount: not for the GUI thread. Gives up once @p stop is set.
[[nodiscard]] FolderListing readFolder(const QString &path, FolderSort sort, const std::atomic_bool *stop = nullptr);

/**
 * The entries of the folder that a popup shows, and the way into its subfolders.
 *
 * Reads and watches the folder in another thread. KCoreDirLister and KDirWatch
 * look at the folder in the calling thread, where a mount that does not answer
 * would stop the dock. Does nothing and holds nothing once cleared.
 */
class FolderContents : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    /// Counts up with every change of the entries.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool loading READ isLoading NOTIFY stateChanged)
    /// Why there is nothing to show; empty if the folder could be read.
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
    /// Name of the folder that is shown.
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    /// There are more than MaxFolderEntries, of which some are shown.
    Q_PROPERTY(bool cut READ isCut NOTIFY changed)
    /// How many folders below the first one.
    Q_PROPERTY(int depth READ depth NOTIFY stateChanged)

public:
    enum Role {
        IconNameRole = Qt::UserRole + 1,
        IsDirRole,
        PreviewRole, ///< id for image://filepreview, empty if there is none
    };

    explicit FolderContents(QObject *parent = nullptr);
    ~FolderContents() override;

    /// Show @p path, starting over.
    void open(const QString &path, FolderSort sort);
    void clear();

    /// Go into the folder at @p row, or the one a link there leads to.
    Q_INVOKABLE void enter(int row);
    /// Back to the folder before. False in the first one.
    Q_INVOKABLE bool back();
    /// First row from @p from on, then from the start, whose name begins with
    /// @p text; -1 if there is none.
    Q_INVOKABLE int find(const QString &text, int from) const;
    /// The roles of @p row by name.
    Q_INVOKABLE QVariantMap entry(int row) const;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const;
    [[nodiscard]] int revision() const;
    [[nodiscard]] bool isLoading() const;
    [[nodiscard]] QString problem() const;
    [[nodiscard]] QString title() const;
    [[nodiscard]] int depth() const;
    /// The folder that is shown or being read.
    [[nodiscard]] QString path() const;
    [[nodiscard]] QString entryPath(int row) const;
    /// Names the file at @p row, wherever it goes, and no other file that takes
    /// its name. Empty if there is no such row.
    Q_INVOKABLE [[nodiscard]] QString token(int row) const;
    /// Row of the file with this token(), -1 if it is gone or another one now.
    Q_INVOKABLE [[nodiscard]] int rowOf(const QString &token) const;
    /// Nothing if there is no such row.
    [[nodiscard]] FolderEntry at(int row) const;
    [[nodiscard]] bool isCut() const;
    [[nodiscard]] bool isDir(int row) const;

Q_SIGNALS:
    void changed();
    void stateChanged();
    /// Another folder is shown now. @p row is the entry to start at: the folder
    /// just left, else the first one.
    void entered(int row);

private:
    struct Watch;

    void go(const QStringList &trail, const QString &from = {});
    void read();
    void show(const QString &path, FolderListing &&listing);
    void lookBehindLinks(const QList<FolderEntry> &entries);
    void setEntries(QList<FolderEntry> &&entries, bool cut);
    void stopReading();
    void fail(const QString &problem);

    QStringList m_trail; ///< the first folder and those entered, latest last
    QString m_shownPath;
    QString m_cameFrom;
    FolderSort m_sort = FolderSort::Name;
    QList<FolderEntry> m_entries;
    QSet<QString> m_folderLinks; ///< names of the links here that lead to a folder
    QString m_problem;
    int m_revision = 0;
    int m_request = 0;
    bool m_cut = false;
    bool m_loading = false;
    bool m_reading = false;
    std::shared_ptr<std::atomic_bool> m_stop; ///< for the thread that reads
    std::shared_ptr<Watch> m_watch;
    std::unique_ptr<QSocketNotifier> m_notifier;
    QTimer m_readAgain;
    QElapsedTimer m_sinceRead;
};

} // namespace krema
