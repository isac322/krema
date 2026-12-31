// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// With "Show the dock when a window is minimized", the hidden dock a window
// minimizes to comes out and hides again by itself; without it the dock stays
// hidden. Restoring the window never shows the dock.
//
// Drives the real MultiDockManager against a KWin virtual compositor with
// ordinary windows from child processes. Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"
#include "krema.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/taskbackend.h"
#include "platform/kwinscript.h"
#include "shell/attentionreveal.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"

#include <KAboutData>
#include <KConfigGroup>
#include <KSharedConfig>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QQuickStyle>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QStandardPaths>
#include <QTest>
#include <QUuid>
#include <QtQml>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

namespace krema
{

/// Follow Active waits a moment before it follows the focus: holds that moment
/// for as long as a test needs (friend of MultiDockManager).
class MultiDockManagerTestAccess
{
public:
    static void holdDebounce(MultiDockManager &manager)
    {
        manager.m_followActiveDebounce.setInterval(std::chrono::hours(1));
    }
    static void endDebounce(MultiDockManager &manager)
    {
        manager.m_followActiveDebounce.stop();
        manager.m_followActiveDebounce.setInterval(300);
        manager.followActive();
    }
    static bool isDebouncing(const MultiDockManager &manager)
    {
        return manager.m_followActiveDebounce.isActive();
    }
    static bool isFocusWaiting(const MultiDockManager &manager)
    {
        return manager.m_focusMoved;
    }
    static QString focusedScreen(const MultiDockManager &manager)
    {
        const auto *screen = manager.focusedScreen();
        return screen ? screen->name() : QString();
    }
};

} // namespace krema

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

using krema::test::kTimeoutMs;
constexpr auto kControlArg = "--control-window";
// Long enough for a dock to come out that should not.
constexpr int kStaysMs = 700;
// With desktop entries: Plasma groups windows without one by their executable,
// and the group of windows on two outputs is on neither.
const QStringList kApps{QStringLiteral("krema-minimize-a"), QStringLiteral("krema-minimize-b")};
// The dock is out for 1.5 s, less the inaccuracy of a coarse timer.
constexpr int kRevealMs = 1400;

struct App {
    std::unique_ptr<KremaSettings> settings;
    std::unique_ptr<krema::DockModel> model;
    std::unique_ptr<krema::NotificationTracker> tracker;
    std::unique_ptr<krema::LauncherEntryTracker> launcherEntries;
};

// Mirrors the QML singletons Application::run() registers.
App &app()
{
    static App *instance = [] {
        auto *a = new App;
        a->settings = std::make_unique<KremaSettings>();
        a->settings->load();
        a->model = std::make_unique<krema::DockModel>();
        a->tracker = std::make_unique<krema::NotificationTracker>();
        a->launcherEntries = std::make_unique<krema::LauncherEntryTracker>();

        auto *model = a->model.get();
        qmlRegisterSingletonType<krema::DockModel>("com.bhyoo.krema", 1, 0, "DockModel", [model](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(model, QQmlEngine::CppOwnership);
            return model;
        });
        auto *settings = a->settings.get();
        qmlRegisterSingletonType<KremaSettings>("com.bhyoo.krema", 1, 0, "DockSettings", [settings](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(settings, QQmlEngine::CppOwnership);
            return settings;
        });
        auto *tracker = a->tracker.get();
        qmlRegisterSingletonType<krema::NotificationTracker>("com.bhyoo.krema", 1, 0, "NotificationTracker", [tracker](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(tracker, QQmlEngine::CppOwnership);
            return tracker;
        });
        auto *launcherEntries = a->launcherEntries.get();
        qmlRegisterSingletonType<krema::LauncherEntryTracker>("com.bhyoo.krema",
                                                              1,
                                                              0,
                                                              "LauncherEntryTracker",
                                                              [launcherEntries](QQmlEngine *, QJSEngine *) -> QObject * {
                                                                  QQmlEngine::setObjectOwnership(launcherEntries, QQmlEngine::CppOwnership);
                                                                  return launcherEntries;
                                                              });
        return a;
    }();
    return *instance;
}

// A normal application window (xdg toplevel) in a child process.
// Arguments: its id, which is also its title, how to open it, and its app.
int runControlWindow(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setDesktopFileName(QString::fromLatin1(argv[4]));
    class Window : public QRasterWindow
    {
    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter(this).fillRect(QRect(QPoint(), size()), Qt::darkCyan);
        }
    } window;
    window.setTitle(QString::fromLatin1(argv[2]));
    window.resize(320, 240);
    const QByteArray state = argv[3];
    if (state == "maximized") {
        window.showMaximized();
    } else if (state == "minimized") {
        // Qt asks KWin to activate a window it shows (QWaylandShellSurface::
        // requestActivateOnShow()), which restores one that is mapped by then.
        window.setProperty("_q_showWithoutActivating", true);
        window.showMinimized();
    } else {
        window.show();
    }
    return application.exec();
}

