// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// With "Show the dock when a window is minimized", the hidden dock a window
// minimizes to comes out and hides again by itself; without it the dock stays
// hidden. Restoring the window never shows the dock.
//
// Drives the real MultiDockManager against a KWin virtual compositor with
// ordinary windows from child processes. Refuses to run outside
// run-with-kwin.sh: it would minimize windows and load scripts in the live KWin.

#include "krema.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/taskbackend.h"
#include "shell/attentionreveal.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"

#include <KAboutData>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QQuickStyle>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QTemporaryFile>
#include <QTest>
#include <QUuid>
#include <QtQml>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string_view>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{

constexpr int kTimeoutMs = 15000;
constexpr auto kControlArg = "--control-window";
// The dock is out for 1.5 s.
constexpr int kStaysMs = 700;
constexpr int kHidesMs = 3000;

/// Whether run-with-kwin.sh started this process: it alone sets the log path,
/// and the runtime and config directories lie next to that log.
bool isIsolated()
{
    const char *log = std::getenv("KREMA_TEST_KWIN_LOG");
    const char *runtime = std::getenv("XDG_RUNTIME_DIR");
    const char *config = std::getenv("XDG_CONFIG_HOME");
    const char *display = std::getenv("WAYLAND_DISPLAY");
    if (!log || !runtime || !config || !display) {
        return false;
    }
    const auto scratch = std::filesystem::path(log).parent_path();
    std::error_code error;
    return runtime == scratch / "runtime" && config == scratch / "config" && std::string_view(display) == "krema-test"
        && std::filesystem::is_socket(scratch / "runtime" / display, error);
}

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
// Arguments: its id, which is also its title, and how to open it.
int runControlWindow(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    QGuiApplication::setDesktopFileName(QStringLiteral("krema-minimize-control"));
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
    const QByteArray state = argc > 3 ? argv[3] : "";
    if (state == "maximized") {
        window.showMaximized();
    } else if (state == "minimized") {
        window.showMinimized();
    } else {
        window.show();
    }
    return application.exec();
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
    QTemporaryFile file;
    if (!file.open()) {
        return {};
    }
    file.write(QStringLiteral("function report(value) { console.info('%1 ' + JSON.stringify(value)); }\n"
                              "const w = workspace.windowList().find(window => window.caption === '%2');\n%3\n")
                   .arg(token, title, body)
                   .toUtf8());
    file.flush();
    QDBusInterface scripting(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"), QStringLiteral("org.kde.kwin.Scripting"));
    const QDBusReply<int> id = scripting.call(QStringLiteral("loadScript"), file.fileName(), token);
    if (!id.isValid() || id.value() < 0) {
        return {};
    }
    QDBusInterface(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting/Script%1").arg(id.value()), QStringLiteral("org.kde.kwin.Script"))
        .call(QStringLiteral("run"));
    QJsonObject result;
    QTest::qWaitFor(
        [&] {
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
    scripting.call(QStringLiteral("unloadScript"), token);
    return result;
}

/// An application window of this run, never another one with a similar title.
class ControlWindow
{
public:
    explicit ControlWindow(const QString &state = {})
    {
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
        m_process.setProcessEnvironment(env);
        m_process.start(QCoreApplication::applicationFilePath(), {QLatin1String(kControlArg), m_id, state});
        REQUIRE(m_process.waitForStarted(kTimeoutMs));
        REQUIRE(QTest::qWaitFor(
            [this] {
                return task().isValid();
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
        m_manager.initialize();
        const auto noteShown = [this] {
            m_shownAtStart = m_shownAtStart || std::ranges::any_of(m_manager.shells(), [](auto *shell) {
                                 return shell->view()->visibilityController()->isDockVisible();
                             });
        };
        noteShown();
        const auto count = monitors == krema::MultiDockManager::AllScreens ? QGuiApplication::screens().size() : 1;
        REQUIRE(QTest::qWaitFor(
            [&] {
                noteShown();
                const auto shells = m_manager.shells();
                return shells.size() == count && std::ranges::all_of(shells, [](auto *shell) {
                           return shell->view()->isExposed();
                       });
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
    [[nodiscard]] bool comesOut(int timeoutMs, const QString &screen = {}) const
    {
        return QTest::qWaitFor(
            [&] {
                return shown(screen);
            },
            timeoutMs);
    }
    [[nodiscard]] bool hides(int timeoutMs, const QString &screen = {}) const
    {
        return QTest::qWaitFor(
            [&] {
                return hidden(screen);
            },
            timeoutMs);
    }

private:
    krema::MultiDockManager m_manager;
    bool m_shownAtStart = false;
};

using Mode = krema::DockPlatform::VisibilityMode;
using Monitors = krema::MultiDockManager::MonitorMode;

} // namespace

TEST_CASE("Minimizing a window shows the hidden dock for a moment", "[minimize-reveal]")
{
    const ControlWindow control;
    auto *settings = app().settings.get();
    settings->setRevealOnMinimize(false);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly);
    REQUIRE(docks.hides(kTimeoutMs));

    // Off (the default): the dock stays hidden.
    control.setMinimized(true);
    CHECK_FALSE(docks.comesOut(kStaysMs));
    control.setMinimized(false);

    // On: it comes out at once, and hides again.
    settings->setRevealOnMinimize(true);
    QTest::qWait(300);
    CHECK(docks.hidden());
    control.setMinimized(true);
    CHECK(docks.comesOut(250));
    QTest::qWait(kStaysMs);
    CHECK(docks.shown());
    CHECK(docks.hides(kHidesMs));

    // Restoring the window is no reason to show the dock.
    control.setMinimized(false);
    CHECK_FALSE(docks.comesOut(kStaysMs));

    // Hiding the dock by hand wins over the reveal.
    control.setMinimized(true);
    REQUIRE(docks.comesOut(250));
    REQUIRE(docks.visibility());
    docks.visibility()->toggleVisibility();
    CHECK(docks.hidden());
    CHECK_FALSE(docks.comesOut(kStaysMs));
    control.setMinimized(false);

    // Switching the setting off ends a running reveal.
    control.setMinimized(true);
    REQUIRE(docks.comesOut(250));
    settings->setRevealOnMinimize(false);
    CHECK(docks.hides(300));
}

TEST_CASE("Only the dock KWin animates the window into comes out", "[minimize-reveal]")
{
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::AllScreens);
    // Copies: an output, and its QScreen, can go away in any wait below.
    struct Output {
        QString name;
        QRect geometry;
    };
    QList<Output> outputs;
    for (const auto *screen : QGuiApplication::screens()) {
        outputs.append({screen->name(), screen->geometry()});
    }
    REQUIRE(outputs.size() == 2);
    for (const auto &output : outputs) {
        REQUIRE(docks.hides(kTimeoutMs, output.name));
    }

    const QRect left = outputs[0].geometry.x() < outputs[1].geometry.x() ? outputs[0].geometry : outputs[1].geometry;
    // In the middle of each output, and near the border between them, where the
    // window's corner is closer to the other output's.
    for (const int x : {left.x() + 300, left.x() + left.width() + 300, left.x() + 640}) {
        CAPTURE(x);
        runInKWin(control.id(), QStringLiteral("w.frameGeometry = {x: %1, y: 200, width: 320, height: 240}; report({});").arg(x));
        QJsonObject icon;
        REQUIRE(QTest::qWaitFor(
            [&] {
                icon = runInKWin(control.id(),
                                 QStringLiteral("report({x: w.iconGeometry.x + w.iconGeometry.width / 2, y: w.iconGeometry.y + w.iconGeometry.height / 2, "
                                                "width: w.iconGeometry.width, at: w.frameGeometry.x});"));
                return icon.value(QStringLiteral("width")).toDouble() > 0 && icon.value(QStringLiteral("at")).toInt() == x;
            },
            kTimeoutMs));
        const QPoint center = QPointF(icon.value(QStringLiteral("x")).toDouble(), icon.value(QStringLiteral("y")).toDouble()).toPoint();
        REQUIRE((outputs[0].geometry.contains(center) || outputs[1].geometry.contains(center)));
        const bool first = outputs[0].geometry.contains(center);
        const QString target = outputs[first ? 0 : 1].name;
        const QString other = outputs[first ? 1 : 0].name;

        control.setMinimized(true);
        CHECK(docks.comesOut(250, target));
        CHECK_FALSE(docks.comesOut(kStaysMs, other));
        CHECK(docks.shown(target));
        CHECK(docks.hides(kHidesMs, target));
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
    REQUIRE(docks.hides(kTimeoutMs));
    REQUIRE(showDesktop(2));

    // The dock shows the windows of all desktops.
    control.setMinimized(true);
    CHECK(docks.comesOut(250));
    CHECK(docks.hides(kHidesMs));
    control.setMinimized(false);

    // Only those of the current one.
    app().model->setVirtualDesktopMode(2);
    control.setMinimized(true);
    CHECK_FALSE(docks.comesOut(kStaysMs));
    // The icon coming back is no reason to show the dock.
    REQUIRE(showDesktop(1));
    CHECK_FALSE(docks.comesOut(kStaysMs));
    control.setMinimized(false);
    control.setMinimized(true);
    CHECK(docks.comesOut(250));
}

TEST_CASE("A dock dodging another window comes out for the minimized one", "[minimize-reveal]")
{
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::DodgeWindows, Monitors::PrimaryOnly);
    REQUIRE(docks.comesOut(kTimeoutMs));
    const ControlWindow covering(QStringLiteral("maximized"));
    REQUIRE(docks.hides(kTimeoutMs));

    control.setMinimized(true);
    CHECK(docks.comesOut(250));
    QTest::qWait(kStaysMs);
    CHECK(docks.shown());
    CHECK(docks.hides(kHidesMs));
}

TEST_CASE("Attention and a minimized window hold the dock independently", "[minimize-reveal]")
{
    const auto asking = [](bool demanding) {
        return QList<krema::TaskAttention>{{.key = QStringLiteral("asking"), .demanding = demanding}};
    };
    krema::AttentionReveal attention;
    attention.setDuration(0); // until it is cleared
    const ControlWindow control;
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly, &attention);
    REQUIRE(docks.hides(kTimeoutMs));

    // The end of the minimize animation leaves the attention's hold alone.
    attention.update(asking(true));
    CHECK(docks.shown());
    control.setMinimized(true);
    QTest::qWait(2000);
    CHECK(docks.shown());

    // And the end of the attention that of the animation.
    control.setMinimized(false);
    control.setMinimized(true);
    attention.reset();
    REQUIRE_FALSE(attention.isRevealing());
    QTest::qWait(kStaysMs);
    CHECK(docks.shown());
    CHECK(docks.hides(kHidesMs));

    // Hiding the dock by hand ends both.
    attention.update(asking(true));
    control.setMinimized(false);
    control.setMinimized(true);
    REQUIRE(docks.shown());
    REQUIRE(docks.visibility());
    docks.visibility()->toggleVisibility();
    CHECK(docks.hidden());
    CHECK_FALSE(attention.isRevealing());
    CHECK_FALSE(docks.comesOut(kStaysMs));
}

TEST_CASE("Windows that are minimized from the start do not show the dock", "[minimize-reveal]")
{
    // Before the dock.
    const ControlWindow early;
    early.setMinimized(true);
    app().settings->setRevealOnMinimize(true);
    const Docks docks(Mode::AutoHide, Monitors::PrimaryOnly);
    CHECK_FALSE(docks.shownAtStart());
    CHECK_FALSE(docks.comesOut(kStaysMs));

    // While the dock is there.
    const ControlWindow late(QStringLiteral("minimized"));
    CHECK_FALSE(docks.comesOut(kStaysMs));
    REQUIRE(late.isMinimized());

    // Both still count once they have been open.
    for (const auto *window : {&early, &late}) {
        window->setMinimized(false);
        window->setMinimized(true);
        CHECK(docks.comesOut(250));
        CHECK(docks.hides(kHidesMs));
    }
}

int main(int argc, char *argv[])
{
    if (!isIsolated()) {
        std::fputs("Refusing to run in this session. Use: dbus-run-session -- tests/run-with-kwin.sh <this test>\n", stderr);
        return 1;
    }
    if (argc > 2 && qstrcmp(argv[1], kControlArg) == 0) {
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
    app(); // loads the task roles every case reads

    return Catch::Session().run(argc, argv);
}
