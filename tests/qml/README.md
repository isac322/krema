# QML component tests (Tier 1)

Qt Quick Test suites that load Krema's **real** QML files from `src/qml`
(`main.qml`, `DockItem.qml`, `PreviewPopup.qml`, `PreviewThumbnail.qml`) and
check their behavior headless (`QT_QPA_PLATFORM=offscreen`, software scene
graph). No compositor, D-Bus, PipeWire, or KWin is needed.

## Run

```sh
cmake -S . -B build -G Ninja -DBUILD_TESTING=ON
cmake --build build --target krema_qml_tests
ctest --test-dir build -R qml --output-on-failure
```

Each test function is its own ctest entry, `qml_<file>: <TestCase>::<function>`
(label `qml`), and `-R qml_tst_dock_main` selects a file. The entries only
report results: the functions of a file run in one or more groups, one process
each (`qml_<file>:group-<n>-of-<groups>`, see `../GroupedTests.cmake`), and
selecting a function runs its group first. So `init()` has to reset what a
function leaves behind. Building `krema_qml_tests` lists the functions again
after a test file changed. To run a single test function directly:

```sh
QT_QUICK_BACKEND=software QT_QUICK_CONTROLS_STYLE=Basic \
  build/bin/krema_qml_tests -input tests/qml/tst_dockitem_zoom.qml DockItemZoom::test_peakAtHoveredItemEqualsMaxZoom
```

The tests reference `src/qml` by relative path (`../../src/qml`), so run them
from the source tree. They must not be copied into the build directory.

## Suites

