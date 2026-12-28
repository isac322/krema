// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinpanelwatcher.h"

#include "utils/inputregion.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QPointer>

#include <array>
#include <cmath>
#include <limits>

Q_LOGGING_CATEGORY(lcPanelWatcher, "krema.platform.panelwatcher", QtInfoMsg)

namespace krema
{

namespace
{
const QString kKWinService = QStringLiteral("org.kde.KWin");
const QString kNameHasNoOwner = QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner");
const QString kWatcherInterface = QStringLiteral("com.bhyoo.krema.PanelWatcher");
const QString kObjectPath = QStringLiteral("/com/bhyoo/krema/PanelWatcher");

// Reports dock-type surfaces per output. Krema's own probe surface is the
// tiny (2x1 or 1x2) dock surface of this process; the dock's other surfaces
// are skipped.
// The report is debounced so a burst of geometry changes (a panel resizing,
// KWin re-placing every layer surface) is sent once, and only when it differs.
// A panel frame is the only supported geometry exposed by KWin: Plasma may
// include transparent floating padding in it, and KWin has no supported
// painted-surface mask API.
const char kScript[] = R"JS(
var kremaPid = %1;
var lastReport = "";
var stripDepth = %5;
// Whether Krema follows the pointer (see KWinPanelWatcher::trackCursor()).
var trackCursor = %6;
// Output geometries of the last report: Krema tests the pointer against the same ones.
var outputRects = [];
// Edge strips holding the pointer, as four bits per entry of outputRects.
var lastStrips = [];
// Where the pointer may be without another report (see notifyCursorMoved()).
var crossing = null;
var generation = 0;
var debounce = new QTimer();
debounce.singleShot = true;
debounce.interval = 50;

function rectOf(g) {
    return [Math.round(g.x), Math.round(g.y), Math.round(g.width), Math.round(g.height)];
}

function report() {
    var outputs = {};
    var screens = workspace.screens;
    for (var i = 0; i < screens.length; ++i) {
        outputs[screens[i].name] = {
            geometry: rectOf(screens[i].geometry),
            free: rectOf(workspace.clientArea(KWin.MaximizeArea, screens[i], workspace.currentDesktop)),
            anchor: null,
            dock: null,
            panels: []
        };
    }
    var windows = workspace.windowList();
    for (var j = 0; j < windows.length; ++j) {
        var w = windows[j];
        if (!w.dock || w.deleted || w.hidden || !w.output) {
            continue;
        }
        var entry = outputs[w.output.name];
        if (!entry) {
            continue;
        }
        var frame = rectOf(w.frameGeometry);
        if (w.pid === kremaPid) {
            if (frame[2] <= 3 && frame[3] <= 3) {
                entry.anchor = frame;
            } else {
                entry.dock = frame;
            }
        } else {
            entry.panels.push(frame);
        }
    }
    var json = JSON.stringify(outputs);
    if (json === lastReport) {
        return;
    }
    lastReport = json;
    outputRects = [];
    for (var name in outputs) {
        outputRects.push(outputs[name].geometry);
    }
    // The pointer can be in another strip now without having moved.
    var p = workspace.cursorPos;
    callDBus("%2", "%3", "%4", "updatePanels", json, p.x, p.y);
    // The path across the panels changed with them. Only this call returns the
    // new rectangle, once Krema has placed the dock for the new panels.
    lastStrips = [];
    if (trackCursor) {
        reportCursor();
    }
}

// Updates lastStrips for (x, y) in place and returns whether it changed.
// Mirrored outputs overlap, so every output counts.
function updateStrips(x, y) {
    var changed = false;
    for (var i = 0; i < outputRects.length; ++i) {
        var g = outputRects[i];
        var left = x - g[0], top = y - g[1];
        var right = g[2] - 1 - left, bottom = g[3] - 1 - top;
        var strips = 0;
        if (left >= 0 && top >= 0 && right >= 0 && bottom >= 0) {
            strips = (top < stripDepth ? 1 : 0) + (bottom < stripDepth ? 2 : 0) + (left < stripDepth ? 4 : 0) + (right < stripDepth ? 8 : 0);
        }
        if (strips !== lastStrips[i]) {
            lastStrips[i] = strips;
            changed = true;
        }
    }
    return changed;
}

// Every report is a D-Bus call and a wakeup of Krema, and the reveal trigger
// only asks whether the pointer is in one of these strips: report it when it
// enters or leaves one, not while it moves inside or outside them. When the
// pointer leaves a strip, Krema may answer with the rectangle it crosses toward
// the revealed dock: leaving that is reported once, too.
function reportCursor() {
    var p = workspace.cursorPos;
    var changed = updateStrips(p.x, p.y);
    if (!changed && !(crossing && !contains(crossing, p.x, p.y))) {
        return;
    }
    crossing = null;
    var request = ++generation;
    callDBus("%2", "%3", "%4", "notifyCursorMoved", p.x, p.y, function (answer) {
        // A newer report is on its way: its answer counts.
        if (answer && request === generation) {
            crossing = JSON.parse(answer);
            // The pointer may have moved on meanwhile.
            reportCursor();
        }
    });
}

function contains(r, x, y) {
    return x >= r[0] && y >= r[1] && x < r[0] + r[2] && y < r[1] + r[3];
}

function schedule() {
    debounce.start();
}

function track(w) {
    if (w.dock) {
        w.frameGeometryChanged.connect(schedule);
        w.outputChanged.connect(schedule);
        w.hiddenChanged.connect(schedule);
    }
}

// A crashed or killed Krema cannot unload this script, and KWin would run it
// until the end of the session. Krema's surfaces go away with it: ask the bus
// a moment later, when it has noticed too. Rebuilt docks also end up here.
// While Krema has no surface (it is starting, or no output is left) nothing
// would announce its end, so keep asking.
var farewell = new QTimer();
farewell.singleShot = true;
function hasSurface() {
    return workspace.windowList().some(function (w) {
        return w.pid === kremaPid && !w.deleted;
    });
}
farewell.timeout.connect(function () {
    callDBus("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner", "%2", function (alive) {
        if (!alive) {
            callDBus("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", "unloadScript", pluginName);
        } else if (!hasSurface()) {
            farewell.interval = 1000;
            farewell.start();
        }
    });
});
farewell.interval = 1000;
farewell.start();
workspace.windowRemoved.connect(function (w) {
    if (w.pid === kremaPid) {
        farewell.interval = 200;
        farewell.start();
    }
});

debounce.timeout.connect(report);
workspace.windowAdded.connect(function (w) {
    track(w);
    schedule();
});
workspace.windowRemoved.connect(schedule);
workspace.screensChanged.connect(schedule);
workspace.virtualScreenGeometryChanged.connect(schedule);
var existing = workspace.windowList();
for (var k = 0; k < existing.length; ++k) {
    track(existing[k]);
}
report();
// KWin runs the handler for every movement anywhere on the screens.
if (trackCursor) {
    workspace.cursorPosChanged.connect(reportCursor);
}
)JS";

// The answer normally takes well under a millisecond.
constexpr int kOwnerTimeoutMs = 100;

QDBusMessage ownerCall()
{
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
                                               QStringLiteral("/org/freedesktop/DBus"),
                                               QStringLiteral("org.freedesktop.DBus"),
                                               QStringLiteral("GetNameOwner"));
    call << kKWinService;
    return call;
}

