# Mouse Interaction

## Features
- mouse-click-activate: Default left-click activates/launches app; grouped default cycles through windows
- mouse-click-policy: Independent single-window and grouped-window left-click choices
- mouse-minimize-state: Active, background, minimized, MRU, and current-child state
- mouse-membership: 1→2→1 membership reselects the current action
- mouse-new-instance: Middle-click launches new instance
- mouse-hover-zoom: Parabolic zoom on mouse hover; magnified icons push neighbours aside, the dock background grows, and in the middle of the dock the background edges and far icons stay still; only entering and leaving the dock animate, plus the pointer glide of Natural and Custom. The hover transition follows the Zoom animation preset: Natural (default, 180 ms in / 240 ms out, ease in and out), Quick (100 ms ease-out both ways, the Krema 0.10 behaviour), Relaxed (300 ms in / 400 ms out, gentle ease in and out), Instant (snap), or Custom (separate zoom-in/zoom-out duration 0–1000 ms and easing, follow delay 0–200 ms). Durations are unscaled baselines: Plasma animation scaling still applies, and a 0 ms direction snaps
- mouse-pointer-glide: While the dock is zoomed the magnification catches up with the pointer within 70 ms with Natural and within the follow delay with Custom (also scaled by the Plasma animation speed). It starts at the pointer when the pointer enters. Hover, clicks, the wheel, and drags go to the icon that comes to rest under the pointer when the glide ends within 200 ms, else the one drawn there; a preview is centred where its icon settles
- mouse-hover-tooltip: Tooltip shows app name on hover
- mouse-wheel-cycle: Scroll wheel cycles windows of grouped app; it never launches a pinned app that isn't running
- mouse-drag-reorder: Drag to reorder dock items
- mouse-indicator-dots: Running app indicator dots
- mouse-task-zones: Adjacent pinned and unpinned items keep correct hover, click, and zoom behavior

## Affected Files
- src/models/minimizedwindows.cpp
- src/qml/WindowTile.qml
- src/qml/WindowTiles.qml
- src/qml/main.qml
- src/qml/DockItem.qml
- src/qml/DockCell.qml
- src/qml/ZoomAnimationProfile.qml
- src/qml/WindowCount.qml
- src/qml/settings/IconsPage.qml
- src/utils/zoomcalculator.h
- src/utils/pointerglide.h
- src/utils/pointerglide.cpp
- src/config/krema.kcfg
- src/shell/dockview.h
- src/shell/dockview.cpp
- src/models/dockactions.h
- src/models/dockactions.cpp
- src/models/dockmodel.h
- src/models/dockmodel.cpp

**Tier:** Tier 2 (Appium/KWin) for real pointer and window state; Tier 1 QML
tests cover the shared `main.qml` input seam. Tier 3 reuses the Appium cases
against installed packages.

---

## TC MOUSE-001: Left-Click Activates Running App

**Precondition:** Dock visible with a running app (e.g., kcalc running).
If the dock is hidden (Auto hide / Dodge windows), show it first (README "Showing a hidden dock for mouse tests").
**Steps:**
1. Find the KCalc button in the krema AT-SPI tree and convert its center to screen coordinates (README pattern 5)
2. Left-click the dock item center
3. Wait 300ms
4. Check which window is active

**Expected:**
- kcalc window becomes the active/focused window
- If kcalc was minimized, it un-minimizes

**Verification:** screenshot (kcalc in foreground), active window
**Automated:** tests/appium/test_02_mouse.py::test_mouse001_left_click_activates_and_unminimizes_running_app, tests/appium/test_02_mouse.py::test_mouse001_click_without_motion_on_an_item_that_appeared_under_the_pointer

---

## TC MOUSE-002: Left-Click Launches Pinned App