| File | Component under test | Covers |
|---|---|---|
| `tst_dockitem_zoom.qml` | `DockItem.qml` + `ZoomAnimationProfile.qml` | Hover zoom fed by the production zoom layout (`DockView.zoomLayout`): the peak equals `maxZoomFactor` at the hovered item, falloff is symmetric and monotonic, neighbours are attenuated, zoom stays at 1.0 outside the panel and beyond the Gaussian range, sigma scales with icon size, the max-zoom setting applies live, zoom eases in and settles back to the rest layout for both styles, zoom animation presets resolve their zoom-in/zoom-out duration and easing (Natural eases in slower than Quick, Instant snaps), custom zoom-in and zoom-out durations follow their own timelines (a 0 ms zoom-in snaps while zoom-out still animates), In place tracks the pointer along the dock without lag, the Scale and Translate transforms match `currentScale`/`currentOffset`, Parabolic pushes neighbours aside with constant gaps and keeps the hovered icon under the pointer, In place scales around fixed centres with overlap, and each edge grows away from the screen edge |
| `tst_dockitem_geometry.qml` | `DockItem.qml` | Item size from `iconSize` per edge (including the indicator reserve), live resize, icon `sourceSize` covering max zoom, icon provider URL and cache-busting, placeholder initial, icon opacity for active/minimized/background/drag-source windows, dimming of other virtual desktops |
| `tst_dockitem_indicators.qml` | `DockItem.qml` | Running dots driven by `IsWindow`/`ChildCount` (capped at 3), with live role updates and active/minimized styling; the badge shows the unread count (`99+` overflow) and follows the number/dot/off modes, scales with icon size, gives the Unity LauncherEntry count priority (per launcher URL, kept during Do Not Disturb), and clears when the window is activated; LauncherEntry progress bar; attention triggers (window, badge increase, SNI, LauncherEntry urgent), the disable setting, DND suppression, auto-stop after the configured duration, and blink restoring icon opacity; accessible description |
| `tst_decorations.qml` | `DecorationLayer.qml` + `settings/AnimationsPage.qml` | Usual places on every edge, every slot, random combinations of places, styles, sizes, icon sizes, borders and zoom up to 8x without overlap and readable, contrast, dragging and keyboard on the stage, looks, invalid settings |
| `tst_dock_main.qml` | `main.qml` | One delegate per task (insert and remove), layout from `iconSize` and `iconSpacing` (with live updates), the panel hugging its content and centering, vertical docks, pointer hover to zoom through the real hit testing, Parabolic hover growing the reported background evenly and pushing neighbours aside (In place: background and positions unchanged), zoom settling when the pointer leaves, hover reporting, launcher tooltip versus window preview, `previewEnabled=false`, left/middle/right click and wheel dispatch, launch bounce (`taskLaunching`, `IsStartup`), keyboard navigation (arrows, clamping, Return, Escape, vertical axis, preview open), the panel sliding out without a fade as Liquid Glass and with one otherwise, `computeDropIndex`, `isDesktopFileUrl`, and drag reorder that does not also fire a click |
| `tst_settings_behavior.qml` | `settings/BehaviorPage.qml` | The stage acting out an app that calls: resizing the stage while the ghost pointer is on its way ends the scene and its timeline |
| `tst_dock_glide.qml` | `main.qml` + `MiniDock.qml` | How the pointer glide moves: only while zoomed and only with Natural or a Custom follow delay, one-way and idle once settled, skipped by entry and drops, ended when it is turned off; a pointer that turns back, leaves or comes back; panel resize; the settings miniature moves the same way, also over the ends of a zoomed pose |
| `tst_dock_glide_anchors.qml` | `main.qml` | What stands at the hovered icon during a glide: tooltip, preview and the way to it wait where the icon comes to rest; for the end icon, hovered only because it is still drawn under the pointer, they stay with the icon on screen, and so does the check for a bouncing icon |
| `tst_dock_glide_targets.qml` | `main.qml` | What the pointer acts on during a glide, on a horizontal and a vertical dock at 1.8x and 8x: clicks of every button and the wheel go to the icon drawn under the pointer (longest delay) or to the one that comes to rest there soon (Natural, end of the longest delay); a dragged icon stays under the pointer and lands in the slot it is over; speaker badges are met where that icon counts; a click acts on the pressed icon when another one arrives before the release |
| `tst_preview_popup.qml` | `PreviewPopup.qml` + `PreviewThumbnail.qml` | Visibility follows the controller; single-window versus grouped thumbnails (titles, window IDs, active/minimized); a lagging `WinIdList` limits the thumbnail count; incremental updates keep existing delegates (and so their PipeWire streams); app switches rebuild the thumbnails; a removed parent hides the popup; thumbnail click activates the right window and close closes it; thumbnail size follows the setting; the size is reported to the controller; keyboard focus ring; placement per edge; hover keeps the preview open and cancels keyboard navigation |
| `tst_liquid_glass.qml` | `PanelBackground.qml` + `panelshape.js` | Corner radius of the Liquid Glass panel against the measured macOS Dock until one is chosen, the chosen radius for the other styles; no fill or border of its own while the style is on, both back afterwards |
| `tst_media_controls.qml` | `MediaControls.qml` in `PreviewPopup.qml` | Buttons, seeking and volume reach the media session; the volume slider opens over the popup without moving anything; a click belongs to the pressed player; markup is shown as text; unsupported actions and live streams; the position clock runs only while playing; controls stay put when a stream closes; the popup reports its new size |
| `tst_settings_look.qml` | `settings/PanelStylePage.qml` | Escape while the corner is pulled brings the stored radius back, also the automatic one of Liquid Glass |
| `tst_settings_menu.qml` | `settings/MenuPage.qml` with the real `MenuLayout` | Moving and removing groups by drag and keyboard, each as one change; the picture as one piece in every frame while the page scrolls; the group in question in view on the small stage; entries in and out of More; presets leave own entries alone; the dialog for own entries |
| `tst_zoom_curve_editor.qml` | `ZoomCurveEditor.qml` | The follow delay on the Custom curve: the short delays get most of the way and the handle keeps clear of the others, dragging with the snap onto the pointer and Escape, keyboard steps, and the played zoom arriving that much after the pointer |
| `tst_zoom_preset_tiles.qml` | `IconsPage.qml` | The Custom tile plays its whole pointer flick with the longest follow delay, at normal and slow Plasma animation speed |

## How the C++ backends are replaced

Production code exposes C++ objects as `com.bhyoo.krema` singletons
(`DockModel`, `DockSettings`, `NotificationTracker`, `LauncherEntryTracker`)
and as per-engine context properties (`DockView`, `DockActions`,
`DockContextMenu`, `DockVisibility`, `PreviewController`, and `SettingsWindow`
in the settings window). `main.cpp`
(`QUICK_TEST_MAIN_WITH_SETUP`) prepends `mocks/` to the QML import path, so
the same identifiers resolve to test doubles:

- `mocks/com/bhyoo/krema/*.qml`: QML singletons with the properties and
  methods the QML uses. Defaults mirror `src/config/krema.kcfg`. Action
  methods record `{ name, args }` into `calls`, which you can query with
  `callsTo(name)`. `KremaMocks.resetAll()` restores every mock and runs in each
  `init()`.
- `DockModel.tasksModel` is a C++ `MockTasksModel` (a `QStandardItemModel`
  with TaskManager role names). Tests populate it with
  `addTask({ display, IsWindow, ChildCount, IsActive, AppId, WinIdList, ... })`,
  `addChildTask(row, {...})`, `setTaskData(row, role, value)`, and
  `removeTask(row)`. `DockModel.iconName()`, `appId()`, `isPinned()`
  (`IsLauncher`), and `isOnCurrentDesktop()` read from those rows.
- `DockView.zoomLayout()` is not a copy: it calls the C++ `ZoomLayoutEngine`
  singleton (`krema.test`), which runs the production
  `krema::computeDockZoom` (`src/utils/zoomcalculator.h`) exactly as
  `DockView::zoomLayout` does. `DockItemRow.qml` feeds DockItem through the
  same pipeline as `main.qml` (zoom cursor, `zoomAmount` eased by
  `ZoomAnimationProfile` on entering and leaving, for both zoom styles).
- `LauncherEntryTracker` (Unity LauncherEntry state) is keyed by the task's
  `LauncherUrlWithoutIcon` role; tests set state with
  `LauncherEntryTracker.setEntry(url, { count, countVisible, urgent, progress, progressVisible })`.
- `org.kde.taskmanager` (`AbstractTasksModel` role enum,
  `ScreencastingRequest`) and `org.kde.pipewire` (`PipeWireSourceItem`) are
  C++ mocks registered in `qmltestmocks.cpp`. Type-less `qmldir` files under
  `mocks/` shadow the installed plugins.
- `i18n()` comes from the real `KLocalization::setupLocalizedContext`, as in
  `DockView`.

`TestCase` is an invisible item. Each file therefore has a visible root `Item`
with a `stage` child that fixtures are parented to. Without it, effective
visibility, Row/Flow layout, and pointer delivery would not work.

Internal items have no `objectName`, so `TestUtils.js` finds them by the
properties they expose (for example, the indicator `Flow` or the badge's
`Text.Fit` label).

## Conventions

- Assertions use `tryCompare`/`tryVerify`, not fixed sleeps. Timers under test
  (hover delay, launch safety net, attention duration) are shortened through
  settings where the QML allows it.
- Do not compare two things while an animation moves them. The input region and
  the hovered item follow it through `Qt.callLater`, one turn of the event loop
  late, and during a glide the dock counts an icon where it comes to rest, not
  where it is drawn. Hold the bounce (`holdBounce()`), use the Instant preset
  (`zoomAnimationPreset = 3`), or wait for the end (`glideArrived()`).
- A late frame can skip a whole animation. A test that has to see one on its way
  sets its progress itself or makes it slow (`AnimationSpeed.set()`), and never
  counts the frames that came in some time. To look at all of it, let
  `FrameClock.follow()` move the animations on with each frame.
- A wait with a limit of its own takes `T.hangLimit`, which only ends a hang. A
  shorter one is for a time that is itself under test; say so there.
- A test only runs QML from `src/qml` plus the mocks. Do not copy application
  QML into this directory.
- Add a new suite by creating `tst_<name>.qml` and listing it in
  `KREMA_QML_TEST_FILES` in `CMakeLists.txt`.

## Not covered here

- Real rendering: icons (the `image://icon` provider is absent),
  shaders/`MultiEffect` (software backend), and PipeWire frames. Tier 2
  (`tests/appium`, a real KWin session) covers these.
- `SettingsDialog.qml` and `settings/*.qml`: the integration test
  `tests/integration/test_settings_lifecycle.cpp` loads every page in a KWin
  session, and Tier 2 drives them.
- The external file drop in `main.qml` (`DropArea` with URLs). Qt Quick Test
  has no API to synthesize a drag carrying MIME data.
