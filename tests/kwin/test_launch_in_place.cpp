// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// A window started for a pinned launcher must take that launcher's place in
// the real TaskManager -> DockModel order, in both zone modes. Plasma 6.8's
// libtaskmanager appends such a window at the end under manual sorting
// (plasma-workspace 4a513cce1), so DockModel restores the launcher slot. An
// explicit reorder made while that repair is pending must not be undone.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "fakepointer.h"
#include "models/dockmodel.h"
#include "models/recentapps.h"

#include <LayerShellQt/Window>

#include <wayland-client.h>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMainWindow>
#include <QMouseEvent>
#include <QProcess>
#include <QRect>
#include <QRegion>
#include <QScopeGuard>
#include <QScreen>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QStringList>
#include <QTest>
#include <QWindow>
#include <QtGui/qguiapplication_platform.h>

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace
{

using krema::test::kTimeoutMs;
// WaylandStartupTasksModel's unchanged default startup-feedback lifetime.
constexpr int kStartupFeedbackLifetimeMs = 5000;
QMainWindow *g_launcherSurface = nullptr;
QRect g_launcherClickRect;
krema::test::FakePointer *g_pointer = nullptr;
const QStringList kAppIds{QStringLiteral("krema-inplace-a"), QStringLiteral("krema-inplace-b"), QStringLiteral("krema-inplace-c")};

krema::DockModel &model()
{
    // Keep the model alive until process exit. KWin's model owns Wayland-side
    // objects whose teardown order is not useful to this integration test.
    static auto *instance = new krema::DockModel;
    return *instance;
}

krema::test::FakePointer &pointer()
{
    Q_ASSERT(g_pointer);
    return *g_pointer;
}

QString launcher(const QString &appId)
{
    return QStringLiteral("applications:%1.desktop").arg(appId);
}

QString title(const QString &appId)
{
    return appId + QStringLiteral("-window");
}

// Row order as "L<n>" for pinned launcher n, "W<n>" for a window task backed
// by launcher n, and "W-1" for any other window task.
QStringList layout()
{
    auto *tasks = model().tasksModel();
    QStringList rows;
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex index = tasks->index(row, 0);
        const int position = model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl());
        const bool isLauncher = index.data(krema::tasks::roles().IsLauncher).toBool();
        rows.append((isLauncher ? QStringLiteral("L") : QStringLiteral("W")) + QString::number(position));
    }
    return rows;
}

bool reaches(const QStringList &expected)
{
    // The fix runs in a deferred pass; the order must also stay put.
    const bool reached = QTest::qWaitFor([&expected] { return layout() == expected; }, kTimeoutMs);
    if (reached) {
        QTest::qWait(500);
    }
    const QStringList actual = layout();
    UNSCOPED_INFO("expected " << expected.join(QLatin1Char(' ')).toStdString() << ", have " << actual.join(QLatin1Char(' ')).toStdString());
    return actual == expected;
}

QString execArgument(QString argument);

QString startupSocketPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/krema-start-")
        + QString::number(QCoreApplication::applicationPid());
}

bool installDesktopEntries()
{
    // Install once, before the task model exists. The Exec and socket remain
    // identical across cases, so no live KService/KSycoca registry is replaced.
    static const bool installed = [] {
        // Unpinned windows also need distinct desktop identities; otherwise
        // libtaskmanager resolves both to the test binary and groups them.
        const QStringList appIds = kAppIds
            + QStringList{QStringLiteral("krema-inplace-unpinned"), QStringLiteral("krema-inplace-unpinned-u"), QStringLiteral("krema-inplace-unpinned-v")};
        for (const QString &appId : appIds) {
            const QString path =
                QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications/") + appId + QStringLiteral(".desktop");
            if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
                return false;
            }
            QFile desktop(path);
            if (!desktop.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                return false;
            }
            const bool pinned = kAppIds.contains(appId);
            QString exec = execArgument(QCoreApplication::applicationFilePath()) + (pinned ? QStringLiteral(" --startup-child ") : QStringLiteral(" --child "))
                + execArgument(appId) + QLatin1Char(' ') + execArgument(title(appId));
            if (pinned) {
                exec += QLatin1Char(' ') + execArgument(startupSocketPath());
            }
            const QByteArray contents = QStringLiteral(
                                            "[Desktop Entry]\nType=Application\nName=%1\nExec=%2\n"
                                            "Icon=utilities-terminal\nStartupNotify=true\nStartupWMClass=%1\n")
                                            .arg(appId, exec)
                                            .toUtf8();
            if (desktop.write(contents) != contents.size()) {
                return false;
            }
        }
        // Web apps and others whose window class is not the name of their entry.
        QFile web(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications/org.example.Web-w.desktop"));
        if (!web.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || web.write("[Desktop Entry]\nType=Application\nName=Web\nExec=true\nStartupWMClass=crx_krema\n") < 0) {
            return false;
        }
        web.close();
        return QProcess::execute(QStringLiteral("kbuildsycoca6"), {}) == 0;
    }();
    return installed;
}

class Children
{
public:
    ~Children()
    {
        for (const auto &process : m_processes) {
            process->kill();
            process->waitForFinished(kTimeoutMs);
        }
    }

    /// Close the window of the @p index-th app started.
    void close(std::size_t index)
    {
        m_processes.at(index)->kill();
    }

    bool start(const QString &appId)
    {
        auto process = std::make_unique<QProcess>();
        process->start(QCoreApplication::applicationFilePath(), {QStringLiteral("--child"), appId, title(appId)});
        const bool started = process->waitForStarted(kTimeoutMs);
        m_processes.push_back(std::move(process));
        return started;
    }

private:
    std::vector<std::unique_ptr<QProcess>> m_processes;
};

void configure(bool separate)
{
    model().setSeparateLaunchers(separate);
    model().setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1]), launcher(kAppIds[2])});
}

int childMain(int argc, char **argv)
{
    const QString appId = QString::fromLocal8Bit(argv[2]);
    QGuiApplication::setDesktopFileName(appId);
    QApplication application(argc, argv);
    QMainWindow window;
    window.setWindowTitle(QString::fromLocal8Bit(argv[3]));
    window.resize(240, 180);
    window.show();
    return application.exec();
}

// Runs a callback when it receives a posted QEvent::User.
class PostedMove : public QObject
{
public:
    explicit PostedMove(std::function<void()> callback)
        : m_callback(std::move(callback))
    {
    }

    void post()
    {
        if (!m_posted) {
            m_posted = true;
            QCoreApplication::postEvent(this, new QEvent(QEvent::User), Qt::HighEventPriority);
        }
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::User) {
            m_posted = false;
            m_callback();
            return true;
        }
        return QObject::event(event);
    }

private:
    std::function<void()> m_callback;
    bool m_posted = false;
};

// Blocking IPC deliberately leaves the parent's Qt event loop untouched:
// startup completion and window insertion arrive before the queued repair.
bool socketReady(int fd, short events, QElapsedTimer &deadline)
{
    while (deadline.elapsed() < kTimeoutMs) {
        pollfd descriptor{fd, events, 0};
        const int result = ::poll(&descriptor, 1, kTimeoutMs - static_cast<int>(deadline.elapsed()));
        if (result > 0) {
            return (descriptor.revents & events) != 0;
        }
        if (result < 0 && errno == EINTR) {
            continue;
        }
        return false;
    }
    return false;
}