/// Call before the first task model exists.
bool installDesktopEntries()
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications/");
    if (!QDir().mkpath(directory)) {
        return false;
    }
    for (const QString &app : kApps) {
        QFile entry(directory + app + QStringLiteral(".desktop"));
        const QByteArray text =
            QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=%1\nIcon=utilities-terminal\nStartupWMClass=%1\n").arg(app).toUtf8();
        if (!entry.open(QIODevice::WriteOnly) || entry.write(text) != text.size()) {
            return false;
        }
    }
    return QProcess::execute(QStringLiteral("kbuildsycoca6"), {}) == 0;
}

/// Every window on its own row, whatever the dock shows.
const krema::tasks::TasksModel &tasks()
{
    static const krema::tasks::TasksModel model(krema::tasks::Backend::instance().createTasksModel("groupMode: TasksModel.GroupDisabled", {}, qApp));
    return model;
}

/// Runs @p body in KWin with `w` as the window titled @p title, and returns
/// what the body passes to report().
QJsonObject runInKWin(const QString &title, const QString &body)
{
    const QString token = QUuid::createUuid().toString(QUuid::Id128);
    // Not by its number alone: Krema's own scripts come and go meanwhile, and
    // KWin can give a new script the number of one that is still loaded.
    krema::KWinScript script(QStringLiteral("krema-minimize-test"));
    script.load(QStringLiteral("org.kde.KWin"),
                QStringLiteral("function report(value) { console.info('%1 ' + JSON.stringify(value)); }\n"
                               "const w = workspace.windowList().find(window => window.caption === '%2');\n%3\n")
                    .arg(token, title, body));
    QJsonObject result;
    QTest::qWaitFor(
        [&] {
            if (!script.isLoaded()) {
                return true; // KWin refused it
            }
            QFile log(qEnvironmentVariable("KREMA_TEST_KWIN_LOG"));
            if (!log.open(QIODevice::ReadOnly)) {
                return false;
            }
            const QByteArray text = log.readAll();
            const auto at = text.indexOf(QByteArray(token.toLatin1() + " {"));
            const auto end = text.indexOf('\n', at);
            if (at < 0 || end < 0) {
                return false;
            }
            result = QJsonDocument::fromJson(text.sliced(at + token.size(), end - at - token.size())).object();
            return true;
        },
        kTimeoutMs);
    script.unload(QDBus::Block);
    return result;
}

/// An application window of this run, never another one with a similar title.
class ControlWindow
{
public:
    explicit ControlWindow(const QString &state = {}, const QString &app = kApps[0])
    {
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
        m_process.setProcessEnvironment(env);
        m_process.start(QCoreApplication::applicationFilePath(), {QLatin1String(kControlArg), m_id, state, app});
        REQUIRE(m_process.waitForStarted(kTimeoutMs));
        // KWin activates it some time after it has appeared. That would undo what
        // the test does to it until then, such as minimizing it.
        REQUIRE(QTest::qWaitFor(
            [&] {
                return state.isEmpty() ? isActive() : task().isValid();
            },
            kTimeoutMs));
    }
    ~ControlWindow()
    {
        m_process.kill();
        m_process.waitForFinished(kTimeoutMs);
        QTest::qWaitFor(
            [this] {
                return !task().isValid();
            },
            kTimeoutMs);
    }
    ControlWindow(const ControlWindow &) = delete;
    ControlWindow &operator=(const ControlWindow &) = delete;