// Far beyond any real layout, and small enough that adding coordinates and
// sizes cannot overflow an int.
constexpr int kMaxCoordinate = 1 << 20;

bool isSaneCursor(int x, int y)
{
    return x >= -kMaxCoordinate && x <= kMaxCoordinate && y >= -kMaxCoordinate && y <= kMaxCoordinate;
}

/// [x, y, w, h] as a rectangle; nullopt unless it is four sane numbers.
std::optional<QRect> rectFrom(const QJsonValue &value)
{
    const QJsonArray a = value.toArray();
    if (a.size() != 4) {
        return std::nullopt;
    }
    std::array<int, 4> v;
    for (int i = 0; i < 4; ++i) {
        const QJsonValue number = a.at(i);
        const double n = number.toDouble();
        const double min = i < 2 ? -kMaxCoordinate : 0; // sizes start at 0
        // Negated so that NaN fails too.
        if (!number.isDouble() || !(n >= min && n <= kMaxCoordinate)) {
            return std::nullopt;
        }
        v[i] = static_cast<int>(std::lround(n));
    }
    return QRect(v[0], v[1], v[2], v[3]);
}

/// The report of one output; nullopt when any part of it is malformed.
std::optional<KWinPanelWatcher::OutputPanels> outputFrom(const QJsonValue &value)
{
    const QJsonObject entry = value.toObject();
    const auto geometry = rectFrom(entry.value(QStringLiteral("geometry")));
    const auto free = rectFrom(entry.value(QStringLiteral("free")));
    const QJsonValue anchorValue = entry.value(QStringLiteral("anchor"));
    const auto anchor = anchorValue.isNull() ? QRect() : rectFrom(anchorValue);
    const QJsonValue dockValue = entry.value(QStringLiteral("dock"));
    const auto dock = dockValue.isNull() ? QRect() : rectFrom(dockValue);
    const QJsonValue panels = entry.value(QStringLiteral("panels"));
    if (!geometry || !free || !anchor || !dock || !panels.isArray()) {
        return std::nullopt;
    }
    KWinPanelWatcher::OutputPanels output{.geometry = *geometry, .free = *free, .anchor = *anchor, .panels = {}, .dock = *dock};
    const QJsonArray list = panels.toArray();
    output.panels.reserve(list.size());
    for (const QJsonValue &v : list) {
        const auto panel = rectFrom(v);
        if (!panel) {
            return std::nullopt;
        }
        output.panels.append(*panel);
    }
    return output;
}