bool sendLine(int fd, const QByteArray &line)
{
    QElapsedTimer deadline;
    deadline.start();
    qsizetype written = 0;
    while (written < line.size()) {
        if (!socketReady(fd, POLLOUT, deadline)) {
            return false;
        }
        const ssize_t count = ::send(fd, line.constData() + written, line.size() - written, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (count > 0) {
            written += count;
        } else if (count < 0 && (errno == EINTR || errno == EAGAIN)) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

QByteArray receiveLine(int fd)
{
    QElapsedTimer deadline;
    deadline.start();
    QByteArray line;
    while (line.size() < 128 && socketReady(fd, POLLIN, deadline)) {
        char byte;
        const ssize_t count = ::recv(fd, &byte, 1, MSG_DONTWAIT);
        if (count == 1) {
            if (byte == '\n') {
                return line;
            }
            line.append(byte);
        } else if (count < 0 && (errno == EINTR || errno == EAGAIN)) {
            continue;
        } else {
            break;
        }
    }
    return {};
}

QString execArgument(QString argument)
{
    // General desktop-entry unescaping precedes the separate Exec parser.
    argument.replace(QLatin1Char('%'), QStringLiteral("%%"));
    argument.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    argument.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    argument.replace(QLatin1Char('`'), QStringLiteral("\\`"));
    argument.replace(QLatin1Char('$'), QStringLiteral("\\$"));
    argument.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    return QLatin1Char('"') + argument + QLatin1Char('"');
}

class StartupChildren : public QObject
{
public:
    StartupChildren()
        : m_path(startupSocketPath())
    {
        qApp->installEventFilter(this);
        const QByteArray path = QFile::encodeName(m_path);
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        if (path.size() >= static_cast<qsizetype>(sizeof(address.sun_path))) {
            return;
        }
        std::memcpy(address.sun_path, path.constData(), path.size() + 1);
        m_server = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (m_server < 0) {
            return;
        }
        if (::bind(m_server, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
            ::close(m_server);
            m_server = -1;
            return;
        }
        m_bound = true;
        m_listening = ::listen(m_server, 4) == 0;
    }

    ~StartupChildren()
    {
        qApp->removeEventFilter(this);
        // KIO owns these processes. SO_PEERCRED identifies the actual child,
        // not an intermediate launcher PID. POLLHUP marks an exited peer.
        for (const Peer &peer : m_peers) {
            pollfd descriptor{peer.fd, POLLIN, 0};
            const int result = ::poll(&descriptor, 1, 0);
            if (result >= 0 && !(descriptor.revents & (POLLHUP | POLLERR | POLLNVAL))) {
                ::kill(peer.pid, SIGTERM);
            }
            QElapsedTimer deadline;
            deadline.start();
            while (socketReady(peer.fd, POLLIN, deadline)) {
                char bytes[128];
                if (::recv(peer.fd, bytes, sizeof(bytes), MSG_DONTWAIT) <= 0) {
                    break;
                }
            }
            ::close(peer.fd);
        }
        if (m_server >= 0) {
            ::close(m_server);
        }
        if (m_bound) {
            ::unlink(QFile::encodeName(m_path).constData());
        }
    }

    StartupChildren(const StartupChildren &) = delete;
    StartupChildren &operator=(const StartupChildren &) = delete;

    bool install() const
    {
        return m_listening && installDesktopEntries();
    }

    bool start(int launcherPosition)
    {
        m_startFailure.clear();
        if (!g_launcherSurface || !g_launcherSurface->windowHandle()) {
            return failStart(QStringLiteral("requesting-surface"));
        }
        if (!pointer().isValid()) {
            return failStart(QStringLiteral("fake-input-device"));
        }
        if (g_launcherClickRect.isEmpty()) {
            return failStart(QStringLiteral("requesting-surface-click-rect"));
        }
        m_pendingPosition = launcherPosition;
        m_pressed = false;
        m_requestIssued = false;
        m_inputTimer.start();
        m_startupObserved.invalidate();
        pointer().moveTo(g_launcherClickRect.center());
        pointer().click();
        if (!QTest::qWaitFor(
                [this] {
                    return m_pendingPosition < 0;
                },
                kTimeoutMs)) {
            m_pendingPosition = -1;
            return failStart(QStringLiteral("actual-spontaneous-input"));
        }
        if (!m_requestIssued) {
            return false;
        }
        if (!QTest::qWaitFor(
                [this] {
                    pollfd descriptor{m_server, POLLIN, 0};
                    return ::poll(&descriptor, 1, 0) > 0 && (descriptor.revents & POLLIN);
                },
                kTimeoutMs)) {
            return failStart(QStringLiteral("child-connection-wait"));
        }
        const int fd = ::accept4(m_server, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            const int error = errno;
            return failStart(QStringLiteral("child-accept"), error);
        }
        ucred credentials{};
        socklen_t length = sizeof(credentials);
        if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &length) != 0) {
            const int error = errno;
            ::close(fd);
            return failStart(QStringLiteral("child-peer-credentials"), error);
        }
        if (credentials.uid != ::getuid() || credentials.pid <= 0 || credentials.pid == ::getpid()) {
            ::close(fd);
            return failStart(QStringLiteral("child-peer-identity"));
        }
        m_peers.push_back({fd, credentials.pid});
        const QByteArray ready = receiveLine(fd);
        const bool tokenPresent = ready.endsWith(" TOKEN 1");
        if (ready != QByteArray("READY ") + QByteArray::number(credentials.pid) + " TOKEN 1") {
            return failStart(QStringLiteral("child-ready-handshake (token present=%1)").arg(tokenPresent));
        }
        return true;
    }

    const QString &startFailure() const
    {
        return m_startFailure;
    }

    void noteStartupObserved()
    {
        m_startupObserved.start();
    }

    bool release(bool completingStartup = false)
    {
        if (m_peers.empty()) {
            return false;
        }
        const Peer &peer = m_peers.back();
        if (!sendLine(peer.fd, QByteArray("RELEASE\n"))) {
            return false;
        }
        const QByteArray mapped = receiveLine(peer.fd);
        UNSCOPED_INFO("compositor map ACK: " << mapped.toStdString());
        if (completingStartup) {
            if (!m_startupObserved.isValid()) {
                UNSCOPED_INFO("startup fixture failure: no startup observation preceded release");
                return false;
            }
            const qint64 observationToMap = m_startupObserved.elapsed();
            const qint64 launchToMap = m_launchTime.elapsed();
            UNSCOPED_INFO("startup observation -> map ACK: " << observationToMap << "ms; launch -> map ACK: " << launchToMap << "ms");
            if (launchToMap >= kStartupFeedbackLifetimeMs) {
                UNSCOPED_INFO("startup fixture failure: mapping did not complete inside the unchanged 5s startup lifetime");
                return false;
            }
        }
        return mapped == QByteArray("MAPPED ") + QByteArray::number(peer.pid);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_pendingPosition < 0) {
            return false;
        }
        const bool target = g_launcherSurface && watched == g_launcherSurface->windowHandle();
        const auto cancel = [this](const QString &stage) {
            m_pendingPosition = -1;
            m_pressed = false;
            failStart(stage);
        };
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseMove) {
            if (!event->spontaneous()) {
                return false;
            }
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const bool hit = target && g_launcherClickRect.contains(mouse->globalPosition().toPoint());
            if (event->type() == QEvent::MouseButtonPress) {
                if (!hit || mouse->button() != Qt::LeftButton || mouse->buttons() != Qt::LeftButton || m_pressed) {
                    cancel(QStringLiteral("actual-left-press-target"));
                    return false;
                }
                m_pressed = true;
                m_pressPosition = mouse->globalPosition().toPoint();
                return true;
            }
            if (event->type() == QEvent::MouseMove) {
                if (m_pressed && (!hit || (mouse->globalPosition().toPoint() - m_pressPosition).manhattanLength() >= QApplication::startDragDistance())) {
                    cancel(QStringLiteral("actual-click-drag"));
                }
                return false;
            }
            if (!hit || !m_pressed || mouse->button() != Qt::LeftButton || mouse->buttons() != Qt::NoButton
                || (mouse->globalPosition().toPoint() - m_pressPosition).manhattanLength() >= QApplication::startDragDistance()) {
                cancel(QStringLiteral("actual-paired-release-target"));
                return false;
            }
            const int position = m_pendingPosition;
            m_pendingPosition = -1;
            m_pressed = false;
            if (m_inputTimer.elapsed() >= kTimeoutMs) {
                failStart(QStringLiteral("actual-input-deadline"));
                return true;
            }
            // Resolve the current row at delivery, then request from the real
            // release callback while Qt still has this native input context.
            auto *tasks = model().tasksModel();
            for (int row = 0; row < tasks->rowCount(); ++row) {
                const QModelIndex index = tasks->index(row, 0);
                if (model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl()) == position) {
                    m_requestIssued = true;
                    m_launchTime.start();
                    model().tasks().requestNewInstance(index);
                    return true;
                }
            }
            failStart(QStringLiteral("launcher-index"));
            return true;
        }
        if (target && m_pressed && (event->type() == QEvent::Leave || event->type() == QEvent::Hide || event->type() == QEvent::UngrabMouse)) {
            cancel(QStringLiteral("actual-click-cancelled"));
        }
        return false;
    }

private:
    bool failStart(const QString &stage, int systemError = 0)
    {
        m_startFailure = stage;
        if (systemError != 0) {
            m_startFailure += QStringLiteral(" errno=%1 (%2)").arg(systemError).arg(QString::fromLocal8Bit(std::strerror(systemError)));
        }
        return false;
    }

    struct Peer {
        int fd;
        pid_t pid;
    };
    QString m_path;
    QString m_startFailure;
    int m_server = -1;
    bool m_bound = false;
    bool m_listening = false;
    std::vector<Peer> m_peers;
    int m_pendingPosition = -1;
    bool m_pressed = false;
    bool m_requestIssued = false;
    QPoint m_pressPosition;
    QElapsedTimer m_inputTimer;
    QElapsedTimer m_launchTime;
    QElapsedTimer m_startupObserved;
};

int startupChildMain(int argc, char **argv)
{
    // QtWayland uses the token when the child window requests activation.
    // Report only its presence, never its value: it is a bearer capability.
    const bool tokenPresent = !qgetenv("XDG_ACTIVATION_TOKEN").isEmpty();
    QGuiApplication::setDesktopFileName(QString::fromLocal8Bit(argv[2]));
    QApplication application(argc, argv);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const QByteArray path = QFile::encodeName(QString::fromLocal8Bit(argv[4]));
    if (path.size() >= static_cast<qsizetype>(sizeof(address.sun_path))) {
        return 3;
    }
    std::memcpy(address.sun_path, path.constData(), path.size() + 1);
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return 3;
    }
    const auto closeSocket = qScopeGuard([fd] {
        ::close(fd);
    });
    if (::connect(fd, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0
        || !sendLine(fd, QByteArray("READY ") + QByteArray::number(::getpid()) + " TOKEN " + QByteArray::number(tokenPresent) + '\n')
        || receiveLine(fd) != QByteArray("RELEASE")) {
        return 3;
    }
    QMainWindow window;
    window.setWindowTitle(QString::fromLocal8Bit(argv[3]));
    window.resize(240, 180);
    window.show();
    if (!QTest::qWaitFor(
            [&window] {
                return window.windowHandle() && window.windowHandle()->isExposed();
            },
            kTimeoutMs)) {
        return 4;
    }
    // Configure/exposure precedes the first buffer. Repaint commits that buffer,
    // then sync flushes native requests before the parent unblocks.
    window.repaint();
    QGuiApplication::sync();
    if (!sendLine(fd, QByteArray("MAPPED ") + QByteArray::number(::getpid()) + '\n')) {
        return 4;
    }
    QSocketNotifier disconnected(fd, QSocketNotifier::Read);
    QObject::connect(&disconnected, &QSocketNotifier::activated, &application, [&] {
        char byte;
        if (::recv(fd, &byte, 1, MSG_DONTWAIT) == 0) {
            application.quit();
        }
    });
    return application.exec();
}

bool settleEvents()
{
    bool settled = false;
    PostedMove fence([&settled] {
        settled = true;
    });
    QCoreApplication::postEvent(&fence, new QEvent(QEvent::User));
    return QTest::qWaitFor(
        [&settled] {
            return settled;
        },
        kTimeoutMs);
}

/// Whether @p reached becomes true and still is once everything that was on its
/// way then has arrived, such as the end of a window whose launcher is back.
bool settles(const std::function<bool()> &reached)
{
    QElapsedTimer waited;
    waited.start();
    while (waited.elapsed() < kTimeoutMs && QTest::qWaitFor(reached, kTimeoutMs) && settleEvents()) {
        if (reached()) {
            return true;
        }
    }
    return false;
}

bool settles(const std::function<QString()> &order, const QString &expected)
{
    const bool settled = settles([&] {
        return order() == expected;
    });
    if (!settled) {
        WARN("expected " << expected.toStdString() << ", have " << order().toStdString());
    }
    return settled;
}

bool awaitLayout(const QStringList &expected)
{
    return settles(
        [] {
            return layout().join(QLatin1Char(' '));
        },
        expected.join(QLatin1Char(' ')));
}

int windowRows(krema::DockModel &dock = model())
{
    auto *tasks = dock.tasksModel();
    int count = 0;
    for (int row = 0; row < tasks->rowCount(); ++row) {
        count += tasks->index(row, 0).data(krema::tasks::roles().IsWindow).toBool();
    }
    return count;
}

bool startupAtFirstSlot()
{
    auto *tasks = model().tasksModel();
    if (tasks->rowCount() == 0) {
        return false;
    }
    const QModelIndex index = tasks->index(0, 0);
    return model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl()) == 0
        && index.data(krema::tasks::roles().IsStartup).toBool() && !index.data(krema::tasks::roles().IsLauncher).toBool()
        && !index.data(krema::tasks::roles().IsWindow).toBool() && index.data(krema::tasks::roles().WinIdList).toList().isEmpty();
}

int groupedWindows(int launcherPosition)
{
    auto *tasks = model().tasksModel();
    for (int row = 0; row < tasks->rowCount(); ++row) {
        const QModelIndex index = tasks->index(row, 0);
        if (model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl()) == launcherPosition
            && index.data(krema::tasks::roles().IsWindow).toBool()) {
            return index.data(krema::tasks::roles().IsGroupParent).toBool() ? tasks->rowCount(index) : 1;
        }
    }
    return 0;
}