    [[nodiscard]] QString id() const
    {
        return m_id;
    }
    [[nodiscard]] bool isActive() const
    {
        return task().data(krema::tasks::roles().IsActive).toBool();
    }
    void activate() const
    {
        runInKWin(m_id, QStringLiteral("workspace.activeWindow = w; report({});"));
        REQUIRE(QTest::qWaitFor(
            [this] {
                return isActive();
            },
            kTimeoutMs));
    }
    /// Moves the window and returns where KWin animates it to: the middle of
    /// its icon in a dock.
    [[nodiscard]] QPoint moveTo(int x, int width = 320) const
    {
        runInKWin(m_id, QStringLiteral("w.frameGeometry = {x: %1, y: 200, width: %2, height: 240}; report({});").arg(x).arg(width));
        QJsonObject icon;
        REQUIRE(QTest::qWaitFor(
            [&] {
                icon = runInKWin(m_id,
                                 QStringLiteral("report({x: w.iconGeometry.x + w.iconGeometry.width / 2, y: w.iconGeometry.y + w.iconGeometry.height / 2, "
                                                "width: w.iconGeometry.width, at: w.frameGeometry.x, size: w.frameGeometry.width});"));
                return icon.value(QStringLiteral("width")).toDouble() > 0 && icon.value(QStringLiteral("at")).toInt() == x
                    && icon.value(QStringLiteral("size")).toInt() == width;
            },
            kTimeoutMs));
        return QPointF(icon.value(QStringLiteral("x")).toDouble(), icon.value(QStringLiteral("y")).toDouble()).toPoint();
    }
    /// KWin opens a window on the output whose window was activated last, also
    /// when that was in another test case.
    void sendTo(const QString &output) const
    {
        REQUIRE(QTest::qWaitFor(
            [&] {
                const auto answer = runInKWin(m_id,
                                              QStringLiteral("if (w.output.name !== '%1') {"
                                                             " workspace.sendClientToScreen(w, workspace.screens.find(screen => screen.name === '%1')); }"
                                                             " report({output: w.output.name});")
                                                  .arg(output));
                return answer.value(QStringLiteral("output")).toString() == output;
            },
            kTimeoutMs));
    }
    [[nodiscard]] bool isMinimized() const
    {
        return task().data(krema::tasks::roles().IsMinimized).toBool();
    }
    void setMinimized(bool minimized) const
    {
        REQUIRE(task().isValid());
        REQUIRE(isMinimized() != minimized);
        tasks().requestToggleMinimized(task());
        REQUIRE(QTest::qWaitFor(
            [&] {
                return isMinimized() == minimized;
            },
            kTimeoutMs));
    }

private:
    [[nodiscard]] QModelIndex task() const
    {
        for (int row = 0; row < tasks().rowCount(); ++row) {
            const QModelIndex task = tasks().index(row);
            if (task.data(Qt::DisplayRole).toString() == m_id) {
                return task;
            }
        }
        return {};
    }

    const QString m_id = QStringLiteral("krema-minimize-") + QUuid::createUuid().toString(QUuid::Id128);
    QProcess m_process;
};

/// The docks of one test case.
class Docks
{
public:
    Docks(krema::DockPlatform::VisibilityMode mode, krema::MultiDockManager::MonitorMode monitors, krema::AttentionReveal *attention = nullptr)
        : m_manager(app().settings.get(), app().model.get(), app().tracker.get())
    {
        app().settings->setVisibilityMode(static_cast<int>(mode));
        app().settings->setMonitorMode(monitors);
        if (attention) {
            m_manager.setAttentionReveal(attention);
        }
        // Its arrival would replace the docks.
        REQUIRE(QTest::qWaitFor(
            [] {
                return krema::OutputOrderMonitor::instance()->orderReady();
            },
            kTimeoutMs));
        m_manager.initialize();
        const auto noteShown = [this] {
            m_shownAtStart = m_shownAtStart || std::ranges::any_of(m_manager.shells(), [](auto *shell) {
                                 return shell->view()->visibilityController()->isDockVisible();
                             });
        };
        noteShown();
        const bool onAll = monitors == krema::MultiDockManager::AllScreens || monitors == krema::MultiDockManager::FollowActive;
        const auto count = onAll ? QGuiApplication::screens().size() : 1;
        const auto mapped = monitors == krema::MultiDockManager::FollowActive ? 1 : count;
        REQUIRE(QTest::qWaitFor(
            [&] {
                noteShown();
                const auto shells = m_manager.shells();
                return shells.size() == count
                    && std::ranges::count_if(shells,
                                             [](auto *shell) {
                                                 return shell->view()->isExposed();
                                             })
                    == mapped;
            },
            kTimeoutMs));
    }

    /// Whether a dock was out at any time until all of them were on screen.
    [[nodiscard]] bool shownAtStart() const
    {
        return m_shownAtStart;
    }

