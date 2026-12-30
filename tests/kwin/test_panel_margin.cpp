// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The floating gap is measured from the panels on the dock's edge (issue #90).
//
// Drives the real MultiDockManager against a KWin virtual compositor. A
// stand-in panel runs in a child process (this binary in helper mode), so
// KWin reports it under a pid other than Krema's, exactly like plasmashell:
// a 500x60 layer surface on the Top layer, namespace "dock", anchored to the
// bottom edge only, reserving 44 px (a floating Plasma panel: the surface
// also holds the panel's own floating gap). A second stand-in reserves
// nothing, like an auto-hide, dodge or windows-go-below panel.
//
// Moving the gap reference moves the Always visible reservation between the
// dock surface and its probe. An ordinary window from another helper process,
// maximized by KWin, must end at exactly one reservation after every switch
// and after Krema restarts, not at a full-output or doubly reserved size.
//
// An auto-hide dock past the panel is revealed from the outer screen edge
// (watched by a KWin script) or, with Reveal trigger set to Dock position,
// from the strip past the panels' band. Real pointer motion and clicks go
// through KWin's fake-input protocol; the stand-in panel logs the presses it
// receives, so the test sees that the dock never takes the panel's clicks.
//
// Geometry comes from KWin itself: a one-shot KWin script (loaded through
// org.kde.kwin.Scripting) reports every dock-type window's frame and each
// output's MaximizeArea back to this process over D-Bus. The dock bar's
// screen rect is the dock surface's KWin frame plus the panel rect QML
// reports to DockVisibilityController (surface-local).
//
// Must run under run-with-kwin.sh, which provides WAYLAND_DISPLAY, a private
// session bus and throwaway XDG directories.

#include "../isolatedsession.h"
#include "../waitlimit.h"

// Test-only access to the platform's private handoff state. Include all
// headers pulled by the platform header before redefining private.
#include "fakepointer.h"
#include <QMargins>
#include <QPointer>
#include <QRegion>
#include <QScreen>
#include <QSignalSpy>
#include <QSize>
#include <QWindow>
#include <functional>
#include <memory>
#include <sstream>
#define private public
#include "platform/waylanddockplatform.h"
#undef private
#include "config/decorations.h"
#include "config/screensettings.h"
#include "krema.h"

#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/recentapps.h"
#include "platform/kwinpanelwatcher.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"
#include "style/backgroundstyle.h"
#include "utils/inputregion.h"
#include "utils/surfacegeometry.h"

#include <KAboutData>
#include <KSycoca>
#include <Kirigami/Platform/Units>
#include <LayerShellQt/Window>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QExposeEvent>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QRasterWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScreen>
#include <QSet>
#include <QSignalSpy>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QVersionNumber>
#include <QtQml>

#include <cmath>
#include <csignal>

#include <memory>
#include <optional>
#include <source_location>
#include <sys/prctl.h>
#include <vector>
#include <wayland-client.h>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

// Named, not anonymous: KWinQuery below goes through moc.
namespace panelmargin
{

using krema::test::kTimeoutMs;
constexpr int kQueryTimeoutMs = 5000;
constexpr auto kPanelArg = "--stand-in-panel";
constexpr auto kMaximizedArg = "--maximized-window";
constexpr auto kWatcherArg = "--panel-watcher";
constexpr auto kSilentArg = "--silent-kwin";
constexpr auto kMaximizedTitle = "krema-panel-margin-maximized";

// DockView::s_padding (src/shell/dockview.h), private there.
constexpr int kDockPadding = 8;

// The stand-in panel: a floating Plasma panel's surface and reservation.
constexpr int kPanelLength = 500;
constexpr int kPanelDepth = 60;
constexpr int kPanelZone = 44;

constexpr int kEdgeBottom = 1;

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
        a->settings->setMonitorMode(krema::MultiDockManager::PrimaryOnly);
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
        krema::registerDecorations(settings);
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

// Always visible on the selected edge, with the given gap reference, margin,
// floating state, and reservation state. Set before the manager exists, or live.
void configure(int reference, int margin, int edge = kEdgeBottom, bool floating = true, bool reserve = true)
{
    auto *s = app().settings.get();
    s->setEdge(edge);
    s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AlwaysVisible));
    s->setReserveScreenSpace(reserve);
    s->setFloating(floating);
    s->setShadowEnabled(false);
    s->setFloatingMargin(margin);
    s->setFloatingMarginReference(reference);
}

// ---------------------------------------------------------------------------
// KWin's view of the session
// ---------------------------------------------------------------------------

struct OutputState {
    QRect geometry;
    QRect maximizeArea;
};

struct DockWindow {
    qint64 pid = 0;
    QString output;
    QRect frame;
};

/// An ordinary (xdg toplevel) window as KWin reports it.
struct NormalWindow {
    qint64 pid = 0;
    QString caption;
    QString output;
    QRect frame;
    /// clientArea(KWin.MaximizeArea, window).
    QRect maximizeArea;
};

struct Snapshot {
    QHash<QString, OutputState> outputs;
    QList<DockWindow> docks;
    QList<NormalWindow> normals;
};

QRect rectFrom(const QJsonValue &value)
{
    const QJsonArray a = value.toArray();
    if (a.size() != 4) {
        return {};
    }
    return QRect(std::lround(a.at(0).toDouble()), std::lround(a.at(1).toDouble()), std::lround(a.at(2).toDouble()), std::lround(a.at(3).toDouble()));
}

// One-shot report of every dock-type and normal window and each output's work
// area, after running an optional action (%5, a JS statement block).
// %1 service, %2 object path, %3 interface, %4 token.
const char kQueryScript[] = R"JS(
function rectOf(g) {
    return [Math.round(g.x), Math.round(g.y), Math.round(g.width), Math.round(g.height)];
}
(function () {
%5
})();
var outputs = {};
var screens = workspace.screens;
for (var i = 0; i < screens.length; ++i) {
    outputs[screens[i].name] = {
        geometry: rectOf(screens[i].geometry),
        maximizeArea: rectOf(workspace.clientArea(KWin.MaximizeArea, screens[i], workspace.currentDesktop))
    };
}
var docks = [];
var normals = [];
var windows = workspace.windowList();
for (var j = 0; j < windows.length; ++j) {
    var w = windows[j];
    if (w.deleted) {
        continue;
    }
    if (w.dock) {
        docks.push({ pid: w.pid, output: w.output ? w.output.name : "", frame: rectOf(w.frameGeometry) });
    } else if (w.normalWindow) {
        normals.push({ pid: w.pid, caption: w.caption, output: w.output ? w.output.name : "",
                       frame: rectOf(w.frameGeometry), maximizeArea: rectOf(workspace.clientArea(KWin.MaximizeArea, w)) });
    }
}
callDBus("%1", "%2", "%3", "report", "%4", JSON.stringify({ outputs: outputs, docks: docks, normals: normals }));
)JS";

/// Runs kQueryScript in KWin and receives its report over D-Bus.
class KWinQuery : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.bhyoo.krema.test.PanelMargin")

public:
    static KWinQuery &instance()
    {
        static KWinQuery *query = new KWinQuery;
        return *query;
    }

    /// KWin's current state after running @p action (JS statements) in KWin;
    /// nullopt when KWin did not answer in time.
    std::optional<Snapshot> snapshot(const QString &action = {})
    {
        auto bus = QDBusConnection::sessionBus();
        if (!m_registered) {
            m_registered = bus.registerObject(QLatin1String(kPath), this, QDBusConnection::ExportScriptableSlots);
            if (!m_registered) {
                qWarning() << "Cannot register" << kPath << bus.lastError().message();
                return std::nullopt;
            }
        }

        const QString token = QString::number(++m_counter);
        QTemporaryFile file(QDir::tempPath() + QStringLiteral("/krema-panel-margin-test-XXXXXX.js"));
        if (!file.open()) {
            return std::nullopt;
        }
        file.write(QString::fromLatin1(kQueryScript)
                       .arg(bus.baseService(), QLatin1String(kPath), QStringLiteral("com.bhyoo.krema.test.PanelMargin"), token, action)
                       .toUtf8());
        file.flush();

        const QString plugin = QStringLiteral("krema-panel-margin-test-%1-%2").arg(QCoreApplication::applicationPid()).arg(token);
        auto load = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                   QStringLiteral("/Scripting"),
                                                   QStringLiteral("org.kde.kwin.Scripting"),
                                                   QStringLiteral("loadScript"));
        load << file.fileName() << plugin;
        const QDBusReply<int> id = bus.call(load, QDBus::Block, kQueryTimeoutMs);
        if (!id.isValid() || id.value() < 0) {
            qWarning() << "KWin refused the query script:" << id.error().message();
            return std::nullopt;
        }
        const auto unload = qScopeGuard([&] {
            auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                          QStringLiteral("/Scripting"),
                                                          QStringLiteral("org.kde.kwin.Scripting"),
                                                          QStringLiteral("unloadScript"));
            message << plugin;
            bus.call(message, QDBus::Block, kQueryTimeoutMs);
        });
        // Not run() of the script: another one can have the same number.
        auto run = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                  QStringLiteral("/Scripting"),
                                                  QStringLiteral("org.kde.kwin.Scripting"),
                                                  QStringLiteral("start"));
        m_reply.reset();
        bus.call(run, QDBus::Block, kQueryTimeoutMs);

        const bool answered = QTest::qWaitFor(
            [&] {
                return m_reply.has_value() && m_reply->first == token;
            },
            kQueryTimeoutMs);
        if (!answered) {
            return std::nullopt;
        }
        return parse(m_reply->second);
    }

public Q_SLOTS:
    Q_SCRIPTABLE void report(const QString &token, const QString &json)
    {
        m_reply = std::make_pair(token, json);
    }

private:
    static constexpr auto kPath = "/com/bhyoo/krema/test/PanelMargin";

    static std::optional<Snapshot> parse(const QString &json)
    {
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject()) {
            qWarning() << "Malformed KWin report:" << error.errorString();
            return std::nullopt;
        }
        Snapshot snapshot;
        const QJsonObject outputs = doc.object().value(QStringLiteral("outputs")).toObject();
        for (auto it = outputs.begin(); it != outputs.end(); ++it) {
            const QJsonObject entry = it.value().toObject();
            snapshot.outputs.insert(it.key(),
                                    OutputState{rectFrom(entry.value(QStringLiteral("geometry"))), rectFrom(entry.value(QStringLiteral("maximizeArea")))});
        }
        const QJsonArray docks = doc.object().value(QStringLiteral("docks")).toArray();
        for (const QJsonValue &value : docks) {
            const QJsonObject entry = value.toObject();
            snapshot.docks.append(DockWindow{entry.value(QStringLiteral("pid")).toInteger(),
                                             entry.value(QStringLiteral("output")).toString(),
                                             rectFrom(entry.value(QStringLiteral("frame")))});
        }
        const QJsonArray normals = doc.object().value(QStringLiteral("normals")).toArray();
        for (const QJsonValue &value : normals) {
            const QJsonObject entry = value.toObject();
            snapshot.normals.append(NormalWindow{entry.value(QStringLiteral("pid")).toInteger(),
                                                 entry.value(QStringLiteral("caption")).toString(),
                                                 entry.value(QStringLiteral("output")).toString(),
                                                 rectFrom(entry.value(QStringLiteral("frame"))),
                                                 rectFrom(entry.value(QStringLiteral("maximizeArea")))});
        }
        return snapshot;
    }

    bool m_registered = false;
    int m_counter = 0;
    std::optional<std::pair<QString, QString>> m_reply;
};

// ---------------------------------------------------------------------------
// Helper processes (this binary in helper mode)
// ---------------------------------------------------------------------------

/// This binary started in a helper mode; killed on destruction.
class HelperProcess
{
public:
    HelperProcess(const QStringList &args, const QProcessEnvironment &env)
    {
        // Keep the helper's warnings in the test log.
        m_process.setProcessChannelMode(QProcess::ForwardedChannels);
        m_process.setProcessEnvironment(env);
        m_process.start(QCoreApplication::applicationFilePath(), args);
    }
    ~HelperProcess()
    {
        stop();
    }
    HelperProcess(const HelperProcess &) = delete;
    HelperProcess &operator=(const HelperProcess &) = delete;

    bool waitForStarted()
    {
        return m_process.waitForStarted(kTimeoutMs);
    }
    [[nodiscard]] qint64 pid() const
    {
        return m_process.processId();
    }
    /// Exit code once it has ended by itself, or -1.
    int result(int timeoutMs = kTimeoutMs)
    {
        return m_process.waitForFinished(timeoutMs) && m_process.exitStatus() == QProcess::NormalExit ? m_process.exitCode() : -1;
    }
    void stop()
    {
        if (m_process.state() != QProcess::NotRunning) {
            m_process.kill();
            m_process.waitForFinished(kTimeoutMs);
        }
    }

protected:
    QProcess m_process;
};

/// A panel-like layer surface on one output. With @p clickLog it appends a
/// line to that file for every mouse button press it receives.
class StandInPanel : public HelperProcess
{
public:
    StandInPanel(int zone, const QString &outputName, const QString &clickLog = {}, int edge = kEdgeBottom)
        : HelperProcess({QLatin1String(kPanelArg), QString::number(zone), QString::number(edge), outputName, clickLog},
                        QProcessEnvironment::systemEnvironment())
    {
    }

    /// Change the reservation and nothing else, as a Plasma panel does between
    /// Always visible and Windows go below.
    void reserve(int zone)
    {
        m_process.write(QByteArray::number(zone) + '\n');
    }
};

/// An ordinary application window (xdg toplevel).
class OrdinaryWindow : public HelperProcess
{
public:
    /// @p app is the desktop file name of its application.
    explicit OrdinaryWindow(const QString &app = QLatin1String(kMaximizedTitle))
        : HelperProcess({QLatin1String(kMaximizedArg), app}, environment())
    {
    }

private:
    static QProcessEnvironment environment()
    {
        // main() forces the layer-shell integration for Krema; an inherited
        // override would make this window a layer surface, not a toplevel.
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("QT_WAYLAND_SHELL_INTEGRATION"));
        return env;
    }
};

int runOrdinaryWindow(int argc, char *argv[])
{
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");
    QGuiApplication application(argc, argv);
    QGuiApplication::setDesktopFileName(QCoreApplication::arguments().at(2));
    class Window : public QRasterWindow
    {
    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter(this).fillRect(QRect(QPoint(), size()), Qt::darkCyan);
        }
    } window;
    window.setTitle(QLatin1String(kMaximizedTitle));
    window.resize(320, 240);
    window.show();
    return application.exec();
}

int runStandInPanel(int argc, char *argv[])
{
    // The panel is a layer surface like the dock; the parent forces the same
    // integration, set it here too so the helper never depends on inheritance.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    QGuiApplication application(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() < 5) {
        return 2;
    }
    const int zone = args.at(2).toInt();
    const int edge = args.at(3).toInt();
    const QString outputName = args.at(4);
    // Optional: a file that gets one line per mouse button press.
    const QString clickLog = args.value(5);

    QScreen *screen = QGuiApplication::primaryScreen();
    for (QScreen *candidate : QGuiApplication::screens()) {
        if (candidate->name() == outputName) {
            screen = candidate;
        }
    }

    class Panel : public QRasterWindow
    {
    public:
        QString clickLog;

    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter(this).fillRect(QRect(QPoint(), size()), Qt::darkGray);
        }
        void mousePressEvent(QMouseEvent *event) override
        {
            if (clickLog.isEmpty()) {
                return;
            }
            QFile file(clickLog);
            if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                const QPoint pos = event->position().toPoint();
                file.write(QStringLiteral("%1,%2\n").arg(pos.x()).arg(pos.y()).toUtf8());
            }
        }
    } window;
    window.clickLog = clickLog;

    const bool vertical = edge == 2 || edge == 3;
    const QSize size = vertical ? QSize(kPanelDepth, kPanelLength) : QSize(kPanelLength, kPanelDepth);
    window.setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    window.setScreen(screen);
    window.setGeometry(QRect(screen->geometry().topLeft(), size));

    auto *layer = LayerShellQt::Window::get(&window);
    if (!layer) {
        return 3;
    }
    layer->setLayer(LayerShellQt::Window::LayerTop);
    // KWin types a layer surface a Dock only for this namespace.
    layer->setScope(QStringLiteral("dock"));
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    LayerShellQt::Window::Anchors anchors = LayerShellQt::Window::AnchorBottom;
    switch (edge) {
    case 0:
        anchors = LayerShellQt::Window::AnchorTop;
        break;
    case 2:
        anchors = LayerShellQt::Window::AnchorLeft;
        break;
    case 3:
        anchors = LayerShellQt::Window::AnchorRight;
        break;
    default:
        break;
    }
    layer->setAnchors(anchors);
    layer->setExclusiveZone(zone);
#ifndef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
    layer->setDesiredSize(size);
#endif
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
    layer->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
    layer->setScreen(screen);