**Precondition:** Dock has a pinned app that is NOT running.
**Steps:**
1. Locate the pinned app's dock item in the AT-SPI tree
2. Left-click the dock item
3. Wait 2000ms for app launch
4. Check the window list — new app window appeared
5. Repeat with the pointer held over the icon on Bottom and Right docks at maximum zoom factors 1.5, 1.6, and 2.0
6. Trigger an attention notification during launch; let launching end while the bounce is near its peak

**Expected:**
- New app instance launches
- Bounce animation plays on the dock item; its full icon remains inside the dock surface throughout the motion, including while hover zoom is held
- Attention waits for the final launch bounce cycle, then starts without overlapping its displacement
- Indicator dot appears under the icon
- When the app still requests live attention, the attention-only dot remains visible after the transient animation ends, including when the notification badge's style is "Only when urgent"; a numeric count remains hidden in that mode.

**Verification:** window list (new window), screenshot (indicator dot), video (zoomed launch bounce), mapped icon bounds (surface containment)
**Automated:** tests/appium/test_02_mouse.py::test_mouse002_left_click_launches_pinned_app (launch bounce: tests/appium/test_02_mouse.py::test_mouse002_pinned_launch_bounces); tests/qml/tst_dockitem_surface_geometry.qml::test_launchBounceStaysInsideSurface (Bottom/Right at 1.5, 1.6, and 2.0); tests/unit/test_input_region.cpp (animated input reserve)

---

## TC MOUSE-003: Parabolic Zoom on Hover

**Precondition:** Dock visible with multiple items. `ZoomStyle=0` (Parabolic, the default) and `ZoomAnimationPreset=0` (Natural, the default: 180 ms ease in and out on entering, 240 ms on leaving, at normal Plasma animation speed).
**Steps:**
1. Screenshot — capture baseline dock state
2. Record rest bounding boxes (position + size) of all dock items from the AT-SPI tree
3. Move the pointer to the center of a middle dock item
4. Wait 300ms for the zoom-in animation
5. Screenshot — capture zoomed state
6. Record zoomed bounding boxes from the AT-SPI tree
7. Move the pointer horizontally across several middle items in small steps, taking a screenshot and reading the AT-SPI bounding boxes after each step
8. Move the pointer toward one dock end in small steps, then away from the dock

**Expected:**
- Hovered item is visually larger (zoomed) and stays under the pointer
- Adjacent items have intermediate zoom; items far from the pointer remain at base size
- Neighbouring items are pushed aside along the dock axis; the gaps between icons stay constant (equal to the rest spacing), so magnified icons never overlap
- The dock background grows to contain the magnified icons
- While the pointer sweeps across the middle of the dock, both background edges and the far icons stay still (no shaking or back-and-forth)
- Toward a dock end, the background grows smoothly toward that end in one direction only
- Moving the pointer along the dock lets the zoom glide after it and settle within 70 ms (Natural) or the follow delay (Custom); with every other preset the zoom stays on the pointer (see MOUSE-020)
- All items and the background return to the rest layout when the pointer leaves the dock, using the zoom-out duration and easing of the configured zoom animation preset with Plasma animation scaling

**Verification:** screenshot comparison (zoomed vs baseline), AT-SPI (item bounding boxes: shifted positions, grown sizes, no overlap)
**Automated:** tests/appium/test_02_mouse.py::test_mouse003_parabolic_zoom_on_hover

---

## TC MOUSE-004: Tooltip on Hover

**Precondition:** Dock visible, no keyboard navigation active. Target a pinned-only
(not running) app to get text tooltip instead of preview popup.
**Steps:**
1. Move the pointer to a pinned-only dock item
2. Wait 800ms (tooltip delay)
3. Screenshot — verify tooltip visible

**Expected:**
- Tooltip appears above/below the dock item with app name (horizontal docks)
- Left/right docks: tooltip appears beside the panel and is fully visible, not cut
  off at the dock surface edge; very long names end with an ellipsis
- Tooltip is NOT in AT-SPI (Accessible.ignored: true by design)
- Only screenshot verification possible