class TransitionTrace : public QObject
{
public:
    TransitionTrace()
        : m_capture([this] {
            capture();
        })
    {
        auto *tasks = model().tasksModel();
        // Proxy signals can fire while their source is still inserting or
        // invalidating cached services. Never query data() on that stack.
        const auto record = [this](const QString &event) {
            m_rows.append(event);
            m_capture.post();
        };
        QObject::connect(tasks, &QAbstractItemModel::rowsInserted, this, [record](const QModelIndex &, int first, int last) {
            record(QStringLiteral("rowsInserted %1-%2").arg(first).arg(last));
        });
        QObject::connect(tasks, &QAbstractItemModel::rowsRemoved, this, [record](const QModelIndex &, int first, int last) {
            record(QStringLiteral("rowsRemoved %1-%2").arg(first).arg(last));
        });
        QObject::connect(tasks, &QAbstractItemModel::rowsMoved, this, [record] {
            record(QStringLiteral("rowsMoved"));
        });
        QObject::connect(tasks, &QAbstractItemModel::layoutChanged, this, [record] {
            record(QStringLiteral("layoutChanged"));
        });
        QObject::connect(tasks, &QAbstractItemModel::dataChanged, this, [record] {
            record(QStringLiteral("dataChanged"));
        });
        capture();
    }

    QString describe() const
    {
        return m_rows.join(QLatin1Char('\n'));
    }

    bool sawStartup(int launcherPosition) const
    {
        return m_startupLaunchers.contains(launcherPosition);
    }

    QString currentRows()
    {
        capture();
        return m_rows.constLast();
    }

private:
    void capture()
    {
        auto *tasks = model().tasksModel();
        QStringList rows;
        for (int row = 0; row < tasks->rowCount(); ++row) {
            const QModelIndex index = tasks->index(row, 0);
            const int position = model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl());
            const bool startup = index.data(krema::tasks::roles().IsStartup).toBool();
            if (startup && !m_startupLaunchers.contains(position)) {
                m_startupLaunchers.append(position);
            }
            rows.append(QStringLiteral("%1:p%2/L%3/S%4/W%5/ids%6/app=%7")
                            .arg(row)
                            .arg(position)
                            .arg(index.data(krema::tasks::roles().IsLauncher).toBool())
                            .arg(startup)
                            .arg(index.data(krema::tasks::roles().IsWindow).toBool())
                            .arg(index.data(krema::tasks::roles().WinIdList).toList().size())
                            .arg(index.data(krema::tasks::roles().AppId).toString()));
        }
        m_rows.append(QStringLiteral("rows: ") + rows.join(QLatin1Char(' ')));
    }

    QStringList m_rows;
    QList<int> m_startupLaunchers;
    PostedMove m_capture;
};

void requireStartupChild(StartupChildren &children, int launcherPosition, TransitionTrace &trace)
{
    const bool started = children.start(launcherPosition);
    const QString rows = trace.currentRows();
    INFO("startup fixture prerequisite: launched child connected with an activation token present");
    INFO("startup fixture failure stage: " << children.startFailure().toStdString());
    INFO("current rows: " << rows.toStdString() << "\nstartup trace:\n" << trace.describe().toStdString());
    REQUIRE(started);
}

void requireSettledStartup(StartupChildren &children, TransitionTrace &trace)
{
    // No startup observation means fixture failure, not a window-only pass.
    const bool reached = QTest::qWaitFor(startupAtFirstSlot, kTimeoutMs);
    const QString rows = trace.currentRows();
    INFO("startup prerequisite: " << (trace.sawStartup(0) ? "startup observed; require its pinned slot" : "fixture failure: no real startup row observed"));
    INFO("current rows: " << rows.toStdString() << "\nstartup trace:\n" << trace.describe().toStdString());
    REQUIRE(reached);
    children.noteStartupObserved();
    REQUIRE(settleEvents());
    REQUIRE(startupAtFirstSlot());
    REQUIRE(layout() == QStringList{QStringLiteral("W0"), QStringLiteral("L1"), QStringLiteral("L2")});
}

} // namespace

TEST_CASE("Started tasks replace their pinned launchers in place", "[launch-in-place]")
{
    REQUIRE(installDesktopEntries());

    for (const bool separate : {false, true}) {
        INFO("separate launchers: " << separate);
        configure(separate);
        REQUIRE(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
        {
            Children children;
            // Middle launcher: the task lands between the two cold launchers.
            REQUIRE(children.start(kAppIds[1]));
            CHECK(reaches({QStringLiteral("L0"), QStringLiteral("W1"), QStringLiteral("L2")}));

            // First launcher: the task takes row 0 ahead of the running task.
            REQUIRE(children.start(kAppIds[0]));
            CHECK(reaches({QStringLiteral("W0"), QStringLiteral("W1"), QStringLiteral("L2")}));

            // Last launcher: anchored to the task that replaced launcher 1.
            REQUIRE(children.start(kAppIds[2]));
            CHECK(reaches({QStringLiteral("W0"), QStringLiteral("W1"), QStringLiteral("W2")}));
        }
        // Children are gone: every launcher must return before the next mode.
        REQUIRE(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    }
}

TEST_CASE("Grouped tasks preserve pinned launcher slots", "[launch-in-place]")
{
    REQUIRE(installDesktopEntries());
    configure(true);
    REQUIRE(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));

    const QString desktopAppId = kAppIds[0] + QStringLiteral(".desktop");
    auto groupedChildCount = [&desktopAppId] {
        auto *tasks = model().tasksModel();
        for (int row = 0; row < tasks->rowCount(); ++row) {
            const QModelIndex index = tasks->index(row, 0);
            const QString appId = index.data(krema::tasks::roles().AppId).toString();
            if ((appId != kAppIds[0] && appId != desktopAppId) || index.data(krema::tasks::roles().IsLauncher).toBool()) {
                continue;
            }
            return tasks->rowCount(index);
        }
        return 0;
    };

    for (const int windowCount : {2, 3}) {
        INFO("grouped window count: " << windowCount);
        const auto restoreLayout = qScopeGuard([] {
            reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")});
        });
        {
            Children children;
            for (int window = 0; window < windowCount; ++window) {
                REQUIRE(children.start(kAppIds[0]));
            }
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return groupedChildCount() == windowCount;
                },
                kTimeoutMs));
            CHECK(reaches({QStringLiteral("W0"), QStringLiteral("L1"), QStringLiteral("L2")}));

            REQUIRE(children.start(kAppIds[1]));
            CHECK(reaches({QStringLiteral("W0"), QStringLiteral("W1"), QStringLiteral("L2")}));
        }
        REQUIRE(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    }
}

TEST_CASE("An explicit reorder wins over a pending launcher-slot repair", "[launch-in-place]")
{
    REQUIRE(installDesktopEntries());
    configure(false);
    REQUIRE(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));

    // An unpinned task to reorder: moving it keeps the launcher list as is,
    // so the move does not reset the model behind the pending pass.
    Children children;
    REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned")));
    REQUIRE(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("W-1")}));

    auto *tasks = model().tasksModel();
    // Row of launcher 1's window task while that launcher is hidden, else -1.
    // A startup notification row for the child comes and goes first.
    const auto startedTaskRow = [tasks]() {
        int taskRow = -1;
        for (int row = 0; row < tasks->rowCount(); ++row) {
            const QModelIndex index = tasks->index(row, 0);
            if (model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl()) != 1) {
                continue;
            }
            if (index.data(krema::tasks::roles().IsLauncher).toBool()) {
                return -1;
            }
            if (index.data(krema::tasks::roles().IsWindow).toBool()) {
                taskRow = row;
            }
        }
        return taskRow;
    };

    // The model change that replaces launcher 1 with its task also queues
    // DockModel's launcher-slot pass. A high-priority posted event runs after
    // that change completes but before the queued pass, so the user's move
    // lands while the repair is still pending. Moving the unpinned task
    // right after launcher 0 parts the started task from that launcher,
    // which the stale repair would undo.
    bool posted = false;
    bool movedOk = false;
    QStringList startedLayout;
    QStringList movedLayout;
    PostedMove mover([&] {
        if (posted || startedTaskRow() < 0) {
            return;
        }
        posted = true;
        startedLayout = layout();
        const int unpinnedRow = static_cast<int>(startedLayout.indexOf(QStringLiteral("W-1")));
        movedOk = startedTaskRow() >= 0 && unpinnedRow > 1 && model().moveTask(unpinnedRow, 1);
        movedLayout = layout();
    });
    QObject watcher;
    const auto watch = [&] {
        mover.post();
    };
    QObject::connect(tasks, &QAbstractItemModel::rowsInserted, &watcher, watch);
    QObject::connect(tasks, &QAbstractItemModel::rowsRemoved, &watcher, watch);
    QObject::connect(tasks, &QAbstractItemModel::rowsMoved, &watcher, watch);
    QObject::connect(tasks, &QAbstractItemModel::layoutChanged, &watcher, watch);
    QObject::connect(tasks, &QAbstractItemModel::dataChanged, &watcher, watch);

    REQUIRE(children.start(kAppIds[1]));
    REQUIRE(QTest::qWaitFor([&movedLayout] { return !movedLayout.isEmpty(); }, kTimeoutMs));
    INFO("started " << startedLayout.join(QLatin1Char(' ')).toStdString() << ", moved " << movedLayout.join(QLatin1Char(' ')).toStdString());
    REQUIRE(movedOk);
    REQUIRE(movedLayout.mid(0, 2) == QStringList{QStringLiteral("L0"), QStringLiteral("W-1")});
    CHECK(model().pinnedLaunchers() == QStringList{launcher(kAppIds[0]), launcher(kAppIds[1]), launcher(kAppIds[2])});
    // Plasma 6.7 replaced launcher 1 in place, 6.8 appended its task; either
    // way the order the user made must stand.
    CHECK(reaches(movedLayout));
}

TEST_CASE("A real startup notification retains its pinned slot when its window arrives", "[launch-in-place][startup-regression]")
{
    const QStringList launchers{launcher(kAppIds[0]), launcher(kAppIds[1]), launcher(kAppIds[2])};
    for (const bool separate : {false, true}) {
        INFO("separate launchers: " << separate);
        const auto restoreLayout = qScopeGuard([] {
            CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
            CHECK(windowRows() == 0);
        });
        {
            StartupChildren children;
            REQUIRE(children.install());
            configure(separate);
            REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
            TransitionTrace trace;
            requireStartupChild(children, 0, trace);
            requireSettledStartup(children, trace);

            // The child is still pre-show. Block this process until KWin has
            // exposed its window, batching startup removal and task insertion.
            REQUIRE(children.release(true));
            REQUIRE(QTest::qWaitFor(
                [] {
                    return groupedWindows(0) == 1;
                },
                kTimeoutMs));
            const bool firstInPlace = awaitLayout({QStringLiteral("W0"), QStringLiteral("L1"), QStringLiteral("L2")});
            INFO("real startup -> window trace:\n" << trace.describe().toStdString());
            CHECK(firstInPlace);
            const QModelIndex first = model().tasksModel()->index(0, 0);
            CHECK(first.data(krema::tasks::roles().IsWindow).toBool());
            CHECK_FALSE(first.data(krema::tasks::roles().IsStartup).toBool());
            CHECK_FALSE(first.data(krema::tasks::roles().WinIdList).toList().isEmpty());
            CHECK(model().pinnedLaunchers() == launchers);

            // Real KDE new-instance launches from an already running task
            // must preserve its slot when the group grows to two and three.
            for (const int count : {2, 3}) {
                INFO("real-launch grouped windows: " << count);
                requireStartupChild(children, 0, trace);
                REQUIRE(children.release());
                REQUIRE(QTest::qWaitFor(
                    [count] {
                        return groupedWindows(0) == count;
                    },
                    kTimeoutMs));
                CHECK(awaitLayout({QStringLiteral("W0"), QStringLiteral("L1"), QStringLiteral("L2")}));
            }
            requireStartupChild(children, 1, trace);
            REQUIRE(children.release());
            REQUIRE(QTest::qWaitFor(
                [] {
                    return groupedWindows(1) == 1;
                },
                kTimeoutMs));
            CHECK(awaitLayout({QStringLiteral("W0"), QStringLiteral("W1"), QStringLiteral("L2")}));
            CHECK(model().pinnedLaunchers() == launchers);
        }
        REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
        CHECK(windowRows() == 0);
    }
}