std::weak_ptr<KWinPanelWatcher> s_shared;
} // namespace

std::shared_ptr<KWinPanelWatcher> KWinPanelWatcher::acquire()
{
    if (auto existing = s_shared.lock()) {
        return existing;
    }
    std::shared_ptr<KWinPanelWatcher> created(new KWinPanelWatcher());
    s_shared = created;
    return created;
}

KWinPanelWatcher::KWinPanelWatcher()
    : m_script(QStringLiteral("krema-panels"))
{
    connect(&m_script, &KWinScript::failed, this, [this](const QString &reason) {
        qCWarning(lcPanelWatcher) << "KWin scripting unavailable; measuring the dock gap from the screen edge:" << reason;
        setAvailable(false);
    });

    // Reload the script when KWin (and with it every loaded script) restarts.
    // A notification may be older than the owner already bound, so it only says
    // when to ask again.
    m_kwinWatcher = std::make_unique<QDBusServiceWatcher>(kKWinService, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_kwinWatcher.get(), &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString & /*service*/, const QString &oldOwner) {
        if (oldOwner == m_kwinOwner) {
            m_ownerConfirmed = false; // refuse its reports until the answer
        }
        queryOwner();
    });

    // The bus daemon answers this, not KWin.
    const QDBusReply<QString> owner = QDBusConnection::sessionBus().call(ownerCall(), QDBus::Block, kOwnerTimeoutMs);
    m_kwinOwner = owner.value();
    load();
    if (!owner.isValid() && owner.error().name() != kNameHasNoOwner) {
        queryOwner(); // the bus is stalled: KWin may well be there
    }
}

void KWinPanelWatcher::queryOwner()
{
    const quint64 query = ++m_ownerQuery;
    // No timeout: a late answer is still the right one.
    auto *call = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(ownerCall(), std::numeric_limits<int>::max()), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, query](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (query != m_ownerQuery) {
            return; // the owner changed again since
        }
        m_ownerConfirmed = true;
        const QDBusPendingReply<QString> reply = *w;
        const QString owner = reply.isValid() ? reply.value() : QString();
        if (owner == m_kwinOwner) {
            return;
        }
        // The script, its reports and a pending load went with the old KWin.
        // Docks fall back to the screen edge until the new script reports.
        m_script.unload();
        m_kwinOwner = owner;
        m_cursorPos.reset();
        m_outputs.clear();
        setAvailable(false);
        load();
    });
}

KWinPanelWatcher::~KWinPanelWatcher()
{
    // Wait briefly so the script does not outlive Krema when it quits.
    m_script.unload(QDBus::Block);
    if (m_registered) {
        QDBusConnection::sessionBus().unregisterObject(kObjectPath);
    }
}

bool KWinPanelWatcher::isAvailable() const
{
    return m_available;
}

void KWinPanelWatcher::keepUntilQuit()
{
    // Never destroyed: without aboutToQuit() it lives until the process ends,
    // when Qt is gone. The script then notices that itself.
    static std::shared_ptr<KWinPanelWatcher> *kept = nullptr;
    if (kept) {
        return;
    }
    kept = new std::shared_ptr<KWinPanelWatcher>(acquire());
    connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] {
        kept->reset();
    });
}

KWinPanelWatcher::OutputPanels KWinPanelWatcher::output(const QString &outputName) const
{
    return m_outputs.value(outputName);
}