**Verification:** screenshot only (tooltip text matches app name)
**Note:** Compute target coordinates from the rest layout before hovering. With
zoom active the item under the pointer comes from its visual position, not its
rest position, and neighbouring items have shifted outward — never reuse a
shifted item's zoomed bounding box as a target.
**Automated:** tests/appium/test_02_mouse.py::test_mouse004_tooltip_shows_app_name_on_hover

---

## TC MOUSE-005: Scroll Wheel Cycles Windows

**Precondition:** App with 2+ open windows (e.g., 2 kcalc instances via middle-click).
**Steps:**
1. Move the pointer to the grouped app's dock item
2. Scroll down one notch
3. Wait 300ms
4. Screenshot — note which window is in foreground
5. Scroll down one notch again
6. Wait 300ms
7. Screenshot — verify different window is in foreground

**Expected:**
- Each scroll switches to the next window of the same app
- Cycling wraps around
- Scrolling over a pinned app that is NOT running does nothing (it does not launch the app)

**Verification:** active window after each scroll (KWin's active window, or screenshot comparison)
**Automated:** tests/appium/test_02_mouse.py::test_mouse005_scroll_wheel_cycles_grouped_windows

**Automated:** `tests/kwin/test_grouped_activation.cpp` (ctest `krema_grouped_activation_tests`) covers the no-launch case

---

## TC MOUSE-006: Middle-Click Launches New Instance

**Precondition:** App is already running (e.g., kcalc). Dock visible.
**Steps:**
1. Count kcalc windows in the window list
2. Show dock and move the pointer to the kcalc item (README "Showing a hidden dock for mouse tests")
3. Middle-click the kcalc dock item
4. Wait 3000ms (app launch time)
5. Count kcalc windows again

**Expected:**
- One additional kcalc window appears in the window list
- Bounce animation plays on the dock icon until the new window maps (screenshot verification); if the app is already active and no new window appears within 5s (single-instance no-op), the bounce stops

**Verification:** window list (kcalc window count increased by 1)
**Automated:** tests/appium/test_02_mouse.py::test_mouse006_middle_click_launches_new_instance (bounce until the new window maps: tests/appium/test_02_mouse.py::test_mouse006_launch_bounce_lasts_until_the_new_window_maps)

---

## TC MOUSE-007: Indicator Dots Reflect Running State

**Precondition:** Dock visible with mix of running and pinned-only apps.
**Steps:**
1. Screenshot — observe indicator dots
2. Launch a pinned-but-not-running app via click
3. Wait 2000ms
4. Screenshot — verify new indicator dot appeared
5. Close the app (via context menu or window close)
6. Wait 1000ms
7. Screenshot — verify indicator dot removed

**Expected:**
- Running apps show indicator dot(s) below icon
- Pinned-only apps have no indicator dots
- State updates within 1s of app launch/close
- The launched app's item stays at the pinned icon's position instead of moving to the end of the dock

**Verification:** screenshot comparison (dots appear/disappear)

**Automated:** tests/appium/test_02_mouse.py::test_mouse007_indicator_dots_reflect_running_state; `tests/kwin/test_launch_in_place.cpp` (ctest `krema_launch_in_place_tests`) covers six in-place slot cases: real startup notifications handing their slot to a window or group, pinned-list setter calls that keep pending repair while a changed list records new intent, and mixed-mode unpinned anchors staying in place

---

## TC MOUSE-008: Left-Click Cycles Windows of a Grouped App

**Precondition:** App with 2+ open windows (e.g., 2 kcalc instances via middle-click).
**Steps:**
1. Click one of the grouped app's windows (call it the last-used window), then click another app's window so the grouped app is not active
2. Left-click the grouped app's dock item
3. Wait 300ms
4. Screenshot — the last-used window is in the foreground
5. Left-click the same dock item again
6. Wait 300ms
7. Screenshot — the app's other window is in the foreground

**Expected:**
- The first click activates the app's most recently used window (scrolling onto the app does the same)
- Each further click activates the app's next window, wrapping around (A→B→A)
- No new instance is launched

**Automated:** `tests/kwin/test_grouped_activation.cpp` (ctest `krema_grouped_activation_tests`)

**Verification:** screenshot comparison (different window in foreground after each click)
**Note:** Click coordinates must come from the rest layout (e.g., the first click
in a sequence). Which item sits under the pointer comes from its visual
position, and adjacent items have shifted outward — never reuse a shifted
neighbour's zoomed position as a click target.

---

## TC MOUSE-009: In-Place Zoom Style

**Precondition:** Dock visible with multiple items. `ZoomAnimationPreset=0` (Natural, the default: 180 ms ease in and out on entering, 240 ms on leaving, at normal Plasma animation speed).
**Steps:**
1. Set `ZoomStyle=1` in `kremarc` (or click the "In place - icons overlap" card in the "Zoom style"
   group on the Size & Zoom settings page) and restart krema
2. Record rest bounding boxes of all dock items from the AT-SPI tree
3. Move the pointer to the center of a middle dock item
4. Wait 300ms for the zoom-in animation
5. Screenshot — capture zoomed state
6. Record zoomed bounding boxes from the AT-SPI tree
7. Move the pointer away from the dock; restore `ZoomStyle=0`

**Expected:**
- Hovered item and its neighbours grow via the same parabolic zoom curve
- Icons scale in place: bounding-box centres do not move and the dock background does not grow
- Magnified icons may overlap each other
- Moving the pointer along the dock rescales icons without per-icon animation; the zoom centre glides after the pointer with Natural or a Custom follow delay and stays on it otherwise
- All icons return to base size when the pointer leaves the dock, using the zoom-out duration and easing of the configured zoom animation preset with Plasma animation scaling

**Verification:** screenshot comparison (zoomed vs baseline), AT-SPI (bounding-box sizes grow while centres stay fixed)
**Automated:** tests/appium/test_02_mouse.py::test_mouse009_in_place_zoom_scales_icons_without_moving_them; direct pointer tracking (Quick): tests/qml/tst_dockitem_zoom.qml::test_inPlaceTracksPointerWithoutLag; Natural glide: tests/qml/tst_dock_glide.qml

---

## TC MOUSE-010: Click policies observe real single and group state

**Precondition:** Run each of the six saved policy pairs:
`single0-group0`, `single0-group1`, `single0-group2`, `single1-group0`,
`single1-group1`, and `single1-group2`. Use real fixture windows and a visible
dock.

**Steps:**
1. Click an active, background, and minimized single window.
2. Open a three-window group and exercise the selected grouped action.
3. Observe KWin active/minimized state and the preview popup after each click.

**Expected:**
- Single0 activates and keeps the active window unminimized.
- Single1 minimizes only an active minimizable single; it activates a
  background or minimized single instead.
- Group0 keeps MRU cycling.
- Group1 opens one explicit popup without activating the group.
- Group2 minimizes only the current active child and follows the current
  child on the next click.

**Verification:** KWin active/minimized state, AT-SPI popup state, and
consumer-visible dock state.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse010_click_policies_observe_single_and_group_window_state`
(six policy cases).

---

## TC MOUSE-011: Membership changes use the current click action

**Precondition:** Single-window action `Minimize active window`, grouped-window
action `Show window previews`, and one running fixture window.

**Steps:**
1. Click the single window and observe its minimized state.
2. Add a second window to form a group, then click the group.
3. Close one child so the task returns to a single window and click again.

**Expected:**
- The 1→2→1 transition immediately uses the current single or grouped
  action.
- The dock does not reuse a cached single/group mode or target.

**Verification:** KWin active/minimized state and AT-SPI preview state.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse011_membership_change_reselects_single_and_group_actions`.

---

## TC MOUSE-012: Group2 restores only the existing MRU child

**Precondition:** Grouped-window action `Minimize active window`; another app
is active; the group has a known MRU child.

**Steps:**
1. Enter the background group with no minimized child and confirm its known
   MRU child becomes active.
2. Minimize every child, click the group, and confirm only the MRU child
   restores.
3. Click the current child to minimize it, then click again to restore only
   one child.

**Expected:**
- The existing MRU child activates or restores.
- Other children keep their prior minimized state.
- A group click does not launch a new window or restore an arbitrary child.

**Verification:** KWin `IsActive` and `IsMinimized` state for every child.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse012_group2_restores_one_mru_child_when_all_children_are_minimized`.

---

## TC MOUSE-013: Explicit preview keeps tooltip text separate

**Precondition:** Grouped-window action `Show window previews`, hover previews
disabled, and one of the existing parameter cases: `window-hover500` or
`launcher-hover0`.

**Steps:**
1. Hover the target and capture the text-tooltip pixels when applicable.
2. Click the grouped item repeatedly while the explicit popup is visible.
3. Re-enter the target while the popup hide delay is pending, then close the
   popup.

**Expected:**
- The explicit popup is shown once and text tooltip glyphs do not overlap it.
- Repeated group clicks keep the same popup.
- After the popup closes, the applicable text tooltip returns without extra
  pointer motion.

**Verification:** ScreenShot2 tooltip glyphs and popup visibility. This visual
  check requires the existing DRM/vgem capture path.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse013_group_preview_clears_tooltip_and_restores_it_after_close`
(two parameter cases).

---

## TC MOUSE-014: Zero-delay launcher tooltip control

**Precondition:** A pinned launcher with `PreviewHoverDelay=0`; no running
window for the launcher.

**Steps:**
1. Move the pointer to the launcher.
2. Capture the dock after the zero-delay hover.

**Expected:** The launcher tooltip still paints with no explicit group popup.

**Verification:** ScreenShot2 tooltip pixels. This visual check requires
DRM/vgem capture.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse014_fast_hover_launcher_tooltip_healthy_control`.

---

## TC MOUSE-015: Defaults preserve activation and MRU cycling

**Precondition:** Omit both new click-action keys so the defaults apply.

**Steps:**
1. Click an active single window.
2. Move focus away from a grouped app, then click the group repeatedly.

**Expected:**
- The active single remains focused and unminimized.
- The grouped app enters its MRU child and cycles A→B→A.

**Verification:** KWin active/minimized state and group child sequence.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse015_unconfigured_defaults_keep_single_active_and_group_cycle_mru`.

---

## TC MOUSE-016: Non-left and keyboard paths ignore click policies

**Precondition:** Run all six policy pairs with a running single and grouped
app.

**Steps:**
1. Use AT-SPI `Press`, keyboard Return and Space, and Meta+N.
2. Open the native context menu with a right click.
3. Exercise the existing middle-click and wheel cases.

**Expected:**
- These paths keep their existing activation, launch, menu, and cycling
  behavior.
- They do not invoke single/group left-click minimize or explicit-preview
  policies.

**Verification:** KWin window state, AT-SPI state, and native menu effect.
**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse016_nonleft_activation_paths_ignore_mouse_click_policies`
(six policy cases), plus the existing MOUSE-005 and MOUSE-006 six-case
parameterizations.

The dedicated normal-hover pending-deadline and drag-time invalidation seams
are Tier 1 QML checks, not additional Appium fixtures. See the named QML tests
in `tests/appium/README.md`.

---

## TC MOUSE-017: Minimize effects target the dock icon geometry

**Precondition:** A running window is visible in the dock. For visual
verification, enable KWin's Magic Lamp or Squash minimize effect in a real
Plasma Wayland session. Use an independent KWin `EffectWindow.iconGeometry`
probe to check the target rectangle.

**Steps:**
1. Record the dock item's resting screen rectangle with the pointer away from
   the dock.
2. Minimize the window from its title bar and observe its target.
3. Hover the dock item, then move the pointer away. Check that zoom does not
   change the published resting-slot target.
4. Move the dock to another edge and change icon size. After layout settles,
   record the new target and minimize again.
5. Select Auto Hide and let the dock hide. Without revealing it, open a new
   application window so a new task appears. Confirm the dock remains hidden
   and the new window already has a nonempty minimize target.
6. Minimize that window while the dock is hidden. Reveal the dock and compare
   the recorded target with the new item's revealed resting slot.
7. Hide the dock again, then open a second window of the same application to
   form or extend a group. Check that every group child has the group's current
   resting-slot target before reveal. Minimize a child, reveal the dock, and
   compare its target with the group's slot.
8. Repeat steps 5–7 in Dodge Windows mode, keeping an overlapping window in
   place so the dock stays hidden during task creation and grouping.

**Expected:**
- KWin receives the unscaled resting layout slot associated with the correct
  dock surface, including for tasks or group children created while hidden.
- Hidden targets use the panel's visible resting position, not its slid-out
  position, a zero rectangle, or an unrelated fallback.
- Magic Lamp or Squash contracts toward the matching Krema item. Revealing the
  dock confirms the target at the current resting slot after relayout.
- Dock movement, icon-size changes, and group membership refresh the target.
  Hover zoom does not publish transient transforms or per-frame geometry IPC.

**Verification:** KWin `EffectWindow.iconGeometry` and the visible minimize
animation in a real Plasma Wayland session. The visual effect requires KWin
animations and is not rendered by the headless compositor probe.
**Automated (Tier 2):** `tests/kwin/test_delegate_geometry.cpp` (ctest
`krema_delegate_geometry_tests`).

**Recorded coverage:** The native compositor test passed for initial
publication, dock movement, icon resizing, grouped windows, and teardown.
Hidden new-task/group and reveal checks remain pending for the updated
runtime. The headless probe checks compositor state, not visible Magic Lamp
or Squash rendering; visual verification remains manual.

---

## TC MOUSE-018: Boundary Hover, Click, and Zoom Respect Task Zones

**Precondition:** Turn on `Divider after pinned apps` (Settings, Dock Items) with at least two pinned items and two unpinned running items. Use the existing parabolic zoom style and a visible dock.

**Steps:**
1. Record the ordered dock buttons and their centres from `accessibility_tree`.
2. Hover the last pinned item, then the first unpinned item, using gradual pointer movement so each hover is observable.
3. For each item, record its zoomed bounds and the centres of both adjacent items.
4. Click each boundary-adjacent item once and inspect the active window.
5. Disable separation and repeat the hover and click checks with the same apps.

**Expected:**
- Hovering either boundary-adjacent item magnifies that item and reflows its neighbours without changing task membership or creating a duplicate.
- A click activates the item under the pointer, not the item on the other side of the boundary.
- Zoomed bounds and current centres remain the hit-test geometry used by the visible dock; the divider takes no pointer input.
- The divider keeps its length, its place across the dock and its margins while the icons beside it are magnified; it only slides along the dock.
- With separation disabled, the existing free layout and click behaviour remain available without a task-zone clamp.

**Verification:** AT-SPI button geometry and names before/during hover, KWin active window after each click, and ordered membership after toggling the option.
**Automated (native Tier 2; rerunnable 8-case coverage):** `tests/qml/tst_dock_main.qml::test_zoomOnlySlidesTheSeparator`, `test_twoDividers` and `tests/unit/test_zoom_calculator.cpp` for the divider; `tests/appium/test_10_task_zone_input.py::test_mouse018_separation_modes_and_magnified_boundary_hits` covers all four edges with separation ON/OFF at `MaxZoomFactor=1.6`, including outward-neighbor reflow, magnified bounds, and enlarged-only hit targeting of the exact native PIDs. Pixel/AA, overlap screenshots, and DRM claims are not made.

---

## TC MOUSE-019: Magnified icons take exactly the pointer that is on them

**Precondition:** Window previews off, `IconSize=96`, `MaxZoomFactor=8`, at least eight dock items, a window that counts its clicks filling the screen below the dock.

**Steps:**
1. Hover the first dock item. Move along it onto the part that reaches past the start of the dock ("Icons overlap"), or onto the grown background there ("Neighbors move aside"), and click. Repeat with the last item and the end of the dock.
2. Hover the last dock item again, move the pointer straight to a point beside the enlarged icon, and click.
3. Repeat with a point above the enlarged icon and a point above the icons at the other end.
4. Repeat for both zoom styles and all four edges.
5. Let an app demand attention with the Bounce animation, and hover the icon at the top of its bounce.

**Expected:**
- In step 1 the dock stays magnified and gets the click
- The most magnified icon is the one the click goes to, and it is in front of its neighbors, also in a row that fills the screen
- Every magnified icon and its name are whole on the screen; on a screen too small for `MaxZoomFactor` the icons grow less
- In steps 2 and 3 the window below gets every click
- In step 5 the icon keeps a pointer it rises from. A click or the wheel on the place it left goes to a neighbour drawn there, on the panel to the icon itself, and above the panel to the window below; between two bounces a click above the icon goes to that window too. Its badges move with it. A pointer that leaves from there ends the zoom within one bounce

**Verification:** Click count of the window below, screenshots

**Automated:** `tests/qml/tst_dock_main.qml::test_highestZoomKeepsTheIconInReachAndTheNameClear` (input rects of the icons as drawn, all edges), `test_magnifiedEndsKeepThePointerPastThePanel` (step 1), `test_bouncingIconTakesInputWhereItIsDrawn` (step 5, and no region updates in a dock at rest), `test_targetIsTheFrontIconAsDrawn` (the target along the whole dock, all edges, both styles, crowded and roomy); `tests/unit/test_input_region.cpp` ("Extra rects take input as they are, the space around them does not"); `tests/unit/test_zoom_calculator.cpp` ("At the highest zoom the most magnified icon is under the cursor"); `tests/unit/test_surface_geometry.cpp` ("A magnified icon and its label fit on the screen")

---

## TC MOUSE-020: Zoom Glides After the Pointer

**Precondition:** Dock visible with at least eight items, `ZoomAnimationPreset=0` (Natural), normal Plasma animation speed.
**Steps:**
1. Enter the dock over any item
2. Sweep along the dock quickly and stop
3. Sweep again and click the moment the pointer stops, while icons are still moving, and also while the pointer moves; repeat with the right and middle button and the wheel, at many positions and speeds, on all four edges and with both zoom styles
4. Press during the catch-up and release only after the zoom has arrived
5. Press during the catch-up, pull the icon out and drop it on another item
6. Click the speaker badge of an app that plays audio during the catch-up
7. Sweep and turn back during the catch-up, to just before the magnified icon, onto it, and past it
8. Leave the dock during the catch-up; come back at another item, and also at the place the pointer left from
9. Select Quick, Relaxed, or Instant and repeat step 2
10. Select Custom and repeat steps 1-8 with a follow delay of 0, 70, 200, and 1000 ms, also with `MaxZoomFactor=8`
11. Drag a file from another application onto an item of a left or right dock

**Expected:**
- On entry the zoom starts at the pointer, also while the previous zoom is still collapsing; it does not travel in from the previous position
- During a sweep the magnification follows behind the pointer and settles on it within 70 ms, without overshooting or moving back
- With Natural and a delay of up to 200 ms, every click, wheel turn, right-click, and drag acts on the icon that comes to rest under the pointer, as with Quick
- With a longer delay they act on the icon drawn under the pointer at that moment, and in the last 200 ms of the glide on the one that comes to rest there
- When the pointer turns back during the catch-up, the zoom never jumps, moves away from the pointer, or passes it
- In step 4 the click acts on the pressed icon, even if another one has arrived under the pointer
- A preview opened during the catch-up is centred where the icon settles
- The dragged icon stays under the pointer and lands in the slot it is over
- A click mutes only where the icon it acts on has its speaker badge
- Selecting Instant, or Plasma's animation speed Instant, during the catch-up puts the zoom on the pointer at once
- After a drop the zoom returns at the drop point
- When the pointer leaves, the zoom collapses without a jump, and all icons return to rest
- Quick, Relaxed, Instant, and Custom with a delay of 0 keep the zoom on the pointer
- With Custom the zoom settles within the follow delay
- A file dropped on a vertical dock opens with the item under the pointer
- Once settled, the dock schedules no further frames

**Verification:** screen recording (icon under the pointer against the activated app), CPU wakeups at rest
**Automated:** tests/unit/test_pointer_glide.cpp (motion at 60 and 144 Hz), tests/qml/tst_dock_glide.qml (motion, turning back, leaving and re-entry, panel resize, turning the glide off, settings miniature), tests/qml/tst_dock_glide_targets.qml (actions against the icon drawn under the pointer with the longest delay on four edges, both zoom styles, 1.8x and 8x; actions against the icon that comes to rest with Natural and at the end of the longest delay; press and release around the arrival, drags, speaker badges), tests/qml/tst_dock_glide_anchors.qml (tooltip, preview anchor, end icon); vertical file drops: tests/appium/test_05_external_drop.py::test_dnd007_document_drop_targets_item_on_vertical_dock (left, right)

---

## TC MOUSE-021: Minimized windows have their own place

**Precondition:** `ShowMinimizedWindows=true`; KWin's Magic Lamp or Squash effect on for the animation.
**Steps:**
1. Minimize windows of one app and of others, also while the dock is hidden, on each edge and with a dock on each of two outputs
2. Click the app's icon while some of its windows are minimized, and while all are
3. Minimize a window by clicking its app's icon (`SingleWindowClickAction=1`) and click again without moving the pointer
4. Click a minimized window; then move the pointer off the dock
5. Right-click a minimized window: Restore, Close, whatever the Right-Click Menu page has turned off
6. Minimize more windows than fit on the screen edge, with and without `ShrinkToFit`
7. Restart Krema with minimized windows; switch `VirtualDesktopMode`

**Expected:**
- Each minimized window gets a place at the end, behind the apps and their divider and in front of the Trash, with a still picture and its app's icon; without a picture a large icon on a plate
- The effect flies straight into that place and back out of it; the target does not change on the way, also for a hidden dock, and lies on the nearest output
- The app's icon keeps its dots and window count. Clicks and the wheel go through its open windows only; with none open they restore the last used one
- Nothing under the pointer moves: the dock grows away from it, and the place of a restored or closed window stays empty until the pointer has left
- The dock shrinks to fit first. Windows without room keep to their app's icon and move up when there is room
- Places follow the dock's virtual desktop mode like the apps
- No window is captured at rest

**Automated:** `tests/integration/test_minimized_windows.cpp` (order, room, empty places, pictures); `tests/kwin/test_delegate_geometry.cpp` ("Windows are minimized to the place their own item will have": KWin's target before and after, edges, hidden dock); `tests/kwin/test_grouped_activation.cpp` ("A minimized window with its own item is left out of the group's clicks"); `tests/qml/tst_dock_main.qml::test_windowsAimAtThePlaceTheirItemWillHave`, `test_itemsStayUnderThePointerWhenAWindowIsMinimized`, `test_placeOfARestoredWindowIsEmpty`, `test_dockTellsItsRoomAndHoldsItemsUnderThePointer`; `tests/appium/test_15_minimized_windows.py::test_mouse021_minimized_windows_come_and_go`
