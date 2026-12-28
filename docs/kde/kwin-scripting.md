# KWin Scripting over D-Bus

Verified against the KWin 6.7.5 sources (`src/scripting/scripting.{h,cpp}`,
`src/scripting/workspace_wrapper.h`, `src/scripting/org.kde.kwin.Script.xml`).
No D-Bus introspection XML for these interfaces is installed.

Krema uses this to learn about global pointer motion: Wayland delivers
pointer events only to the surface under the pointer, so a client cannot see
the pointer moving over other windows (`src/platform/kwinpointermotionwatcher.cpp`).

It also uses it to find the panels on the dock's edge
(`src/platform/kwinpanelwatcher.cpp`). On Wayland no client API returns other
surfaces' geometry or the work area: `QScreen::availableGeometry()` equals
`geometry()`, `KX11Extras::workArea()` is X11-only, and
`org_kde_plasma_window_management` skips layer-shell surfaces.

And the same script (`src/platform/kwinpanelwatcher.cpp`, Reveal trigger
"Screen edge") watches the pointer (`workspace.cursorPosChanged` ->
`notifyCursorMoved(x, y)` on `com.bhyoo.krema.PanelWatcher`) so a hidden dock
that rests past such panels can still be revealed from the outer screen edge.
The dock surface cannot put its own reveal strip on the screen edge there:
that strip would sit over the panels and take their clicks. `DockVisibilityController`
compares the reported position against the 4 px strip along the outer edge of
the dock's output. The script calls Krema only when the pointer enters or
leaves such a strip of any output, so ordinary pointer motion costs no D-Bus
traffic. Both sides use the output geometries of the last `updatePanels`
report, which carries the pointer position too: an output can be resized or
moved under a resting pointer, without a `cursorPosChanged`.
When the pointer leaves the strip of a revealed dock, the `callDBus` reply names
the rectangle across the panels toward the dock; the script reports once more
when the pointer leaves that, and the dock stays shown until then. The script
repeats the call after every panel report to get the new rectangle.
The script never
takes input, so clicks there still reach the panel. Meanwhile the hidden dock
surface keeps a 1x1 input region instead of a strip (an empty region would
accept input on the whole surface). Without
KWin scripting, panel-relative placement is unavailable; both reveal choices
use the dock surface's screen-edge strip.

A script stays in KWin until it is unloaded, even when the process that loaded
it is gone. Krema unloads its panel script when it quits, including on SIGTERM
and SIGINT. After a crash or SIGKILL the script unloads itself: when a surface
of Krema is removed, and every second while Krema has none, it asks the bus
whether Krema's unique name still has an owner (`NameHasOwner`) and otherwise
calls `unloadScript` with its own plugin name, which is the base name of the
script file.

## D-Bus API (service `org.kde.KWin`)

| Object / interface | Method | Notes |
|---|---|---|
| `/Scripting`, `org.kde.kwin.Scripting` | `int loadScript(QString filePath, QString pluginName = {})` | Returns the script id, or `-1` if `pluginName` is already loaded. The script is not started. |
| `/Scripting`, `org.kde.kwin.Scripting` | `bool unloadScript(QString pluginName)` | `deleteLater()`: the name stays taken until KWin's event loop runs, so reuse a fresh name when reloading. |
| `/Scripting`, `org.kde.kwin.Scripting` | `bool isScriptLoaded(QString pluginName)` | |
| `/Scripting`, `org.kde.kwin.Scripting` | `void start()` | Re-reads kwinrc and (re)loads every *installed* script before running all — avoid for ad-hoc scripts. |
| `/Scripting/Script<id>`, `org.kde.kwin.Script` | `run()`, `stop()` | `run()` reads the file in a worker thread (keep it until then). |
| `/KWin`, `org.kde.KWin` | `void showDesktop(bool showing)` | Toggles Show Desktop (Meta+D). KWin ends Show Desktop when the requesting connection closes. |
| `/KWin`, `org.kde.KWin` | property `bool showingDesktop`, signal `showingDesktopChanged(bool showing)` | True while Show Desktop is active. Windows are hidden, not minimized (`Window::hiddenByShowDesktop`), so Plasma's task model still reports them; `KWinShowDesktopWatcher` lets Dodge windows treat the desktop as uncovered. `KWindowSystem::showingDesktop()` cannot replace it: its Wayland backend only caches changes, and KWin does not send the current state to a new client. Verified on KWin 6.8.4. |