TEST_CASE("Launcher-list setters distinguish pending repair from new pinned intent", "[launch-in-place][startup-regression]")
{
    const QStringList original{launcher(kAppIds[0]), launcher(kAppIds[1]), launcher(kAppIds[2])};
    QStringList requested;
    QStringList expected;
    SECTION("The same launcher list retains the startup anchor")
    {
        requested = original;
        expected = {QStringLiteral("W0"), QStringLiteral("L1"), QStringLiteral("L2")};
    }
    SECTION("A reordered launcher list replaces the old intent")
    {
        requested = {launcher(kAppIds[2]), launcher(kAppIds[0]), launcher(kAppIds[1])};
        expected = {QStringLiteral("L0"), QStringLiteral("W1"), QStringLiteral("L2")};
    }
    SECTION("A changed launcher list replaces the old intent")
    {
        requested = {launcher(kAppIds[2]), launcher(kAppIds[0])};
        expected = {QStringLiteral("L0"), QStringLiteral("W1")};
    }
    const auto restoreLayout = qScopeGuard([&original] {
        model().setPinnedLaunchers(original);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
        CHECK(windowRows() == 0);
    });
    {
        StartupChildren children;
        REQUIRE(children.install());
        configure(false);
        REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
        TransitionTrace trace;
        requireStartupChild(children, 0, trace);
        requireSettledStartup(children, trace);

        bool posted = false;
        bool setterRan = false;
        QObject watcher;
        PostedMove setter([&] {
            if (posted || groupedWindows(0) != 1) {
                return;
            }
            posted = true;
            model().setPinnedLaunchers(requested);
            setterRan = true;
        });
        auto *tasks = model().tasksModel();
        // The high-priority observer runs after source-model mutation and
        // before the queued repair; signal handlers only schedule it.
        const auto watch = [&] {
            setter.post();
        };
        QObject::connect(tasks, &QAbstractItemModel::rowsInserted, &watcher, watch);
        QObject::connect(tasks, &QAbstractItemModel::rowsRemoved, &watcher, watch);
        QObject::connect(tasks, &QAbstractItemModel::layoutChanged, &watcher, watch);
        QObject::connect(tasks, &QAbstractItemModel::dataChanged, &watcher, watch);
        REQUIRE(children.release(true));
        REQUIRE(QTest::qWaitFor(
            [&setterRan] {
                return setterRan;
            },
            kTimeoutMs));
        CHECK(awaitLayout(expected));
        CHECK(model().pinnedLaunchers() == requested);

        model().setPinnedLaunchers(requested);
        CHECK(awaitLayout(expected));
    }
    model().setPinnedLaunchers(original);
    REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    CHECK(windowRows() == 0);
}

TEST_CASE("Real startup replacement preserves mixed-mode unpinned anchors", "[launch-in-place][startup-regression]")
{
    const QString unpinnedU = QStringLiteral("krema-inplace-unpinned-u");
    const QString unpinnedV = QStringLiteral("krema-inplace-unpinned-v");
    const QStringList launchers{launcher(kAppIds[0]), launcher(kAppIds[1])};
    const auto restoreLayout = qScopeGuard([] {
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
        CHECK(windowRows() == 0);
    });
    {
        StartupChildren started;
        REQUIRE(started.install());
        configure(false);
        model().setPinnedLaunchers(launchers);
        REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1")}));
        TransitionTrace trace;
        Children children;
        const auto mixedLayout = [&] {
            QStringList rows = layout();
            auto *tasks = model().tasksModel();
            for (int row = 0; row < tasks->rowCount(); ++row) {
                const QModelIndex index = tasks->index(row, 0);
                QString appId = index.data(krema::tasks::roles().AppId).toString();
                appId.remove(QStringLiteral(".desktop"));
                if (index.data(krema::tasks::roles().IsWindow).toBool() && !index.data(krema::tasks::roles().WinIdList).toList().isEmpty()
                    && appId == unpinnedU) {
                    rows[row] = QStringLiteral("U");
                } else if (index.data(krema::tasks::roles().IsWindow).toBool() && !index.data(krema::tasks::roles().WinIdList).toList().isEmpty()
                           && appId == unpinnedV) {
                    rows[row] = QStringLiteral("V");
                }
            }
            return rows;
        };
        REQUIRE(children.start(unpinnedU));
        const QStringList uOnly{QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("U")};
        const bool uMapped = QTest::qWaitFor(
            [&] {
                return mixedLayout() == uOnly;
            },
            kTimeoutMs);
        INFO("mapped U prerequisite: expected " << uOnly.join(QLatin1Char(' ')).toStdString() << ", actual "
                                                << mixedLayout().join(QLatin1Char(' ')).toStdString());
        REQUIRE(uMapped);
        REQUIRE(settleEvents());
        REQUIRE(mixedLayout() == uOnly);
        REQUIRE(model().moveTask(2, 1));
        REQUIRE(children.start(unpinnedV));

        const QStringList before{QStringLiteral("L0"), QStringLiteral("U"), QStringLiteral("L1"), QStringLiteral("V")};
        const bool mixedPrepared = QTest::qWaitFor(
            [&] {
                return mixedLayout() == before;
            },
            kTimeoutMs);
        const QString mixedRows = trace.currentRows();
        INFO("mixed fixture pre-startup prerequisite: expected " << before.join(QLatin1Char(' ')).toStdString() << ", actual "
                                                                 << mixedLayout().join(QLatin1Char(' ')).toStdString());
        INFO("current rows with resolved AppIds: " << mixedRows.toStdString() << "\nfixture preparation trace:\n" << trace.describe().toStdString());
        REQUIRE(mixedPrepared);
        REQUIRE(settleEvents());
        REQUIRE(mixedLayout() == before);
        // Prepare V's acknowledged activation before clicking the dock-like
        // layer, whose KeyboardInteractivityNone does not request focus.
        auto *tasks = model().tasksModel();
        model().tasks().requestActivate(tasks->index(3, 0));
        auto *waylandApp = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
        REQUIRE(waylandApp);
        wl_display *display = waylandApp->display();
        REQUIRE(display);
        struct ActivationSync {
            wl_callback *callback = nullptr;
            bool done = false;
        } activationSync;
        const auto destroyActivationSync = qScopeGuard([&] {
            if (activationSync.callback) {
                wl_callback_destroy(activationSync.callback);
            }
        });
        static const wl_callback_listener activationSyncListener = {
            .done =
                [](void *data, wl_callback *callback, uint32_t) {
                    auto &sync = *static_cast<ActivationSync *>(data);
                    sync.done = true;
                    wl_callback_destroy(callback);
                    sync.callback = nullptr;
                },
        };
        // V may already be active, but acknowledge its forced activation
        // before the launch gesture to keep setup requests out of that action.
        // This callback inherits Qt's display default queue; Qt flushes and
        // dispatches it on the GUI thread while qWaitFor waits for the ack.
        activationSync.callback = wl_display_sync(display);
        REQUIRE(activationSync.callback);
        REQUIRE(wl_callback_add_listener(activationSync.callback, &activationSyncListener, &activationSync) == 0);
        const bool foreignFocusReady = QTest::qWaitFor(
            [&] {
                return activationSync.done && mixedLayout() == before && tasks->index(3, 0).data(krema::tasks::roles().IsActive).toBool()
                    && !g_launcherSurface->windowHandle()->isActive();
            },
            kTimeoutMs);
        INFO("foreign-focus prerequisite: activation acknowledged=" << activationSync.done
                                                                    << ", V active=" << tasks->index(3, 0).data(krema::tasks::roles().IsActive).toBool()
                                                                    << ", launcher active=" << g_launcherSurface->windowHandle()->isActive());
        REQUIRE(foreignFocusReady);
        requireStartupChild(started, 1, trace);
        const auto startupInPlace = [&] {
            auto *tasks = model().tasksModel();
            if (tasks->rowCount() != 4) {
                return false;
            }
            const QModelIndex index = tasks->index(2, 0);
            return model().tasks().launcherPosition(index.data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl()) == 1
                && index.data(krema::tasks::roles().IsStartup).toBool() && !index.data(krema::tasks::roles().IsWindow).toBool()
                && !index.data(krema::tasks::roles().IsLauncher).toBool() && index.data(krema::tasks::roles().WinIdList).toList().isEmpty();
        };
        const bool startupReached = QTest::qWaitFor(startupInPlace, kTimeoutMs);
        const QString startupRows = trace.currentRows();
        INFO("startup prerequisite: " << (trace.sawStartup(1) ? "startup observed; require its mixed-mode slot"
                                                              : "fixture failure: no real startup row observed"));
        INFO("current rows: " << startupRows.toStdString() << "\nstartup trace:\n" << trace.describe().toStdString());
        REQUIRE(startupReached);
        started.noteStartupObserved();
        REQUIRE(settleEvents());
        REQUIRE(startupInPlace());
        // IsActive is the TaskManager snapshot before RELEASE, not a claim
        // that V keeps seat focus after the new child maps.
        CHECK(tasks->index(3, 0).data(krema::tasks::roles().IsActive).toBool());
        CHECK_FALSE(g_launcherSurface->windowHandle()->isActive());
        REQUIRE(started.release(true));
        const QStringList after{QStringLiteral("L0"), QStringLiteral("U"), QStringLiteral("W1"), QStringLiteral("V")};
        REQUIRE(QTest::qWaitFor(
            [] {
                return groupedWindows(1) == 1;
            },
            kTimeoutMs));
        const bool placed = QTest::qWaitFor(
            [&] {
                return mixedLayout() == after;
            },
            kTimeoutMs);
        REQUIRE(settleEvents());
        INFO("mixed layout: " << mixedLayout().join(QLatin1Char(' ')).toStdString());
        CHECK(placed);
        CHECK(mixedLayout() == after);
        CHECK(model().pinnedLaunchers() == launchers);
    }
    REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1")}));
    CHECK(windowRows() == 0);
}

