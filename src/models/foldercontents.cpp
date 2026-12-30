// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "foldercontents.h"

#include "utils/offthread.h"

#include <KIO/Global>
#include <KLocalizedString>

#include <QCollator>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QMimeDatabase>
#include <QSocketNotifier>

#include <algorithm>
#include <array>
#include <dirent.h>
#include <memory>
#include <sys/inotify.h>
#include <unistd.h>

namespace krema
{

namespace
{

// Long enough for a big folder on a slow drive. Nobody but the popup waits.
constexpr std::chrono::seconds Patience{30};
// The links stay without the icon of a folder if one of them takes longer.
constexpr std::chrono::seconds LinkPatience{3};
// A folder that is being filled is read this often at most.
constexpr std::chrono::milliseconds ReadInterval{250};
/// And less and less often while that goes on.
constexpr std::chrono::milliseconds MaxReadInterval{4000};

/// Readers of a folder that have not come back yet. Those stuck on a dead mount
/// must not use up the threads of offThread() for everything else.
constexpr long MaxReaders = 2;
QHash<QString, std::weak_ptr<int>> &readers()
{
    static QHash<QString, std::weak_ptr<int>> table;
    return table;
}

void sortEntries(QList<FolderEntry> &entries, FolderSort sort)
{
    // Natural order, as in Dolphin: "file 9" before "file 10". The bare C
    // locale cannot do that.
    QLocale locale;
    if (locale.language() == QLocale::C) {
        locale = QLocale(QLocale::English, QLocale::UnitedStates);
    }
    QCollator collator(locale);
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);

    std::vector<std::pair<QCollatorSortKey, qsizetype>> byName;
    byName.reserve(entries.size());
    for (qsizetype i = 0; i < entries.size(); ++i) {
        byName.emplace_back(collator.sortKey(entries.at(i).name), i);
    }
    std::ranges::stable_sort(byName, [](const auto &a, const auto &b) {
        return a.first < b.first;
    });
    QList<FolderEntry> sorted;
    sorted.reserve(entries.size());
    for (const auto &[key, i] : byName) {
        sorted.append(std::move(entries[i]));
    }

    switch (sort) {
    case FolderSort::Name:
        break;
    case FolderSort::Modified:
        std::ranges::stable_sort(sorted, std::greater{}, &FolderEntry::modified);
        break;
    case FolderSort::Created:
        std::ranges::stable_sort(sorted, std::greater{}, &FolderEntry::created);
        break;
    case FolderSort::Type:
        std::ranges::stable_sort(sorted, [&collator](const FolderEntry &a, const FolderEntry &b) {
            return collator.compare(a.type, b.type) < 0;
        });
        break;
    case FolderSort::Size:
        std::ranges::stable_sort(sorted, std::greater{}, &FolderEntry::size);
        break;
    }
    if (sort != FolderSort::Modified && sort != FolderSort::Created) {
        std::ranges::stable_partition(sorted, &FolderEntry::isDir);
    }
    entries = std::move(sorted);
}

} // namespace

QString themeIconFor(const QString &path)
{
    const QString name = KIO::iconNameForUrl(QUrl::fromLocalFile(path));
    // Neither a path nor a URL.
    if (!name.isEmpty() && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char(':'))) {
        return name;
    }
    return QMimeDatabase().mimeTypeForFile(path).iconName();
}

QString folderName(const QString &path)
{
    const QString name = path.section(QLatin1Char('/'), -1, -1, QString::SectionSkipEmpty);
    return name.isEmpty() ? path : name;
}