    /// The dock on @p screen, or the primary one. Looked up every time: the
    /// shell is replaced when the output order arrives, or gone with its output.
    [[nodiscard]] krema::DockVisibilityController *visibility(const QString &screen = {}) const
    {
        if (screen.isEmpty()) {
            auto *shell = m_manager.primaryShell();
            return shell ? shell->view()->visibilityController() : nullptr;
        }
        for (auto *shell : m_manager.shells()) {
            if (shell->view()->screen()->name() == screen) {
                return shell->view()->visibilityController();
            }
        }
        return nullptr;
    }
    [[nodiscard]] krema::MultiDockManager &manager()
    {
        return m_manager;
    }
    [[nodiscard]] const krema::MultiDockManager &manager() const
    {
        return m_manager;
    }
    /// The screens whose dock is mapped; one of them in Follow Active.
    [[nodiscard]] QStringList mapped() const
    {
        QStringList names;
        for (auto *shell : m_manager.shells()) {
            if (shell->view()->isVisible()) {
                names << shell->view()->screen()->name();
            }
        }
        return names;
    }
    [[nodiscard]] bool movesTo(const QString &screen) const
    {
        return QTest::qWaitFor(
            [&] {
                return mapped() == QStringList{screen};
            },
            kTimeoutMs);
    }
    [[nodiscard]] bool shown(const QString &screen = {}) const
    {
        auto *dock = visibility(screen);
        return dock && dock->isDockVisible();
    }
    [[nodiscard]] bool hidden(const QString &screen = {}) const
    {
        auto *dock = visibility(screen);
        return dock && !dock->isDockVisible();
    }
    [[nodiscard]] bool hides(const QString &screen = {}) const
    {
        return QTest::qWaitFor(
            [&] {
                return hidden(screen);
            },
            kTimeoutMs);
    }

private:
    krema::MultiDockManager m_manager;
    bool m_shownAtStart = false;
};

/// What the docks do, in order, recorded as it happens: a busy machine can keep
/// a test from looking until a dock has come out and hidden again.
class History
{
public:
    enum Event {
        Out,
        In,
        Arrived, ///< the time for the minimized window is over
        Mapped,
    };

    explicit History(const Docks &docks)
        : m_primary(docks.visibility())
    {
        m_clock.start();
        for (auto *shell : docks.manager().shells()) {
            auto *view = shell->view();
            auto *dock = view->visibilityController();
            const QString screen = view->screen()->name();
            if (dock == m_primary) {
                m_primaryScreen = screen;
            }
            QObject::connect(dock, &krema::DockVisibilityController::dockVisibleChanged, &m_context, [this, dock, screen] {
                add(dock->isDockVisible() ? Out : In, screen);
                if (m_pinned && dock->isDockVisible()) {
                    dock->holdReveal(krema::DockVisibilityController::Reveal::Minimize);
                }
            });
            QObject::connect(dock, &krema::DockVisibilityController::minimizeRevealEnded, &m_context, [this, screen] {
                add(Arrived, screen);
            });
            QObject::connect(view, &QWindow::visibleChanged, &m_context, [this, screen](bool visible) {
                if (visible) {
                    add(Mapped, screen);
                }
            });
        }
    }

    /// Forget the past. With @p pinned a dock that comes out from now on stays
    /// for its minimized window until the test ends that.
    void restart(bool pinned = false)
    {
        m_entries.clear();
        m_pinned = pinned;
    }
    [[nodiscard]] bool has(Event event, const QString &screen = {}) const
    {
        return indexOf(event, screen) >= 0;
    }
    [[nodiscard]] bool waitFor(Event event, const QString &screen = {}) const
    {
        return QTest::qWaitFor(
            [&] {
                return has(event, screen);
            },
            kTimeoutMs);
    }
    /// Whether @p first and @p second happened in this order.
    [[nodiscard]] bool inOrder(std::pair<Event, QString> first, std::pair<Event, QString> second) const
    {
        const auto a = indexOf(first.first, first.second);
        return a >= 0 && a < indexOf(second.first, second.second);
    }
    /// How long the dock was out the first time.
    [[nodiscard]] qint64 timeOut() const
    {
        const auto out = indexOf(Out, {});
        const auto in = indexOf(In, {});
        return out >= 0 && in > out ? m_entries[in].at - m_entries[out].at : -1;
    }
    /// Whether no dock comes out for a while.
    [[nodiscard]] bool staysQuiet()
    {
        restart();
        QTest::qWait(kStaysMs);
        return std::ranges::none_of(m_entries, [](const Entry &entry) {
            return entry.event == Out;
        });
    }

private:
    struct Entry {
        Event event;
        QString screen;
        qint64 at;
    };
    void add(Event event, const QString &screen)
    {
        m_entries.append({event, screen, m_clock.elapsed()});
    }
    [[nodiscard]] qsizetype indexOf(Event event, const QString &screen) const
    {
        const auto it = std::ranges::find_if(m_entries, [&](const Entry &entry) {
            return entry.event == event && entry.screen == (screen.isEmpty() ? m_primaryScreen : screen);
        });
        return it == m_entries.end() ? -1 : it - m_entries.begin();
    }

    QObject m_context;
    QElapsedTimer m_clock;
    QList<Entry> m_entries;
    const krema::DockVisibilityController *m_primary;
    QString m_primaryScreen;
    bool m_pinned = false;
};

using Mode = krema::DockPlatform::VisibilityMode;
using Reveal = krema::DockVisibilityController::Reveal;
using Access = krema::MultiDockManagerTestAccess;
using Monitors = krema::MultiDockManager::MonitorMode;

