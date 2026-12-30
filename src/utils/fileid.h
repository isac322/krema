// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KFileSystemType>

#include <QByteArray>
#include <QFile>
#include <QString>

#include <optional>

#include <fcntl.h>
#include <sys/stat.h>

namespace krema
{

/// Tells a file from another one that took its name. A rename keeps it.
struct FileId {
    quint64 device = 0;
    quint64 inode = 0;
    qint64 born = 0; ///< ns; an inode number is used again
    quint32 type = 0; ///< S_IFMT bits

    bool operator==(const FileId &) const = default;

    static FileId of(const struct statx &info)
    {
        return {
            .device = quint64(info.stx_dev_major) << 32 | info.stx_dev_minor,
            .inode = info.stx_ino,
            .born = info.stx_mask & STATX_BTIME ? qint64(info.stx_btime.tv_sec) * 1'000'000'000 + info.stx_btime.tv_nsec : 0,
            .type = quint32(info.stx_mode & S_IFMT),
        };
    }
    /// Of @p path itself, not of what a link leads to. Nothing if there is no
    /// such file. Slow on a slow mount.
    static std::optional<FileId> at(const QString &path)
    {
        return at(path, AT_SYMLINK_NOFOLLOW);
    }
    /// Of the folder that @p path leads to, through any links.
    static std::optional<FileId> ofFolder(const QString &path)
    {
        return at(path, 0);
    }

private:
    static std::optional<FileId> at(const QString &path, int flags)
    {
        struct statx info{};
        const int failed = ::statx(AT_FDCWD, QFile::encodeName(path).constData(), flags, STATX_TYPE | STATX_INO | STATX_BTIME, &info);
        return failed ? std::nullopt : std::optional(of(info));
    }
};

/// Whether @p path is on a disk of this computer, which always answers. Asking
/// is slow on a slow mount.
inline bool isLocalDisk(const QString &path)
{
    switch (KFileSystemType::fileSystemType(path)) {
    case KFileSystemType::Fat:
    case KFileSystemType::Ramfs:
    case KFileSystemType::Other:
    case KFileSystemType::Ntfs:
    case KFileSystemType::Exfat:
        return true;
    default:
        return false;
    }
}

} // namespace krema