FolderListing readFolder(const QString &path, FolderSort sort, const std::atomic_bool *stop)
{
    FolderListing listing;
    const QByteArray encoded = QFile::encodeName(path);
    const std::unique_ptr<DIR, decltype([](DIR *open) {
                              ::closedir(open);
                          })>
        folder(::opendir(encoded.constData()));
    if (!folder || ::access(encoded.constData(), X_OK) != 0) {
        listing.state = errno == EACCES ? FolderListing::State::Denied : FolderListing::State::Missing;
        return listing;
    }
    struct statx info{};
    // Of the entries themselves, as they are known here: what is mounted on one of
    // them, or behind a link, may not answer.
    const auto look = [&folder, &info](const char *name) {
        constexpr int flags = AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_STATX_DONT_SYNC;
        return ::statx(::dirfd(folder.get()), name, flags, STATX_BASIC_STATS | STATX_BTIME, &info) == 0;
    };
    if (!look(".")) {
        listing.state = FolderListing::State::Missing;
        return listing;
    }
    // Not by the device number: on an overlay file system files have another one
    // than the folder they are in. Linux 5.8 and later knows.
    const quint64 device = FileId::of(info).device;
    const auto isMounted = [&info, device]() {
        if (info.stx_attributes_mask & STATX_ATTR_MOUNT_ROOT) {
            return (info.stx_attributes & STATX_ATTR_MOUNT_ROOT) != 0;
        }
        return FileId::of(info).device != device;
    };
    const bool localDisk = isLocalDisk(path);
    const QString prefix = path.endsWith(QLatin1Char('/')) ? path : path + QLatin1Char('/');
    const QMimeDatabase types;
    while (const dirent *child = ::readdir(folder.get())) {
        if (stop && *stop) {
            return {};
        }
        if (child->d_name[0] == '.' || !look(child->d_name)) {
            continue;
        }
        // Qt cannot name such a file: another one may read the same, and neither
        // can be opened.
        const QString name = QFile::decodeName(child->d_name);
        if (QFile::encodeName(name) != child->d_name) {
            continue;
        }
        const FileId id = FileId::of(info);
        const bool isLink = id.type == S_IFLNK;
        if (!isLink && id.type != S_IFREG && id.type != S_IFDIR) {
            continue; // reading a pipe or a device does not end
        }
        if (listing.entries.size() == MaxFolderEntries) {
            listing.cut = true;
            break;
        }
        const auto time = [](const statx_timestamp &stamp) {
            return qint64(stamp.tv_sec) * 1000 + stamp.tv_nsec / 1'000'000;
        };
        FolderEntry entry;
        entry.name = name;
        entry.id = id;
        entry.isDir = id.type == S_IFDIR;
        entry.isLink = isLink;
        entry.modified = time(info.stx_mtime);
        entry.created = info.stx_mask & STATX_BTIME ? time(info.stx_btime) : 0;
        const bool here = localDisk && !isMounted();
        if (entry.isDir) {
            const QMimeType type = types.mimeTypeForName(QStringLiteral("inode/directory"));
            entry.mimeType = type.name();
            entry.type = type.comment();
            // Looks into the folder for its own icon.
            entry.iconName = here ? themeIconFor(prefix + entry.name) : type.iconName();
        } else {
            // Reading into files with an ambiguous name is only fast on a disk.
            QMimeType type = types.mimeTypeForFile(prefix + entry.name, here && !isLink ? QMimeDatabase::MatchDefault : QMimeDatabase::MatchExtension);
            if (isLink && type.isDefault()) {
                type = types.mimeTypeForName(QStringLiteral("inode/symlink"));
            }
            entry.mimeType = type.name();
            entry.type = type.comment();
            entry.iconName = type.iconName();
            entry.size = isLink ? 0 : qint64(info.stx_size);
            entry.previewable = here && !isLink && entry.size > 0;
        }
        listing.entries.append(std::move(entry));
    }
    sortEntries(listing.entries, sort);
    return listing;
}

/// An inotify instance. The reading thread keeps it open as long as it uses it.
struct FolderContents::Watch {
    Watch()
        : fd(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC))
    {
    }
    ~Watch()
    {
        if (fd >= 0) {
            ::close(fd);
        }
    }
    Q_DISABLE_COPY_MOVE(Watch)

    /// Can block, as it looks the path up. Does nothing when done again.
    void add(const QString &path) const
    {
        ::inotify_add_watch(fd,
                            QFile::encodeName(path).constData(),
                            IN_ONLYDIR | IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_DELETE_SELF | IN_MOVE_SELF);
    }

    const int fd;
};

