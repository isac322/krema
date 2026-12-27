// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

#include <chrono>
#include <functional>

namespace KIO
{
class CopyJob;
class DeleteOrTrashJob;
}

namespace krema
{

/**
 * Takes back drops on the Trash, the last one first.
 *
 * KIO::FileUndoManager keeps the history and moves the files. It works with
 * URLs like trash:/0-notes.txt, which name another file once the trash was
 * emptied and filled again, and it forgets the rest of a drop when one file
 * fails. So Undo is offered only while every file of the drop is still the one
 * that was dropped, and starts only if all of them can go back.
 */
class TrashUndo : public QObject
{
    Q_OBJECT

public:
    explicit TrashUndo(QObject *parent = nullptr);

    /// Tells a file from another one that took its name.
    struct FileId {
        quint64 device = 0;
        quint64 inode = 0;
        quint32 type = 0;
        qint64 size = 0;
        qint64 seconds = 0; ///< of the last change of its content
        qint64 nanoseconds = 0;
        bool operator==(const FileId &) const = default;
    };
    struct Folder {
        QString path; ///< without symbolic links
        quint64 device = 0;
        quint64 inode = 0;
        bool operator==(const Folder &) const = default;
    };
    /// A file about to be trashed.
    struct Source {
        QString path;
        FileId file;
        Folder folder;
    };
    /// The same file in the trash.
    struct Item {
        Source source;
        QUrl trashed; ///< trash:/ID-NAME, ID being the volume
        QString trash; ///< directory of that volume's trash
        quint64 device = 0; ///< of the directory that holds @a trash
        FileId file;
        QByteArray record; ///< its .trashinfo
    };
    using Clock = std::chrono::steady_clock;
    using Volumes = QHash<QString, QString>; ///< ID to directory of the trash

    /// What to know about @p urls before they are moved. Slow on a slow mount.
    [[nodiscard]] static QList<Source> look(const QList<QUrl> &urls);
    /// Complete @p item with what the trash has now. False if it does not have
    /// the source of @p item. Slow on a slow mount.
    [[nodiscard]] static bool locate(Item &item);
    /// What KIO's list of trash directories says about the URL of an item.
    enum class Listing {
        Same,
        Moved, ///< it leads elsewhere by now: the volume was mounted again
        Missing, ///< the list does not have the volume
        NoAnswer, ///< there is no list
    };
    [[nodiscard]] static Listing listing(const Item &item, const Volumes &volumes);
    /// Remember what @p job moves to the trash. Call before it starts.
    void follow(KIO::DeleteOrTrashJob *job, const QList<Source> &sources);

    /// Identifies the drop that can be undone now; 0 if there is none.
    [[nodiscard]] quint64 current() const;
    /// Menu text that names what current() restores.
    [[nodiscard]] QString text() const;
    /// Restore the files of drop @p id, or report why not; the files then stay in
    /// the trash. @p id may come from a menu that is out of date. Does nothing
    /// while the same drop is being undone, or afterwards.
    void undo(quint64 id);
    /// Look again whether the last drop is still in the trash.
    void refresh();

Q_SIGNALS:
    /// refresh() is done, and nothing else was reported meanwhile.
    void settled();

private:
    struct Drop {
        quint64 id = 0;
        QList<Item> items;
    };

    /// What the looks of refresh() found since check() began.
    enum class News {
        Clean, ///< every one, also if there was none, that all files are there
        Unclear, ///< one did not find out
        Changed,
    };

    void remember(KIO::CopyJob *job, const QList<Source> &sources);
    /// Ask KIO where the trash of each volume is. Empty if it does not answer,
    /// or if @p items are all in the home trash.
    void findVolumes(const QList<Item> &items, const std::function<void(const Volumes &)> &done);
    /// The steps of undo(), which first waits for refresh(). Nothing waits between
    /// the end of the check in restore() and KIO's undo.
    void check(quint64 id);
    void restore(quint64 id, const Volumes &volumes);
    /// The end of restore(), whose own check found every file: start KIO's undo,
    /// unless a look of refresh() since then found otherwise, did not find out or
    /// is not done, or the last look of that check began too long ago. Then say
    /// why not.
    void moveBack(quint64 id, Clock::time_point lookedAt);
    [[nodiscard]] const Drop *find(quint64 id) const;
    void forget(quint64 id);

    QList<Drop> m_drops;
    quint64 m_offered = 0; ///< last drop, unless some of it is known to have left the trash
    quint64 m_undoing = 0; ///< drop of the undo() in progress
    News m_news = News::Clean;
    bool m_looking = false;
    bool m_lookAgain = false;
};

} // namespace krema