#endif
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        return 4;
    }
    QSocketNotifier zoneRequests(input.handle(), QSocketNotifier::Read);
    QObject::connect(&zoneRequests, &QSocketNotifier::activated, &window, [&] {
        const QByteArray line = input.readLine();
        if (line.isEmpty()) {
            zoneRequests.setEnabled(false);
            return;
        }
        layer->setExclusiveZone(line.toInt());
        window.update();
    });
    window.show();
    return application.exec();
}

// ---------------------------------------------------------------------------
// Measurements
// ---------------------------------------------------------------------------

struct Placement {
    QString outputName;
    QRect output;
    QRect maximizeArea;
    /// Dock surface frame as KWin placed it.
    QRect dockFrame;
    /// Visible dock bar in global coordinates.
    QRect dockBar;
    /// Frames of the stand-in panels on the dock's output.
    QList<QRect> standIns;
    /// Ordinary windows on the dock's output.
    QList<NormalWindow> normals;

    [[nodiscard]] int outputBottom() const
    {
        return output.y() + output.height();
    }
    [[nodiscard]] int dockBottom() const
    {
        return dockBar.y() + dockBar.height();
    }
};

/// Why the last measurement of measureShell() has no result.
QString s_noMeasurement;

std::string describe(const std::optional<Placement> &p)
{
    if (!p) {
        return "no measurement: " + s_noMeasurement.toStdString();
    }
    const auto rect = [](const QRect &r) {
        return QStringLiteral("[%1,%2 %3x%4]").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
    };
    QString panels;
    for (const QRect &r : p->standIns) {
        panels += rect(r) + QLatin1Char(' ');
    }
    QString normals;
    for (const NormalWindow &w : p->normals) {
        normals += QStringLiteral("%1 (pid %2) frame %3 maximizeArea %4; ").arg(w.caption).arg(w.pid).arg(rect(w.frame), rect(w.maximizeArea));
    }
    return QStringLiteral("output %1 %2, maximizeArea %3, dock frame %4, dock bar %5 (bottom %6, output bottom %7), stand-ins %8, windows %9")
        .arg(p->outputName, rect(p->output), rect(p->maximizeArea), rect(p->dockFrame), rect(p->dockBar))
        .arg(p->dockBottom())
        .arg(p->outputBottom())
        .arg(panels.isEmpty() ? QStringLiteral("none") : panels)
        .arg(normals.isEmpty() ? QStringLiteral("none") : normals)
        .toStdString();
}

/// The dock's placement as KWin reports it, after KWin runs @p action.
std::optional<Placement> measureShell(krema::DockShell *shell,
                                      const QSet<qint64> &standInPids,
                                      const QString &action = {},
                                      bool requirePanelRect = true)
{
    if (!shell || !shell->view()->screen() || !shell->view()->isExposed()) {
        s_noMeasurement = !shell       ? QStringLiteral("no dock")
            : !shell->view()->screen() ? QStringLiteral("the dock has no screen")
                                       : QStringLiteral("the dock is not exposed");
        return std::nullopt;
    }
    auto *view = shell->view();
    const QRect panelRect = view->visibilityController()->panelRect();
    if (requirePanelRect && (panelRect.width() <= 0 || panelRect.height() <= 0)) {
        s_noMeasurement = QStringLiteral("the dock has no panel rect");
        return std::nullopt;
    }
    const auto snapshot = KWinQuery::instance().snapshot(action);
    if (!snapshot) {
        s_noMeasurement = QStringLiteral("KWin did not answer");
        return std::nullopt;
    }
    Placement p;
    p.outputName = view->screen()->name();
    if (!snapshot->outputs.contains(p.outputName)) {
        s_noMeasurement = QStringLiteral("KWin has no output %1").arg(p.outputName);
        return std::nullopt;
    }
    p.output = snapshot->outputs.value(p.outputName).geometry;
    p.maximizeArea = snapshot->outputs.value(p.outputName).maximizeArea;
    const qint64 kremaPid = QCoreApplication::applicationPid();
    QString frames;
    for (const DockWindow &w : snapshot->docks) {
        frames += QStringLiteral(" %1x%2 at %3,%4 on %5 (pid %6)")
                      .arg(w.frame.width())
                      .arg(w.frame.height())
                      .arg(w.frame.x())
                      .arg(w.frame.y())
                      .arg(w.output)
                      .arg(w.pid);
        if (w.output != p.outputName) {
            continue;
        }
        if (w.pid == kremaPid && w.frame.size() == view->size()) {
            p.dockFrame = w.frame;
        } else if (standInPids.contains(w.pid)) {
            p.standIns.append(w.frame);
        }
    }
    if (p.dockFrame.isNull()) {
        s_noMeasurement = QStringLiteral("KWin has no dock of %1x%2 on %3 for pid %4, only:%5")
                              .arg(view->width())
                              .arg(view->height())
                              .arg(p.outputName)
                              .arg(kremaPid)
                              .arg(frames);
        return std::nullopt;
    }
    for (const NormalWindow &w : snapshot->normals) {
        if (w.output == p.outputName) {
            p.normals.append(w);
        }
    }
    p.dockBar = panelRect.translated(p.dockFrame.topLeft());
    return p;
}

std::optional<Placement> measure(krema::MultiDockManager &manager,
                                 const QSet<qint64> &standInPids,
                                 const QString &action = {},
                                 bool requirePanelRect = true)
{
    return measureShell(manager.primaryShell(), standInPids, action, requirePanelRect);
}

/// Waits until @p accept holds for two fresh measurements in a row, the second
/// after everything KWin had sent before the first has arrived; reports the last
/// one. A size that KWin sent for an earlier change can still take a dock that
/// is already in its place away from there.
template<typename Accept>
void requireShellSettles(const std::function<krema::DockShell *()> &shell, const QSet<qint64> &standInPids, const char *what, Accept accept)
{
    std::optional<Placement> last;
    bool matched = false;
    const bool settled = QTest::qWaitFor(
        [&] {
            last = measureShell(shell(), standInPids);
            const bool matches = last && accept(*last);
            if (matches && matched) {
                return true;
            }
            matched = matches;
            if (matches) {
                wl_display_roundtrip(qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display());
            }
            // Each measurement loads a script into KWin, which has to move the
            // dock at the same time.
            QTest::qWait(30);
            return false;
        },
        kTimeoutMs);
    INFO(what << ": " << describe(last));
    REQUIRE(settled);
}

template<typename Accept>
void requireShellSettles(krema::DockShell *shell, const QSet<qint64> &standInPids, const char *what, Accept accept)
{
    requireShellSettles(
        [shell] {
            return shell;
        },
        standInPids,
        what,
        accept);
}

template<typename Accept>
void requireSettles(krema::MultiDockManager &manager, const QSet<qint64> &standInPids, const char *what, Accept accept)
{
    requireShellSettles(
        [&manager] {
            return manager.primaryShell();
        },
        standInPids,
        what,
        accept);
}

/// Distance from the output edge to the outward side of @p rect.
int edgeGap(const QRect &output, const QRect &rect, int edge)
{
    switch (edge) {
    case 0:
        return rect.y() - output.y();
    case 1:
        return output.y() + output.height() - (rect.y() + rect.height());
    case 2:
        return rect.x() - output.x();
    case 3:
        return output.x() + output.width() - (rect.x() + rect.width());
    default:
        return -1;
    }
}

/// Distance between the inner side of @p panel and the outward side of @p dock.
int panelDockGap(const QRect &panel, const QRect &dock, int edge)
{
    switch (edge) {
    case 0:
        return dock.y() - (panel.y() + panel.height());
    case 1:
        return panel.y() - (dock.y() + dock.height());
    case 2:
        return dock.x() - (panel.x() + panel.width());
    case 3:
        return panel.x() - (dock.x() + dock.width());
    default:
        return -1;
    }
}

/// The stand-in panel is mapped and still flush with the selected edge.
bool standInUnpushed(const Placement &p, int edge = kEdgeBottom)
{
    if (p.standIns.size() != 1) {
        return false;
    }
    const QRect panel = p.standIns.first();
    if (edge == 0 || edge == 1) {
        return panel.height() == kPanelDepth && edgeGap(p.output, panel, edge) == 0;
    }
    return panel.width() == kPanelDepth && edgeGap(p.output, panel, edge) == 0;
}

/// KWin's maximize area remains on the content side of the visible dock bar.
bool reservationCoversDock(const Placement &p, int edge = kEdgeBottom)
{
    if (p.maximizeArea.isEmpty()) {
        return false;
    }
    switch (edge) {
    case 0:
        return p.maximizeArea.y() >= p.dockBar.y() + p.dockBar.height();
    case 1:
        return p.maximizeArea.y() + p.maximizeArea.height() <= p.dockBar.y();
    case 2:
        return p.maximizeArea.x() >= p.dockBar.x() + p.dockBar.width();
    case 3:
        return p.maximizeArea.x() + p.maximizeArea.width() <= p.dockBar.x();
    default:
        return false;
    }
}

std::unique_ptr<krema::MultiDockManager> startDock()
{
    // Wait until the Plasma output order is known before creating shells, as
    // Application::run() does; otherwise primaryOutputChanged() fires mid-test
    // and processTopologyUpdate() destroys and recreates the shells under
    // local view/visibility pointers.
    REQUIRE(QTest::qWaitFor(
        [] {
            return krema::OutputOrderMonitor::instance()->orderReady();
        },
        kTimeoutMs));
    auto manager = std::make_unique<krema::MultiDockManager>(app().settings.get(), app().model.get(), app().tracker.get());
    manager->initialize();
    return manager;
}

/// KWin script statements: move the window of @p pid to @p outputName (when
/// elsewhere) and maximize it, as the user would.
QString maximizeAction(qint64 pid, const QString &outputName)
{
    return QStringLiteral(R"JS(
    var ws = workspace.windowList();
    var target = null;
    for (var k = 0; k < ws.length; ++k) {
        if (ws[k].pid === PID && ws[k].normalWindow && !ws[k].deleted) {
            target = ws[k];
        }
    }
    var out = null;
    for (var s = 0; s < workspace.screens.length; ++s) {
        if (workspace.screens[s].name === "OUTPUT") {
            out = workspace.screens[s];
        }
    }
    if (!target || !out) {
        return;
    }
    if (!target.output || target.output.name !== out.name) {
        var g = out.geometry;
        target.frameGeometry = { x: g.x + 40, y: g.y + 40, width: 320, height: 240 };
    }
    target.setMaximize(true, true);
)JS")
        .replace(QLatin1String("PID"), QString::number(pid))
        .replace(QLatin1String("OUTPUT"), outputName);
}

/// The window of @p pid on the dock's output, if KWin reported it there.
std::optional<NormalWindow> windowOf(const Placement &p, qint64 pid)
{
    for (const NormalWindow &w : p.normals) {
        if (w.pid == pid) {
            return w;
        }
    }
    return std::nullopt;
}

/// Samples KWin's maximized work-area top inset on every short event-loop turn.
QList<int> sampleMaximizedTop(krema::MultiDockManager &manager, qint64 pid, const QSet<qint64> &, int durationMs)
{
    QList<int> samples;
    auto *shell = manager.primaryShell();
    const QString outputName = shell && shell->view()->screen() ? shell->view()->screen()->name() : QString();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < durationMs) {
        const auto snapshot = KWinQuery::instance().snapshot();
        if (snapshot && snapshot->outputs.contains(outputName)) {
            const QRect output = snapshot->outputs.value(outputName).geometry;
            for (const auto &normal : snapshot->normals) {
                if (normal.pid == pid) {
                    samples.append(normal.maximizeArea.y() - output.y());
                    break;
                }
            }
        }
        QTest::qWait(1);
    }
    return samples;
}

/// Whether this KWin has bug 459136 (fixed in 6.8.5): a maximized window whose
/// work area changes and changes back before its app has answered keeps the
/// size in between. https://bugs.kde.org/show_bug.cgi?id=459136
/// A distribution can have backported the fix; that is not visible here.
/// Delete this and what depends on it once no tested KWin is older than 6.8.5.
bool kwinLosesResizeBack()
{
    static const bool loses = [] {
        const QDBusReply<QString> info = QDBusConnection::sessionBus().call(QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                                                                           QStringLiteral("/KWin"),
                                                                                                           QStringLiteral("org.kde.KWin"),
                                                                                                           QStringLiteral("supportInformation")));
        static const QRegularExpression line(QStringLiteral("^KWin version: ([\\d.]+)"), QRegularExpression::MultilineOption);
        const auto version = QVersionNumber::fromString(line.match(info.value()).captured(1));
        REQUIRE_FALSE(version.isNull());
        return version < QVersionNumber(6, 8, 5);
    }();
    return loses;
}

/// KWin script statements: maximize the maximized window of @p pid again. In
/// one turn, so KWin asks the app once, for the size of the work area.
QString refitAction(qint64 pid)
{
    return QStringLiteral(
               "var w = workspace.windowList().find(function (c) { return c.pid === %1 && c.normalWindow && !c.deleted; });"
               "if (w) { w.setMaximize(false, false); w.setMaximize(true, true); }")
        .arg(pid);
}

/// The maximized window fills its work area, and the work area holds exactly
/// one dock reservation: the resting panel bar plus @p margin (no other
/// panel reserves space here).
bool maximizedFitsOneReservation(const Placement &p, qint64 pid, int margin)
{
    const auto w = windowOf(p, pid);
    if (!w || w->maximizeArea.isEmpty()) {
        return false;
    }
    const int reserved = krema::panelBarHeight(app().settings->iconSize(), kDockPadding, margin);
    return w->frame == w->maximizeArea && w->maximizeArea.y() + w->maximizeArea.height() == p.outputBottom() - reserved && reservationCoversDock(p);
}

// ---------------------------------------------------------------------------
// Real pointer input
// ---------------------------------------------------------------------------

/// Mouse button presses the stand-in panel logged to @p path.
int clickCount(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return 0;
    }
    return static_cast<int>(file.readAll().count('\n'));
}

/// @p condition holds throughout the next @p ms milliseconds.
template<typename Condition>
bool holdsFor(int ms, Condition condition)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        if (!condition()) {
            return false;
        }
        QTest::qWait(20);
    }
    return condition();
}

/// Launchers for @p count apps, in @p dir.
QStringList crowd(const QTemporaryDir &dir, int count)
{
    QStringList launchers;
    for (int i = 0; i < count; ++i) {
        QFile entry(dir.filePath(QStringLiteral("krema-long-%1.desktop").arg(i)));
        if (entry.open(QIODevice::WriteOnly)) {
            entry.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Long %1\nExec=/bin/true %1\nIcon=folder\n").arg(i).toUtf8());
            launchers.append(QUrl::fromLocalFile(entry.fileName()).toString());
        }
    }
    return launchers;
}

/// Has the name of KWin and never answers.
class SilentScripting : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.Scripting")
public:
    int loads = 0;
public Q_SLOTS:
    Q_SCRIPTABLE int loadScript(const QString & /*file*/, const QString & /*plugin*/)
    {
        ++loads;
        setDelayedReply(true);
        return 0;
    }
};

/// A long dock on this compositor, but on a bus where KWin does not answer.
/// Returns 0 if it appears in time, stays hidden while it is meant to, and
/// follows a report that comes late.
int runSilentKWin(int argc, char *argv[])
{
    QProcess daemon;
    daemon.setChildProcessModifier([] {
        ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    });
    daemon.start(QStringLiteral("dbus-daemon"), {QStringLiteral("--session"), QStringLiteral("--nofork"), QStringLiteral("--print-address")});
    if (!daemon.waitForReadyRead(kTimeoutMs)) {
        return 1;
    }
    qputenv("DBUS_SESSION_BUS_ADDRESS", daemon.readLine().trimmed());
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    QApplication application(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    KAboutData::setApplicationData(KAboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test")));
    initResources();

    SilentScripting scripting;
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("silent-kwin"));
    if (!bus.registerObject(QStringLiteral("/Scripting"), &scripting, QDBusConnection::ExportScriptableSlots)
        || !bus.registerService(QStringLiteral("org.kde.KWin"))) {
        return 2;
    }

    QTemporaryDir dir;
    app().model->setPinnedLaunchers(crowd(dir, 20));
    app().settings->setIconSize(96);
    configure(1, 8);
    if (!QTest::qWaitFor(
            [] {
                return krema::OutputOrderMonitor::instance()->orderReady();
            },
            kTimeoutMs)) {
        return 3;
    }
    for (const bool wanted : {true, false}) {
        krema::MultiDockManager manager(app().settings.get(), app().model.get(), app().tracker.get());
        manager.initialize();
        auto *view = manager.primaryShell()->view();
        if (view->isVisible()) {
            return 4;
        }
        view->setShown(wanted);
        // Not at once either, and far below the 25 s of a D-Bus call.
        if (view->isVisible()) {
            return 5;
        }
        constexpr int kBelowDBusTimeoutMs = 15000;
        const auto appears = [view] {
            return QTest::qWaitFor(
                [&] {
                    return view->isVisible();
                },
                kBelowDBusTimeoutMs);
        };
        if (!wanted) {
            QTest::qWait(1500);
        }
        if (wanted ? !appears() : view->isVisible()) {
            return 6;
        }
        if (scripting.loads != 1) {
            return 10;
        }
        if (!wanted) {
            view->setShown(true);
            return appears() ? 0 : 7;
        }
        const int size = view->iconSize();
        const QRect g = view->screen()->geometry();
        const QJsonObject output{
            {QStringLiteral("geometry"), QJsonArray{g.x(), g.y(), g.width(), g.height()}},
            {QStringLiteral("free"), QJsonArray{g.x() + 100, g.y(), g.width() - 100, g.height()}},
            {QStringLiteral("anchor"), QJsonValue::Null},
            {QStringLiteral("dock"), QJsonValue::Null},
            {QStringLiteral("panels"), QJsonArray{}},
        };
        const auto watcher = krema::KWinPanelWatcher::acquire();
        // The gap is measured from the screen edge while nothing is known.
        app().settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::DodgeWindows));
        watcher->updatePanels(QString::fromUtf8(QJsonDocument(QJsonObject{{view->screen()->name(), output}}).toJson()), 0, 0);
        if (!QTest::qWaitFor(
                [&] {
                    return view->iconSize() < size;
                },
                kTimeoutMs)) {
            return 8;
        }
        // As at the start, for the second round.
        watcher->updatePanels(QStringLiteral("{}"), 0, 0);
    }
    return 9;
}
} // namespace panelmargin