FolderContents::FolderContents(QObject *parent)
    : QAbstractListModel(parent)
{
    m_readAgain.setSingleShot(true);
    m_readAgain.setInterval(ReadInterval);
    connect(&m_readAgain, &QTimer::timeout, this, &FolderContents::read);
}

FolderContents::~FolderContents()
{
    stopReading();
}

void FolderContents::stopReading()
{
    if (m_stop) {
        *m_stop = true;
        m_stop.reset();
    }
    m_sinceRead.invalidate();
    m_readAgain.setInterval(ReadInterval);
}

void FolderContents::open(const QString &path, FolderSort sort)
{
    clear();
    m_sort = sort;
    go({path});
}

void FolderContents::clear()
{
    ++m_request;
    stopReading();
    m_reading = false;
    m_readAgain.stop();
    m_notifier.reset();
    m_watch.reset();
    m_trail.clear();
    m_shownPath.clear();
    m_cameFrom.clear();
    m_folderLinks.clear();
    m_problem.clear();
    m_loading = false;
    setEntries({}, false);
    m_entries.squeeze();
    Q_EMIT stateChanged();
}

void FolderContents::go(const QStringList &trail, const QString &from)
{
    m_trail = trail;
    m_folderLinks.clear();
    m_cameFrom = from;
    ++m_request; // what is being read is not wanted any more
    stopReading();
    m_reading = false;
    m_loading = true;
    m_notifier.reset();
    m_watch = std::make_shared<Watch>();
    if (m_watch->fd >= 0) {
        m_notifier = std::make_unique<QSocketNotifier>(m_watch->fd, QSocketNotifier::Read);
        connect(m_notifier.get(), &QSocketNotifier::activated, this, [this]() {
            // Whatever happened, the folder is read again, and until then more
            // of it does not matter.
            m_notifier->setEnabled(false);
            // A folder that changes all the time is read less and less often.
            const bool goesOn = m_reading || (m_sinceRead.isValid() && m_sinceRead.durationElapsed() < m_readAgain.intervalAsDuration());
            m_readAgain.start(goesOn ? std::min(2 * m_readAgain.intervalAsDuration(), MaxReadInterval) : ReadInterval);
        });
    }
    Q_EMIT stateChanged();
    read();
}

void FolderContents::read()
{
    if (m_reading) {
        m_readAgain.start();
        return;
    }
    if (m_notifier) {
        std::array<char, 4096> events;
        while (::read(m_watch->fd, events.data(), events.size()) > 0) { }
        m_notifier->setEnabled(true);
    }
    const QString path = m_trail.constLast();
    readers().removeIf([](const auto &entry) {
        return entry.value().expired();
    });
    std::weak_ptr<int> &known = readers()[path];
    if (known.use_count() >= MaxReaders) {
        fail(i18nc("@info", "This folder does not respond"));
        return;
    }
    std::shared_ptr<int> reader = known.lock();
    if (!reader) {
        reader = std::make_shared<int>();
        known = reader;
    }

    m_reading = true;
    m_stop = std::make_shared<std::atomic_bool>(false);
    const auto work = [path, sort = m_sort, watch = m_watch, stop = m_stop, reader = std::move(reader)]() {
        // First, so that no change is missed.
        watch->add(path);
        return readFolder(path, sort, stop.get());
    };
    offThread(this, Patience, work, [this, path, request = m_request](std::optional<FolderListing> listing) {
        if (request != m_request) {
            return;
        }
        m_reading = false;
        *m_stop = true; // if it took too long
        m_sinceRead.start();
        if (listing) {
            show(path, std::move(*listing));
        } else {
            fail(i18nc("@info", "This folder does not respond"));
        }
    });
}