namespace
{

// layout() with Trash as "T".
QStringList itemLayout()
{
    const QStringList tasks = layout();
    QStringList items;
    for (int index = 0; index < model().items()->rowCount(); ++index) {
        const int row = model().taskRow(index);
        items.append(row < 0 ? QStringLiteral("T") : tasks.value(row));
    }
    return items;
}

bool awaitItems(const QString &expected)
{
    return settles(
        [] {
            return itemLayout().join(QLatin1Char(' '));
        },
        expected);
}

/// reaches() with Trash: the row of a new window can be replaced once more.
bool reachesItems(const QString &expected)
{
    const auto reached = [&expected] {
        return itemLayout().join(QLatin1Char(' ')) == expected;
    };
    if (QTest::qWaitFor(reached, kTimeoutMs)) {
        QTest::qWait(500);
    }
    UNSCOPED_INFO("expected " << expected.toStdString() << ", have " << itemLayout().join(QLatin1Char(' ')).toStdString());
    return reached();
}

/// awaitItems() with @p windows windows. Needed after a start: the row of the
/// startup notification goes away before that of the window comes.
bool awaitWindows(const QString &expected, int windows)
{
    return settles(
        [] {
            return QStringLiteral("%1 with %2 windows").arg(itemLayout().join(QLatin1Char(' '))).arg(windowRows());
        },
        QStringLiteral("%1 with %2 windows").arg(expected).arg(windows));
}

/// KWin activates a new window some time after it has appeared, and then goes to
/// the desktop of that window. Wait for it before showing another desktop.
bool awaitActivation(const QString &appId)
{
    return QTest::qWaitFor(
        [&appId] {
            const auto *tasks = model().tasksModel();
            for (int row = 0; row < tasks->rowCount(); ++row) {
                const QModelIndex task = tasks->index(row, 0);
                if (task.data().toString() == title(appId) && task.data(krema::tasks::roles().IsActive).toBool()) {
                    return true;
                }
            }
            return false;
        },
        kTimeoutMs);
}

} // namespace

TEST_CASE("Trash keeps its place among launchers, windows and restarts", "[launch-in-place][trash]")
{
    const auto cleanup = qScopeGuard([] {
        model().setTrashVisible(false);
        model().setTrashSlot(-1);
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    configure(false);
    REQUIRE(awaitItems(QStringLiteral("L0 L1 L2")));

    // Default place: the end, also for windows opened later.
    model().setTrashVisible(true);
    REQUIRE(awaitItems(QStringLiteral("L0 L1 L2 T")));
    CHECK(model().itemIndex(2) == 2);
    {
        Children children;
        REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-u")));
        CHECK(awaitWindows(QStringLiteral("L0 L1 L2 W-1 T"), 1));

        // Settings picks "behind the last launcher", which is also in front of
        // the running apps, and the end again.
        model().setTrashSlot(3);
        CHECK(awaitItems(QStringLiteral("L0 L1 L2 T W-1")));
        model().setTrashSlot(-1);
        CHECK(awaitItems(QStringLiteral("L0 L1 L2 W-1 T")));

        // Between pinned launchers. Task rows, and so Meta+number, are unchanged.
        REQUIRE(model().moveTask(4, 1));
        CHECK(awaitItems(QStringLiteral("L0 T L1 L2 W-1")));
        CHECK(model().trashSlot() == 1);
        CHECK(layout() == QStringList{QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2"), QStringLiteral("W-1")});
        CHECK(model().itemIndex(1) == 2);

        // A launcher in front of Trash is replaced by its window in place.
        REQUIRE(children.start(kAppIds[0]));
        CHECK(awaitWindows(QStringLiteral("W0 T L1 L2 W-1"), 2));

        // Behind the launchers, in front of running apps.
        REQUIRE(model().moveTask(1, 3));
        CHECK(awaitItems(QStringLiteral("W0 L1 L2 T W-1")));
        CHECK(model().trashSlot() == 3);
    }
    REQUIRE(awaitItems(QStringLiteral("L0 L1 L2 T")));
    {
        // The saved slot, not "currently last", decides where new windows go.
        Children children;
        REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-u")));
        CHECK(awaitWindows(QStringLiteral("L0 L1 L2 T W-1"), 1));

        // With zones Trash may sit in either one, but a task stays in its own.
        model().setSeparateLaunchers(true);
        REQUIRE(settleEvents());
        CHECK_FALSE(model().moveTask(4, 1));
        REQUIRE(model().moveTask(3, 4));
        CHECK(awaitItems(QStringLiteral("L0 L1 L2 W-1 T")));
        CHECK(model().trashSlot() == -1);
        CHECK_FALSE(model().moveTask(2, 4));
        model().setSeparateLaunchers(false);
    }
    REQUIRE(awaitItems(QStringLiteral("L0 L1 L2 T")));

    // Dragging a launcher across Trash changes what is in front of it.
    REQUIRE(model().moveTask(3, 1));
    REQUIRE(model().moveTask(3, 0));
    CHECK(awaitItems(QStringLiteral("L0 L1 T L2")));
    CHECK(model().trashSlot() == 2);
    CHECK(model().pinnedLaunchers() == QStringList{launcher(kAppIds[2]), launcher(kAppIds[0]), launcher(kAppIds[1])});
    // Dropping it on Trash only swaps the two.
    REQUIRE(model().moveTask(1, 2));
    CHECK(awaitItems(QStringLiteral("L0 T L1 L2")));
    CHECK(model().trashSlot() == 1);

    // Unpinning a launcher in front of Trash moves the slot with it.
    REQUIRE(model().tasks().requestRemoveLauncher(QUrl(launcher(kAppIds[2]))));
    CHECK(awaitItems(QStringLiteral("T L0 L1")));
    CHECK(model().trashSlot() == 0);

    // Pinning a running app between launchers and Trash: A U T B stays put, and
    // the stored launcher order matches it for the next start.
    configure(false);
    model().setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1])});
    model().setTrashSlot(1);
    {
        const QString unpinned = QStringLiteral("krema-inplace-unpinned-u");
        Children children;
        REQUIRE(children.start(unpinned));
        // Dropped as soon as it shows up, which can be before its window does.
        REQUIRE(QTest::qWaitFor(
            [] {
                return itemLayout().join(QLatin1Char(' ')) == QLatin1String("L0 T L1 W-1");
            },
            kTimeoutMs));
        REQUIRE(model().moveTask(3, 1));
        REQUIRE(awaitWindows(QStringLiteral("L0 W-1 T L1"), 1));
        // Settings moves it away and back (Escape or undo): behind the same app.
        for (const int away : {0, -1}) {
            model().setTrashSlot(away);
            CHECK(awaitItems(away == 0 ? QStringLiteral("T L0 W-1 L1") : QStringLiteral("L0 W-1 L1 T")));
            model().setTrashSlot(1);
            CHECK(awaitItems(QStringLiteral("L0 W-1 T L1")));
        }
        // Restore Defaults and its undo.
        model().setTrashVisible(false);
        model().setTrashSlot(-1);
        model().setTrashVisible(true);
        model().setTrashSlot(1);
        CHECK(awaitItems(QStringLiteral("L0 W-1 T L1")));
        REQUIRE(model().addLauncher(QUrl(launcher(unpinned))));
        CHECK(awaitItems(QStringLiteral("L0 W1 T L2")));
        CHECK(model().trashSlot() == 2);
        CHECK(model().pinnedLaunchers() == QStringList{launcher(kAppIds[0]), launcher(unpinned), launcher(kAppIds[1])});
    }
    CHECK(awaitItems(QStringLiteral("L0 L1 T L2")));

    // A saved slot is restored when the item is shown again (as on startup).
    model().setTrashVisible(false);
    configure(false);
    model().setTrashSlot(2);
    model().setTrashVisible(true);
    CHECK(awaitItems(QStringLiteral("L0 L1 T L2")));
}

namespace
{

/// The dock's items as a view has them: read again only where the model says so.
class ShownItems : public QObject
{
public:
    explicit ShownItems(krema::DockModel &model)
        : m_model(model)
        , m_items(model.items())
    {
        const auto readAll = [this] {
            m_shown = actual();
        };
        connect(m_items, &QAbstractItemModel::rowsInserted, this, readAll);
        connect(m_items, &QAbstractItemModel::rowsRemoved, this, readAll);
        connect(m_items, &QAbstractItemModel::rowsMoved, this, readAll);
        connect(m_items, &QAbstractItemModel::layoutChanged, this, readAll);
        connect(m_items, &QAbstractItemModel::modelReset, this, readAll);
        connect(m_items, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &first, const QModelIndex &last, const QList<int> &roles) {
            if (roles.isEmpty() || roles.contains(krema::tasks::roles().LauncherUrlWithoutIcon)) {
                for (int row = first.row(); row <= last.row(); ++row) {
                    m_shown[row] = item(row);
                }
            }
        });
        readAll();
    }

    /// The items once the rows are settled and the view shows @p expected, or
    /// what is wrong: the last letter of each app's ID, T for Trash.
    std::string await(const QString &expected)
    {
        const auto reached = [&] {
            return m_model.rowsSettled() && m_shown.join(QLatin1Char(' ')) == expected && actual() == m_shown;
        };
        if (settles(reached)) {
            return expected.toStdString();
        }
        return QStringLiteral("shown: %1, in the model: %2, launchers: %3, settled: %4")
            .arg(m_shown.join(QLatin1Char(' ')), actual().join(QLatin1Char(' ')), m_model.pinnedLaunchers().join(QLatin1Char(' ')))
            .arg(m_model.rowsSettled())
            .toStdString();
    }

private:
    [[nodiscard]] QString item(int row) const
    {
        const int task = m_model.taskRow(row);
        if (task < 0) {
            return QStringLiteral("T");
        }
        const QUrl url = m_model.tasksModel()->index(task, 0).data(krema::tasks::roles().LauncherUrlWithoutIcon).toUrl();
        return url.path().chopped(QLatin1String(".desktop").size()).right(1);
    }

    [[nodiscard]] QStringList actual() const
    {
        QStringList items;
        for (int row = 0; row < m_items->rowCount(); ++row) {
            items.append(item(row));
        }
        return items;
    }

    krema::DockModel &m_model;
    QAbstractItemModel *m_items;
    QStringList m_shown;
};

/// A model whose rows change order as in Plasma before 6.7: the grouping there
/// does not hear of it, so no signal leaves the task model. With Plasma 6.7 the
/// launchers of running apps are hidden as before it too; 6.8 hides them below
/// the grouping, where it does no harm. Kept like model().
krema::DockModel &modelBeforePlasma67()
{
    static auto *instance = [] {
        auto *dock = new krema::DockModel;
        const QObjectList parts = dock->tasksModel()->children();
        const auto part = [&parts](const char *className) {
            const auto found = std::ranges::find_if(parts, [className](const QObject *object) {
                return qstrcmp(object->metaObject()->className(), className) == 0;
            });
            REQUIRE(found != parts.end());
            return qobject_cast<QAbstractItemModel *>(*found);
        };
        auto *filter = part("TaskManager::TaskFilterProxyModel");
        auto *grouping = part("TaskManager::TaskGroupingProxyModel");
        QObject::disconnect(filter, &QAbstractItemModel::layoutAboutToBeChanged, grouping, nullptr);
        QObject::disconnect(filter, &QAbstractItemModel::layoutChanged, grouping, nullptr);
        return dock;
    }();
    return *instance;
}

} // namespace