using namespace panelmargin;

TEST_CASE("Panels mode measures the gap from a panel started after Krema", "[panel-margin]")
{
    configure(1, 8);
    const auto restore = qScopeGuard([] {
        configure(1, 8);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    const QString outputName = manager->primaryShell()->view()->screen()->name();

    // No panel: Panels measures from the screen edge.
    requireSettles(*manager, {}, "no panel, Panels", [](const Placement &p) {
        return edgeGap(p.output, p.dockBar, kEdgeBottom) == 8 && reservationCoversDock(p);
    });

    // An always-visible floating panel appears on the dock's edge: the dock
    // moves past the panel's whole surface, the panel stays where it is, and
    // maximized windows still end above the dock.
    auto panel = std::make_unique<StandInPanel>(kPanelZone, outputName);
    REQUIRE(panel->waitForStarted());
    QSet<qint64> pids{panel->pid()};
    requireSettles(*manager, pids, "reserving panel, Panels, margin 8", [](const Placement &p) {
        return standInUnpushed(p) && panelDockGap(p.standIns.first(), p.dockBar, kEdgeBottom) == 8 && reservationCoversDock(p);
    });

    // Input: the panel's band below the dock stays click-through, the dock
    // bar itself takes input.
    {
        auto *view = manager->primaryShell()->view();
        QRegion mask;
        QRect panelRect;
        const QRect band(view->width() / 2 - 1, view->height() - kPanelDepth, 2, kPanelDepth);
        const bool settled = QTest::qWaitFor(
            [&] {
                mask = view->mask();
                panelRect = view->visibilityController()->panelRect();
                return !mask.isEmpty() && mask.intersected(band).isEmpty() && mask.contains(panelRect.center());
            },
            kTimeoutMs);
        INFO("surface " << view->width() << "x" << view->height() << ", mask bounding rect " << mask.boundingRect().x() << "," << mask.boundingRect().y() << " "
                        << mask.boundingRect().width() << "x" << mask.boundingRect().height() << ", panel rect " << panelRect.x() << "," << panelRect.y() << " "
                        << panelRect.width() << "x" << panelRect.height());
        REQUIRE(settled);
    }

    // Screen edge: back to the old placement, the margin from the screen edge.
    app().settings->setFloatingMarginReference(0);
    requireSettles(*manager, pids, "reserving panel, Screen edge, margin 8", [](const Placement &p) {
        return edgeGap(p.output, p.dockBar, kEdgeBottom) == 8 && reservationCoversDock(p);
    });

    // Panels again with a wider margin, applied live.
    app().settings->setFloatingMarginReference(1);
    app().settings->setFloatingMargin(40);
    requireSettles(*manager, pids, "reserving panel, Panels, margin 40", [](const Placement &p) {
        return standInUnpushed(p) && panelDockGap(p.standIns.first(), p.dockBar, kEdgeBottom) == 40 && reservationCoversDock(p);
    });

    // A non-reserving panel still provides the visible frame for the gap,
    // with no extra Krema margin. Reservation remains Krema-owned.
    app().settings->setFloatingMargin(8);
    panel.reset();
    panel = std::make_unique<StandInPanel>(-1, outputName);
    REQUIRE(panel->waitForStarted());
    pids = {panel->pid()};
    requireSettles(*manager, pids, "non-reserving panel, Panels, margin 8", [](const Placement &p) {
        return standInUnpushed(p) && panelDockGap(p.standIns.first(), p.dockBar, kEdgeBottom) == 8 && reservationCoversDock(p);
    });
}

TEST_CASE("Panels mode uses same-edge panels and screen references across all dock edges", "[panel-margin][all-edges]")
{
    constexpr int edges[] = {0, 1, 2, 3};
    constexpr int references[] = {0, 1};
    constexpr bool floatingStates[] = {false, true};
    constexpr int margins[] = {8, 40};
    auto *settings = app().settings.get();
    const int oldEdge = settings->edge();
    const int oldVisibilityMode = settings->visibilityMode();
    const bool oldReserve = settings->reserveScreenSpace();
    const bool oldFloating = settings->floating();
    const int oldMargin = settings->floatingMargin();
    const int oldReference = settings->floatingMarginReference();
    const bool oldShadow = settings->shadowEnabled();
    configure(1, 8, kEdgeBottom, true, false);
    const auto restore = qScopeGuard([=] {
        settings->setEdge(oldEdge);
        settings->setVisibilityMode(oldVisibilityMode);
        settings->setReserveScreenSpace(oldReserve);
        settings->setFloating(oldFloating);
        settings->setShadowEnabled(oldShadow);
        settings->setFloatingMargin(oldMargin);
        settings->setFloatingMarginReference(oldReference);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    auto *platform = dynamic_cast<krema::WaylandDockPlatform *>(view->platform());
    REQUIRE(platform);
    const QString outputName = view->screen()->name();

    // Independent no-panel controls cover every dock edge without a panel, so no
    // other exclusive zone affects the absolute bar geometry.
    SECTION("no panel")
    {
        for (const int dockEdge : edges) {
            for (const bool floating : floatingStates) {
                for (const int margin : margins) {
                    platform->setEdge(static_cast<krema::DockPlatform::Edge>(dockEdge));
                    view->setEdge(static_cast<krema::DockPlatform::Edge>(dockEdge));
                    app().settings->setFloating(floating);
                    app().settings->setFloatingMargin(margin);
                    app().settings->setFloatingMarginReference(1);
                    const QByteArray label = QStringLiteral("no panel, edge %1, floating %2, margin %3").arg(dockEdge).arg(floating).arg(margin).toLocal8Bit();
                    requireSettles(*manager, {}, label.constData(), [&](const Placement &p) {
                        return edgeGap(p.output, p.dockBar, dockEdge) == (floating ? margin : 0);
                    });
                }
            }
        }
    }

    // Each 4x4 panel/dock-edge cell is exercised live for both references,
    // both floating states, and both margins. KWin frame plus visible bar
    // geometry remains the only oracle.
    for (const int panelEdge : edges) {
        DYNAMIC_SECTION("panel edge " << panelEdge)
        {
            StandInPanel panel(kPanelZone, outputName, {}, panelEdge);
            REQUIRE(panel.waitForStarted());
            const QSet<qint64> pids{panel.pid()};

            for (const int dockEdge : edges) {
                for (const int reference : references) {
                    for (const bool floating : floatingStates) {
                        for (const int margin : margins) {
                            platform->setEdge(static_cast<krema::DockPlatform::Edge>(dockEdge));
                            view->setEdge(static_cast<krema::DockPlatform::Edge>(dockEdge));
                            app().settings->setReserveScreenSpace(false);
                            app().settings->setFloatingMarginReference(reference);
                            app().settings->setFloating(floating);
                            app().settings->setFloatingMargin(margin);
                            const int requestedGap = floating ? margin : 0;
                            const QByteArray label = QStringLiteral("panel edge %1, dock edge %2, reference %3, floating %4, margin %5")
                                                         .arg(panelEdge)
                                                         .arg(dockEdge)
                                                         .arg(reference == 1 ? QStringLiteral("Panels") : QStringLiteral("Screen edge"))
                                                         .arg(floating)
                                                         .arg(margin)
                                                         .toLocal8Bit();
                            requireSettles(*manager, pids, label.constData(), [&](const Placement &p) {
                                if (!standInUnpushed(p, panelEdge)) {
                                    return false;
                                }
                                if (panelEdge == dockEdge) {
                                    if (reference == 1) {
                                        // Panels uses zone -1 and places the bar relative to the panel frame.
                                        return panelDockGap(p.standIns.first(), p.dockBar, dockEdge) == requestedGap;
                                    }
                                    // AlwaysVisible Screen edge uses zone 0 even with reservation off.
                                    // KWin therefore offsets it by the panel's fixture reservation (SET-021).
                                    return edgeGap(p.output, p.dockBar, dockEdge) == kPanelZone + requestedGap;
                                }
                                return edgeGap(p.output, p.dockBar, dockEdge) == requestedGap;
                            });
                        }
                    }
                }
            }
        }
    }

    // Re-enable reservation after the absolute geometry matrix and verify the
    // real KWin work area still excludes the visible dock bar.
    app().settings->setReserveScreenSpace(true);
    app().settings->setFloatingMarginReference(0);
    app().settings->setFloating(true);
    app().settings->setFloatingMargin(40);
    platform->setEdge(krema::DockPlatform::Edge::Bottom);
    view->setEdge(krema::DockPlatform::Edge::Bottom);
    requireSettles(*manager, {}, "reserved-on, no panel, bottom, Screen edge, floating, margin 40", [](const Placement &p) {
        return edgeGap(p.output, p.dockBar, kEdgeBottom) == 40 && p.maximizeArea != p.output && reservationCoversDock(p);
    });
}

// The icons fit between the panels on the neighbouring edges, and take the room
// back when a panel goes.
TEST_CASE("Icons shrink to the length that the panels leave", "[panel-margin][shrink-to-fit]")
{
    enum Kind {
        Shortened, // KWin shortens the surface beside every reserving panel
        Reserving, // KWin shortens it beside those from before the dock
        PanelRelative, // the surface ignores reservations
        AutoHide, // the same
    };
    const int kind = GENERATE(Shortened, Reserving, PanelRelative, AutoHide);
    const int dockEdge = GENERATE(1, 2, 3);
    const bool vertical = dockEdge >= 2;
    CAPTURE(kind, dockEdge);
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings,
                                      edge = settings->edge(),
                                      mode = settings->visibilityMode(),
                                      reserve = settings->reserveScreenSpace(),
                                      floating = settings->floating(),
                                      margin = settings->floatingMargin(),
                                      reference = settings->floatingMarginReference(),
                                      shadow = settings->shadowEnabled(),
                                      launchers = app().model->pinnedLaunchers()] {
        app().model->setPinnedLaunchers(launchers);
        settings->setShrinkToFit(settings->defaultShrinkToFitValue());
        settings->setEdge(edge);
        settings->setVisibilityMode(mode);
        settings->setReserveScreenSpace(reserve);
        settings->setFloating(floating);
        settings->setFloatingMargin(margin);
        settings->setFloatingMarginReference(reference);
        settings->setShadowEnabled(shadow);
    });
    configure(kind == PanelRelative ? 1 : 0, 8, dockEdge, true, kind != Shortened);
    if (kind == AutoHide) {
        settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
    }
    settings->setShrinkToFit(true);
    const QString outputName = QGuiApplication::primaryScreen()->name();
    const auto startPanel = [&](int edge) {
        auto panel = std::make_unique<StandInPanel>(kPanelZone, outputName, QString(), edge);
        REQUIRE(panel->waitForStarted());
        REQUIRE(QTest::qWaitFor(
            [&] {
                const auto snapshot = KWinQuery::instance().snapshot();
                return snapshot && std::ranges::any_of(snapshot->docks, [&](const DockWindow &w) {
                           return w.pid == panel->pid();
                       });
            },
            kTimeoutMs));
        return panel;
    };
    std::unique_ptr<StandInPanel> first;
    std::unique_ptr<StandInPanel> second;
    if (kind == Reserving) {
        first = startPanel(vertical ? 0 : 2);
        second = startPanel(vertical ? 1 : 3);
    }
    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const QSize screen = view->screen()->geometry().size();
    const int screenLength = vertical ? screen.height() : screen.width();

    constexpr int slots = 22;
    REQUIRE(settings->iconSpacing() == 4);
    QTemporaryDir dir;
    app().model->setPinnedLaunchers(crowd(dir, slots));
    // KWin places a reserving surface along a horizontal edge before those
    // along the vertical ones: it keeps the whole width.
    const bool ignoresPanels = kind == PanelRelative || kind == AutoHide;
    const bool keepsLength = ignoresPanels || (kind == Reserving && !vertical);
    const auto fits = [&](int panels) {
        const int length = keepsLength ? screenLength : screenLength - panels * kPanelZone;
        // In the middle of the screen, one panel takes as much as two.
        const int clear = ignoresPanels ? screenLength - (panels > 0 ? 2 * kPanelZone : 0) : length;
        return (vertical ? view->height() : view->width()) == length && view->iconSize() == (clear - 2 * (44 + kDockPadding) - (slots - 1) * 4) / slots;
    };
    const auto fitsSoon = [&](int panels) {
        return QTest::qWaitFor(
            [&] {
                return fits(panels);
            },
            kTimeoutMs);
    };
    if (kind != Reserving) {
        REQUIRE(fitsSoon(0));
        first = startPanel(vertical ? 0 : 2);
        REQUIRE(fitsSoon(1));
        second = startPanel(vertical ? 1 : 3);
    }
    REQUIRE(fitsSoon(2));

    // A change of the depth alone does not bring the screen's length back.
    settings->setFloatingMargin(24);
    QTest::qWait(500);
    CHECK(fits(2));

    // The panels stay where they are and let the windows go below.
    second->reserve(0);
    CHECK(fitsSoon(1));
    first->reserve(0);
    CHECK(fitsSoon(0));
    second->reserve(kPanelZone);
    CHECK(fitsSoon(1));
    first->reserve(kPanelZone);
    CHECK(fitsSoon(2));

    second.reset();
    CHECK(fitsSoon(1));
    first.reset();
    CHECK(fitsSoon(0));
}

// A long dock appears at the size that fits beside the panels, not at one that
// fits the whole screen first.
TEST_CASE("A long dock starts at its final icon size", "[panel-margin][shrink-to-fit]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, size = settings->iconSize(), launchers = app().model->pinnedLaunchers()] {
        settings->setIconSize(size);
        settings->setFloatingMarginReference(0);
        app().model->setPinnedLaunchers(launchers);
    });
    // The dock may give up waiting for the panels, which is another test.
    const auto patience = qScopeGuard([timeout = std::exchange(krema::DockView::firstReportTimeoutMs, 4 * kTimeoutMs)] {
        krema::DockView::firstReportTimeoutMs = timeout;
    });
    QTemporaryDir dir;
    app().model->setPinnedLaunchers(crowd(dir, 20));
    settings->setIconSize(96);
    configure(1, 8, kEdgeBottom);

    StandInPanel panel(kPanelZone, QGuiApplication::primaryScreen()->name(), QString(), 2);
    REQUIRE(panel.waitForStarted());
    REQUIRE(QTest::qWaitFor(
        [&] {
            const auto snapshot = KWinQuery::instance().snapshot();
            return snapshot && std::ranges::any_of(snapshot->docks, [&](const DockWindow &w) {
                       return w.pid == panel.pid();
                   });
        },
        kTimeoutMs));

    auto manager = startDock();
    auto *view = manager->primaryShell()->view();
    REQUIRE_FALSE(view->isVisible());
    QList<int> sizes;
    QObject::connect(view, &krema::DockView::iconSizeChanged, view, [&] {
        if (view->isVisible()) {
            sizes.append(view->iconSize());
        }
    });
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->isExposed();
        },
        kTimeoutMs));
    QTest::qWait(500);
    CHECK(sizes.isEmpty());
    const int slots = view->rootObject()->property("_slotCount").toInt();
    const int clear = view->screen()->geometry().width() - 2 * kPanelZone;
    CHECK(view->iconSize() == krema::fittingIconSize(96, slots, settings->iconSpacing(), {}, kDockPadding, clear));
}