// Copies: an output, and its QScreen, can go away in any wait.
struct Output {
    QString name;
    QRect geometry;
};
struct Outputs {
    Output primary;
    Output other;
};
Outputs twoOutputs()
{
    REQUIRE(QTest::qWaitFor(
        [] {
            return krema::OutputOrderMonitor::instance()->orderReady() && QGuiApplication::screens().size() == 2;
        },
        kTimeoutMs));
    Outputs outputs;
    for (const auto *screen : QGuiApplication::screens()) {
        (screen == krema::OutputOrderMonitor::instance()->primaryScreen() ? outputs.primary : outputs.other) = Output{screen->name(), screen->geometry()};
    }
    REQUIRE((!outputs.primary.name.isEmpty() && !outputs.other.name.isEmpty()));
    return outputs;
}

bool setOutputEnabled(const QString &name, bool enabled)
{
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
    QProcess process;
    process.setProcessEnvironment(env);
    process.start(QStandardPaths::findExecutable(QStringLiteral("kscreen-doctor")),
                  {QStringLiteral("output.%1.%2").arg(name, enabled ? QStringLiteral("enable") : QStringLiteral("disable"))});
    // Not waitForFinished(): the docks have to follow meanwhile.
    return QTest::qWaitFor(
               [&] {
                   return process.state() == QProcess::NotRunning;
               },
               kTimeoutMs)
        && process.error() == QProcess::UnknownError && process.exitCode() == 0;
}

} // namespace

TEST_CASE("Minimizing a window shows the hidden dock for a moment", "[minimize-reveal]")
{
    const ControlWindow control;
    auto *settings = app().settings.get();
    settings->setRevealOnMinimize(false);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly);
    REQUIRE(docks.hides());
    History history(docks);

    // Off (the default): the dock stays hidden.
    control.setMinimized(true);
    CHECK(history.staysQuiet());
    control.setMinimized(false);

    // On: it comes out, and hides again.
    settings->setRevealOnMinimize(true);
    CHECK(history.staysQuiet());
    history.restart();
    control.setMinimized(true);
    REQUIRE(history.waitFor(History::Out));
    REQUIRE(history.waitFor(History::In));
    CHECK(history.timeOut() >= kRevealMs);

    // Restoring the window is no reason to show the dock.
    history.restart();
    control.setMinimized(false);
    CHECK_FALSE(history.has(History::Out));
    CHECK(history.staysQuiet());

    // Hiding the dock by hand wins over the reveal.
    history.restart(true);
    control.setMinimized(true);
    REQUIRE(history.waitFor(History::Out));
    REQUIRE(docks.shown());
    docks.visibility()->toggleVisibility();
    CHECK(docks.hidden());
    CHECK(history.staysQuiet());
    control.setMinimized(false);

    // Switching the setting off ends a running reveal.
    history.restart(true);
    control.setMinimized(true);
    REQUIRE(history.waitFor(History::Out));
    REQUIRE(docks.shown());
    settings->setRevealOnMinimize(false);
    CHECK(docks.hidden());
}

TEST_CASE("Only the dock KWin animates the window into comes out", "[minimize-reveal]")
{
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::AllScreens);
    const Outputs outputs = twoOutputs();
    REQUIRE(docks.hides(outputs.primary.name));
    REQUIRE(docks.hides(outputs.other.name));
    History history(docks);

    const QRect left = outputs.primary.geometry.x() < outputs.other.geometry.x() ? outputs.primary.geometry : outputs.other.geometry;
    struct Place {
        int x;
        int width;
    };
    // In the middle of each output, and near the border between them, where the
    // window's corner is closer to the other output's. The last one's center is
    // half a pixel from the border.
    for (const auto &[x, width] :
         {Place{left.x() + 300, 320}, Place{left.x() + left.width() + 300, 320}, Place{left.x() + 640, 320}, Place{left.right() - 160, 321}}) {
        CAPTURE(x);
        const QPoint icon = control.moveTo(x, width);
        const bool toPrimary = outputs.primary.geometry.contains(icon);
        REQUIRE((toPrimary || outputs.other.geometry.contains(icon)));
        const QString target = toPrimary ? outputs.primary.name : outputs.other.name;
        const QString other = toPrimary ? outputs.other.name : outputs.primary.name;

        history.restart();
        control.setMinimized(true);
        CHECK(history.waitFor(History::In, target));
        CHECK(history.has(History::Out, target));
        CHECK_FALSE(history.has(History::Out, other));
        control.setMinimized(false);
    }
}