TEST_CASE("The dock shows the order of a launcher list set from outside", "[launch-in-place][trash]")
{
    REQUIRE(installDesktopEntries());
    const bool old = GENERATE(false, true);
    const bool separate = GENERATE(false, true);
    CAPTURE(old, separate);
    krema::DockModel &dock = old ? modelBeforePlasma67() : model();
    const auto pin = [&dock](const QString &order) {
        QStringList launchers;
        for (const QChar app : order) {
            launchers.append(launcher(QStringLiteral("krema-inplace-") + app));
        }
        dock.setPinnedLaunchers(launchers);
    };
    const auto cleanup = qScopeGuard([&] {
        dock.setTrashVisible(false);
        dock.setTrashSlot(-1);
        dock.setSeparateLaunchers(false);
        pin(QStringLiteral("abc"));
    });
    dock.setSeparateLaunchers(separate);
    pin(QStringLiteral("abc"));
    ShownItems shown(dock);
    REQUIRE(shown.await(QStringLiteral("a b c")) == "a b c");

    // A drag in Settings, undo and redo.
    pin(QStringLiteral("cab"));
    CHECK(shown.await(QStringLiteral("c a b")) == "c a b");
    pin(QStringLiteral("abc"));
    CHECK(shown.await(QStringLiteral("a b c")) == "a b c");
    pin(QStringLiteral("cab"));
    CHECK(shown.await(QStringLiteral("c a b")) == "c a b");

    // Set while the rows of a window that opened or closed are not settled yet.
    QString order;
    PostedMove setter([&] {
        if (!order.isEmpty()) {
            pin(std::exchange(order, {}));
        }
    });
    const auto post = [&] {
        setter.post();
    };
    QObject::connect(dock.tasksModel(), &QAbstractItemModel::rowsInserted, &setter, post);
    QObject::connect(dock.tasksModel(), &QAbstractItemModel::rowsRemoved, &setter, post);
    Children children;
    order = QStringLiteral("bca");
    REQUIRE(children.start(kAppIds[1]));
    CHECK(shown.await(QStringLiteral("b c a")) == "b c a");
    CHECK(order.isEmpty());
    order = QStringLiteral("acb");
    REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-u")));
    CHECK(shown.await(QStringLiteral("a c b u")) == "a c b u");
    CHECK(order.isEmpty());
    // Nothing else changes here: the launcher of the running app stays hidden.
    pin(QStringLiteral("bac"));
    CHECK(shown.await(QStringLiteral("b a c u")) == "b a c u");
    pin(QStringLiteral("cab"));
    CHECK(shown.await(QStringLiteral("c a b u")) == "c a b u");
    order = QStringLiteral("cba");
    children.close(0);
    CHECK(shown.await(QStringLiteral("c b a u")) == "c b a u");
    CHECK(order.isEmpty());

    // With Trash among them, whose slot Settings sets after the list.
    dock.setTrashVisible(true);
    dock.setTrashSlot(1);
    REQUIRE(shown.await(QStringLiteral("c T b a u")) == "c T b a u");
    pin(QStringLiteral("abc"));
    dock.setTrashSlot(2);
    CHECK(shown.await(QStringLiteral("a b T c u")) == "a b T c u");
    pin(QStringLiteral("cba"));
    dock.setTrashSlot(1);
    CHECK(shown.await(QStringLiteral("c T b a u")) == "c T b a u");
}

TEST_CASE("A running app keeps its side of Trash while another desktop is shown", "[launch-in-place][trash]")
{
    QDBusInterface desktops(QStringLiteral("org.kde.KWin"), QStringLiteral("/VirtualDesktopManager"), QStringLiteral("org.kde.KWin.VirtualDesktopManager"));
    QDBusInterface kwin(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"));
    REQUIRE(desktops.call(QStringLiteral("createDesktop"), 1U, QStringLiteral("Second")).type() == QDBusMessage::ReplyMessage);
    const auto show = [&kwin](int desktop) {
        return kwin.call(QStringLiteral("setCurrentDesktop"), desktop).arguments().value(0).toBool();
    };
    const auto cleanup = qScopeGuard([&] {
        show(1);
        model().setVirtualDesktopMode(0);
        model().setTrashVisible(false);
        model().setTrashSlot(-1);
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    // The apps of the test before have quit.
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRows() == 0;
        },
        kTimeoutMs));
    REQUIRE(installDesktopEntries());
    configure(false);
    model().setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1])});
    model().setVirtualDesktopMode(2);
    model().setTrashVisible(true);
    model().setTrashSlot(1);

    Children children;
    REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-u")));
    REQUIRE(awaitWindows(QStringLiteral("L0 T L1 W-1"), 1));
    REQUIRE(model().moveTask(3, 1));
    REQUIRE(awaitItems(QStringLiteral("L0 W-1 T L1")));
    REQUIRE(awaitActivation(QStringLiteral("krema-inplace-unpinned-u")));
    REQUIRE(show(2));
    REQUIRE(awaitItems(QStringLiteral("L0 T L1")));
    REQUIRE(show(1));
    CHECK(awaitWindows(QStringLiteral("L0 W-1 T L1"), 1));

    // Settings moves Trash away and back meanwhile (Escape or undo).
    REQUIRE(show(2));
    REQUIRE(awaitItems(QStringLiteral("L0 T L1")));
    model().setTrashSlot(0);
    model().setTrashSlot(1);
    REQUIRE(show(1));
    CHECK(awaitWindows(QStringLiteral("L0 W-1 T L1"), 1));
    model().setTrashSlot(0);
    REQUIRE(show(2));
    REQUIRE(awaitItems(QStringLiteral("T L0 L1")));
    model().setTrashSlot(1);
    REQUIRE(show(1));
    CHECK(awaitWindows(QStringLiteral("L0 W-1 T L1"), 1));

    // Behind Trash it comes back behind Trash.
    REQUIRE(model().moveTask(1, 2));
    REQUIRE(awaitItems(QStringLiteral("L0 T W-1 L1")));
    REQUIRE(show(2));
    REQUIRE(awaitItems(QStringLiteral("L0 T L1")));
    REQUIRE(show(1));
    CHECK(awaitWindows(QStringLiteral("L0 T W-1 L1"), 1));

    // Moving Trash decides anew where hidden windows come back. Both windows
    // are in front of Trash when the first desktop is left.
    model().setPinnedLaunchers({});
    model().setTrashSlot(-1);
    REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-v")));
    REQUIRE(reachesItems(QStringLiteral("W-1 W-1 T")));
    REQUIRE(show(2));
    REQUIRE(awaitItems(QStringLiteral("T")));
    REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned")));
    REQUIRE(reachesItems(QStringLiteral("W-1 T")));
    REQUIRE(model().moveTask(1, 0));
    REQUIRE(awaitItems(QStringLiteral("T W-1")));
    REQUIRE(show(1));
    CHECK(reachesItems(QStringLiteral("T W-1 W-1")));
}

TEST_CASE("A starting app stays where it was dropped when its window arrives", "[launch-in-place][trash]")
{
    const auto cleanup = qScopeGuard([] {
        model().setTrashVisible(false);
        model().setTrashSlot(-1);
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    // A slow app shows its window only after the notification timed out.
    for (const bool slow : {false, true}) {
        INFO("slow: " << slow);
        StartupChildren started;
        REQUIRE(started.install());
        model().setTrashVisible(false);
        configure(false);
        REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
        TransitionTrace trace;
        requireStartupChild(started, 2, trace);
        REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("W2")}));
        started.noteStartupObserved();
        // Unpinned, only the notification is left of the app.
        REQUIRE(model().tasks().requestRemoveLauncher(QUrl(launcher(kAppIds[2]))));
        model().setTrashSlot(1);
        model().setTrashVisible(true);
        REQUIRE(awaitWindows(QStringLiteral("L0 T L1 W-1"), 0));
        REQUIRE(model().moveTask(3, 1));
        REQUIRE(awaitWindows(QStringLiteral("L0 W-1 T L1"), 0));
        if (!slow) {
            REQUIRE(started.release(true));
            CHECK(awaitWindows(QStringLiteral("L0 W-1 T L1"), 1));
            continue;
        }
        REQUIRE(awaitItems(QStringLiteral("L0 T L1")));
        // Settings moves Trash away, and back once the window is there.
        model().setTrashSlot(0);
        REQUIRE(started.release());
        CHECK(awaitWindows(QStringLiteral("T L0 W-1 L1"), 1));
        model().setTrashSlot(1);
        CHECK(awaitWindows(QStringLiteral("L0 W-1 T L1"), 1));
    }
}

namespace
{
/// Leaves "W-1 L0 L1": an unpinned app that is starting, dragged to the front.
void requireStartupInFront(StartupChildren &started)
{
    REQUIRE(started.install());
    configure(false);
    REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    TransitionTrace trace;
    requireStartupChild(started, 2, trace);
    REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("W2")}));
    started.noteStartupObserved();
    REQUIRE(model().tasks().requestRemoveLauncher(QUrl(launcher(kAppIds[2]))));
    REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("W-1")}));
    REQUIRE(model().moveTask(2, 0));
    REQUIRE(awaitLayout({QStringLiteral("W-1"), QStringLiteral("L0"), QStringLiteral("L1")}));
}
} // namespace