// An app that is opened again is in the dock twice for a moment: its window came
// and its icon is not yet gone. Nothing changes its size for that, also not
// during a drag, which keeps both until it ends.
TEST_CASE("Opening a closed app again leaves a long dock alone", "[panel-margin][shrink-to-fit]")
{
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    REQUIRE(QDir().mkpath(folder));
    const QString app = QStringLiteral("krema-reopened");
    {
        QFile entry(folder + QStringLiteral("/%1.desktop").arg(app));
        REQUIRE(entry.open(QIODevice::WriteOnly));
        entry.write("[Desktop Entry]\nType=Application\nName=Reopened\nExec=/bin/true\nIcon=folder\n");
    }
    REQUIRE(QProcess::execute(QStringLiteral("kbuildsycoca6"), {}) == 0);
    KSycoca::self()->ensureCacheValid();

    auto *settings = panelmargin::app().settings.get();
    auto *model = panelmargin::app().model.get();
    auto *recent = model->recentApps();
    REQUIRE(recent);
    const auto restore = qScopeGuard([&, size = settings->iconSize(), launchers = model->pinnedLaunchers()] {
        settings->setIconSize(size);
        settings->setShowRecentApps(false);
        recent->setEnabled(false);
        model->setPinnedLaunchers(launchers);
    });
    QTemporaryDir dir;
    model->setPinnedLaunchers(crowd(dir, 20));
    settings->setIconSize(96);
    settings->setShowRecentApps(true);
    recent->setApps({QStringLiteral("applications:%1.desktop").arg(app)});
    recent->setEnabled(true);
    configure(0, 8);
    auto manager = startDock();
    auto *view = manager->primaryShell()->view();
    const auto slots = [&] {
        return view->rootObject()->property("_slotCount").toInt();
    };
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->isExposed() && recent->rowCount() == 1 && slots() == 21;
        },
        kTimeoutMs));
    const int before = slots();
    const int size = krema::fittingIconSize(96, before, settings->iconSpacing(), {}, kDockPadding, view->screen()->geometry().width());
    REQUIRE(size < 96);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->iconSize() == size;
        },
        kTimeoutMs));

    int most = before;
    QList<int> sizes;
    QObject::connect(view, &krema::DockView::iconSizeChanged, view, [&] {
        sizes.append(view->iconSize());
    });
    QObject::connect(model->items(), &QAbstractItemModel::rowsInserted, view, [&] {
        most = std::max(most, model->items()->rowCount());
    });
    const bool dragging = GENERATE(false, true);
    CAPTURE(dragging);
    {
        if (dragging) {
            model->holdRows(true);
        }
        auto drop = qScopeGuard([&] {
            if (dragging) {
                model->holdRows(false);
            }
        });
        OrdinaryWindow window(app);
        REQUIRE(window.waitForStarted());
        if (dragging) {
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return slots() > before;
                },
                kTimeoutMs));
            QTest::qWait(300);
            CHECK(sizes.isEmpty());
        }
        drop.dismiss();
        if (dragging) {
            model->holdRows(false);
        }
        REQUIRE(QTest::qWaitFor(
            [&] {
                return recent->rowCount() == 0;
            },
            kTimeoutMs));
        QTest::qWait(300);
        CHECK(slots() == before);
        CHECK(sizes.isEmpty());
        // The premise.
        CHECK(most > before);
    }
    REQUIRE(QTest::qWaitFor(
        [&] {
            return recent->rowCount() == 1;
        },
        kTimeoutMs));
    QTest::qWait(300);
    CHECK(slots() == before);
    CHECK(sizes.isEmpty());
}

// The dock waits for KWin's first panel report, but not for long.
TEST_CASE("A long dock appears although KWin does not answer", "[panel-margin][shrink-to-fit]")
{
    HelperProcess dock({QLatin1String(kSilentArg)}, QProcessEnvironment::systemEnvironment());
    REQUIRE(dock.waitForStarted());
    CHECK(dock.result(2 * kTimeoutMs) == 0);
}

// The docks go when the monitor mode changes, and new ones come.
TEST_CASE("The panels stay known while there is no dock", "[panel-margin][shrink-to-fit]")
{
    auto *settings = app().settings.get();
    const auto restore = qScopeGuard([settings, size = settings->iconSize(), launchers = app().model->pinnedLaunchers()] {
        settings->setIconSize(size);
        app().model->setPinnedLaunchers(launchers);
    });
    QTemporaryDir dir;
    app().model->setPinnedLaunchers(crowd(dir, 20));
    settings->setIconSize(96);
    configure(1, 8);
    auto manager = startDock();
    const auto known = [outputName = manager->primaryShell()->view()->screen()->name()] {
        return !krema::KWinPanelWatcher::acquire()->output(outputName).geometry.isEmpty();
    };
    // The dock appears without the first report if KWin takes long for it.
    REQUIRE(QTest::qWaitFor(
        [&] {
            return manager->primaryShell()->view()->isExposed() && known();
        },
        kTimeoutMs));
    // The dock does not wait long for the first report: a slow KWin sends it later.
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !krema::KWinPanelWatcher::acquire()->output(outputName).geometry.isEmpty();
        },
        kTimeoutMs));
    manager.reset();
    // A new watcher would know nothing yet.
    CHECK(known());
}

// The strip that notices reservations is only there for a dock that panels
// could make too long.
TEST_CASE("Only a long dock watches the panels to fit", "[panel-margin][shrink-to-fit]")
{
    auto *settings = app().settings.get();
    const auto restore =
        qScopeGuard([settings, mode = settings->visibilityMode(), reference = settings->floatingMarginReference(), launchers = app().model->pinnedLaunchers()] {
            app().model->setPinnedLaunchers(launchers);
            settings->setVisibilityMode(mode);
            settings->setFloatingMarginReference(reference);
            settings->setShrinkToFit(settings->defaultShrinkToFitValue());
        });
    QTemporaryDir dir;
    configure(0, 8, kEdgeBottom);
    settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const auto strips = [] {
        const auto snapshot = KWinQuery::instance().snapshot();
        return snapshot ? std::ranges::count_if(snapshot->docks,
                                                [](const DockWindow &w) {
                                                    return w.pid == QCoreApplication::applicationPid() && w.frame.height() == 1 && w.frame.width() > 100;
                                                })
                        : -1;
    };
    const auto becomes = [&](int count) {
        return QTest::qWaitFor(
            [&] {
                return strips() == count;
            },
            kTimeoutMs);
    };
    // The icons of the default size take 52 px each of the 1024.
    app().model->setPinnedLaunchers(crowd(dir, 6));
    QTest::qWait(500);
    CHECK(strips() == 0);
    app().model->setPinnedLaunchers(crowd(dir, 12));
    CHECK(becomes(1));
    CHECK(view->iconSize() == settings->iconSize());
    settings->setShrinkToFit(false);
    CHECK(becomes(0));
    settings->setShrinkToFit(true);
    CHECK(becomes(1));
    // The compositor shortens the surface of this one itself.
    settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AlwaysVisible));
    CHECK(becomes(0));
}

TEST_CASE("Floating margin animates the native dock bar on every edge", "[panel-margin][motion]")
{
    constexpr int kStartMargin = 8;
    constexpr int kTargetMargin = 48;
    constexpr int edges[] = {0, 1, 2, 3};

    auto *settings = app().settings.get();
    const int oldEdge = settings->edge();
    const int oldVisibilityMode = settings->visibilityMode();
    const bool oldReserve = settings->reserveScreenSpace();
    const bool oldFloating = settings->floating();
    const int oldMargin = settings->floatingMargin();
    const int oldReference = settings->floatingMarginReference();
    const bool oldShadow = settings->shadowEnabled();
    configure(1, kStartMargin, kEdgeBottom, true, false);
    const auto restore = qScopeGuard([=] {
        settings->setEdge(oldEdge);
        settings->setVisibilityMode(oldVisibilityMode);
        settings->setReserveScreenSpace(oldReserve);
        settings->setFloating(oldFloating);
        settings->setFloatingMargin(oldMargin);
        settings->setFloatingMarginReference(oldReference);
        settings->setShadowEnabled(oldShadow);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    auto *platform = dynamic_cast<krema::WaylandDockPlatform *>(view->platform());
    REQUIRE(platform);
    QQuickItem *panel = nullptr;
    for (auto *item : view->rootObject()->childItems()) {
        if (item->property("restEdgePos").isValid()) {
            panel = item;
            break;
        }
    }
    REQUIRE(panel);

    for (const int edge : edges) {
        DYNAMIC_SECTION("edge " << edge)
        {
            platform->setEdge(static_cast<krema::DockPlatform::Edge>(edge));
            view->setEdge(static_cast<krema::DockPlatform::Edge>(edge));
            settings->setReserveScreenSpace(false);
            settings->setFloatingMarginReference(1);
            settings->setFloating(true);
            settings->setFloatingMargin(kStartMargin);
            requireSettles(*manager, {}, "motion start margin", [&](const Placement &p) {
                return edgeGap(p.output, p.dockBar, edge) == kStartMargin;
            });

            const QSize initialSurfaceSize = view->size();
            bool barContained = true;
            int largestSurfaceExtent = edge < 2 ? initialSurfaceSize.height() : initialSurfaceSize.width();
            QSize sampledSurfaceSize = initialSurfaceSize;

            const auto sample = [&](int target, bool &sawIntermediate, int &stableTargetSamples) {
                // Observe the painted item, not the coalesced input-region report.
                const QRect panelRect = panel->mapRectToScene(QRectF(0, 0, panel->width(), panel->height())).toAlignedRect();
                const QSize surfaceSize = view->size();
                const QRect surfaceRect(QPoint(), surfaceSize);
                sampledSurfaceSize = surfaceSize;
                const bool contained = panelRect.x() >= surfaceRect.x() && panelRect.y() >= surfaceRect.y() && panelRect.right() <= surfaceRect.right()
                    && panelRect.bottom() <= surfaceRect.bottom();
                barContained = barContained && contained;

                const int gap = edgeGap(surfaceRect, panelRect, edge);
                if (gap > kStartMargin && gap < kTargetMargin) {
                    sawIntermediate = true;
                }
                if (gap == target) {
                    ++stableTargetSamples;
                } else {
                    stableTargetSamples = 0;
                }
                largestSurfaceExtent = std::max(largestSurfaceExtent, edge < 2 ? surfaceSize.height() : surfaceSize.width());
                return gap;
            };

            // Slow, so that a late frame is not the end of the way.
            auto *units = view->engine()->singletonInstance<Kirigami::Platform::Units *>("org.kde.kirigami.platform", "Units");
            REQUIRE(units);
            const int longDuration = units->longDuration();
            const auto restoreUnits = qScopeGuard([units, longDuration] {
                units->setLongDuration(longDuration);
            });
            units->setLongDuration(2000);
            settings->setFloatingMargin(kTargetMargin);
            bool sawForwardIntermediate = false;
            int forwardStableSamples = 0;
            const bool foundIntermediate = QTest::qWaitFor(
                [&] {
                    const int gap = sample(kTargetMargin, sawForwardIntermediate, forwardStableSamples);
                    return sawForwardIntermediate && gap < kTargetMargin;
                },
                kTimeoutMs);
            REQUIRE(foundIntermediate);
            REQUIRE(largestSurfaceExtent > (edge < 2 ? initialSurfaceSize.height() : initialSurfaceSize.width()));

            units->setLongDuration(longDuration);
            settings->setFloatingMargin(kStartMargin);
            // Exercise a same-event-loop retarget: the final state must still
            // return to the exact bar gap and native surface extent from 8.
            settings->setFloatingMargin(kTargetMargin);
            settings->setFloatingMargin(kStartMargin);
            bool sawReverseIntermediate = false;
            int reverseStableSamples = 0;
            int lastSampleGap = 0;
            const bool reversed = QTest::qWaitFor(
                [&] {
                    const int gap = sample(kStartMargin, sawReverseIntermediate, reverseStableSamples);
                    lastSampleGap = gap;
                    return gap == kStartMargin && reverseStableSamples >= 2 && sampledSurfaceSize == initialSurfaceSize;
                },
                kTimeoutMs);
            const auto *root = view->rootObject();
            const QVariant displayedEdgeDistance = root ? root->property("displayedEdgeDistance") : QVariant{};
            CAPTURE(edge,
                    lastSampleGap,
                    sampledSurfaceSize.width(),
                    sampledSurfaceSize.height(),
                    initialSurfaceSize.width(),
                    initialSurfaceSize.height(),
                    reverseStableSamples);
            INFO("sampledSurfaceSize: " << sampledSurfaceSize.width() << "x" << sampledSurfaceSize.height()
                                        << ", initialSurfaceSize: " << initialSurfaceSize.width() << "x" << initialSurfaceSize.height());
            INFO("displayedEdgeDistance: " << displayedEdgeDistance.toString().toStdString());
            REQUIRE(reversed);

            bool sawFinalIntermediate = false;
            int finalStableSamples = 0;
            units->setLongDuration(2000);
            settings->setFloatingMargin(kTargetMargin);
            const bool converged = QTest::qWaitFor(
                [&] {
                    sample(kTargetMargin, sawFinalIntermediate, finalStableSamples);
                    return sawFinalIntermediate && finalStableSamples >= 2;
                },
                kTimeoutMs);
            REQUIRE(converged);
            REQUIRE(barContained);

            // KWin sees the final surface state with the dock's next frame.
            std::optional<Placement> finalPlacement;
            const bool placed = QTest::qWaitFor(
                [&] {
                    finalPlacement = measure(*manager, {}, {}, false);
                    return finalPlacement && edgeGap(finalPlacement->output, finalPlacement->dockBar, edge) == kTargetMargin;
                },
                kTimeoutMs);
            INFO("final placement: " << describe(finalPlacement));
            REQUIRE(placed);
        }
    }
}

// A turn asks KWin for a size in between, then for the right one. Here KWin's
// answer to the first arrives before the second is asked for. No other answer
// follows, and Qt gives the dock the size in between.
TEST_CASE("A turned dock keeps its depth when KWin answers in between", "[panel-margin][edge]")
{
    configure(0, 8, kEdgeBottom, true, false);
    auto *s = app().settings.get();
    const auto restore = qScopeGuard([=, x = s->shadowLightX(), y = s->shadowLightY(), z = s->shadowLightZ(), elevation = s->shadowElevation()] {
        s->setShadowLightX(x);
        s->setShadowLightY(y);
        s->setShadowLightZ(z);
        s->setShadowElevation(elevation);
        configure(1, 8);
    });
    // A shadow that needs more room than the labels at the side makes the dock
    // as deep there as at the bottom: every turn asks for the same depth.
    const bool sameDepth = GENERATE(false, true);
    if (sameDepth) {
        s->setShadowLightX(-300);
        s->setShadowLightY(-300);
        s->setShadowLightZ(100);
        s->setShadowElevation(50);
        s->setShadowEnabled(true);
    }
    for (const int side : {2, 3}) {
        DYNAMIC_SECTION("edge " << side << (sameDepth ? ", same depth" : ""))
        {
            auto manager = startDock();
            requireSettles(*manager, {}, "bottom", [](const Placement &p) {
                return edgeGap(p.output, p.dockBar, kEdgeBottom) == 8;
            });
            auto *view = manager->primaryShell()->view();
            const int bottomDepth = view->height();
            for (const int edge : {side, int(kEdgeBottom), side}) {
                INFO("turned to edge " << edge);
                view->platform()->setEdge(static_cast<krema::DockPlatform::Edge>(edge));
                krema::commitSurfaceNow(view);
                // KWin arranges the dock after the first one.
                for (int i = 0; i < 2; ++i) {
                    wl_display_roundtrip(qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display());
                }
                view->setEdge(static_cast<krema::DockPlatform::Edge>(edge));
                const auto depth = [edge](const QSize &size) {
                    return edge == kEdgeBottom ? size.height() : size.width();
                };
                const int asked = depth(view->size());
                REQUIRE((asked == bottomDepth) == (sameDepth || edge == kEdgeBottom));
                const auto inPlace = [&] {
                    const auto p = measure(*manager, {});
                    return p && depth(p->dockFrame.size()) == asked && edgeGap(p->output, p->dockBar, edge) == 8;
                };
                // The size in between can still be on its way at the first match.
                CHECK(QTest::qWaitFor(
                    [&] {
                        return inPlace() && holdsFor(500, inPlace);
                    },
                    kTimeoutMs));
                INFO("asked for " << asked << ": " << describe(measure(*manager, {})) << ", dock " << view->width() << "x" << view->height());
                CHECK(inPlace());
            }
        }
    }
}

TEST_CASE("The shadow strength resizes the dock only from and to zero", "[panel-margin][shadow]")
{
    auto *settings = app().settings.get();
    configure(0, 8, 0, true, false);
    const auto restore =
        qScopeGuard([=, enabled = settings->shadowEnabled(), icons = settings->shadowIconElevation(), intensity = settings->shadowIntensity()] {
            settings->setShadowEnabled(enabled);
            settings->setShadowIconElevation(icons);
            settings->setShadowIntensity(intensity);
        });
    settings->setShadowEnabled(true);
    settings->setShadowIconElevation(20);
    settings->setShadowIntensity(0.3);

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed();
        },
        kTimeoutMs));
    // Emitted by every updateSize().
    QSignalSpy resized(manager->primaryShell()->view(), &krema::DockView::shadowOverflowChanged);
    settings->setShadowIntensity(0.4);
    settings->setShadowIntensity(0.5);
    CHECK(resized.count() == 0);
    settings->setShadowIntensity(0.0);
    CHECK(resized.count() == 1);
    settings->setShadowIntensity(0.5);
    CHECK(resized.count() == 2);

    settings->setShadowIconElevation(0);
    resized.clear();
    settings->setShadowIntensity(0.0);
    settings->setShadowIntensity(0.5);
    CHECK(resized.count() == 0);
}