TEST_CASE("A window without an icon in the dock does not show it", "[minimize-reveal]")
{
    QDBusInterface desktops(QStringLiteral("org.kde.KWin"), QStringLiteral("/VirtualDesktopManager"), QStringLiteral("org.kde.KWin.VirtualDesktopManager"));
    QDBusInterface kwin(QStringLiteral("org.kde.KWin"), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"));
    REQUIRE(desktops.call(QStringLiteral("createDesktop"), 1U, QStringLiteral("Second")).type() == QDBusMessage::ReplyMessage);
    const auto showDesktop = [&](int desktop) {
        const QVariant before = app().model->currentDesktop();
        return QDBusReply<bool>(kwin.call(QStringLiteral("setCurrentDesktop"), desktop)).value()
            && QTest::qWaitFor(
                   [&] {
                       return app().model->currentDesktop() != before;
                   },
                   kTimeoutMs);
    };
    const auto cleanup = qScopeGuard([&] {
        kwin.call(QStringLiteral("setCurrentDesktop"), 1);
        app().model->setVirtualDesktopMode(0);
    });

    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly);
    REQUIRE(docks.hides());
    History history(docks);
    REQUIRE(showDesktop(2));

    // The dock shows the windows of all desktops.
    control.setMinimized(true);
    CHECK(history.waitFor(History::In));
    control.setMinimized(false);

    // Only those of the current one.
    app().model->setVirtualDesktopMode(2);
    history.restart();
    control.setMinimized(true);
    CHECK_FALSE(history.has(History::Out));
    CHECK(history.staysQuiet());
    // The icon coming back is no reason to show the dock.
    REQUIRE(showDesktop(1));
    CHECK_FALSE(history.has(History::Out));
    CHECK(history.staysQuiet());
    control.setMinimized(false);
    control.setMinimized(true);
    CHECK(history.waitFor(History::Out));
}

TEST_CASE("A dock dodging another window comes out for the minimized one", "[minimize-reveal]")
{
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::DodgeWindows, Monitors::PrimaryOnly);
    const ControlWindow covering(QStringLiteral("maximized"));
    covering.sendTo(docks.manager().primaryShell()->view()->screen()->name());
    REQUIRE(docks.hides());
    History history(docks);

    control.setMinimized(true);
    REQUIRE(history.waitFor(History::Out));
    REQUIRE(history.waitFor(History::In));
    CHECK(history.timeOut() >= kRevealMs);
}

TEST_CASE("Attention and a minimized window hold the dock independently", "[minimize-reveal]")
{
    const QList<krema::TaskAttention> asking{{.key = QStringLiteral("asking"), .demanding = true}};
    krema::AttentionReveal attention;
    attention.setDuration(0); // until it is cleared
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly, &attention);
    REQUIRE(docks.hides());
    History history(docks);

    // The end of the minimize animation leaves the attention's hold alone.
    attention.update(asking);
    REQUIRE(docks.shown());
    control.setMinimized(true);
    REQUIRE(history.waitFor(History::Arrived));
    CHECK_FALSE(history.has(History::In));
    CHECK(docks.shown());

    // And the end of the attention that of the animation.
    docks.visibility()->holdReveal(Reveal::Minimize);
    attention.reset();
    REQUIRE_FALSE(attention.isRevealing());
    CHECK(docks.shown());
    docks.visibility()->releaseReveal(Reveal::Minimize);
    CHECK(docks.hidden());
}

TEST_CASE("Windows that are minimized from the start do not show the dock", "[minimize-reveal]")
{
    // Before the dock.
    const ControlWindow early;
    early.setMinimized(true);
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly);
    CHECK_FALSE(docks.shownAtStart());
    History history(docks);
    CHECK(history.staysQuiet());

    // While the dock is there.
    history.restart();
    const ControlWindow late(QStringLiteral("minimized"));
    CHECK_FALSE(history.has(History::Out));
    CHECK(history.staysQuiet());
    REQUIRE(late.isMinimized());

    // Both still count once they have been open.
    for (const auto *window : {&early, &late}) {
        window->setMinimized(false);
        history.restart();
        window->setMinimized(true);
        CHECK(history.waitFor(History::In));
        CHECK(history.has(History::Out));
    }
}

TEST_CASE("Toggle Dock hides the dock a window minimizes to on another output", "[minimize-reveal]")
{
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    Docks docks(Mode::AutoHide, Monitors::AllScreens);
    const auto [primary, other] = twoOutputs();
    REQUIRE(docks.hides(primary.name));
    REQUIRE(docks.hides(other.name));
    REQUIRE(other.geometry.contains(control.moveTo(other.geometry.x() + 300)));
    History history(docks);
    history.restart(true);

    control.setMinimized(true);
    REQUIRE(history.waitFor(History::Out, other.name));
    REQUIRE(docks.shown(other.name));
    docks.manager().toggleDock();
    CHECK(docks.hidden(other.name));
    CHECK_FALSE(history.has(History::Out, primary.name));
    CHECK(history.staysQuiet());

    // Without a reveal it is the primary dock's again.
    docks.manager().toggleDock();
    CHECK(docks.shown(primary.name));
    CHECK(docks.hidden(other.name));
    docks.manager().toggleDock();
    CHECK(docks.hidden(primary.name));
}