void FolderContents::show(const QString &path, FolderListing &&listing)
{
    switch (listing.state) {
    case FolderListing::State::Missing:
        fail(i18nc("@info", "This folder is not there at the moment"));
        return;
    case FolderListing::State::Denied:
        fail(i18nc("@info", "You are not allowed to open this folder"));
        return;
    case FolderListing::State::Ready:
        break;
    }
    if (!m_folderLinks.isEmpty()) {
        const QMimeType type = QMimeDatabase().mimeTypeForName(QStringLiteral("inode/directory"));
        for (FolderEntry &entry : listing.entries) {
            if (entry.isLink && m_folderLinks.contains(entry.name)) {
                entry.isDir = true;
                entry.type = type.comment();
                entry.iconName = type.iconName();
            }
        }
        sortEntries(listing.entries, m_sort);
    }
    lookBehindLinks(listing.entries);
    const bool isNew = m_shownPath != path;
    if (isNew) {
        m_shownPath = path;
        beginResetModel();
        m_entries = std::move(listing.entries);
        m_cut = listing.cut;
        endResetModel();
        ++m_revision;
        Q_EMIT changed();
    } else {
        setEntries(std::move(listing.entries), listing.cut);
    }
    m_loading = false;
    m_problem.clear();
    Q_EMIT stateChanged();
    if (isNew) {
        const auto from = std::ranges::find(std::as_const(m_entries), m_cameFrom, &FolderEntry::name);
        Q_EMIT entered(from == m_entries.cend() ? 0 : static_cast<int>(from - m_entries.cbegin()));
    }
}

void FolderContents::lookBehindLinks(const QList<FolderEntry> &entries)
{
    QStringList links;
    for (const FolderEntry &entry : entries) {
        if (entry.isLink) {
            links.append(entry.name);
        }
    }
    if (links.isEmpty()) {
        return;
    }
    // What is behind a link may not answer. So the folder is shown first, and
    // however often it is opened, this holds one thread.
    const QString path = m_trail.constLast();
    const auto look = [path, links]() {
        QSet<QString> folders;
        for (const QString &link : links) {
            if (QFileInfo(path + QLatin1Char('/') + link).isDir()) {
                folders.insert(link);
            }
        }
        return folders;
    };
    offThreadOnce(this, QStringLiteral("links:") + path, LinkPatience, look, [this, path](const std::optional<QSet<QString>> &folders) {
        // Also for the same folder opened again meanwhile, which did not ask anew.
        if (m_trail.value(m_trail.size() - 1) == path && folders && *folders != m_folderLinks) {
            m_folderLinks = *folders;
            read();
        }
    });
}

void FolderContents::fail(const QString &problem)
{
    m_shownPath.clear();
    setEntries({}, false);
    m_loading = false;
    m_problem = problem;
    Q_EMIT stateChanged();
}

void FolderContents::setEntries(QList<FolderEntry> &&entries, bool cut)
{
    if (entries == m_entries && cut == m_cut) {
        return;
    }
    m_cut = cut;
    // Rows that stay keep their delegates and the view its place.
    QHash<QString, qsizetype> wanted;
    wanted.reserve(entries.size());
    for (qsizetype i = 0; i < entries.size(); ++i) {
        wanted.insert(entries.at(i).name, i);
    }
    for (qsizetype last = m_entries.size() - 1; last >= 0; --last) {
        if (wanted.contains(m_entries.at(last).name)) {
            continue;
        }
        qsizetype first = last;
        while (first > 0 && !wanted.contains(m_entries.at(first - 1).name)) {
            --first;
        }
        beginRemoveRows({}, static_cast<int>(first), static_cast<int>(last));
        m_entries.remove(first, last - first + 1);
        endRemoveRows();
        last = first;
    }
    const bool inOrder = std::ranges::is_sorted(m_entries, {}, [&wanted](const FolderEntry &entry) {
        return wanted.value(entry.name);
    });
    if (!inOrder) {
        beginResetModel();
        m_entries = std::move(entries);
        endResetModel();
    } else {
        for (qsizetype i = 0; i < entries.size(); ++i) {
            if (i < m_entries.size() && m_entries.at(i).name == entries.at(i).name) {
                if (m_entries.at(i) != entries.at(i)) {
                    m_entries[i] = entries.at(i);
                    const QModelIndex at = index(static_cast<int>(i));
                    Q_EMIT dataChanged(at, at);
                }
                continue;
            }
            const qsizetype end = i < m_entries.size() ? wanted.value(m_entries.at(i).name) : entries.size();
            beginInsertRows({}, static_cast<int>(i), static_cast<int>(end - 1));
            for (qsizetype row = i; row < end; ++row) {
                m_entries.insert(row, entries.at(row));
            }
            endInsertRows();
            i = end - 1;
        }
    }
    ++m_revision;
    Q_EMIT changed();
}