TEST_CASE("Transparent keeps no room for a panel shadow", "[panel-margin][shadow]")
{
    auto *settings = app().settings.get();
    configure(0, 8, kEdgeBottom, true, false);
    const auto restore = qScopeGuard([=,
                                      enabled = settings->shadowEnabled(),
                                      style = settings->backgroundStyle(),
                                      panel = settings->shadowElevation(),
                                      icons = settings->shadowIconElevation(),
                                      lightY = settings->shadowLightY(),
                                      lightZ = settings->shadowLightZ()] {
        settings->setShadowEnabled(enabled);
        settings->setBackgroundStyle(style);
        settings->setShadowElevation(panel);
        settings->setShadowIconElevation(icons);
        settings->setShadowLightY(lightY);
        settings->setShadowLightZ(lightZ);
    });
    // A low lamp below the dock throws the panel's shadow far up the screen.
    settings->setShadowEnabled(true);
    settings->setBackgroundStyle(static_cast<int>(krema::BackgroundStyleType::Tinted));
    settings->setShadowElevation(50);
    settings->setShadowIconElevation(0);
    settings->setShadowLightY(300);
    settings->setShadowLightZ(100);

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const int room = view->shadowOverflow();
    const int height = view->height();
    REQUIRE(room > 0);

    settings->setBackgroundStyle(static_cast<int>(krema::BackgroundStyleType::Transparent));
    CHECK(view->shadowOverflow() == 0);
    CHECK(view->height() < height);
    CHECK(settings->shadowElevation() == 50);
    // The icons' shadows fall as if the panel lay on the desktop.
    settings->setShadowIconElevation(20);
    const int overTransparent = view->iconShadowOverflow();
    CHECK(overTransparent > 0);
    settings->setShadowElevation(10);
    CHECK(view->iconShadowOverflow() == overTransparent);
    settings->setShadowElevation(50);
    settings->setShadowIconElevation(0);

    settings->setBackgroundStyle(static_cast<int>(krema::BackgroundStyleType::Tinted));
    CHECK(view->shadowOverflow() == room);
    CHECK(view->height() == height);
}

TEST_CASE("The material of one screen decides about its panel shadow", "[panel-margin][shadow]")
{
    static constexpr int transparent = static_cast<int>(krema::BackgroundStyleType::Transparent);
    static constexpr int tinted = static_cast<int>(krema::BackgroundStyleType::Tinted);
    const int global = GENERATE(transparent, tinted);
    const int own = global == transparent ? tinted : transparent;
    CAPTURE(global, own);

    auto *settings = app().settings.get();
    configure(0, 8, kEdgeBottom, true, false);
    const auto restore = qScopeGuard([=,
                                      enabled = settings->shadowEnabled(),
                                      style = settings->backgroundStyle(),
                                      panel = settings->shadowElevation(),
                                      lightY = settings->shadowLightY(),
                                      lightZ = settings->shadowLightZ()] {
        settings->setShadowEnabled(enabled);
        settings->setBackgroundStyle(style);
        settings->setShadowElevation(panel);
        settings->setShadowLightY(lightY);
        settings->setShadowLightZ(lightZ);
    });
    settings->setShadowEnabled(true);
    settings->setBackgroundStyle(global);
    settings->setShadowElevation(50);
    settings->setShadowLightY(300);
    settings->setShadowLightZ(100);

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    auto *screen = manager->primaryShell()->findChild<krema::ScreenSettings *>();
    REQUIRE(screen);
    const auto clear = qScopeGuard([screen] {
        screen->clearOverrides();
        screen->save();
    });
    const auto shows = [view](int style) {
        const bool panel = style == tinted;
        CHECK(view->backgroundStyleType() == style);
        CHECK((view->backgroundColor().alpha() > 0) == panel);
        CHECK((view->shadowOverflow() > 0) == panel);
    };
    shows(global);
    const int globalHeight = view->height();

    screen->setBackgroundStyle(own);
    shows(own);
    CHECK((view->height() > globalHeight) == (own == tinted));

    // One key or all of them: the live dock is back at the global material.
    screen->clearOverride(QStringLiteral("BackgroundStyle"));
    shows(global);
    CHECK(view->height() == globalHeight);
    screen->setBackgroundStyle(own);
    shows(own);
    screen->clearOverrides();
    shows(global);
    CHECK(view->height() == globalHeight);
}

TEST_CASE("Screen-edge zone-0 panel shifts the shadow boundary without changing the visible gap", "[panel-margin][shadow]")
{
    auto *settings = app().settings.get();
    const int oldEdge = settings->edge();
    const int oldVisibilityMode = settings->visibilityMode();
    const bool oldReserve = settings->reserveScreenSpace();
    const bool oldFloating = settings->floating();
    const int oldMargin = settings->floatingMargin();
    const int oldReference = settings->floatingMarginReference();
    const bool oldShadow = settings->shadowEnabled();
    const int oldLightX = settings->shadowLightX();
    const int oldLightY = settings->shadowLightY();
    const int oldLightZ = settings->shadowLightZ();
    const int oldElevation = settings->shadowElevation();
    const double oldRadius = settings->shadowLightRadius();
    constexpr int requestedGap = 8;
    configure(0, requestedGap, 0, true, false);
    settings->setShadowEnabled(true);
    settings->setShadowLightY(40);
    settings->setShadowLightZ(100);
    settings->setShadowElevation(50);
    settings->setShadowLightRadius(1.0);
    const auto restore = qScopeGuard([=] {
        settings->setEdge(oldEdge);
        settings->setVisibilityMode(oldVisibilityMode);
        settings->setReserveScreenSpace(oldReserve);
        settings->setFloating(oldFloating);
        settings->setFloatingMargin(oldMargin);
        settings->setFloatingMarginReference(oldReference);
        settings->setShadowEnabled(oldShadow);
        settings->setShadowLightX(oldLightX);
        settings->setShadowLightY(oldLightY);
        settings->setShadowLightZ(oldLightZ);
        settings->setShadowElevation(oldElevation);
        settings->setShadowLightRadius(oldRadius);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const QString outputName = view->screen()->name();
    auto *platform = dynamic_cast<krema::WaylandDockPlatform *>(view->platform());
    REQUIRE(platform);
    REQUIRE(settings->shadowEnabled());
    REQUIRE_FALSE(settings->reserveScreenSpace());
    StandInPanel panel(kPanelZone, outputName, {}, 0);
    REQUIRE(panel.waitForStarted());
    const QSet<qint64> pids{panel.pid()};

    requireSettles(*manager, pids, "Screen edge, zone 0, same-edge panel, shadow enabled", [&](const Placement &p) {
        if (!standInUnpushed(p, 0)) {
            return false;
        }
        const QRect localSurface(QPoint(), view->size());
        const QRect localPanel = view->visibilityController()->panelRect();
        const int frameOffset = edgeGap(p.output, p.dockFrame, 0);
        const int visibleOffset = edgeGap(p.output, p.dockBar, 0);
        const int localGap = edgeGap(localSurface, localPanel, 0);
        // KWin's zone-0 layer surface starts after the panel reservation.
        // The visible bar keeps the requested local gap; shadowOverflow is
        // larger, so its outward lobe reaches this shifted surface boundary
        // and is intentionally clipped there rather than moving the bar.
        return platform->m_layerWindow && platform->m_layerWindow->exclusionZone() == 0 && frameOffset == kPanelZone
            && visibleOffset == kPanelZone + requestedGap && localGap == requestedGap
            && view->floatingPadding() == requestedGap && view->shadowOverflow() > requestedGap;
    });
}

TEST_CASE("Per-screen Floating overrides follow and diverge from the global setting", "[panel-margin][screen-settings]")
{
    REQUIRE(QGuiApplication::screens().size() >= 2);
    auto *settings = app().settings.get();
    const int oldMonitorMode = settings->monitorMode();
    const int oldEdge = settings->edge();
    const int oldVisibilityMode = settings->visibilityMode();
    const bool oldReserve = settings->reserveScreenSpace();
    const bool oldFloating = settings->floating();
    const int oldMargin = settings->floatingMargin();
    const int oldReference = settings->floatingMarginReference();
    const bool oldShadow = settings->shadowEnabled();

    const auto screens = QGuiApplication::screens();
    const QString firstName = screens.at(0)->name();
    const QString secondName = screens.at(1)->name();
    const auto restore = qScopeGuard([&] {
        for (const QString &name : {firstName, secondName}) {
            krema::ScreenSettings screenSettings(name, settings);
            screenSettings.clearOverrides();
            screenSettings.save();
        }
        settings->setMonitorMode(oldMonitorMode);
        settings->setEdge(oldEdge);
        settings->setVisibilityMode(oldVisibilityMode);
        settings->setReserveScreenSpace(oldReserve);
        settings->setFloating(oldFloating);
        settings->setFloatingMargin(oldMargin);
        settings->setFloatingMarginReference(oldReference);
        settings->setShadowEnabled(oldShadow);
    });

    configure(0, 40, kEdgeBottom, false, true);
    settings->setMonitorMode(krema::MultiDockManager::AllScreens);

    // Seed one real per-screen override before shell creation; the other
    // output deliberately has no override and must follow the global value.
    {
        krema::ScreenSettings firstSettings(firstName, settings);
        firstSettings.clearOverrides();
        firstSettings.setFloating(true);
        firstSettings.save();
        krema::ScreenSettings secondSettings(secondName, settings);
        secondSettings.clearOverrides();
        secondSettings.save();
    }
    settings->setFloating(false);

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return manager->shells().size() == 2;
        },
        kTimeoutMs));
    const auto shellFor = [&](const QString &name) -> krema::DockShell * {
        for (auto *shell : manager->shells()) {
            if (shell && shell->view()->screen() && shell->view()->screen()->name() == name) {
                return shell;
            }
        }
        return nullptr;
    };
    auto *firstShell = shellFor(firstName);
    auto *secondShell = shellFor(secondName);
    REQUIRE(firstShell);
    REQUIRE(secondShell);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return firstShell->view()->isExposed() && secondShell->view()->isExposed();
        },
        kTimeoutMs));
    auto *firstScreenSettings = firstShell->findChild<krema::ScreenSettings *>();
    auto *secondScreenSettings = secondShell->findChild<krema::ScreenSettings *>();
    REQUIRE(firstScreenSettings);
    REQUIRE(secondScreenSettings);
    CHECK(firstScreenSettings->floating());
    CHECK_FALSE(secondScreenSettings->hasOverrides());
    CHECK_FALSE(secondScreenSettings->floating());

    const auto requireFloatingState = [&](bool firstFloating, bool secondFloating, const char *what) {
        requireShellSettles(firstShell, {}, what, [&](const Placement &p) {
            return edgeGap(p.output, p.dockBar, kEdgeBottom) == (firstFloating ? 40 : 0) && p.maximizeArea != p.output
                && reservationCoversDock(p, kEdgeBottom);
        });
        requireShellSettles(secondShell, {}, what, [&](const Placement &p) {
            return edgeGap(p.output, p.dockBar, kEdgeBottom) == (secondFloating ? 40 : 0) && p.maximizeArea != p.output
                && reservationCoversDock(p, kEdgeBottom);
        });
    };

    // Per-screen true wins over global false; the non-overridden second output
    // follows global false.
    requireFloatingState(true, false, "screen override true, global false");

    settings->setFloating(true);
    // The override remains true and the non-overridden output follows global
    // true in the opposite direction.
    requireFloatingState(true, true, "screen override true, global true");

    // Per-screen false wins over global true.
    firstScreenSettings->setFloating(false);
    requireFloatingState(false, true, "screen override false, global true");

    firstScreenSettings->clearOverrides();
    CHECK_FALSE(firstScreenSettings->hasOverrides());
    requireFloatingState(true, true, "screen overrides cleared, global true");
}