// The table in TC VIS-013.
TEST_CASE("Toggle Dock hides every dock that is held out", "[minimize-reveal]")
{
    const auto [primary, other] = twoOutputs();
    krema::AttentionReveal attention;
    attention.setDuration(0); // until it is cleared
    KConfigGroup override(KSharedConfig::openConfig(QStringLiteral("kremarc")), QStringLiteral("Screen-%1").arg(primary.name));
    const auto restore = qScopeGuard([&] {
        override.deleteGroup();
    });
    struct Row {
        const char *what;
        bool attention;
        bool minimize; // to the other dock
        QString hovered;
        bool primaryNeverHides = false;
    };
    for (const auto &row : {Row{"minimize", false, true, {}},
                            Row{"minimize, pointer on that dock", false, true, other.name},
                            Row{"attention", true, false, {}},
                            Row{"attention, pointer on the primary dock", true, false, primary.name},
                            Row{"attention, pointer on the other dock", true, false, other.name},
                            Row{"attention and minimize", true, true, {}},
                            Row{"attention, primary dock never hides", true, false, {}, true},
                            Row{"attention and minimize, primary dock never hides", true, true, {}, true}}) {
        CAPTURE(row.what);
        if (row.primaryNeverHides) {
            override.writeEntry("VisibilityMode", 0);
        }
        Docks docks(Mode::AutoHide, Monitors::AllScreens, &attention);
        REQUIRE((row.primaryNeverHides || docks.hides(primary.name)));
        REQUIRE(docks.hides(other.name));
        if (row.attention) {
            attention.reset();
            attention.update({{.key = QStringLiteral("asking"), .demanding = true}});
            REQUIRE(docks.shown(primary.name));
        }
        if (row.minimize) {
            docks.visibility(other.name)->holdReveal(Reveal::Minimize);
        }
        if (!row.hovered.isEmpty()) {
            docks.visibility(row.hovered)->setHovered(true);
        }
        REQUIRE(docks.shown(other.name));

        docks.manager().toggleDock();
        CHECK(docks.shown(primary.name) == row.primaryNeverHides);
        CHECK(docks.hidden(other.name));
        CHECK_FALSE(attention.isRevealing());
        CHECK_FALSE(docks.visibility(other.name)->isRevealHeld(Reveal::Minimize));
    }
}

TEST_CASE("Toggle Dock hides a single dock whatever shows it", "[minimize-reveal]")
{
    krema::AttentionReveal attention;
    attention.setDuration(0); // until it is cleared
    Docks docks(Mode::AutoHide, Monitors::PrimaryOnly, &attention);
    REQUIRE(docks.hides());
    for (const bool hovered : {false, true}) {
        CAPTURE(hovered);
        attention.reset();
        attention.update({{.key = QStringLiteral("asking"), .demanding = true}});
        docks.visibility()->holdReveal(Reveal::Minimize);
        docks.visibility()->setHovered(hovered);
        REQUIRE(docks.shown());
        docks.manager().toggleDock();
        CHECK(docks.hidden());
        CHECK_FALSE(attention.isRevealing());
        docks.manager().toggleDock();
        CHECK(docks.shown());
        docks.manager().toggleDock();
        CHECK(docks.hidden());
    }
}

namespace
{

/// Follow Active by focus, with a window on each output. The dock and the
/// focus are on the first one.
struct FocusFixture {
    FocusFixture()
        : outputs(twoOutputs())
        , docks((app().settings->setFollowActiveTrigger(1), Mode::AutoHide), Monitors::FollowActive)
    {
        static_cast<void>(there.moveTo(second().geometry.x() + 300));
        static_cast<void>(here.moveTo(first().geometry.x() + 300));
        here.activate(); // the window opened last has the focus already
        focus(there, second());
        REQUIRE(docks.movesTo(second().name));
        focus(here, first());
        REQUIRE(docks.movesTo(first().name));
        REQUIRE(docks.hides(first().name));
    }
    [[nodiscard]] const Output &first() const
    {
        return outputs.primary;
    }
    [[nodiscard]] const Output &second() const
    {
        return outputs.other;
    }
    void focus(const ControlWindow &window, const Output &output)
    {
        window.activate();
        REQUIRE(focusArrives(output));
    }
    [[nodiscard]] bool focusArrives(const Output &output)
    {
        return QTest::qWaitFor(
            [&] {
                return Access::focusedScreen(docks.manager()) == output.name;
            },
            kTimeoutMs);
    }
    [[nodiscard]] bool debounceEnds()
    {
        return QTest::qWaitFor(
            [&] {
                return !Access::isDebouncing(docks.manager());
            },
            kTimeoutMs);
    }

