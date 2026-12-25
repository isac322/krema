// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "processinfo.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFuture>
#include <QPromise>
#include <QRegularExpression>
#include <QThreadPool>

#include <cerrno>
#include <memory>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace krema::process
{

namespace
{

constexpr qint64 maxFileSize = 64 * 1024;

QByteArray readProcFile(int pid, QLatin1StringView name)
{
    QFile file(u"/proc/%1/%2"_s.arg(pid).arg(name));
    return file.open(QIODevice::ReadOnly) ? file.read(maxFileSize) : QByteArray();
}

struct Stat {
    Process process; ///< pid 0 when it is gone
    int parent = 0;
};

Stat statOf(int pid)
{
    // "pid (comm) state ppid ... starttime ...", the start time being field 22.
    // comm may contain spaces and parentheses.
    const QByteArray stat = readProcFile(pid, "stat"_L1);
    const QList<QByteArray> fields = stat.mid(stat.lastIndexOf(')') + 2).split(' ');
    const quint64 startTime = fields.value(19).toULongLong();
    return startTime == 0 ? Stat{} : Stat{.process = {.pid = pid, .startTime = startTime}, .parent = fields.value(1).toInt()};
}

/// The snap that confines the process, "" if none, no value when unknown.
std::optional<QString> snapOf(int pid)
{
    // Snaps are confined by AppArmor. Without it no process is.
    static const std::optional<bool> appArmor = []() -> std::optional<bool> {
        QFile enabled(u"/sys/module/apparmor/parameters/enabled"_s);
        if (enabled.open(QIODevice::ReadOnly)) {
            return enabled.read(1) == "Y";
        }
        return !enabled.exists() && QFile::exists(u"/sys/module"_s) ? std::optional(false) : std::nullopt;
    }();
    if (!appArmor) {
        return std::nullopt;
    }
    if (!*appArmor) {
        return QString();
    }
    const QByteArray label = readProcFile(pid, "attr/apparmor/current"_L1);
    // Kernels before 5.8 have only the file that all security modules share.
    return parseSnapLabel(label.isEmpty() ? readProcFile(pid, "attr/current"_L1) : label);
}

/// Undo systemd's escaping of unit names ("\x2d").
QString unescaped(const QString &name)
{
    static const QRegularExpression escape(u"\\\\x([0-9a-f]{2})"_s);
    QByteArray result;
    qsizetype done = 0;
    for (const auto &match : escape.globalMatch(name)) {
        result += QStringView(name).sliced(done, match.capturedStart() - done).toUtf8();
        result += static_cast<char>(match.capturedView(1).toInt(nullptr, 16));
        done = match.capturedEnd();
    }
    return QString::fromUtf8(result + QStringView(name).sliced(done).toUtf8());
}

/// Follows the XDG desktop environment rules for unit names, Flatpak and snapd.
QStringList idsOfUnit(const QString &unit)
{
    // snap.PACKAGE.APP-UUID.scope or snap.PACKAGE.APP.UUID.scope; the desktop
    // entry of a snap is PACKAGE_APP.
    static const QRegularExpression snap(u"^snap\\.([^.]+)\\.(.+?)(?:[-.][0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12})?\\.(?:scope|service)$"_s);
    if (const auto match = snap.match(unit); match.hasMatch()) {
        return {unescaped(match.captured(1)) + u'_' + unescaped(match.captured(2))};
    }
    // Flatpak, and applications started over D-Bus by their bus name.
    static const QRegularExpression plain(u"^(?:(?:app-)?flatpak-(.+)-\\d+\\.scope|dbus-:[\\d.]+-(.+)@\\d+\\.service)$"_s);
    if (const auto match = plain.match(unit); match.hasMatch()) {
        return {unescaped(match.captured(1) + match.captured(2))};
    }
    // app[-LAUNCHER]-ID-RANDOM.scope and app[-LAUNCHER]-ID[@RANDOM].service
    static const QRegularExpression app(u"^app-(?:(.+)-[^-]+\\.scope|([^@]+)(?:@[^@]*)?\\.service)$"_s);
    if (const auto match = app.match(unit); match.hasMatch()) {
        const QString name = match.captured(1) + match.captured(2);
        // Some launchers do not escape the hyphens of the ID, so the whole
        // name comes before the part behind a launcher.
        QStringList ids{unescaped(name)};
        if (const qsizetype hyphen = name.lastIndexOf(u'-'); hyphen >= 0) {
            ids.append(unescaped(name.sliced(hyphen + 1)));
        }
        return ids;
    }
    return {};
}

/// The Flatpak or snap that confines the process, "" if none. No value when it
/// cannot be told; such a process must not pass for an unconfined one.
std::optional<QString> sandboxOf(int pid)
{
    const int root = open(qPrintable(u"/proc/%1/root"_s.arg(pid)), O_PATH | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) {
        return std::nullopt;
    }
    const int info = openat(root, ".flatpak-info", O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    const bool none = info < 0 && errno == ENOENT;
    close(root);
    if (none) {
        return snapOf(pid);
    }
    if (info < 0) {
        return std::nullopt;
    }
    struct stat status{};
    QFile file;
    if (fstat(info, &status) != 0 || !S_ISREG(status.st_mode) || !file.open(info, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        close(info);
        return std::nullopt;
    }
    const QString app = parseFlatpakInfo(file.read(maxFileSize));
    return app.isEmpty() ? std::nullopt : std::optional(app);
}

} // namespace

bool isRunning(const Process &process)
{
    return process.pid > 0 && statOf(process.pid).process == process;
}

AppUnit parseAppUnit(const QByteArray &cgroup)
{
    QString path;
    for (const QByteArray &line : cgroup.split('\n')) {
        if (line.startsWith("0::")) {
            path = QString::fromUtf8(line.sliced(3));
        }
    }
    // Units nest: a terminal has a unit of its own for every tab.
    for (qsizetype end = path.size(); end > 0;) {
        const qsizetype start = path.lastIndexOf(u'/', end - 1) + 1;
        if (const QStringList ids = idsOfUnit(path.sliced(start, end - start)); !ids.isEmpty()) {
            return {.path = path.first(end), .ids = ids};
        }
        end = start - 1;
    }
    return {};
}

QString parseFlatpakInfo(const QByteArray &info)
{
    bool application = false;
    for (const QByteArray &line : info.split('\n')) {
        if (line.startsWith('[')) {
            application = line.trimmed() == "[Application]";
        } else if (application && line.startsWith("name=")) {
            return QString::fromUtf8(line.sliced(5).trimmed());
        }
    }
    return {};
}

std::optional<QString> parseSnapLabel(const QByteArray &label)
{
    // "snap.PACKAGE.APP (enforce)", or "unconfined" without a mode.
    const QByteArray name = label.split(' ').constFirst().trimmed();
    if (name.isEmpty()) {
        return std::nullopt;
    }
    if (!name.startsWith("snap.")) {
        return QString();
    }
    const qsizetype dot = name.indexOf('.', 5);
    return dot > 5 ? std::optional(QString::fromUtf8(name.sliced(5, dot - 5) + '_' + name.sliced(dot + 1))) : std::nullopt;
}

Facts readFacts(int pid)
{
    // Inside a sandbox /proc numbers other processes than the bus does.
    static const bool sandboxed = QFile::exists(u"/.flatpak-info"_s);
    if (pid <= 1 || sandboxed) {
        return {};
    }
    Stat current = statOf(pid);
    const auto sandbox = sandboxOf(pid);
    if (current.process.pid == 0 || !sandbox) {
        return {};
    }
    const AppUnit unit = parseAppUnit(readProcFile(pid, "cgroup"_L1));
    // The kernel marks a program that was upgraded while it runs.
    QString program = QFileInfo(QFile::symLinkTarget(u"/proc/%1/exe"_s.arg(pid))).fileName();
    if (program.endsWith(" (deleted)"_L1)) {
        program.chop(10);
    }
    Facts facts{.lineage = {current.process}, .unitIds = unit.ids, .sandbox = *sandbox, .program = program};
    constexpr int maxDepth = 16;
    while (facts.lineage.size() < maxDepth) {
        const Stat parent = statOf(current.parent);
        // A parent is older; a younger process only got the ID of one that is gone.
        if (parent.process.pid <= 1 || parent.process.startTime > current.process.startTime) {
            break;
        }
        // In another unit: that application started this one. So did the dock.
        if (parent.process.pid == QCoreApplication::applicationPid() || parseAppUnit(readProcFile(parent.process.pid, "cgroup"_L1)).path != unit.path) {
            break;
        }
        facts.lineage.append(parent.process);
        current = parent;
    }
    // All of this is about the process it started with.
    if (!isRunning(facts.lineage.constFirst())) {
        return {};
    }
    return facts;
}

const Facts *FactsCache::find(const QString &peer, int pid)
{
    const auto it = m_entries.constFind(peer);
    if (it != m_entries.cend() && it->pid == pid) {
        return it->facts ? &*it->facts : nullptr;
    }
    // Never destroyed, because that would wait for a reader that is stuck.
    static auto *pool = [] {
        auto *threads = new QThreadPool;
        threads->setMaxThreadCount(2);
        return threads;
    }();
    constexpr int maxReading = 64;
    if (m_reading >= maxReading) {
        return nullptr; // asked again after ready()
    }
    ++m_reading;
    m_entries.insert(peer, {.pid = pid, .facts = {}});
    const auto promise = std::make_shared<QPromise<Facts>>();
    promise->future().then(this, [this, peer, pid](const Facts &facts) {
        --m_reading;
        if (const auto it = m_entries.find(peer); it != m_entries.end() && it->pid == pid) {
            it->facts = facts;
        }
        Q_EMIT ready();
    });
    pool->start([promise, pid] {
        promise->start();
        promise->addResult(readFacts(pid));
        promise->finish();
    });
    return nullptr;
}

void FactsCache::retain(const QSet<QString> &peers)
{
    m_entries.removeIf([&peers](const auto &entry) {
        return !peers.contains(entry.key());
    });
}

} // namespace krema::process

#include "moc_processinfo.cpp"