TEST_CASE("Panel probe ownership survives transient exposure loss during edge switches", "[panel-margin][issue-135]")
{
    configure(1, 8);
    const auto restore = qScopeGuard([] {
        configure(1, 8);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const QString outputName = view->screen()->name();
    StandInPanel panel(kPanelZone, outputName);
    REQUIRE(panel.waitForStarted());

    auto *platform = dynamic_cast<krema::WaylandDockPlatform *>(view->platform());
    REQUIRE(platform);
    const auto probeOwnsReservation = [&] {
        return platform->m_probe && platform->m_probeLayerWindow && platform->m_probeLayerWindow->exclusionZone() > 0
            && platform->m_layerWindow && platform->m_layerWindow->exclusionZone() == -1;
    };
    REQUIRE(QTest::qWaitFor(probeOwnsReservation, kTimeoutMs));

    // A real empty expose event is delivered while the native surface remains
    // visible. Force the resulting transient state deterministically so this
    // test also exercises the exact owner-loss branch from the bug report.
    QExposeEvent transient{QRegion()};
    QCoreApplication::sendEvent(platform->m_probe.get(), &transient);
    platform->m_probeMapped = false;
    platform->setExclusiveZone(platform->m_exclusiveZone);
    REQUIRE(probeOwnsReservation());

    const krema::DockPlatform::Edge edges[] = {
        krema::DockPlatform::Edge::Top,
        krema::DockPlatform::Edge::Left,
        krema::DockPlatform::Edge::Right,
        krema::DockPlatform::Edge::Bottom,
    };
    for (const auto edge : edges) {
        platform->setEdge(edge);
        view->setEdge(edge);
        QExposeEvent edgeTransient{QRegion()};
        QCoreApplication::sendEvent(platform->m_probe.get(), &edgeTransient);
        platform->m_probeMapped = false;
        platform->setExclusiveZone(platform->m_exclusiveZone);
        INFO("edge switch retained a single positive reservation");
        REQUIRE(probeOwnsReservation());
    }
}

TEST_CASE("Panel probe edge switch keeps KWin consumer work area single-reserved", "[panel-margin][issue-135]")
{
    configure(1, 8);
    const auto restore = qScopeGuard([] {
        configure(1, 8);
    });

    OrdinaryWindow consumer;
    REQUIRE(consumer.waitForStarted());
    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const qint64 consumerPid = consumer.pid();
    REQUIRE(QTest::qWaitFor(
        [&] {
            const auto placement = measure(*manager, {}, maximizeAction(consumerPid, manager->primaryShell()->view()->screen()->name()), false);
            const auto window = placement ? windowOf(*placement, consumerPid) : std::nullopt;
            return window && !window->maximizeArea.isEmpty();
        },
        kTimeoutMs));

    std::optional<Placement> initial;
    REQUIRE(QTest::qWaitFor(
        [&] {
            initial = measure(*manager, {}, {}, false);
            return initial.has_value() && windowOf(*initial, consumerPid).has_value();
        },
        kTimeoutMs));
    const auto initialWindow = windowOf(*initial, consumerPid);
    REQUIRE(initialWindow);
    const int singleReservation = initial->output.bottom() - initialWindow->maximizeArea.bottom();
    REQUIRE(singleReservation > 0);

    auto *platform = dynamic_cast<krema::WaylandDockPlatform *>(view->platform());
    REQUIRE(platform);
    platform->setEdge(krema::DockPlatform::Edge::Top);
    view->setEdge(krema::DockPlatform::Edge::Top);
    // Simulate transient expose loss without detaching the probe. Explicitly
    // request the probe update so the old implementation commits both the
    // existing probe reservation and its fallback dock reservation.
    platform->m_probeMapped = false;
    if (platform->m_probeLayerWindow) {
        platform->m_probeLayerWindow->setExclusiveZone(platform->m_exclusiveZone);
        platform->m_probe->requestUpdate();
    }
    platform->setExclusiveZone(platform->m_exclusiveZone);

    const QList<int> samples = sampleMaximizedTop(*manager, consumerPid, {}, 700);
    REQUIRE(!samples.isEmpty());
    REQUIRE(platform->m_layerWindow->exclusionZone() == -1);
    INFO("KWin top inset sample count " << samples.size() << ", max " << *std::max_element(samples.cbegin(), samples.cend()));
    REQUIRE(*std::max_element(samples.cbegin(), samples.cend()) <= singleReservation);
    REQUIRE(std::find(samples.cbegin(), samples.cend(), singleReservation) != samples.cend());
}

TEST_CASE("Panel probe teardown returns ownership before remapping", "[panel-margin][issue-135]")
{
    configure(1, 8);
    const auto restore = qScopeGuard([] {
        configure(1, 8);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    const QString outputName = view->screen()->name();
    StandInPanel panel(kPanelZone, outputName);
    REQUIRE(panel.waitForStarted());

    auto *platform = dynamic_cast<krema::WaylandDockPlatform *>(view->platform());
    REQUIRE(platform);
    const auto probeOwnsReservation = [&] {
        return platform->m_probe && platform->m_probeLayerWindow && platform->m_probeLayerWindow->exclusionZone() > 0
            && platform->m_layerWindow && platform->m_layerWindow->exclusionZone() == -1;
    };
    REQUIRE(QTest::qWaitFor(probeOwnsReservation, kTimeoutMs));

    platform->m_probe->hide();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return platform->m_probe && !platform->m_probeMapped && platform->m_layerWindow->exclusionZone() > 0;
        },
        kTimeoutMs));

    platform->showProbe();
    REQUIRE(QTest::qWaitFor(probeOwnsReservation, kTimeoutMs));

    // Disable Panels while exposure is transiently lost. The probe must be
    // cleared and destroyed before the dock receives the positive zone.
    QExposeEvent transient{QRegion()};
    QCoreApplication::sendEvent(platform->m_probe.get(), &transient);
    platform->m_probeMapped = false;
    platform->setPanelRelative(false);
    REQUIRE(platform->m_probe == nullptr);
    REQUIRE(platform->m_probeLayerWindow == nullptr);
    REQUIRE(platform->m_layerWindow->exclusionZone() > 0);

    platform->setPanelRelative(true);
    REQUIRE(QTest::qWaitFor(probeOwnsReservation, kTimeoutMs));

    // SurfaceAboutToBeDestroyed is a real teardown boundary, even when the
    // QWindow itself still reports visible.
    QPlatformSurfaceEvent surfaceDestroyed{QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed};
    QCoreApplication::sendEvent(platform->m_probe.get(), &surfaceDestroyed);
    REQUIRE(!platform->m_probeMapped);
    REQUIRE(platform->m_layerWindow->exclusionZone() > 0);

    platform->showProbe();
    REQUIRE(QTest::qWaitFor(probeOwnsReservation, kTimeoutMs));
}

TEST_CASE("Panels mode measures the gap from a panel started before Krema", "[panel-margin]")
{
    configure(1, 8);

    // One reserving panel per output, so the dock finds one wherever it lands.
    std::vector<std::unique_ptr<StandInPanel>> panels;
    QSet<qint64> pids;
    for (QScreen *screen : QGuiApplication::screens()) {
        panels.push_back(std::make_unique<StandInPanel>(kPanelZone, screen->name()));
        REQUIRE(panels.back()->waitForStarted());
        pids.insert(panels.back()->pid());
    }
    // Every stand-in is mapped before Krema starts.
    REQUIRE(QTest::qWaitFor(
        [&] {
            const auto snapshot = KWinQuery::instance().snapshot();
            if (!snapshot) {
                return false;
            }
            qsizetype mapped = 0;
            for (const DockWindow &w : snapshot->docks) {
                mapped += pids.contains(w.pid) && w.frame.height() == kPanelDepth ? 1 : 0;
            }
            return mapped == pids.size();
        },
        kTimeoutMs));

    auto manager = startDock();
    requireSettles(*manager, pids, "reserving panel started first, Panels, margin 8", [](const Placement &p) {
        return standInUnpushed(p) && p.dockBottom() == p.outputBottom() - kPanelDepth - 8 && reservationCoversDock(p);
    });
}

TEST_CASE("Maximized windows follow the reservation as it moves between the dock and its probe", "[panel-margin][maximized]")
{
    // Panels with no panel on the edge: the reservation sits on the probe in
    // Panels mode and on the dock surface in Screen edge mode, so every
    // switch moves it between two surfaces; the reserved depth is the same.
    constexpr int kMargin = 8;
    configure(1, kMargin);
    const auto restore = qScopeGuard([] {
        configure(1, kMargin);
    });

    OrdinaryWindow window;
    REQUIRE(window.waitForStarted());
    const qint64 pid = window.pid();

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    const QString outputName = manager->primaryShell()->view()->screen()->name();

    // Maximize the window on the dock's output (the window maps
    // asynchronously in its own process, so retry until KWin has it).
    {
        std::optional<Placement> last;
        const bool maximized = QTest::qWaitFor(
            [&] {
                last = measure(*manager, {}, maximizeAction(pid, outputName));
                const auto w = last ? windowOf(*last, pid) : std::nullopt;
                return w && !w->maximizeArea.isEmpty() && w->frame == w->maximizeArea;
            },
            kTimeoutMs);
        INFO("maximizing " << kMaximizedTitle << " (pid " << pid << "): " << describe(last));
        REQUIRE(maximized);
    }
    // Until the window fits for a while. It can also fit because its app has not
    // answered yet, and a single measurement would take that for the end.
    const auto fits = [&](const char *what, const QString &action = {}) {
        std::optional<Placement> last;
        QElapsedTimer since;
        const bool settled = QTest::qWaitFor(
            [&] {
                last = measure(*manager, {}, action);
                if (!last || !maximizedFitsOneReservation(*last, pid, kMargin)) {
                    since.invalidate();
                } else if (!since.isValid()) {
                    since.start();
                } else if (since.elapsed() >= 300) {
                    return true;
                }
                QTest::qWait(30);
                return false;
            },
            kTimeoutMs);
        INFO(what << ": " << describe(last));
        REQUIRE(settled);
    };
    const auto converges = [&](const char *what) {
        fits(what);
    };
    // Where the reservation goes and comes back at once, a KWin with bug 459136
    // can leave the window at the size in between, so there the window is
    // maximized again with every measurement. The work area gets no help: it
    // still has to hold exactly one reservation, and the window to fill it.
    const auto convergesAfterHandoff = [&](const char *what) {
        fits(what, kwinLosesResizeBack() ? refitAction(pid) : QString());
    };
    converges("maximized, Panels");

    // Settled switches and quick flip-flops, with varied gaps so the
    // reservation moves while KWin may still be reflowing the window.
    const int delays[] = {50, 120, 200, 80, 160};
    for (int round = 0; round < 5; ++round) {
        const int d = delays[round];
        const int dBack = delays[4 - round];
        INFO("round " << round << ", delays " << d << "/" << dBack << " ms");

        app().settings->setFloatingMarginReference(0);
        convergesAfterHandoff("switched to Screen edge");

        app().settings->setFloatingMarginReference(1);
        QTest::qWait(d);
        app().settings->setFloatingMarginReference(0);
        QTest::qWait(dBack);
        app().settings->setFloatingMarginReference(1);
        convergesAfterHandoff("flip-flopped back to Panels");
    }

    // Krema starting with the maximized window already present.
    const auto restart = [&](int reference, bool waitForFullOutput, const char *what) {
        INFO(what);
        manager.reset();
        if (waitForFullOutput) {
            // No dock, no reservation: the window grows to the whole output,
            // so the next start begins from a known state.
            std::optional<Snapshot> snapshot;
            const bool grown = QTest::qWaitFor(
                [&] {
                    snapshot = KWinQuery::instance().snapshot();
                    if (!snapshot || !snapshot->outputs.contains(outputName)) {
                        return false;
                    }
                    const QRect output = snapshot->outputs.value(outputName).geometry;
                    for (const NormalWindow &w : snapshot->normals) {
                        if (w.pid == pid) {
                            return w.maximizeArea == output && w.frame == output;
                        }
                    }
                    return false;
                },
                kTimeoutMs);
            REQUIRE(grown);
        }
        app().settings->setFloatingMarginReference(reference);
        manager = startDock();
        if (waitForFullOutput) {
            converges(what);
        } else {
            convergesAfterHandoff(what);
        }
    };
    restart(1, true, "restarted in Panels mode from a full-output window");
    restart(0, true, "restarted in Screen edge mode from a full-output window");
    restart(1, false, "restarted in Panels mode right after the previous dock went away");
}

// KWin's fake-input protocol moves the pointer and clicks. One device for the
// life of the process so the seat's pointer capability stays up.
krema::test::FakePointer &fakePointer()
{
    static krema::test::FakePointer pointer("krema_panel_margin_tests", "reveal trigger test");
    return pointer;
}

/// Tests run in any order: takes the pointer off the dock and every screen edge.
void parkPointer()
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    // The surface of a large dock reaches a quarter into the screen, and all of
    // it takes the pointer until the dock has set its input region. KWin tells
    // a resting pointer about the smaller region only when it moves again, so
    // the dock would stay hovered. The center is clear on every edge.
    pointer.moveTo(QGuiApplication::primaryScreen()->geometry().center());
}

// Moves the ordinary window of @p pid to @p frame and waits until KWin has it.
bool placeWindow(krema::MultiDockManager &manager, qint64 pid, const QRect &frame)
{
    const QString action = QStringLiteral(R"JS(
    var ws = workspace.windowList();
    for (var k = 0; k < ws.length; ++k) {
        if (ws[k].pid === %1 && ws[k].normalWindow && !ws[k].deleted) {
            ws[k].setMaximize(false, false);
            ws[k].frameGeometry = { x: %2, y: %3, width: %4, height: %5 };
        }
    }
)JS")
                               .arg(pid)
                               .arg(frame.x())
                               .arg(frame.y())
                               .arg(frame.width())
                               .arg(frame.height());
    return QTest::qWaitFor(
        [&] {
            const auto last = measure(manager, {}, action);
            const auto w = last ? windowOf(*last, pid) : std::nullopt;
            return w && w->frame == frame;
        },
        kTimeoutMs);
}

// A window centred on the bar along @p edge whose edge side reaches @p depth
// past the bar's inner side (negative: stays clear of the bar).
QRect windowBeside(const QRect &bar, int edge, int depth)
{
    constexpr QSize size(320, 240);
    QRect r(QPoint(bar.x() + (bar.width() - size.width()) / 2, bar.y() + (bar.height() - size.height()) / 2), size);
    switch (edge) {
    case 0:
        r.moveTop(bar.y() + bar.height() - depth);
        break;
    case 1:
        r.moveTop(bar.y() + depth - size.height());
        break;
    case 2:
        r.moveLeft(bar.x() + bar.width() - depth);
        break;
    default:
        r.moveLeft(bar.x() + depth - size.width());
        break;
    }
    return r;
}

// The dock bar at rest along @p edge, 8 px from the output edge.
QRect restingBar(krema::MultiDockManager &manager, int edge)
{
    QRect bar;
    requireSettles(manager, {}, "resting", [&](const Placement &p) {
        bar = p.dockBar;
        return edgeGap(p.output, bar, edge) == 8;
    });
    return bar;
}

// A window that only touches the dock does not overlap it, also while the dock
// slides in: a slide longer than the evaluation delay must not be reversed.
TEST_CASE("Dodge dock reveals once beside a flush window with slow animations on every edge", "[panel-margin][dodge][flush]")
{
    parkPointer();
    auto *s = app().settings.get();
    const int iconSize = s->iconSize();
    const auto restore = qScopeGuard([&] {
        s->setIconSize(iconSize);
        configure(1, 8);
    });
    s->setIconSize(47);
    for (const int edge : {0, 1, 2, 3}) {
        DYNAMIC_SECTION("edge " << edge)
        {
            configure(0, 8, edge);
            OrdinaryWindow window;
            REQUIRE(window.waitForStarted());
            auto manager = startDock();
            const QRect bar = restingBar(*manager, edge);
            auto *view = manager->primaryShell()->view();
            auto *units = view->engine()->singletonInstance<Kirigami::Platform::Units *>("org.kde.kirigami.platform", "Units");
            REQUIRE(units);
            const int longDuration = units->longDuration();
            const auto restoreUnits = qScopeGuard([units, longDuration] {
                units->setLongDuration(longDuration);
            });
            units->setLongDuration(1000);
            auto *visibility = view->visibilityController();
            REQUIRE(placeWindow(*manager, window.pid(), windowBeside(bar, edge, 6)));
            s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::DodgeWindows));
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return !visibility->isDockVisible();
                },
                kTimeoutMs));
            QTest::qWait(1500);

            QSignalSpy changes(visibility, &krema::DockVisibilityController::dockVisibleChanged);
            REQUIRE(placeWindow(*manager, window.pid(), windowBeside(bar, edge, 0)));
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return visibility->isDockVisible();
                },
                kTimeoutMs));
            QElapsedTimer slide;
            slide.start();
            qint64 lastFrame = 0;
            const QObject context;
            QObject::connect(visibility, &krema::DockVisibilityController::panelRectChanged, &context, [&] {
                lastFrame = slide.elapsed();
            });
            QTest::qWait(3000);
            CHECK(changes.count() == 1);
            CHECK(visibility->isDockVisible());
            // The animations were slow enough to outlast the evaluation delay.
            CHECK(lastFrame > 400);
        }
    }
}

// An odd dock centred on an even output starts at half a pixel. With a border it
// is painted from the next whole pixel, and a window may end right there.
TEST_CASE("Dodge dock with a border shows beside a window that touches its ends", "[panel-margin][dodge][flush]")
{
    parkPointer();
    auto *s = app().settings.get();
    const int iconSize = s->iconSize();
    const bool border = s->borderEnabled();
    const auto restore = qScopeGuard([=] {
        s->setIconSize(iconSize);
        s->setBorderEnabled(border);
        configure(1, 8);
    });
    s->setBorderEnabled(true);
    s->setIconSize(95);
    for (const int edge : {0, 1, 2, 3}) {
        DYNAMIC_SECTION("edge " << edge)
        {
            configure(0, 8, edge);
            OrdinaryWindow window;
            REQUIRE(window.waitForStarted());
            auto manager = startDock();
            const bool vertical = edge >= 2;
            // One app: 95 px and the padding.
            QRect bar;
            requireSettles(*manager, {}, "odd dock", [&](const Placement &p) {
                bar = p.dockBar;
                return edgeGap(p.output, bar, edge) == 8 && (vertical ? bar.height() : bar.width()) == 111;
            });
            const auto *visibility = manager->primaryShell()->view()->visibilityController();
            s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::DodgeWindows));
            const auto beside = [&](bool leading, int depth) {
                QRect r = windowBeside(bar, edge, 20);
                if (vertical) {
                    r.moveTop(leading ? bar.y() + depth - r.height() : bar.y() + bar.height() - depth);
                } else {
                    r.moveLeft(leading ? bar.x() + depth - r.width() : bar.x() + bar.width() - depth);
                }
                return r;
            };
            for (const bool leading : {true, false}) {
                INFO("leading end: " << leading);
                REQUIRE(placeWindow(*manager, window.pid(), beside(leading, 1)));
                REQUIRE(QTest::qWaitFor(
                    [&] {
                        return !visibility->isDockVisible();
                    },
                    kTimeoutMs));
                REQUIRE(placeWindow(*manager, window.pid(), beside(leading, 0)));
                CHECK(QTest::qWaitFor(
                    [&] {
                        return visibility->isDockVisible();
                    },
                    kTimeoutMs));
                CHECK(holdsFor(800, [&] {
                    return visibility->isDockVisible();
                }));
            }
        }
    }
}

// A panel that resizes re-places the dock; that must not overtake the show or
// hide delay the pointer has started.
TEST_CASE("Moving the resting place keeps the running show and hide delays", "[panel-margin][delays]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    auto *s = app().settings.get();
    const int showDelay = s->showDelay();
    const int hideDelay = s->hideDelay();
    const auto restore = qScopeGuard([s, showDelay, hideDelay] {
        configure(1, 8);
        s->setShowDelay(showDelay);
        s->setHideDelay(hideDelay);
    });
    configure(1, 8);
    s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
    s->setShowDelay(1500);
    s->setHideDelay(1500);

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    const auto *visibility = manager->primaryShell()->view()->visibilityController();
    const auto isVisible = [&] {
        return visibility->isDockVisible();
    };
    const auto isHidden = [&] {
        return !visibility->isDockVisible();
    };
    const QRect screen = manager->primaryShell()->view()->screen()->geometry();
    const QPoint away(screen.center().x(), screen.y() + screen.height() / 4);
    pointer.moveTo(away);
    REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));
    QTest::qWait(400);

    pointer.moveTo(QPoint(screen.center().x(), screen.y() + screen.height() - 1));
    QTest::qWait(100);
    s->setFloatingMargin(30);
    CHECK(holdsFor(900, isHidden));
    REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
    QTest::qWait(400);

    pointer.moveTo(away);
    QTest::qWait(100);
    s->setFloatingMargin(8);
    CHECK(holdsFor(900, isVisible));
    REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));
}