    const Outputs outputs;
    Docks docks;
    const ControlWindow here{QString(), kApps[0]};
    const ControlWindow there{QString(), kApps[1]};
};

} // namespace

TEST_CASE("The dock follows the focus only after the window has arrived", "[minimize-reveal]")
{
    app().settings->setRevealOnMinimize(true);
    FocusFixture f;
    History history(f.docks);

    SECTION("on its own")
    {
        f.here.setMinimized(true);
        f.focus(f.there, f.second());
        REQUIRE(history.waitFor(History::Mapped, f.second().name));
        CHECK(history.inOrder({History::Out, f.first().name}, {History::Arrived, f.first().name}));
        CHECK(history.inOrder({History::Arrived, f.first().name}, {History::Mapped, f.second().name}));
        CHECK(f.docks.movesTo(f.second().name));
    }
    SECTION("when that is cut short")
    {
        history.restart(true);
        f.here.setMinimized(true);
        f.focus(f.there, f.second());
        REQUIRE(f.debounceEnds());
        REQUIRE(Access::isFocusWaiting(f.docks.manager()));
        REQUIRE(f.docks.mapped() == QStringList{f.first().name});
        REQUIRE(f.docks.shown(f.first().name));

        SECTION("by Toggle Dock")
        {
            f.docks.manager().toggleDock();
            CHECK(f.docks.hidden(f.first().name));
            CHECK(f.docks.movesTo(f.second().name));
        }
        SECTION("by the setting")
        {
            app().settings->setRevealOnMinimize(false);
            CHECK(f.docks.movesTo(f.second().name));
        }
        SECTION("by another monitor mode")
        {
            f.docks.manager().setMonitorMode(Monitors::PrimaryOnly);
            CHECK_FALSE(Access::isFocusWaiting(f.docks.manager()));
            CHECK(f.docks.movesTo(f.first().name));
        }
        SECTION("by unplugging the output")
        {
            const auto restore = qScopeGuard([&] {
                setOutputEnabled(f.first().name, true);
                QTest::qWaitFor(
                    [] {
                        return QGuiApplication::screens().size() == 2;
                    },
                    kTimeoutMs);
            });
            REQUIRE(setOutputEnabled(f.first().name, false));
            CHECK(f.docks.movesTo(f.second().name));
            CHECK_FALSE(Access::isFocusWaiting(f.docks.manager()));
        }
    }
}

TEST_CASE("The dock stays when the focus comes back in time", "[minimize-reveal]")
{
    app().settings->setRevealOnMinimize(true);
    FocusFixture f;
    History history(f.docks);
    auto &manager = f.docks.manager();

    SECTION("without a reveal")
    {
        Access::holdDebounce(manager);
        f.focus(f.there, f.second());
        REQUIRE(Access::isDebouncing(manager));
        f.focus(f.here, f.first());
    }
    SECTION("around a reveal")
    {
        history.restart(true);
        f.here.setMinimized(true);
        f.focus(f.there, f.second());
        REQUIRE(f.debounceEnds());
        REQUIRE(Access::isFocusWaiting(manager));
        Access::holdDebounce(manager);

        SECTION("during it")
        {
            f.here.setMinimized(false);
            f.focus(f.here, f.first());
            f.docks.visibility(f.first().name)->releaseReveal(Reveal::Minimize);
        }
        SECTION("after it")
        {
            f.docks.visibility(f.first().name)->releaseReveal(Reveal::Minimize);
            REQUIRE(Access::isDebouncing(manager));
            f.here.setMinimized(false);
            f.focus(f.here, f.first());
        }
        REQUIRE(Access::isDebouncing(manager));
    }

    Access::endDebounce(manager);
    CHECK(f.docks.mapped() == QStringList{f.first().name});
    CHECK_FALSE(Access::isFocusWaiting(manager));
    CHECK_FALSE(history.has(History::Mapped, f.second().name));

    // The next one is followed.
    f.focus(f.there, f.second());
    CHECK(f.docks.movesTo(f.second().name));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();
    if (argc > 4 && qstrcmp(argv[1], kControlArg) == 0) {
        return runControlWindow(argc, argv);
    }

    // Opt into the layer-shell platform plugin. Equivalent to the deprecated
    // LayerShellQt::Shell::useLayerShell(), which only sets this variable.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

    QApplication application(argc, argv);
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();
    if (!installDesktopEntries()) {
        qCritical("Cannot install the desktop entries of the test windows");
        return 1;
    }
    app(); // loads the task roles every case reads

    return Catch::Session().run(argc, argv);
}