Caveat: the id is `scripts.size()` at load time, so after an unload a new
script can get the id (and object path) of a script that is still loaded;
`registerObject` then fails for the new one. Waiting for the lower script's
deferred deletion does not prevent a collision with the surviving higher id.
`run()` on that id succeeds, but reaches the other script.

`KWinScript` (`src/platform/kwinscript.cpp`) therefore loads every script of
Krema. The script's first statement is a `callDBus` that says it has started.
KWin evaluates a script before it answers `run()`, so an answer without that
report means that the id was taken. Krema then loads another copy, which gets
the next id, and unloads the copies that did not start. With n other scripts at
most n ids are taken, so n + 1 copies are enough. There is one exception: a KWin
that has just started calls `run()` on every loaded script itself, and answers
a second `run()` at once. So a copy that starts late is as good as the last one.
(KWin 6.0, 6.3, 6.4 and 6.8 sources; ids and order seen on KWin 6.8.4.)

The file is read by KWin's process with `QFile`: it must be a real file
(no `qrc:`), readable by the session user.

## Private E2E oracle lifetime

The E2E window queries load one private KWin script before Krema starts and
keep it for the whole test session. The session-scoped pointer fixture's first
`cursor_pos()` query initializes it before any test starts Krema or its panel
watcher. Python queues a query and invokes the script's unique keyless action
on the discovered KGlobalAccel component. The callback retrieves the token
and JavaScript through asynchronous `callDBus` and executes
`new Function("report", source)`, giving each query its own declarations and
local `report` closure.

Startup waits for the script's `ready` callback and for its action to appear
in KGlobalAccel with no active keys: `allShortcutInfos()` may represent this
as `[]` or as zero combined key codes (`[0]` on the tested stack); any nonzero
key is rejected. It discovers the component path through `/kglobalaccel`'s
`org.kde.KGlobalAccel.allComponents()` and each component's
`org.kde.kglobalaccel.Component.shortcutNames()`; it does not assume the
component is named `kwin` or `kwin_wayland`. Dispatch uses that component's
`invokeShortcut(actionName)`. The initial file is kept through readiness,
then removed. Shutdown unloads only the oracle plugin and unregisters the
Python object by its Gio registration id.

Loading and unloading a script for every query is unsafe. KWin assigns a new
script id from `scripts.size()`, so an unloaded lower id can be reused while a
higher script is still alive; the new script then has an object path already
owned by the higher script and its callback can never run. The persistent
oracle avoids that allocator collision. A timed-out query clears both its
queued command and current token, and later reports with that token are
ignored, so a missing report does not satisfy a subsequent query. Overlapping
queries are rejected.