// The show and hide delays are for a dock that dodges a window. Once the last
// overlapping window is gone the dock shows at once, pointer or not.
TEST_CASE("Dodge dock shows at once when the last overlapping window goes away during a delay", "[panel-margin][dodge][delays]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    auto *s = app().settings.get();
    const int showDelay = s->showDelay();
    const int hideDelay = s->hideDelay();
    const auto restore = qScopeGuard([s, showDelay, hideDelay] {
        configure(1, 8);
        s->setShowDelay(showDelay);
        s->setHideDelay(hideDelay);
    });
    // Leaving the edge before the show delay ends starts the hide delay,
    // although the dock is still hidden.
    for (const bool leavesEdge : {false, true}) {
        DYNAMIC_SECTION((leavesEdge ? "hide delay" : "show delay"))
        {
            configure(1, 8);
            s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::DodgeWindows));
            s->setShowDelay(50);
            s->setHideDelay(150);

            auto manager = startDock();
            const QRect bar = restingBar(*manager, 1);
            const auto *visibility = manager->primaryShell()->view()->visibilityController();
            const auto isVisible = [&] {
                return visibility->isDockVisible();
            };
            const auto isHidden = [&] {
                return !visibility->isDockVisible();
            };
            const QRect screen = manager->primaryShell()->view()->screen()->geometry();
            const QPoint away(screen.center().x(), screen.y() + screen.height() / 4);
            const QPoint edge(screen.center().x(), screen.y() + screen.height() - 1);
            pointer.moveTo(away);

            auto window = std::make_unique<OrdinaryWindow>();
            REQUIRE(window->waitForStarted());
            REQUIRE(placeWindow(*manager, window->pid(), windowBeside(bar, 1, 20)));
            REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));
            QTest::qWait(500);
            // The pointer at the edge does start the delay.
            pointer.moveTo(edge);
            REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
            pointer.moveTo(away);
            REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));
            QTest::qWait(500);

            constexpr int kLongDelayMs = 8000;
            s->setShowDelay(kLongDelayMs);
            s->setHideDelay(kLongDelayMs);
            pointer.moveTo(edge);
            QElapsedTimer delay;
            delay.start();
            if (leavesEdge) {
                QTest::qWait(300);
                pointer.moveTo(away);
            }
            // The window still overlaps: the delay holds.
            REQUIRE(holdsFor(1000, isHidden));
            window.reset();
            REQUIRE(QTest::qWaitFor(isVisible, 2 * kLongDelayMs));
            CHECK(delay.elapsed() < kLongDelayMs - 2000);
            CHECK(holdsFor(1000, isVisible));
        }
    }
}

// The dock waits for a pointer crossing the panels only while KWin holds the
// matching rectangle and will report the pointer leaving it. Losing that
// rectangle would leave the dock shown for good.
TEST_CASE("Leaving the path across the panels always lets the dock hide", "[panel-margin][crossing]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    auto *s = app().settings.get();
    const int showDelay = s->showDelay();
    const int hideDelay = s->hideDelay();
    const auto restore = qScopeGuard([s, showDelay, hideDelay] {
        configure(1, 8);
        s->setShowDelay(showDelay);
        s->setHideDelay(hideDelay);
    });
    s->setShowDelay(50);
    s->setHideDelay(150);

    for (int edge = 0; edge < 4; ++edge) {
        INFO("edge " << edge);
        configure(1, 8, edge);
        s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
        auto manager = startDock();
        REQUIRE(QTest::qWaitFor(
            [&] {
                auto *shell = manager->primaryShell();
                return shell && shell->view()->isExposed() && shell->view()->screen();
            },
            kTimeoutMs));
        auto *view = manager->primaryShell()->view();
        const auto *visibility = view->visibilityController();
        const QRect screen = view->screen()->geometry();
        const auto isVisible = [&] {
            return visibility->isDockVisible();
        };
        const auto isHidden = [&] {
            return !visibility->isDockVisible();
        };
        // What the dock knew and did, for a check that fails.
        QStringList history;
        QElapsedTimer clock;
        clock.start();
        const auto watcher = krema::KWinPanelWatcher::acquire();
        const auto note = [&](const char *event) {
            const QPoint pos = watcher->cursorPos().value_or(QPoint(-1, -1));
            history += QStringLiteral("%1 ms: %2, pointer %3,%4, gap %5, %6")
                           .arg(clock.elapsed())
                           .arg(QLatin1String(event))
                           .arg(pos.x())
                           .arg(pos.y())
                           .arg(view->floatingPadding())
                           .arg(isVisible() ? QLatin1String("visible") : QLatin1String("hidden"));
        };
        const QObject context;
        QObject::connect(watcher.get(), &krema::KWinPanelWatcher::panelsChanged, &context, [&] {
            note("panels");
        });
        QObject::connect(watcher.get(), &krema::KWinPanelWatcher::cursorMoved, &context, [&] {
            note("pointer");
        });
        QObject::connect(visibility, &krema::DockVisibilityController::dockVisibleChanged, &context, [&] {
            note("dock");
        });
        const auto checkStays = [&](int ms, const auto &condition, const std::source_location &where = std::source_location::current()) {
            const bool stayed = holdsFor(ms, condition);
            if (!stayed) {
                note("failed");
            }
            INFO("line " << where.line() << ":\n" << history.join(QLatin1Char('\n')).toStdString());
            CHECK(stayed);
        };
        // A point @p depth px off the dock's edge, @p along px down that edge.
        const auto at = [&](int along, int depth) {
            switch (edge) {
            case 0:
                return QPoint(screen.left() + along, screen.top() + depth);
            case 2:
                return QPoint(screen.left() + depth, screen.top() + along);
            case 3:
                return QPoint(screen.right() - depth, screen.top() + along);
            default:
                return QPoint(screen.left() + along, screen.bottom() - depth);
            }
        };
        const auto cross = [&](int along, int toDepth) {
            for (int depth = 0; depth <= toDepth; depth += 2) {
                pointer.moveTo(at(along, depth));
                QTest::qWait(15);
            }
        };
        const auto bandIs = [&](int depth) {
            return QTest::qWaitFor(
                [&] {
                    return view->floatingPadding() == depth + 8;
                },
                kTimeoutMs);
        };
        const QPoint away = screen.center();
        pointer.moveTo(away);

        auto outer = std::make_unique<StandInPanel>(kPanelZone, view->screen()->name(), QString(), edge);
        REQUIRE(outer->waitForStarted());
        REQUIRE(bandIs(kPanelDepth));
        // The first panel makes Krema load the script that follows the pointer;
        // a crossing before that script has started goes unseen.
        REQUIRE(QTest::qWaitFor(
            [&] {
                return watcher->cursorPos() == away;
            },
            kTimeoutMs));
        REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

        // Along the perpendicular screen edge the pointer never leaves its strip.
        // Not in the top left corner: KWin opens Overview there, which takes the
        // next click.
        const int corner = edge == 0 ? screen.width() - 1 : edge == 2 ? screen.height() - 1 : 0;
        pointer.moveTo(at(corner, 0));
        REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
        cross(corner, kPanelDepth - 10);
        checkStays(500, isVisible);
        pointer.moveTo(at(corner, kPanelDepth + 40));
        CHECK(QTest::qWaitFor(isHidden, kTimeoutMs));
        pointer.moveTo(away);
        REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

        // Toggled away halfway across: back at the edge the dock is revealed.
        pointer.moveTo(at(40, 0));
        REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
        cross(40, kPanelDepth / 2);
        checkStays(300, isVisible);
        view->visibilityController()->toggleVisibility();
        checkStays(500, isHidden);
        pointer.moveTo(at(40, 0));
        CHECK(QTest::qWaitFor(isVisible, kTimeoutMs));
        pointer.moveTo(away);
        REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

        // The panels get shallower under the crossing pointer.
        for (const bool staysInBand : {false, true}) {
            INFO("pointer stays in the band: " << staysInBand);
            auto inner = std::make_unique<StandInPanel>(kPanelZone, view->screen()->name(), QString(), edge);
            REQUIRE(inner->waitForStarted());
            REQUIRE(bandIs(kPanelZone + kPanelDepth));
            pointer.moveTo(at(40, 0));
            REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
            cross(40, staysInBand ? 30 : kPanelDepth + 20);
            checkStays(300, isVisible);
            inner.reset();
            REQUIRE(bandIs(kPanelDepth));
            if (staysInBand) {
                checkStays(800, isVisible);
                pointer.moveTo(at(40, kPanelDepth + 20));
            }
            CHECK(QTest::qWaitFor(isHidden, kTimeoutMs));
            pointer.moveTo(away);
            REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));
        }
    }
}

// Closing an app shortens the dock, and with it the path to the dock's ends. A
// pointer resting there sends no motion that would let the dock hide.
TEST_CASE("Dock that shrinks away from the crossing pointer hides", "[panel-margin][crossing]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    auto *s = app().settings.get();
    const int showDelay = s->showDelay();
    const int hideDelay = s->hideDelay();
    const int iconSize = s->iconSize();
    const auto restore = qScopeGuard([=] {
        configure(1, 8);
        s->setShowDelay(showDelay);
        s->setHideDelay(hideDelay);
        s->setIconSize(iconSize);
    });
    // The largest icon makes a dock with one app longer than an empty one.
    s->setIconSize(96);
    s->setShowDelay(50);
    s->setHideDelay(150);
    for (const int edge : {0, 1, 2, 3}) {
        DYNAMIC_SECTION("edge " << edge)
        {
            configure(1, 8, edge);
            parkPointer();
            auto window = std::make_unique<OrdinaryWindow>();
            REQUIRE(window->waitForStarted());
            auto manager = startDock();
            restingBar(*manager, edge);
            auto *view = manager->primaryShell()->view();
            const auto *visibility = view->visibilityController();
            const QRect screen = view->screen()->geometry();
            const bool vertical = edge >= 2;
            StandInPanel panel(kPanelZone, view->screen()->name(), QString(), edge);
            REQUIRE(panel.waitForStarted());
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return view->floatingPadding() == kPanelDepth + 8;
                },
                kTimeoutMs));
            // The surface spans the whole edge.
            const auto barEnd = [&] {
                const QRect bar = visibility->panelRect();
                return vertical ? bar.bottom() : bar.right();
            };
            // The window's icon may still be sliding into the dock.
            int end = 0;
            REQUIRE(QTest::qWaitFor(
                [&] {
                    end = barEnd();
                    return holdsFor(300, [&] {
                        return barEnd() == end;
                    });
                },
                kTimeoutMs));
            const auto at = [&](int along, int depth) {
                switch (edge) {
                case 0:
                    return QPoint(screen.left() + along, screen.top() + depth);
                case 2:
                    return QPoint(screen.left() + depth, screen.top() + along);
                case 3:
                    return QPoint(screen.right() - depth, screen.top() + along);
                default:
                    return QPoint(screen.left() + along, screen.bottom() - depth);
                }
            };
            const auto isVisible = [&] {
                return visibility->isDockVisible();
            };
            const auto isHidden = [&] {
                return !visibility->isDockVisible();
            };
            s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
            REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

            // From the middle of the edge to the last pixel of the dock's end.
            const int middle = (vertical ? screen.height() : screen.width()) / 2;
            pointer.moveTo(at(middle, 0));
            REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
            for (int step = 0; step <= 10; ++step) {
                pointer.moveTo(at(middle + (end - middle) * step / 10, 3 * step));
                QTest::qWait(15);
            }
            REQUIRE(holdsFor(800, isVisible));

            window.reset();
            REQUIRE(QTest::qWaitFor(
                [&] {
                    return barEnd() < end;
                },
                kTimeoutMs));
            CHECK(QTest::qWaitFor(isHidden, kTimeoutMs));
        }
    }
}

TEST_CASE("Auto-hide dock beside a panel reveals from the screen edge without stealing panel clicks, or from the dock position", "[panel-margin][reveal]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());

    auto *s = app().settings.get();
    const int showDelay = s->showDelay();
    const int hideDelay = s->hideDelay();
    configure(1, 8);
    s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
    s->setShowDelay(50);
    s->setHideDelay(150);
    s->setRevealTriggerLocation(0);
    const auto restore = qScopeGuard([s, showDelay, hideDelay] {
        configure(1, 8);
        s->setShowDelay(showDelay);
        s->setHideDelay(hideDelay);
        s->setRevealTriggerLocation(0);
    });

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    auto *visibility = view->visibilityController();
    const QString outputName = view->screen()->name();
    const QRect screen = view->screen()->geometry();
    // Off the dock, so auto hide hides it.
    const QPoint away(screen.center().x(), screen.y() + screen.height() / 4);
    pointer.moveTo(away);

    QTemporaryFile clickLog(QDir::tempPath() + QStringLiteral("/krema-panel-clicks-XXXXXX"));
    REQUIRE(clickLog.open());
    StandInPanel panel(kPanelZone, outputName, clickLog.fileName());
    REQUIRE(panel.waitForStarted());
    const QSet<qint64> pids{panel.pid()};

    const auto isVisible = [&] {
        return visibility->isDockVisible();
    };
    const auto isHidden = [&] {
        return !visibility->isDockVisible();
    };
    // The panels' band on the dock surface (anchored to the bottom edge).
    const auto band = [&] {
        return QRect(0, view->height() - kPanelDepth, view->width(), kPanelDepth);
    };
    const auto describeMask = [&] {
        const QRect r = view->mask().boundingRect();
        return QStringLiteral("surface %1x%2, mask bounding rect %3,%4 %5x%6, dock visible %7")
            .arg(view->width())
            .arg(view->height())
            .arg(r.x())
            .arg(r.y())
            .arg(r.width())
            .arg(r.height())
            .arg(visibility->isDockVisible() ? QStringLiteral("yes") : QStringLiteral("no"))
            .toStdString();
    };

    // Hidden past the panel, Screen edge: KWin watches the outer screen edge,
    // so the surface keeps only a 1x1 placeholder (never an empty mask, which
    // would accept all input) and nothing over the band or at its inner edge.
    std::optional<Placement> placed;
    {
        const bool settled = QTest::qWaitFor(
            [&] {
                placed = measure(*manager, pids, {}, false);
                return placed && standInUnpushed(*placed) && isHidden() && view->mask() == QRegion(0, 0, 1, 1);
            },
            kTimeoutMs);
        INFO("hidden, Screen edge: " << describe(placed) << "; " << describeMask());
        REQUIRE(settled);
    }

    const QRect standIn = placed->standIns.first();
    const int x = standIn.center().x();
    const QPoint screenEdge(x, placed->outputBottom() - 1);
    const QPoint panelBand(x, placed->outputBottom() - kPanelDepth / 2);
    // Dock position: the trigger strip just past the panels' band.
    const QPoint innerEdge(x, placed->dockFrame.y() + view->height() - kPanelDepth - 1);
    INFO(describe(placed));
    REQUIRE(standIn.contains(screenEdge));
    REQUIRE(standIn.contains(panelBand));

    // On the panel, off the screen edge: the dock stays hidden and the panel
    // gets the click.
    pointer.moveTo(panelBand);
    REQUIRE(holdsFor(500, isHidden));
    pointer.click();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return clickCount(clickLog.fileName()) == 1;
        },
        kTimeoutMs));

    // The outer screen edge, over the panel: the dock is revealed, its
    // surface still leaves the band to the panel, and the panel still gets
    // the click.
    pointer.moveTo(screenEdge);
    REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
    {
        const bool clear = QTest::qWaitFor(
            [&] {
                const QRegion mask = view->mask();
                return !mask.isEmpty() && mask.intersected(band()).isEmpty();
            },
            kTimeoutMs);
        INFO("revealed from the screen edge: " << describeMask());
        REQUIRE(clear);
    }
    pointer.click();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return clickCount(clickLog.fileName()) == 2;
        },
        kTimeoutMs));
    REQUIRE(isVisible());

    // Leaving the screen edge without entering the dock (e.g. after clicking
    // the panel) hides the dock again after the hide delay.
    pointer.moveTo(away);
    REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

    // Reveal from the screen edge again, then move across the band onto the
    // dock: it stays shown while the pointer is on it.
    pointer.moveTo(screenEdge);
    REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
    {
        std::optional<Placement> shown;
        REQUIRE(QTest::qWaitFor(
            [&] {
                shown = measure(*manager, pids);
                return shown && shown->dockBottom() == shown->outputBottom() - kPanelDepth - 8
                    && view->mask().contains(shown->dockBar.center() - shown->dockFrame.topLeft());
            },
            kTimeoutMs));
        INFO("revealed: " << describe(shown));
        pointer.moveTo(shown->dockBar.center());
        REQUIRE(holdsFor(600, isVisible));
    }

    pointer.moveTo(away);
    REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));
    // Crossing the panel slowly, however long it takes: the dock waits, the
    // motion sends no reports and the band stays the panel's.
    pointer.moveTo(screenEdge);
    REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));
    {
        const auto watcher = krema::KWinPanelWatcher::acquire();
        int reports = 0;
        const auto connection = QObject::connect(watcher.get(), &krema::KWinPanelWatcher::cursorMoved, watcher.get(), [&reports] {
            ++reports;
        });
        const auto disconnect = qScopeGuard([&connection] {
            QObject::disconnect(connection);
        });
        for (int y = screenEdge.y(); y >= panelBand.y(); --y) {
            pointer.moveTo(QPoint(x, y));
            QTest::qWait(30);
        }
        CHECK(holdsFor(800, isVisible));
        CHECK(reports == 1);
        CHECK(view->mask().intersected(band()).isEmpty());
        // Off the path to the dock, still on the panel: the hide delay runs.
        pointer.moveTo(QPoint(screen.x() + 20, panelBand.y()));
        CHECK(QTest::qWaitFor(isHidden, kTimeoutMs));
    }
    pointer.moveTo(away);
    REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

    // Dock position: the screen edge no longer reveals the dock; the strip
    // past the band does, and the band stays click-through.
    s->setRevealTriggerLocation(1);
    {
        const bool settled = QTest::qWaitFor(
            [&] {
                const QRegion mask = view->mask();
                return isHidden() && mask.contains(innerEdge - placed->dockFrame.topLeft()) && mask.intersected(band()).isEmpty();
            },
            kTimeoutMs);
        INFO("hidden, Dock position: " << describeMask());
        REQUIRE(settled);
    }
    pointer.moveTo(screenEdge);
    REQUIRE(holdsFor(500, isHidden));
    pointer.click();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return clickCount(clickLog.fileName()) == 3;
        },
        kTimeoutMs));

    pointer.moveTo(innerEdge);
    REQUIRE(QTest::qWaitFor(isVisible, kTimeoutMs));

    pointer.moveTo(away);
    REQUIRE(QTest::qWaitFor(isHidden, kTimeoutMs));

    // Rebuilding the dock shell while external screen-edge reveal is active
    // (e.g. changing Monitor mode) must tear down cleanly without calling into
    // a destroyed platform from QWindow::visibleChanged(false).
    s->setRevealTriggerLocation(0);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return isHidden() && view->mask() == QRegion(0, 0, 1, 1);
        },
        kTimeoutMs));
    manager->setMonitorMode(krema::MultiDockManager::AllScreens);
    manager->setMonitorMode(krema::MultiDockManager::PrimaryOnly);
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->mask() == QRegion(0, 0, 1, 1);
        },
        kTimeoutMs));
}