TEST_CASE("Rows stay put during a drag and are repaired after it", "[launch-in-place][trash]")
{
    const auto cleanup = qScopeGuard([] {
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    const QStringList appended{QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("W-1")};
    const QStringList repaired{QStringLiteral("W-1"), QStringLiteral("L0"), QStringLiteral("L1")};
    StartupChildren started;
    requireStartupInFront(started);
    // Two docks: the rows are free when the last one lets go.
    model().holdRows(true);
    model().holdRows(true);
    REQUIRE(started.release(true));
    CHECK(reaches(appended));
    model().holdRows(false);
    REQUIRE(settleEvents());
    CHECK(layout() == appended);
    model().holdRows(false);
    model().settleRows();
    CHECK(layout() == repaired);
    CHECK(reaches(repaired));
}

TEST_CASE("A failed start leaves no place for a later one", "[launch-in-place][trash]")
{
    const auto cleanup = qScopeGuard([] {
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    {
        StartupChildren started;
        requireStartupInFront(started);
        // The app quits without a window.
    }
    REQUIRE(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1")}));
    QTest::qWait(11000); // DockModel gives a late window 10 s
    Children children;
    REQUIRE(children.start(kAppIds[2]));
    CHECK(reaches({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("W-1")}));
}

TEST_CASE("Trash shown again ignores a start that failed long ago", "[launch-in-place][trash]")
{
    const auto cleanup = qScopeGuard([] {
        model().setTrashVisible(false);
        model().setTrashSlot(-1);
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    Children children;
    {
        StartupChildren started;
        REQUIRE(started.install());
        configure(false);
        // Another window would end the notification, so it opens first.
        REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-u")));
        REQUIRE(awaitWindows(QStringLiteral("L0 L1 L2 W-1"), 1));
        TransitionTrace trace;
        requireStartupChild(started, 2, trace);
        REQUIRE(awaitItems(QStringLiteral("L0 L1 W2 W-1")));
        REQUIRE(model().tasks().requestRemoveLauncher(QUrl(launcher(kAppIds[2]))));
        REQUIRE(awaitWindows(QStringLiteral("L0 L1 W-1 W-1"), 1));
        model().setTrashSlot(2);
        model().setTrashVisible(true);
        REQUIRE(awaitWindows(QStringLiteral("L0 L1 T W-1 W-1"), 1));
        // Behind the starting app, then hidden.
        REQUIRE(model().moveTask(2, 3));
        REQUIRE(awaitWindows(QStringLiteral("L0 L1 W-1 T W-1"), 1));
        REQUIRE(model().trashSlot() == 2);
        model().setTrashVisible(false);
        // The app quits without a window.
    }
    REQUIRE(awaitItems(QStringLiteral("L0 L1 W-1")));
    QTest::qWait(11000); // DockModel gives a late window 10 s
    REQUIRE(children.start(kAppIds[2]));
    REQUIRE(reachesItems(QStringLiteral("L0 L1 W-1 W-1")));
    model().setTrashVisible(true);
    CHECK(reachesItems(QStringLiteral("L0 L1 T W-1 W-1")));
}

namespace
{

/// The dock by the last letter of each app: pinned ones uppercase, closed ones
/// in parentheses, Trash as "*".
QString dockOrder(krema::DockModel &dock = model())
{
    QString order;
    for (int index = 0; index < dock.items()->rowCount(); ++index) {
        if (index == dock.trashIndex()) {
            order += QLatin1Char('*');
            continue;
        }
        const QString app = QUrl(dock.launcherUrl(index)).path().chopped(8).right(1);
        const auto extra = dock.extraAt(index);
        order += extra ? QLatin1Char('(') + app + QLatin1Char(')') : dock.isPinned(index) ? app.toUpper() : app;
        if (dock.taskModelIndex(index).data(krema::tasks::roles().IsStartup).toBool()) {
            order += QLatin1Char('?'); // its window comes in another row
        }
    }
    return order;
}

bool awaitOrder(const QString &expected, krema::DockModel &dock = model())
{
    return settles(
        [&dock] {
            return dockOrder(dock);
        },
        expected);
}

} // namespace

TEST_CASE("A closed app keeps its place and gives it to its next window", "[launch-in-place][recent]")
{
    const auto cleanup = qScopeGuard([] {
        model().recentApps()->setEnabled(false);
        model().recentApps()->setApps({});
        model().setTrashVisible(false);
        model().setTrashSlot(-1);
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    const QString b = kAppIds[1];
    const QString c = kAppIds[2];
    const QString u = QStringLiteral("krema-inplace-unpinned-u");
    const QString v = QStringLiteral("krema-inplace-unpinned-v");
    const auto findRecent = [] {
        return static_cast<int>(dockOrder().remove(QLatin1Char(')')).indexOf(QLatin1Char('(')));
    };
    model().recentApps()->setEnabled(true);
    for (const bool separate : {false, true}) {
        INFO("separate: " << separate);
        configure(separate);
        model().setPinnedLaunchers({launcher(kAppIds[0])});
        // The apps of the round before have quit.
        REQUIRE(QTest::qWaitFor(
            [] {
                return windowRows() == 0;
            },
            kTimeoutMs));
        model().recentApps()->setApps({});
        REQUIRE(awaitOrder(QStringLiteral("A")));

        Children children;
        QString order = QStringLiteral("A");
        for (const QString &app : {u, v, b}) {
            REQUIRE(children.start(app));
            REQUIRE(awaitOrder(order += app.right(1)));
        }

        // Both in the middle; the last one closed starts first.
        children.close(0);
        REQUIRE(awaitOrder(QStringLiteral("A(u)vb")));
        children.close(1);
        REQUIRE(awaitOrder(QStringLiteral("A(u)(v)b")));
        REQUIRE(children.start(v));
        CHECK(awaitOrder(QStringLiteral("A(u)vb")));
        children.close(3);
        REQUIRE(awaitOrder(QStringLiteral("A(u)(v)b")));
        REQUIRE(children.start(u));
        CHECK(awaitOrder(QStringLiteral("Au(v)b")));
        children.close(4);
        REQUIRE(children.start(v));
        REQUIRE(awaitOrder(QStringLiteral("A(u)vb")));
        // Another new app does not move them.
        REQUIRE(children.start(c));
        CHECK(awaitOrder(QStringLiteral("A(u)vbc")));

        // The user drags a task over it, it over a task, and Trash next to it.
        REQUIRE(model().moveTask(2, 1));
        CHECK(awaitOrder(QStringLiteral("Av(u)bc")));
        REQUIRE(model().moveTask(findRecent(), 3));
        CHECK(awaitOrder(QStringLiteral("Avb(u)c")));
        model().setTrashSlot(-1);
        model().setTrashVisible(true);
        CHECK(awaitOrder(QStringLiteral("Avb(u)c*")));
        REQUIRE(model().moveTask(5, 3));
        CHECK(awaitOrder(QStringLiteral("Avb*(u)c")));
        model().setTrashVisible(false);
        CHECK(awaitOrder(QStringLiteral("Avb(u)c")));

        // The pinned app starts and stays in front.
        REQUIRE(children.start(kAppIds[0]));
        REQUIRE(QTest::qWaitFor(
            [] {
                return windowRows() == 4;
            },
            kTimeoutMs));
        CHECK(awaitOrder(QStringLiteral("Avb(u)c")));

        // Dropped on the pinned app it is pinned there.
        REQUIRE(model().moveTask(3, 0));
        CHECK(awaitOrder(QStringLiteral("UAvbc")));
        CHECK(model().pinnedLaunchers() == QStringList{launcher(u), launcher(kAppIds[0])});
        CHECK(model().recentApps()->apps().isEmpty());

        // Pinned from the menu, a closed app stays where it is or joins the zone.
        children.close(2);
        REQUIRE(awaitOrder(QStringLiteral("UAv(b)c")));
        REQUIRE(model().addLauncher(QUrl(launcher(b))));
        CHECK(awaitOrder(separate ? QStringLiteral("UABvc") : QStringLiteral("UAvBc")));
        model().setTrashSlot(-1);
    }
}

TEST_CASE("Closed apps are pinned while the task model hides their launchers for a moment", "[launch-in-place][recent]")
{
    const QString u = QStringLiteral("krema-inplace-unpinned-u");
    const QString v = QStringLiteral("krema-inplace-unpinned-v");
    bool hide = false;
    bool hidden = false;
    QObject watcher;
    const auto cleanup = qScopeGuard([&] {
        hide = false;
        model().recentApps()->setExcluded({});
        model().recentApps()->setEnabled(false);
        model().recentApps()->setApps({});
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    // The apps of the round before have quit.
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRows() == 0;
        },
        kTimeoutMs));
    configure(false);
    model().setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1])});
    Children children;
    // Before Plasma 6.7 a running pinned app is enough for that, inside
    // syncLaunchers(). Later versions need help at the same point.
    REQUIRE(children.start(kAppIds[0]));
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRows() == 1;
        },
        kTimeoutMs));
    model().recentApps()->setApps({launcher(u), launcher(v)});
    model().recentApps()->setEnabled(true);
    REQUIRE(awaitOrder(QStringLiteral("AB(u)(v)")));

    hide = GENERATE(false, true);
    CAPTURE(hide);
    krema::tasks::connectSignal(model().tasksModel(), "launcherListChanged", &watcher, [&] {
        // Not for the launcher that is only added, at the end.
        if (hide && model().pinnedLaunchers().constLast() == launcher(kAppIds[1])) {
            hidden = true;
            model().tasks().setProperty("filterNotMinimized", true);
            model().tasks().setProperty("filterNotMinimized", false);
        }
    });

    SECTION("One that is dropped on a running pinned app")
    {
        REQUIRE(model().moveTask(2, 0));
        CHECK(awaitOrder(QStringLiteral("UAB(v)")));
        CHECK(model().pinnedLaunchers() == QStringList{launcher(u), launcher(kAppIds[0]), launcher(kAppIds[1])});
        CHECK(model().recentApps()->apps() == QStringList{launcher(v)});
    }
    SECTION("One after the other")
    {
        REQUIRE(model().moveTask(3, 0));
        REQUIRE(model().moveTask(3, 1));
        CHECK(awaitOrder(QStringLiteral("VUAB")));
        CHECK(model().pinnedLaunchers() == QStringList{launcher(v), launcher(u), launcher(kAppIds[0]), launcher(kAppIds[1])});
        CHECK(model().recentApps()->apps().isEmpty());
    }
    SECTION("While one in front of it goes away")
    {
        // The change arrives while the launcher is being moved.
        krema::tasks::connectSignal(model().tasksModel(), "launcherListChanged", &watcher, [&] {
            if (model().pinnedLaunchers().constLast() == launcher(kAppIds[1])) {
                model().recentApps()->setExcluded({launcher(u)});
            }
        });
        REQUIRE(model().moveTask(3, 0));
        CHECK(awaitOrder(QStringLiteral("VAB")));
        CHECK(model().pinnedLaunchers() == QStringList{launcher(v), launcher(kAppIds[0]), launcher(kAppIds[1])});
    }
    CHECK(hidden == hide);
}

TEST_CASE("Pinning a closed app keeps the place of an app that opened during the drag", "[launch-in-place][recent]")
{
    const QString u = QStringLiteral("krema-inplace-unpinned-u");
    REQUIRE(installDesktopEntries());
    const bool old = GENERATE(false, true);
    CAPTURE(old);
    krema::DockModel &dock = old ? modelBeforePlasma67() : model();
    const auto cleanup = qScopeGuard([&] {
        dock.recentApps()->setEnabled(false);
        dock.recentApps()->setApps({});
        dock.setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1]), launcher(kAppIds[2])});
        CHECK(awaitOrder(QStringLiteral("ABC"), dock));
    });
    // The apps of the round before have quit.
    REQUIRE(QTest::qWaitFor(
        [&dock] {
            return windowRows(dock) == 0;
        },
        kTimeoutMs));
    dock.setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1])});
    dock.recentApps()->setApps({launcher(u)});
    dock.recentApps()->setEnabled(true);
    REQUIRE(awaitOrder(QStringLiteral("AB(u)"), dock));

    // Its desktop file is dragged over the dock, which holds the rows.
    dock.holdRows(true);
    Children children;
    const bool opened = children.start(kAppIds[0])
        && QTest::qWaitFor(
                            [&dock] {
                                return windowRows(dock) == 1;
                            },
                            kTimeoutMs)
        && settleEvents();
    // Plasma 6.8.0 and 6.8.1 leave the window at the end for the repair, which
    // waits; the others put it in place by themselves.
    if (dock.isPinned(0) && dock.launcherUrl(0) == QUrl(launcher(kAppIds[0]))) {
        CHECK(dock.tasks().move(0, 1));
    }
    CHECK(settleEvents());
    CHECK(dockOrder(dock).startsWith(QLatin1String("BA")));
    const bool pinned = opened && dock.addLauncher(QUrl(launcher(u)));
    dock.holdRows(false);
    REQUIRE(pinned);
    CHECK(awaitOrder(QStringLiteral("ABU"), dock));
    CHECK(dock.pinnedLaunchers() == QStringList{launcher(kAppIds[0]), launcher(kAppIds[1]), launcher(u)});
}