std::optional<QPoint> KWinPanelWatcher::cursorPos() const
{
    return m_tracking.expired() ? std::nullopt : m_cursorPos;
}

std::shared_ptr<void> KWinPanelWatcher::trackCursor()
{
    if (auto existing = m_tracking.lock()) {
        return existing;
    }
    // Later: docks that are rebuilt take a new token in the same turn, and with
    // its last user this watcher goes anyway.
    std::shared_ptr<void> token(this, [watcher = QPointer(this)](void *) {
        if (watcher) {
            QMetaObject::invokeMethod(watcher, &KWinPanelWatcher::updateTracking, Qt::QueuedConnection);
        }
    });
    m_tracking = token;
    updateTracking();
    return token;
}

void KWinPanelWatcher::updateTracking()
{
    if (m_scriptTracks == !m_tracking.expired() || !m_script.isLoaded()) {
        return;
    }
    // The position of the last report may be outdated by now. The panels stay
    // valid until the new script sends its first report.
    m_cursorPos.reset();
    load();
}

void KWinPanelWatcher::load()
{
    auto bus = QDBusConnection::sessionBus();
    if (m_kwinOwner.isEmpty() || !bus.isConnected()) {
        setAvailable(false);
        return;
    }
    if (!m_registered) {
        m_registered = bus.registerObject(kObjectPath, this, QDBusConnection::ExportScriptableSlots);
        if (!m_registered) {
            qCWarning(lcPanelWatcher) << "Failed to register" << kObjectPath << bus.lastError().message();
            setAvailable(false);
            return;
        }
    }
    m_scriptTracks = !m_tracking.expired();
    m_leaveRect = QRect();
    m_script.load(m_kwinOwner,
                  QString::fromLatin1(kScript).arg(QString::number(QCoreApplication::applicationPid()),
                                                   bus.baseService(),
                                                   kObjectPath,
                                                   kWatcherInterface,
                                                   QString::number(kEdgeTriggerThickness),
                                                   m_scriptTracks ? QStringLiteral("true") : QStringLiteral("false")));
}

void KWinPanelWatcher::setAvailable(bool available)
{
    if (m_available == available) {
        return;
    }
    m_available = available;
    Q_EMIT availableChanged();
}

bool KWinPanelWatcher::refuseForeignCall() const
{
    if (!calledFromDBus() || (m_ownerConfirmed && message().service() == m_kwinOwner)) {
        return false;
    }
    sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only KWin may call this"));
    return true;
}

void KWinPanelWatcher::updatePanels(const QString &json, int cursorX, int cursorY)
{
    if (refuseForeignCall()) {
        return;
    }
    if (!m_script.isLoaded()) {
        return; // stale report from a script being unloaded
    }
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject() || !isSaneCursor(cursorX, cursorY)) {
        qCWarning(lcPanelWatcher) << "Dropped a malformed panel report";
        return;
    }

    QHash<QString, OutputPanels> outputs;
    const QJsonObject root = doc.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        auto output = outputFrom(it.value());
        if (!output) {
            qCWarning(lcPanelWatcher) << "Dropped a malformed panel report for output" << it.key();
            return;
        }
        outputs.insert(it.key(), *std::move(output));
    }
    m_outputs = std::move(outputs);
    m_cursorPos = QPoint(cursorX, cursorY);
    qCDebug(lcPanelWatcher) << "Panel report:" << json;
    setAvailable(true);
    Q_EMIT panelsChanged();
}

QString KWinPanelWatcher::notifyCursorMoved(int x, int y)
{
    if (refuseForeignCall() || !m_script.isLoaded() || !isSaneCursor(x, y)) {
        return {};
    }
    m_leaveRect = QRect();
    m_cursorPos = QPoint(x, y);
    Q_EMIT cursorMoved();
    if (m_leaveRect.isEmpty()) {
        return {};
    }
    return QStringLiteral("[%1,%2,%3,%4]").arg(m_leaveRect.x()).arg(m_leaveRect.y()).arg(m_leaveRect.width()).arg(m_leaveRect.height());
}

void KWinPanelWatcher::reportLeaving(const QRect &rect)
{
    // Docks on mirrored outputs share the pointer: report the first one it leaves.
    m_leaveRect = m_leaveRect.isEmpty() ? rect : m_leaveRect.intersected(rect);
}

} // namespace krema