API sources:
[KWin scripting.cpp](https://raw.githubusercontent.com/KDE/kwin/master/src/scripting/scripting.cpp)
(`registerShortcut`, `callDBus`, script ids),
[KGlobalAccel root XML](https://raw.githubusercontent.com/KDE/kglobalaccel/master/src/org.kde.KGlobalAccel.xml)
(`allComponents`),
[component XML](https://raw.githubusercontent.com/KDE/kglobalaccel/master/src/org.kde.kglobalaccel.Component.xml)
(`shortcutNames`, `allShortcutInfos`, `invokeShortcut`), and
[kglobalacceld component.cpp](https://raw.githubusercontent.com/KDE/kglobalacceld/master/src/component.cpp)
(`invokeShortcut` emits the action even without a key binding).

## Who sends a `callDBus` message

`callDBus` goes out through `QDBusConnection::sessionBus()`, the connection that
also registers `org.kde.KWin` (`scripting.cpp` and `dbusinterface.cpp`, the same
in 6.0, 6.3, 6.4 and 6.8). In a KWin 6.8.4 session `dbus-monitor` showed both
`updatePanels` and `notifyCursorMoved` coming from the unique name that
`GetNameOwner("org.kde.KWin")` returned, KWin's only connection to the bus.

An object exported for a script is open to every process on the session bus.
`KWinPanelWatcher` therefore compares the sender with that owner
(`QDBusContext::message().service()`) and answers anyone else with
`AccessDenied`:

- The owner is asked for before loading, with a call that blocks for 100 ms at
  most and that the bus daemon answers. If the bus stalls longer, an asynchronous
  query takes over. `loadScript`, `run` and `unloadScript` go
  to that unique name, so a script id is never used on another KWin.
  `QDBusServiceWatcher::serviceOwnerChanged` keeps it current. Notifications
  queued before the blocking answer are older than it, so each one only triggers
  a new query, and the same owner is never loaded twice. A notification that
  names the bound owner as the old one also blocks its reports until the answer. That signal also
  covers a direct handover, for which `serviceRegistered` is not emitted.
- `QDBusPendingCall::reply().service()` cannot replace the question: Qt leaves
  it empty for replies (seen with Qt 6.12).
- This does not stop a process that may itself load KWin scripts: its
  `callDBus` messages come from KWin too. Reports are therefore also checked:
  four numbers per rectangle, no negative size, nothing beyond 2^20. One bad
  value drops the whole report.

When the owner goes away, the script and everything it reported are void: the
watcher drops both and becomes unavailable, so docks use the screen edge until
the first report of the new script.

## JavaScript API used

- `workspace.cursorPos` (`QPoint`), signal `workspace.cursorPosChanged()`
  (connected to `Cursor::posChanged`, fires on every pointer move, also
  fake-input moves).
- `callDBus(service, path, interface, method, args..., callback?)` — async;
  target the client's unique name (`QDBusConnection::baseService()`).
  A whole number arrives as D-Bus type `i` (a `QPoint` member or a
  `Math.round()` result), a fraction as `d`.
- `workspace.cursorPos` can be in another place relative to an output without a
  `cursorPosChanged`: the output was resized, moved or removed. A script that
  reports only changes must re-read it on `screensChanged` and
  `virtualScreenGeometryChanged`.
- Signals support `.connect(fn)` / `.disconnect(fn)`.

Panel watcher (verified in the KWin 6.0, 6.3, 6.4 and 6.7 sources, and
against a real plasmashell 6.7.5 panel on `kwin_wayland --virtual`):

- `workspace.windowList()`, signals `windowAdded(w)`, `windowRemoved(w)`,
  `screensChanged()`, `virtualScreenGeometryChanged()`.
- `workspace.screens`: outputs with `name` and `geometry` (`QRect`).
- Window properties `dock` (layer-shell scope `"dock"`; any other scope is a
  normal window), `pid`, `deleted`, `hidden`, `output` (signals
  `outputChanged`, `hiddenChanged`), and `frameGeometry` (`QRectF`, signal
  `frameGeometryChanged`). Hidden frames are omitted from reports, and a
  `hiddenChanged` event schedules the same debounced report as geometry/output
  changes. Layer-shell panels are in `windowList()`; a floating Plasma panel's
  frame includes its floating gap (44 px panel: 60 px surface, 44 px
  reserved).
- The panel report keeps two separate measurements: the probe frame gives the
  exclusive-zone depth (`reserved`), while visible same-edge panel frames give
  the physical surface depth (`total`). Thus a visible auto-hide, dodge, or
  windows-go-below panel can have `reserved == 0` while still extending
  `total`. KWin exposes the frame, not a painted-surface mask; Plasma's frame
  can include transparent floating padding.
- `new QTimer()` (`singleShot`, `interval`, `timeout`, `start()`) works in JS
  scripts; used to debounce reports.
- There is no per-window exclusive-zone property and no signal when only the
  reserved space changes (e.g. a panel switching to auto-hide), and
  `clientArea(KWin.MaximizeArea, …)` can still be stale inside
  `frameGeometryChanged`. Krema's probe surface (below) turns reservation
  changes into a `frameGeometryChanged` of the probe.

### Probe surface for reserved space

A 1 px layer surface on the **Bottom** layer, anchored to one edge only, is
placed by KWin directly inside the space every always-visible panel reserves
on that edge, regardless of start order, and KWin moves it when that space
changes (auto-hide on/off, panel height, plasmashell restart). On the Top
layer the same surface, started first, takes the screen edge and pushes the
panel inward instead. Panels that auto-hide, dodge windows or let windows go
below reserve nothing, so the probe stays at the screen edge; if one is
visible, its same-edge frame is still reported and contributes to `total`.

A layer surface anchored to an edge and both perpendicular edges (like the
dock) is placed before a custom-length panel on that edge whatever the start
order, so a reserving dock pushes such a panel inward; with exclusive zone
`-1` it stays at the screen edge and leaves the panel alone.

Along the edge, KWin centres the probe in the area left by panels on the
perpendicular edges, so its position along the edge says nothing; Krema makes
it 2x1 on a horizontal edge and 1x2 on a vertical one so a report shows which
edge it was placed for (a report from before an edge change is ignored).

Moving a reservation between two surfaces must happen in one KWin
re-arrange: commit both mapped surfaces in the same flush (or commit the new
holder and destroy the old one together). Two quick re-arranges (the
reservation briefly gone, or briefly doubled) can leave an already-maximized
window at the intermediate size even after MaximizeArea is correct again
(seen on KWin 6.3-6.7 in Distro E2E).