void FolderContents::enter(int row)
{
    // While another folder loads, the rows are still those of the last one.
    if (!m_loading && (isDir(row) || at(row).isLink)) {
        const QString path = entryPath(row);
        go(QStringList(m_trail) << path);
    }
}

bool FolderContents::back()
{
    if (depth() == 0) {
        return false;
    }
    const QString left = QFileInfo(m_trail.constLast()).fileName();
    go(m_trail.first(m_trail.size() - 1), left);
    return true;
}

int FolderContents::find(const QString &text, int from) const
{
    const int rows = count();
    for (int i = 0; i < rows; ++i) {
        const int row = (std::max(0, from) + i) % rows;
        if (m_entries.at(row).name.startsWith(text, Qt::CaseInsensitive)) {
            return row;
        }
    }
    return -1;
}

QVariantMap FolderContents::entry(int row) const
{
    QVariantMap roles;
    if (row >= 0 && row < count()) {
        const QHash<int, QByteArray> names = roleNames();
        for (const auto &[role, name] : names.asKeyValueRange()) {
            roles.insert(QString::fromLatin1(name), data(index(row), role));
        }
    }
    return roles;
}

int FolderContents::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant FolderContents::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const FolderEntry &entry = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return entry.name;
    case IconNameRole:
        return entry.iconName;
    case IsDirRole:
        return entry.isDir;
    case PreviewRole:
        // Time and size make a changed file another image. Any name survives
        // the way through a URL in base 64.
        return entry.previewable ? QStringLiteral("%1/%2-%3/%4")
                                       .arg(QString::fromLatin1(entryPath(index.row()).toUtf8().toBase64(QByteArray::Base64UrlEncoding)),
                                            QString::number(entry.modified),
                                            QString::number(entry.size),
                                            entry.mimeType)
                                 : QString();
    default:
        return {};
    }
}

QHash<int, QByteArray> FolderContents::roleNames() const
{
    return {
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {IconNameRole, QByteArrayLiteral("iconName")},
        {IsDirRole, QByteArrayLiteral("isDir")},
        {PreviewRole, QByteArrayLiteral("preview")},
    };
}

int FolderContents::count() const
{
    return static_cast<int>(m_entries.size());
}

int FolderContents::revision() const
{
    return m_revision;
}

bool FolderContents::isLoading() const
{
    return m_loading;
}

QString FolderContents::problem() const
{
    return m_problem;
}

QString FolderContents::title() const
{
    return m_trail.isEmpty() ? QString() : folderName(m_trail.constLast());
}

int FolderContents::depth() const
{
    return std::max(0, static_cast<int>(m_trail.size()) - 1);
}

QString FolderContents::path() const
{
    return m_trail.isEmpty() ? QString() : m_trail.constLast();
}

QString FolderContents::entryPath(int row) const
{
    if (row < 0 || row >= count()) {
        return {};
    }
    return m_shownPath + (m_shownPath.endsWith(QLatin1Char('/')) ? QString() : QStringLiteral("/")) + m_entries.at(row).name;
}

QString FolderContents::token(int row) const
{
    if (row < 0 || row >= count()) {
        return {};
    }
    const FileId &id = m_entries.at(row).id;
    return QStringLiteral("%1:%2:%3:").arg(id.device).arg(id.inode).arg(id.born) + entryPath(row);
}

int FolderContents::rowOf(const QString &token) const
{
    for (int row = 0; row < count(); ++row) {
        if (token.endsWith(m_entries.at(row).name) && this->token(row) == token) {
            return row;
        }
    }
    return -1;
}

FolderEntry FolderContents::at(int row) const
{
    return m_entries.value(row);
}

bool FolderContents::isCut() const
{
    return m_cut;
}

bool FolderContents::isDir(int row) const
{
    return row >= 0 && row < count() && m_entries.at(row).isDir;
}

} // namespace krema