TEST_CASE("A web app keeps its place under its own name", "[launch-in-place][recent]")
{
    const auto cleanup = qScopeGuard([] {
        model().recentApps()->setEnabled(false);
        model().recentApps()->setApps({});
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    configure(false);
    // The apps of the test before have quit.
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRows() == 0;
        },
        kTimeoutMs));
    model().setPinnedLaunchers({launcher(kAppIds[0])});
    model().recentApps()->setEnabled(true);
    Children children;
    const QString web = QStringLiteral("crx_krema");
    REQUIRE(children.start(web));
    REQUIRE(awaitOrder(QStringLiteral("Aw")));
    children.close(0);
    REQUIRE(awaitOrder(QStringLiteral("A(w)")));
    CHECK(model().recentApps()->apps() == QStringList{QStringLiteral("applications:org.example.Web-w.desktop")});
    REQUIRE(children.start(web));
    CHECK(awaitOrder(QStringLiteral("Aw")));
    children.close(1);
    REQUIRE(awaitOrder(QStringLiteral("A(w)")));
    REQUIRE(model().addLauncher(QUrl(model().recentApps()->apps().constFirst())));
    CHECK(awaitOrder(QStringLiteral("AW")));
}

TEST_CASE("Closed apps take no place but their own", "[launch-in-place][recent]")
{
    const QString u = QStringLiteral("krema-inplace-unpinned-u");
    const QString v = QStringLiteral("krema-inplace-unpinned-v");
    const auto cleanup = qScopeGuard([] {
        model().recentApps()->setEnabled(false);
        model().recentApps()->setApps({});
        model().recentApps()->setLimit(3);
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    configure(false);

    // Unpinned while the feature is off, then a list is restored.
    REQUIRE(model().tasks().requestRemoveLauncher(QUrl(launcher(kAppIds[0]))));
    REQUIRE(awaitOrder(QStringLiteral("BC")));
    model().recentApps()->setApps({launcher(u)});
    model().recentApps()->setEnabled(true);
    CHECK(awaitOrder(QStringLiteral("BC(u)")));
    model().recentApps()->setApps({});
    REQUIRE(awaitOrder(QStringLiteral("BC")));

    // The oldest one makes room in front of the one that closes.
    model().recentApps()->setLimit(1);
    Children children;
    for (const QString &app : {u, v, kAppIds[0]}) {
        REQUIRE(children.start(app));
        REQUIRE(QTest::qWaitFor(
            [&app] {
                return dockOrder().endsWith(app.right(1));
            },
            kTimeoutMs));
    }
    REQUIRE(awaitOrder(QStringLiteral("BCuva")));
    children.close(0);
    REQUIRE(awaitOrder(QStringLiteral("BC(u)va")));
    children.close(1);
    CHECK(awaitOrder(QStringLiteral("BC(v)a")));

    // Separate zones keep the order of the closed apps between pinned ones.
    model().recentApps()->setLimit(3);
    model().recentApps()->setEnabled(false);
    model().recentApps()->setApps({launcher(u), launcher(v)});
    model().recentApps()->setEnabled(true);
    REQUIRE(awaitOrder(QStringLiteral("BCa(u)(v)")));
    REQUIRE(model().moveTask(1, 4));
    REQUIRE(awaitOrder(QStringLiteral("Ba(u)(v)C")));
    model().setSeparateLaunchers(true);
    CHECK(awaitOrder(QStringLiteral("BCa(u)(v)")));
}

TEST_CASE("A pinned app closes while the dock shows one desktop", "[launch-in-place][recent]")
{
    const auto cleanup = qScopeGuard([] {
        model().setVirtualDesktopMode(0);
        model().recentApps()->setEnabled(false);
        model().recentApps()->setApps({});
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    configure(false);
    model().setPinnedLaunchers({launcher(kAppIds[0])});
    model().recentApps()->setEnabled(true);
    model().setVirtualDesktopMode(2);
    const auto awaitWindows = [](int count) {
        return QTest::qWaitFor(
            [count] {
                return windowRows() == count;
            },
            kTimeoutMs);
    };
    REQUIRE(awaitWindows(0)); // the apps of the test before have quit
    Children children;
    REQUIRE(children.start(kAppIds[0]));
    REQUIRE(awaitWindows(1));
    REQUIRE(children.start(QStringLiteral("krema-inplace-unpinned-u")));
    REQUIRE(awaitOrder(QStringLiteral("Au")));
    // Its launcher comes back while the other task models have yet to hear of
    // the closed window.
    children.close(0);
    REQUIRE(awaitWindows(1));
    CHECK(awaitOrder(QStringLiteral("Au")));
    children.close(1);
    CHECK(awaitOrder(QStringLiteral("A(u)")));
}

TEST_CASE("Closed apps behind the pinned zone and on other desktops", "[launch-in-place][recent]")
{
    QDBusInterface desktops(QStringLiteral("org.kde.KWin"), QStringLiteral("/VirtualDesktopManager"), QStringLiteral("org.kde.KWin.VirtualDesktopManager"));
    QDBusInterface kwin(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"));
    REQUIRE(desktops.call(QStringLiteral("createDesktop"), 1U, QStringLiteral("Second")).type() == QDBusMessage::ReplyMessage);
    const auto show = [&kwin](int desktop) {
        return kwin.call(QStringLiteral("setCurrentDesktop"), desktop).arguments().value(0).toBool();
    };
    const auto cleanup = qScopeGuard([&] {
        show(1);
        model().setVirtualDesktopMode(0);
        model().recentApps()->setEnabled(false);
        model().recentApps()->setApps({});
        configure(false);
        CHECK(awaitLayout({QStringLiteral("L0"), QStringLiteral("L1"), QStringLiteral("L2")}));
    });
    REQUIRE(installDesktopEntries());
    configure(false);
    const QString u = QStringLiteral("krema-inplace-unpinned-u");
    const QString v = QStringLiteral("krema-inplace-unpinned-v");
    model().setPinnedLaunchers({launcher(kAppIds[0]), launcher(kAppIds[1])});
    // The apps of the test before have quit.
    REQUIRE(QTest::qWaitFor(
        [] {
            return windowRows() == 0;
        },
        kTimeoutMs));
    model().recentApps()->setEnabled(true);
    Children children;
    REQUIRE(children.start(u));
    REQUIRE(awaitOrder(QStringLiteral("ABu")));
    REQUIRE(model().moveTask(2, 1));
    children.close(0);
    REQUIRE(awaitOrder(QStringLiteral("A(u)B")));
    model().setSeparateLaunchers(true);
    CHECK(awaitOrder(QStringLiteral("AB(u)")));

    // A window that another desktop hides is not closed.
    model().setVirtualDesktopMode(2);
    REQUIRE(children.start(v));
    REQUIRE(awaitOrder(QStringLiteral("ABv(u)")));
    REQUIRE(awaitActivation(v));
    REQUIRE(show(2));
    CHECK(awaitOrder(QStringLiteral("AB(u)")));
    QTest::qWait(300);
    CHECK(awaitOrder(QStringLiteral("AB(u)")));
    children.close(1);
    // Where its window was shown.
    CHECK(awaitOrder(QStringLiteral("AB(v)(u)")));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    if (argc > 1 && qstrcmp(argv[1], "--child") == 0) {
        if (argc != 4) {
            return 2;
        }
        return childMain(argc, argv);
    }
    if (argc > 1 && qstrcmp(argv[1], "--startup-child") == 0) {
        if (argc != 5) {
            return 2;
        }
        return startupChildMain(argc, argv);
    }

    // Advertise the persistent pointer before Qt initializes its Wayland seat.
    // Injector roundtrips cannot make a later Qt get_pointer precede a click.
    krema::test::FakePointer input("krema-launch-in-place-test", "Click the launcher surface to request a real startup token");
    if (!input.isValid()) {
        qCritical("Startup fixture prerequisite failed: fake-input device unavailable");
        return 2;
    }
    g_pointer = &input;

    // KIO requests a real Wayland token from the launcher's QWindow. A layer
    // surface models the dock without adding a task to the expected order.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    QApplication application(argc, argv);
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen) {
        qCritical("Startup fixture prerequisite failed: no screen for parent layer-shell surface");
        return 2;
    }
    g_launcherClickRect = QRect(screen->geometry().topLeft(), QSize(8, 8));
    QMainWindow launcherSurface;
    launcherSurface.setWindowFlags(Qt::FramelessWindowHint);
    launcherSurface.resize(g_launcherClickRect.size());
    launcherSurface.winId();
    launcherSurface.windowHandle()->setScreen(screen);
    g_launcherSurface = &launcherSurface;
    auto *layer = LayerShellQt::Window::get(launcherSurface.windowHandle());
    if (!layer) {
        qCritical("Startup fixture prerequisite failed: no parent layer-shell surface");
        return 2;
    }
    layer->setScope(QStringLiteral("krema-startup-fixture"));
    layer->setAnchors(LayerShellQt::Window::Anchors{LayerShellQt::Window::AnchorTop} | LayerShellQt::Window::AnchorLeft);
    layer->setLayer(LayerShellQt::Window::LayerTop);
    layer->setExclusiveZone(0);
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
    layer->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
    layer->setScreen(screen);
#endif
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    launcherSurface.setMask(QRegion(launcherSurface.rect()));
    launcherSurface.show();
    // The shell integration is initialized in this process. Child launches
    // must keep using their ordinary xdg-shell windows.
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    if (!QTest::qWaitFor(
            [&launcherSurface] {
                return launcherSurface.windowHandle()->isExposed();
            },
            kTimeoutMs)) {
        qCritical("Startup fixture prerequisite failed: parent layer-shell surface was not exposed");
        return 2;
    }
    launcherSurface.repaint();
    QGuiApplication::sync();
    if (!installDesktopEntries()) {
        qCritical("Startup fixture prerequisite failed: desktop entries or service cache could not be installed");
        return 2;
    }
    // Only the dock-like layer exists in this process; it must not appear as
    // a task when libtaskmanager completes its initial Wayland round trip.
    model();
    QGuiApplication::sync();
    if (!settleEvents() || windowRows() != 0) {
        qCritical("Startup fixture prerequisite failed: parent layer surface appeared as a window task");
        return 2;
    }
    return Catch::Session().run(argc, argv);
}