// Every report costs a D-Bus call from KWin and a wakeup of Krema, and the
// reveal trigger only asks which edge strips hold the pointer.
TEST_CASE("KWin reports the pointer only when it enters or leaves an edge strip", "[panel-margin][reveal]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());

    configure(1, 8);
    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    REQUIRE(QGuiApplication::screens().size() >= 2);
    const auto watcher = krema::KWinPanelWatcher::acquire();
    // Panel reports carry the pointer too: wait for the last one of the startup.
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !watcher->output(manager->primaryShell()->view()->screen()->name()).anchor.isNull();
        },
        kTimeoutMs));
    const QSignalSpy reports(watcher.get(), &krema::KWinPanelWatcher::cursorMoved);
    {
        // Not at all for docks that do not wait for it.
        const QRect screen = QGuiApplication::screens().first()->geometry();
        pointer.moveTo(screen.center());
        pointer.moveTo(QPoint(screen.center().x(), screen.y()));
        pointer.moveTo(screen.center());
        REQUIRE(holdsFor(300, [&] {
            return reports.isEmpty() && !watcher->cursorPos();
        }));
    }
    const auto tracking = watcher->trackCursor();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return watcher->cursorPos().has_value();
        },
        kTimeoutMs));
    qsizetype expected = 0;
    // The latest motion was reported, and it is the only one since the last call.
    const auto reported = [&](const QPoint &pos) {
        ++expected;
        return QTest::qWaitFor(
                   [&] {
                       return reports.count() >= expected;
                   },
                   kTimeoutMs)
            && watcher->cursorPos() == pos && reports.count() == expected;
    };
    const auto silent = [&] {
        return holdsFor(200, [&] {
            return reports.count() == expected;
        });
    };
    // Away from every edge, whatever strip the previous test left the pointer in.
    pointer.moveTo(QGuiApplication::screens().first()->geometry().center());
    QTest::qWait(200);
    expected = reports.count();

    for (const QScreen *output : QGuiApplication::screens()) {
        const QRect screen = output->geometry();
        INFO("output " << output->name().toStdString());
        const QPoint inside = screen.center();
        const int right = screen.x() + screen.width() - 1;
        const int bottom = screen.y() + screen.height() - 1;
        struct Edge {
            QPoint outermost;
            QPoint inward; // from the outermost pixel to the innermost one of the strip
            QPoint along;
        };
        const QPoint down(0, krema::kEdgeTriggerThickness - 1);
        const QPoint across(krema::kEdgeTriggerThickness - 1, 0);
        for (const Edge &edge : {Edge{{inside.x(), screen.y()}, down, {40, 0}},
                                 Edge{{inside.x(), bottom}, -down, {40, 0}},
                                 Edge{{screen.x(), inside.y()}, across, {0, 40}},
                                 Edge{{right, inside.y()}, -across, {0, 40}}}) {
            INFO("edge pixel " << edge.outermost.x() << "," << edge.outermost.y());
            pointer.moveTo(inside);
            pointer.moveTo(edge.outermost);
            REQUIRE(reported(edge.outermost));

            // Inside the strip, and then outside it: one report, for leaving.
            pointer.moveTo(edge.outermost + edge.inward);
            pointer.moveTo(edge.outermost + edge.along);
            REQUIRE(silent());
            pointer.moveTo(inside);
            REQUIRE(reported(inside));
            pointer.moveTo(inside + QPoint(40, 30));
            REQUIRE(silent());

            // The strip's innermost pixel is reported, the next one is not.
            pointer.moveTo(edge.outermost + edge.inward + edge.inward / (krema::kEdgeTriggerThickness - 1));
            REQUIRE(silent());
            pointer.moveTo(edge.outermost + edge.inward);
            REQUIRE(reported(edge.outermost + edge.inward));
            pointer.moveTo(inside);
            REQUIRE(reported(inside));
        }
    }

    // From one output's strip straight into another's.
    const QRect first = QGuiApplication::screens().at(0)->geometry();
    const QRect second = QGuiApplication::screens().at(1)->geometry();
    const QPoint from(first.center().x(), first.y() + first.height() - 1);
    const QPoint to(second.center().x(), second.y() + second.height() - 1);
    pointer.moveTo(from);
    REQUIRE(reported(from));
    pointer.moveTo(to);
    REQUIRE(reported(to));
}

// KWin runs a handler for every movement while anyone follows the pointer. That
// ends with the last dock that waits for it, and comes back with the next one.
TEST_CASE("KWin stops following the pointer with the last dock that waits for it", "[panel-margin][reveal]")
{
    auto &pointer = fakePointer();
    REQUIRE(pointer.isValid());
    auto *s = app().settings.get();
    const auto restore = qScopeGuard([s, show = s->showDelay(), hide = s->hideDelay()] {
        configure(1, 8);
        s->setShowDelay(show);
        s->setHideDelay(hide);
    });
    s->setShowDelay(20);
    s->setHideDelay(50);
    const int edge = GENERATE(0, 1, 2, 3);
    CAPTURE(edge);
    configure(1, 8, edge);
    parkPointer();
    // Outlives the docks' use of it.
    const auto watcher = krema::KWinPanelWatcher::acquire();
    auto manager = startDock();
    restingBar(*manager, edge);
    auto *view = manager->primaryShell()->view();
    const auto *visibility = view->visibilityController();
    const QString outputName = view->screen()->name();
    const QRect screen = view->screen()->geometry();
    StandInPanel panel(kPanelZone, outputName, QString(), edge);
    REQUIRE(panel.waitForStarted());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return view->floatingPadding() == kPanelDepth + 8;
        },
        kTimeoutMs));

    const QPoint inside = screen.center();
    const QPoint outermost = edge == 0 ? QPoint(inside.x(), screen.top())
        : edge == 1                    ? QPoint(inside.x(), screen.bottom())
        : edge == 2                    ? QPoint(screen.left(), inside.y())
                                       : QPoint(screen.right(), inside.y());
    const QSignalSpy reports(watcher.get(), &krema::KWinPanelWatcher::cursorMoved);
    const auto reveals = [&] {
        pointer.moveTo(inside);
        if (!QTest::qWaitFor(
                [&] {
                    return watcher->cursorPos() && !visibility->isDockVisible();
                },
                kTimeoutMs)) {
            return false;
        }
        pointer.moveTo(outermost);
        const bool shown = QTest::qWaitFor(
            [&] {
                return visibility->isDockVisible();
            },
            kTimeoutMs);
        pointer.moveTo(inside);
        return shown;
    };
    // KWin answers a query after it has sent what the movements before caused.
    const auto reported = [&] {
        const auto before = reports.count();
        for (const QPoint &place : {outermost, inside}) {
            pointer.moveTo(place);
            REQUIRE(KWinQuery::instance().snapshot());
        }
        return reports.count() > before;
    };
    // The script that follows the pointer may still run for a moment.
    const auto fallsSilent = [&] {
        return QTest::qWaitFor(
                   [&] {
                       return !reported();
                   },
                   kTimeoutMs)
            && !reported();
    };
    const auto setMode = [s](krema::DockPlatform::VisibilityMode mode) {
        s->setVisibilityMode(static_cast<int>(mode));
    };
    setMode(krema::DockPlatform::VisibilityMode::AutoHide);
    REQUIRE(reveals());

    // Another dock still waits.
    auto other = watcher->trackCursor();
    setMode(krema::DockPlatform::VisibilityMode::AlwaysVisible);
    QTest::qWait(200);
    CHECK(reported());

    other.reset();
    CHECK_FALSE(watcher->cursorPos());
    CHECK(fallsSilent());
    CHECK_FALSE(watcher->cursorPos());
    {
        // The panels are still followed.
        const auto panels = [&] {
            return watcher->output(outputName).panels.size();
        };
        const auto before = panels();
        StandInPanel second(kPanelZone, outputName, QString(), edge < 2 ? 2 : 0);
        REQUIRE(second.waitForStarted());
        CHECK(QTest::qWaitFor(
            [&] {
                return panels() == before + 1;
            },
            kTimeoutMs));
        CHECK_FALSE(reported());
    }

    setMode(krema::DockPlatform::VisibilityMode::AutoHide);
    CHECK(reveals());

    // The dock goes, as with its monitor.
    manager.reset();
    CHECK(fallsSilent());
}

// An output can be resized or moved under a resting pointer: the new geometry
// and the pointer position arrive together, so no motion is needed to reveal
// the dock, and a position from the old layout cannot.
TEST_CASE("A new output geometry re-evaluates the resting pointer for the reveal", "[panel-margin][reveal]")
{
    auto *s = app().settings.get();
    const int showDelay = s->showDelay();
    const int hideDelay = s->hideDelay();
    configure(1, 8);
    s->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AutoHide));
    s->setShowDelay(50);
    s->setHideDelay(150);
    s->setRevealTriggerLocation(0);
    const auto restore = qScopeGuard([s, showDelay, hideDelay] {
        configure(1, 8);
        s->setShowDelay(showDelay);
        s->setHideDelay(hideDelay);
    });
    fakePointer().moveTo(QPoint(300, 200));

    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    auto *visibility = view->visibilityController();
    StandInPanel panel(kPanelZone, view->screen()->name());
    REQUIRE(panel.waitForStarted());
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !visibility->isDockVisible() && view->mask() == QRegion(0, 0, 1, 1);
        },
        kTimeoutMs));

    const auto watcher = krema::KWinPanelWatcher::acquire();
    int reported = 0;
    const auto report = [&](int height, const QPoint &cursor) {
        reported = height;
        const QRect g = view->screen()->geometry();
        const QJsonObject output{
            {QStringLiteral("geometry"), QJsonArray{g.x(), g.y(), g.width(), height}},
            {QStringLiteral("free"), QJsonArray{g.x(), g.y(), g.width(), g.height() - kPanelZone}},
            {QStringLiteral("anchor"), QJsonArray{g.x() + 10, g.y() + height - kPanelZone - 1, 2, 1}},
            {QStringLiteral("dock"), QJsonValue::Null},
            {QStringLiteral("panels"), QJsonArray{QJsonArray{g.x(), g.y() + height - kPanelDepth, kPanelLength, kPanelDepth}}},
        };
        watcher->updatePanels(QString::fromUtf8(QJsonDocument(QJsonObject{{view->screen()->name(), output}}).toJson()), cursor.x(), cursor.y());
    };
    const QRect g = view->screen()->geometry();
    const QPoint resting(g.x() + 100, g.y() + 599);
    // KWin can still report the real output, for example when a late frame has
    // changed the dock. That must not end the new geometry.
    const QObject context;
    QObject::connect(
        watcher.get(),
        &krema::KWinPanelWatcher::panelsChanged,
        &context,
        [&] {
            if (watcher->output(view->screen()->name()).geometry.height() != reported) {
                report(reported, resting);
            }
        },
        Qt::QueuedConnection);

    report(g.height(), resting);
    REQUIRE(holdsFor(300, [&] {
        return !visibility->isDockVisible();
    }));
    report(600, resting);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return visibility->isDockVisible();
        },
        kTimeoutMs));
    report(g.height(), resting);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !visibility->isDockVisible();
        },
        kTimeoutMs));
}

TEST_CASE("Toggling the dock during its slide keeps it hidden under a window", "[panel-margin][dodge]")
{
    const int edge = GENERATE(0, 1, 2, 3);
    configure(0, 8, edge);
    const auto restore = qScopeGuard([] {
        configure(1, 8);
    });
    OrdinaryWindow window;
    REQUIRE(window.waitForStarted());

    app().settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::DodgeWindows));
    auto manager = startDock();
    REQUIRE(QTest::qWaitFor(
        [&] {
            auto *shell = manager->primaryShell();
            return shell && shell->view()->isExposed() && shell->view()->screen();
        },
        kTimeoutMs));
    auto *view = manager->primaryShell()->view();
    auto *visibility = view->visibilityController();
    const auto isHidden = [&] {
        return !visibility->isDockVisible();
    };
    const QString outputName = view->screen()->name();
    REQUIRE(QTest::qWaitFor(
        [&] {
            // Hidden alone is not enough: a starting dock is, before it has a size.
            const auto placement = measure(*manager, {}, maximizeAction(window.pid(), outputName));
            const auto w = placement ? windowOf(*placement, window.pid()) : std::nullopt;
            return w && !w->maximizeArea.isEmpty() && w->frame == w->maximizeArea && isHidden();
        },
        kTimeoutMs));
    REQUIRE(holdsFor(1000, isHidden));

    // Show it and change one's mind while it slides in (longDuration, 200 ms).
    for (const int delay : {40, 80, 120}) {
        INFO("edge " << edge << ", toggled back after " << delay << " ms");
        visibility->toggleVisibility();
        REQUIRE(visibility->isDockVisible());
        QTest::qWait(delay);
        visibility->toggleVisibility();
        CHECK(holdsFor(1200, isHidden));
    }
}

// Crashes with its panel script running in KWin, before it shows any surface.
int runPanelWatcher(int argc, char *argv[])
{
    QGuiApplication application(argc, argv);
    const auto watcher = krema::KWinPanelWatcher::acquire();
    QObject::connect(watcher.get(), &krema::KWinPanelWatcher::panelsChanged, [] {
        std::raise(SIGKILL);
    });
    return application.exec();
}

TEST_CASE("The panel script leaves KWin after a crash before the dock appeared", "[panel-margin][crash]")
{
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("TMPDIR"), tmp.path());
    QProcess watcher;
    watcher.setProcessChannelMode(QProcess::ForwardedChannels);
    watcher.setProcessEnvironment(environment);
    watcher.start(QCoreApplication::applicationFilePath(), {QLatin1String(kWatcherArg)});
    REQUIRE(watcher.waitForFinished(kTimeoutMs));
    REQUIRE(watcher.exitStatus() == QProcess::CrashExit);

    // The plugin is named after its file, which the crash left behind.
    const QStringList scripts = QDir(tmp.path()).entryList({QStringLiteral("krema-panels-*.js")});
    REQUIRE(scripts.size() == 1);
    const QString plugin = QFileInfo(scripts.first()).completeBaseName();
    const auto loaded = [&plugin] {
        auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                      QStringLiteral("/Scripting"),
                                                      QStringLiteral("org.kde.kwin.Scripting"),
                                                      QStringLiteral("isScriptLoaded"));
        message << plugin;
        const QDBusReply<bool> reply = QDBusConnection::sessionBus().call(message);
        REQUIRE(reply.isValid());
        return reply.value();
    };
    CHECK(QTest::qWaitFor(
        [&loaded] {
            return !loaded();
        },
        kTimeoutMs));
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    if (argc > 1 && qstrcmp(argv[1], kWatcherArg) == 0) {
        return runPanelWatcher(argc, argv);
    }
    if (argc > 1 && qstrcmp(argv[1], kSilentArg) == 0) {
        return runSilentKWin(argc, argv);
    }
    if (argc > 1 && qstrcmp(argv[1], kPanelArg) == 0) {
        return runStandInPanel(argc, argv);
    }
    if (argc > 1 && qstrcmp(argv[1], kMaximizedArg) == 0) {
        return runOrdinaryWindow(argc, argv);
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

    return Catch::Session().run(argc, argv);
}

#include "test_panel_margin.moc"
