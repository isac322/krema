// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

/**
 * What the kernel says about a process, as opposed to what the process says
 * about itself.
 */
namespace krema::process
{

/// A process for good: its ID alone can name another one later.
struct Process {
    int pid = 0;
    quint64 startTime = 0; ///< clock ticks since boot
    bool operator==(const Process &) const = default;
};
[[nodiscard]] inline size_t qHash(const Process &process, size_t seed = 0) noexcept
{
    return qHashMulti(seed, process.pid, process.startTime);
}
/// Whether the process still runs. Reads one small file of the kernel.
[[nodiscard]] bool isRunning(const Process &process);

struct Facts {
    /// The process, then its parents within the same application unit. Empty
    /// when nothing is known: the process is gone, or it cannot be told
    /// whether it is sandboxed.
    QList<Process> lineage;
    QStringList unitIds; ///< desktop entry names its systemd unit can stand for, best first
    QString sandbox; ///< desktop entry name of the Flatpak or snap that confines it
    QString program; ///< file name of the executable
    bool operator==(const Facts &) const = default;
};

/// Desktop entry names in the innermost application unit in the text of a
/// /proc/PID/cgroup file, and the path of that unit. A name, not a proof:
/// programs can choose their unit.
struct AppUnit {
    QString path;
    QStringList ids;
    bool operator==(const AppUnit &) const = default;
};
[[nodiscard]] AppUnit parseAppUnit(const QByteArray &cgroup);

/// Application in the text of a /.flatpak-info file.
[[nodiscard]] QString parseFlatpakInfo(const QByteArray &info);
/// Desktop entry name of the snap in an AppArmor label, "" for a label of
/// something else. No value when the label cannot be read.
[[nodiscard]] std::optional<QString> parseSnapLabel(const QByteArray &label);

/// Opens a file inside the process's own mounts, so it can block: not for the
/// GUI thread.
[[nodiscard]] Facts readFacts(int pid);

/**
 * Facts about the processes behind peers (bus connections, audio clients),
 * read once per peer on a worker thread.
 */
class FactsCache : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /// Null until they are read; ready() follows.
    [[nodiscard]] const Facts *find(const QString &peer, int pid);
    /// Forget all peers but these.
    void retain(const QSet<QString> &peers);

Q_SIGNALS:
    void ready();

private:
    struct Entry {
        int pid = 0;
        std::optional<Facts> facts;
    };
    QHash<QString, Entry> m_entries;
    int m_reading = 0;
};

} // namespace krema::process
