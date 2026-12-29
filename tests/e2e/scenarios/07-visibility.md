# Visibility Control

## Features
- vis-always-visible: Dock always shown regardless of windows
- vis-reserve-screen-space: Optional Always Visible reservation reflows maximized windows live on all four edges
- vis-explicit-preview-hold: Repeated explicit previews release visibility holds after close
- vis-auto-hide: Dock hides after timeout, shows on mouse approach
- vis-dodge-windows: Dock hides when windows overlap its area
- vis-smart-hide: Dodge windows with "Only dodge active window": dock hides when the active window overlaps its area
- vis-keyboard-lock: Keyboard navigation prevents auto-hide
- vis-screen-edge-trigger: Mouse at screen edge triggers dock show, also past an always-visible panel on the same edge (Reveal trigger: Screen edge or Dock position)
- vis-show-desktop: Show Desktop (Meta+D) hides app windows but not the dock, and reveals a dock hidden by Dodge windows
- vis-attention-reveal: An app demanding attention reveals the hidden dock without taking focus
- vis-minimize-reveal: Minimizing a window reveals the hidden dock it minimizes to

## Affected Files
- src/shell/dockvisibilitycontroller.h
- src/shell/dockvisibilitycontroller.cpp
- src/shell/attentionreveal.h
- src/shell/attentionreveal.cpp
- src/shell/minimizewatcher.h
- src/shell/minimizewatcher.cpp
- src/shell/multidockmanager.cpp
- src/models/attentiontracker.h
- src/models/attentiontracker.cpp
- src/platform/waylanddockplatform.h
- src/platform/waylanddockplatform.cpp
- src/platform/kwinpanelwatcher.h
- src/platform/kwinpanelwatcher.cpp
- src/platform/kwinshowdesktopwatcher.h
- src/platform/kwinshowdesktopwatcher.cpp
- src/utils/panelinset.h
- src/utils/inputregion.h
- src/utils/inputregion.cpp
- src/shell/previewcontroller.cpp
- src/shell/dockview.cpp
- src/app/application.cpp
- src/qml/settings/BehaviorPage.qml
- src/qml/settings/LayoutPage.qml
- src/qml/settings/IconsPage.qml
- src/qml/main.qml
- src/config/krema.kcfg
**Tier:** Tier 2 (Appium) for real visibility, KWin, and multi-output state.
Tier 3 reuses the Appium cases against installed packages.
Keyboard navigation still locks visibility, and context-menu actions remain
unchanged; VIS-008 checks only release of the explicit-preview hold.



---

## TC VIS-001: Always Visible Mode

**Precondition:** Visibility mode set to AlwaysVisible and `Reserve screen space` enabled (the default).
**Steps:**
1. Screenshot — verify dock visible
2. Maximize a window (e.g., kcalc)
3. Wait 500ms
4. Screenshot — verify dock still visible
5. Move the pointer to the center of the screen
6. Wait 2000ms
7. Screenshot — verify dock still visible

**Expected:**
- Dock remains visible at all times
- With reservation enabled, maximized windows stop before the visible panel
  bar. Disabling reservation keeps the dock shown but allows windows to use
  that screen space; see VIS-009.

**Verification:** AT-SPI dock visibility and KWin maximized frame/output
geometry in all states; screenshot when capture is available.

**Automated:** tests/appium/test_07_visibility.py::test_vis001_always_visible_dock_stays_shown_over_a_maximized_window
**Automated:** tests/appium/test_07_visibility.py::test_vis001_always_visible_reserves_the_dock_area_for_maximized_windows
**Automated:** tests/kwin/test_panel_margin.cpp (ctest `krema_panel_margin_tests`) checks that with an always-visible panel reserving the dock's edge, the dock bar rests past the panel and KWin's MaximizeArea still ends above it (SET-021)

---

## TC VIS-002: Auto-Hide Mode — Hide on Timeout

**Precondition:** Visibility mode set to AutoHide. Mouse NOT on dock.
**Steps:**
1. Move the pointer to the dock area to show it
2. Wait 300ms — dock should be visible
3. Screenshot — verify visible
4. Move the pointer to the center of the screen (away from dock)
5. Wait for hide timeout (typically 1-2 seconds)
6. Screenshot — verify dock hidden (slid off screen)

**Expected:**
- Dock hides with slide animation after timeout
- Dock area is reclaimed (windows can use full screen)

**Verification:** screenshot (dock hidden)

**Automated:** tests/appium/test_07_visibility.py::test_vis002_auto_hide_hides_after_timeout_and_frees_the_screen

---

## TC VIS-003: Auto-Hide Mode — Show on Edge Approach

**Precondition:** VIS-002 completed (dock hidden in AutoHide mode).
**Steps:**
1. Move the pointer to the dock's screen edge (the bottom 1-2 px for a bottom dock)
2. Wait for the show delay
3. Screenshot — verify dock slides back in
4. Move the pointer away from the dock

**Expected:**
- Pointer in the edge trigger strip shows the dock with slide-in animation
- Pointer just above the trigger strip leaves the dock hidden
- Dock remains visible while the pointer is in the dock area (setHovered triggers), and hides again after it leaves

**Verification:** screenshot / AT-SPI `showing` (dock visible after edge approach)

**Automated:** tests/appium/test_07_visibility.py::test_vis003_auto_hide_shows_on_screen_edge_approach (real fake-input pointer to the bottom-edge trigger strip)

**Variant (panel on the dock's edge, VIS-010):** with an always-visible panel on the same edge and "Measure gap from" set to "Panels", the dock rests past the panel; see VIS-010 for where the hidden dock is revealed.

---

## TC VIS-004: Dodge Windows Mode

**Precondition:** Visibility mode set to DodgeWindows. One app window open but not overlapping dock.
**Steps:**
1. Screenshot — verify dock visible (no overlap)
2. Move/resize window to overlap dock area
3. During the hide transition, sample the dock frame and displayed edge; wait 500ms
4. Screenshot — verify dock has moved out and is hidden
5. Move window away from dock area
6. During the reveal transition, sample the dock frame and displayed edge; wait 500ms
7. Screenshot — verify dock is visible again at its resting edge distance
8. Interrupt one hide/reveal transition by moving the window back across the dock area; verify the final state follows the current overlap, not the stale transition target

**Expected:**
- Dock hides when ANY window overlaps its area and stays hidden on every screen edge, with the normal movement animation rather than only a visibility-state change
- Dock shows when no windows overlap, animating back to its displayed resting edge distance
- The native surface remains large enough during the transition; the dock and any open preview remain drawable and input-stable
- An interrupted transition settles at the current overlap state without a stale offset

**Verification:** screenshot (hide/show based on window overlap), KWin
frame/displayed-edge samples, and input/preview behavior during movement

**Automated:** tests/appium/test_07_visibility.py::test_vis004_dodge_windows_hides_while_a_window_overlaps_the_dock, tests/appium/test_07_visibility.py::test_vis004_dodge_windows_hides_for_an_inactive_overlapping_window
and `test_vis004_dodge_windows_keeps_a_vertical_dock_hidden` (left and right edges)
and `tests/kwin/test_panel_margin.cpp` `[dodge]` (interrupted slide
and a window that only touches the dock on any side, four edges)
cover the virtual-session window-overlap hide/show checks; they do not cover
the genuine Plasma panel visibility, resize, or interrupted-transition cases
listed in SET-021 and VIS-010.

---

## TC VIS-005: Dodge Active Window Only (Smart Hide)

**Precondition:** Visibility mode set to Dodge windows with "Only dodge active window" on. Two app windows open.
**Steps:**
1. Activate window that does NOT overlap dock
2. Wait 500ms
3. Screenshot — verify dock visible
4. Activate window that DOES overlap dock area
5. Wait 500ms
6. Screenshot — verify dock hidden

**Expected:**
- Dock hides only when the ACTIVE window overlaps its area
- Inactive windows overlapping dock do not trigger hide

**Verification:** screenshot (hide only for active overlap)

**Automated:** tests/appium/test_07_visibility.py::test_vis005_smart_hide_hides_only_for_the_active_overlapping_window (SmartHide = VisibilityMode=2 + DodgeActiveOnly=true)

---

## TC VIS-006: Keyboard Navigation Locks Visibility

**Precondition:** Visibility mode set to AutoHide. Dock currently hidden.
**Steps:**
1. Press Meta+Alt+D (keyboard navigation entry)
2. Wait 500ms
3. Screenshot — verify dock is visible
4. Wait 5 seconds (longer than auto-hide timeout)
5. Screenshot — verify dock STILL visible (keyboard lock active)
6. Press Escape (exit keyboard nav)
7. Move the pointer away from dock
8. Wait for hide timeout
9. Screenshot — verify dock hides after keyboard nav ends

**Expected:**
- Dock forced visible during keyboard navigation regardless of visibility mode
- After keyboard nav ends, normal auto-hide behavior resumes
- Variant (AutoHide and DodgeWindows with a maximized window): hover a running task until its preview opens, rest the pointer on the preview, press Meta+Alt+D, open the item's context menu with the Menu key (the menu closes the preview), press Escape twice. The dock hides again with the pointer resting off the dock.

**Verification:** screenshot (visible during keyboard, hidden after escape + timeout)

**Automated:** tests/appium/test_07_visibility.py::test_vis006_keyboard_navigation_keeps_auto_hide_dock_visible, tests/appium/test_07_visibility.py::test_vis006_keyboard_menu_over_preview_lets_the_dock_hide_again (variant)

---

## TC VIS-007: Show Desktop Keeps the Dock

**Precondition:** One app window open (e.g., kcalc). Pointer away from the dock.
**Steps:**
1. AlwaysVisible: press Meta+D (or call `org.kde.KWin.showDesktop true` on `/KWin`, the same path), then leave Show Desktop (Meta+D again, or `showDesktop false`)
2. DodgeWindows, with and without "Only dodge active window": maximize the window, press Meta+D, then leave Show Desktop
3. Automated only (visibility controller without a dock surface): with a window over its place and Show Desktop active, create a DodgeWindows controller. A whole dock cannot be started this way: KWin leaves Show Desktop when the dock maps its preview surface
4. DodgeWindows with a long show delay: with the window maximized, rest the pointer on the screen edge and press Meta+D before the delay ends
5. AutoHide: press Meta+D; leave Show Desktop, reveal the dock with Toggle Dock, press Meta+D twice
6. DodgeWindows on two outputs: cover the dock on one of them, press Meta+D, then leave Show Desktop

**Expected:**
- KWin treats the dock surface as a Dock (layer-shell namespace `dock`), so Show Desktop leaves it on screen like a Plasma panel (#16)
- DodgeWindows: the covered dock slides in while the desktop is shown and hides again afterwards (#199), without waiting for the show delay
- Controller created during Show Desktop: it is shown as soon as KWin has answered
- AutoHide: Show Desktop neither reveals a hidden dock nor hides one revealed with Toggle Dock
- Two outputs: the uncovered dock stays visible throughout; only the covered one reacts
- KWin restart: the state ends with the old KWin and is read again from the new one

**Verification:** AT-SPI showing state and dock item geometry; KWin `showingDesktop`
**Automated:** tests/appium/test_07_visibility.py::test_vis007_show_desktop_reveals_a_covered_dodge_dock, test_vis007_show_desktop_does_not_wait_for_a_pending_reveal, test_vis007_show_desktop_leaves_a_toggled_auto_hide_dock_alone; ctest `krema_showdesktop_tests` (tests/kwin: AlwaysVisible, created during Show Desktop, two outputs) and `krema_panel_watcher_tests` (tests/integration/test_show_desktop_watcher.cpp: KWin restart on a private bus).

---

## TC VIS-008: Explicit previews release visibility holds

**Precondition:** Use each of AutoHide, DodgeWindows, and SmartHide. In a
two-output session also use Follow active display with its existing mouse and
focus triggers.

**Steps:**
1. Start with the dock hidden because of the selected visibility mode.
2. Open the explicit group preview three times.
3. Close it by leaving or by selecting a thumbnail.
4. Wait for the existing hide delay, then reveal and leave the dock again.

**Expected:**
- The popup and its pointer hold keep the dock usable while visible.
- Closing or leaving the popup releases the hold.
- AutoHide, DodgeWindows, SmartHide, and follow-screen interaction resume
  their existing hide/reveal behavior.
- The repeated popup does not leave a dock or hidden secondary output stuck
  visible.

**Verification:** AT-SPI showing state, KWin dock/window geometry, and
two-output screen placement. Visual popup checks require DRM/vgem capture.
**Automated (Tier 2):** `tests/appium/test_07_visibility.py::test_clk012_repeated_explicit_preview_releases_visibility_hold`
(six cases) and
`tests/appium/test_07_visibility.py::test_clk012_repeated_explicit_preview_releases_follow_active_screen_hold`
(four `outputs(2)` cases).

Run the multi-screen cases with:
`KREMA_E2E_OUTPUT_COUNT=2 tests/appium/run-e2e.sh -m outputs`.

---

## TC VIS-009: Optional reservation reflows maximized windows on every edge

**Precondition:** A source-built KWin E2E session on the virtual compositor
with one output and no other panel reserving space. Launch a fixture window,
maximize it in KWin, and verify its maximized state and frame geometry. Use
`Always visible`. Keep this same maximized window alive throughout each
toggle.

**Steps:**
1. Open Settings → Behavior. At the bottom edge, toggle `Reserve screen
   space` off and on. Record the output bounds and the existing fixture's
   settled frame bounds after each toggle, with the window identity and
   maximized state.
2. With reservation off, verify the frame reaches the output's bottom edge.
   With it on, verify the frame ends before the resting panel bar, including
   the floating gap (the configured Floating margin, default 8 px) when
   enabled. Verify the dock remains visible in both
   states; do not accept a maximize-command echo as the result.
3. Repeat on the top, left, and right edges using the real `Screen edge`
   picker on the Position page. For top/left, compare the fixture frame's leading edge with the
   output's leading edge; for bottom/right, compare its trailing edge.
4. Repeat each edge with floating mode off and on. Change icon size on the
   Size & Zoom page and the Floating margin on the Position page while
   reservation is enabled and verify the existing maximized frame updates to
   the current panel-bar thickness plus margin (SET-020). During each live
   update, observe the displayed dock edge animate while the native allocation
   envelope remains sufficient; an open preview follows the displayed depth.
   Move the pointer away before sampling; hover zoom/tooltip surface space is
   not reserved.
5. Disable reservation, restart Krema, and observe the same maximized
   fixture using the full output. Enable reservation, restart again, and
   verify the saved setting restores reserved geometry. Check the Behavior
   switch state after each restart.
6. Save each reservation value in turn and switch through `Auto hide` and
   `Dodge windows`. Close Settings and move the pointer away. Verify the
   maximized frame can use the full output in both modes; reveal the dock
   and verify visibility/overlap behavior remains unchanged.
7. Return to `Always visible`. Verify the saved reservation value applies
   immediately and the switch reappears with the same state.

**Expected:**
- Turning reservation off/on expands/shrinks an already-maximized window
  in the live session; no window restore/remaximize or Krema restart is
  needed for the toggle itself.
- All four edges reserve only the current resting panel bar and floating
  gap (the current Floating margin), not the full zoom/tooltip surface.
- Panel-depth, Floating, and floating-margin changes animate the displayed
  dock depth without shrinking the native allocation envelope mid-transition;
  the dock and any open preview follow the displayed depth.
- Shadow overflow enlarges only the containing surface; any outward shadow
  beyond the output boundary is clipped by that output, not turned into an
  extra visible gap or reservation.
- The chosen reservation setting survives restart independently of edge,
  floating mode, floating margin, icon size, and visibility mode.
- Auto Hide and Dodge Windows reserve no space with either saved value.

**Verification:** KWin maximized state, window identity, output/frame bounds,
AT-SPI settings/dock state, and `kremarc`. Save geometry samples and assert
their actual differences; source calls, sent commands, and configuration
values alone are insufficient. Screenshots may supplement these checks.
Missing DRM/ScreenShot2 capture must not skip the geometry/input/persistence
path; report only the pixel checks as unavailable.
**Automated (Tier 2):**
`tests/appium/test_08_reservation.py::test_vis009_reservation_off_maximized_window_uses_full_output`,
`test_vis009_already_maximized_window_reflows_on_live_reservation_toggle`,
and `test_vis009_live_icon_size_and_floating_update_maximized_consumer`
each run on top, bottom, left, and right edges.
`test_vis009_reservation_off_and_on_persist_and_reflow_existing_window_after_restart`
covers restart in both states on the bottom edge.
`test_vis009_visibility_policy_ignores_and_retains_reservation_preference`
covers Auto Hide/Dodge Windows on all four edges with both saved reservation
values, including full-output geometry while Settings is open, hidden-dock
geometry after it closes, and restored Always Visible geometry while Settings
is open. That the dock then stays shown without Settings is part of
`test_set015_reservation_switch_is_native_conditional_and_autosaves`.
`test_vis009_fresh_config_default_reserves_screen_space_for_maximized_consumer`
covers the initially absent reservation key, checked native control,
positive reserved workarea, both hidden-mode rows, and restored Always
Visible behavior on the bottom edge.
`reservation-geometry.jsonl` records actual fixture/window identities,
frame/workarea/output bounds, and resting icon/surface bounds for reserved
states. No test requires screenshots. SET-015 maps the native control;
four-edge restart combinations beyond the bottom-edge node remain manual
acceptance checks.
`test_vis009_live_floating_margin_update_maximized_consumer` checks on all
four edges that a Floating margin change moves the maximized fixture by
exactly the margin delta, that Floating off removes the whole margin, and
that the margin survives restart; its shadow checks keep the visible gap
fixed while the containing surface grows. SET-020 maps its control checks.
`tests/kwin/test_panel_margin.cpp` (ctest `krema_panel_margin_tests`, test
case "Floating margin animates the native dock bar on every edge"
`[panel-margin][motion]`) additionally samples the native dock bar's
intermediate 8 px → 48 px motion, reversal to 8 px, surface containment
while the native allocation envelope grows, envelope release after reversal,
and final convergence on all four edges. It does not represent a genuine
Plasma panel.

These checks establish the frame/workarea/input/AT-SPI contract without
requiring screenshots or live PipeWire thumbnails. The source-built KWin E2E
runs on a virtual compositor; the user's original physical desktop root
cause remains unverified. The automated cases do not assert animation pixels,
preview movement, or genuine-Plasma panel visibility transitions; those remain
manual acceptance checks in SET-021 and VIS-010.

---

## TC VIS-010: Reveal trigger beside an always-visible panel

**Precondition:** One output with an always-visible panel (it reserves
space) on the dock's edge. Visibility mode `Auto hide` (repeat with `Dodge
windows` and a window over the dock's resting place), "Measure gap from" set
to "Panels", "Reveal trigger" set to "Screen edge" (the default). The dock is
hidden past the panel.
**Steps:**
1. Move the pointer onto the panel, away from the outer screen edge, and click it.
2. Push the pointer against the outer screen edge over the panel and click.
3. Move the pointer up across the panel onto the dock, then away.
4. Set "Reveal trigger" to "Dock position". Repeat step 2, then move the
   pointer to the panel's inner edge (the side facing the screen centre).
5. Repeat step 3 with "Hide delay (ms)" at 0.
6. On each edge, repeat with "Floating" off and panel heights 48 px → 72 px
   → 48 px. While the panel is visible, interrupt a hide/reveal or resize
   transition and verify the dock settles against the current panel frame.
   Keep a preview open during one transition and verify it follows the
   displayed dock depth.

**Expected:**
- Step 1: the dock stays hidden and the panel gets the click.
- Step 2: the dock is revealed after the show delay, and the click still
  reaches the panel: Krema's surface takes no input over the panel band.
- Step 3: the dock stays shown while the pointer crosses the panel and rests
  on it, then hides after the hide delay once the pointer leaves.
- Step 4: with "Dock position" the outer screen edge leaves the dock hidden;
  the strip at the panel's inner edge reveals it.
- Step 5: on the path from the screen edge across the panel to the dock the dock
  stays shown however slowly the pointer moves; leaving the path starts the hide
  delay (at least 250 ms, so a 0 ms hide delay does not hide the dock mid-way).
- This also holds along the perpendicular screen edge (reveal in a corner) and
  when a panel resizes under the crossing pointer: once the pointer is off the
  current path, the dock hides. It also hides when the dock gets shorter and the
  path with it, unless the pointer reaches the dock.
- A panel resizing while the show or hide delay runs does not cut it short. In
  Dodge windows the dock still shows at once when the last overlapping window
  goes away during either delay.
- Visible panel-depth changes animate the displayed dock edge distance while
  the native allocation envelope remains sufficient; an open preview follows
  the displayed depth.
- A hidden dodge or auto-hide panel frame is ignored; when the panel is
  visible again, its edge-touching frame is followed, including with no
  exclusive zone.
- Without KWin scripting, panel-relative placement is unavailable; both reveal
  choices use the dock surface's screen-edge strip.

**Verification:** dock visibility (`DockVisibilityController::isDockVisible`,
AT-SPI `showing`), the dock surface's input mask, clicks received by the
panel, KWin pointer position.

**Automated (Tier 2):** `tests/kwin/test_panel_margin.cpp` (ctest
`krema_panel_margin_tests`, test case "Auto-hide dock beside a panel reveals
from the screen edge without stealing panel clicks, or from the dock
position") covers steps 1–4 in Auto hide on the bottom edge with a stand-in
panel process that logs its clicks and real pointer input through KWin's
fake-input protocol. The same suite's "Panels mode uses only same-edge panels
across all dock edges" case covers the 4×4 native panel matrix; unrelated
panel edges must not change the dock's normal edge gap. `tests/unit/test_input_region.cpp`
checks the input regions with and without the external edge trigger.
The same suite's test case "Floating margin animates the native dock bar on
every edge" `[panel-margin][motion]` samples the native dock bar's
intermediate 8 px → 48 px motion, reversal to 8 px, surface containment
while the native allocation envelope grows, envelope release after reversal,
and final convergence on all four edges. It exercises the native dock bar,
not a genuine Plasma panel, and does not cover preview movement.
"KWin reports the pointer only when it enters or leaves an edge strip" counts
the reports of the real script on two outputs and all four edges. "A new output
geometry re-evaluates the resting pointer for the reveal" hands the watcher
reports of a resized output; it does not resize one in KWin.
`tests/integration/test_panel_watcher.cpp` (ctest `krema_panel_watcher_tests`)
plays KWin on a private bus: reports from other processes and malformed ones
change nothing, a restarted KWin is followed, and only KWin gets the rectangle
across the panels. `[panel-margin][crossing]` leaves that path on all four edges.
`[panel-margin][delays]` moves the dock and closes the last overlapping window
during the delays.
These automated stand-in cases do not cover genuine Plasma panel hide/reveal,
48 px → 72 px → 48 px resizing, interrupted transitions, or preview
movement. Dodge windows, step 5, and the fallback without KWin scripting
remain manual checks; SET-023 maps the settings control.
**Manual:** In a genuine Plasma 6 session, perform step 6 on all four edges
and record panel clicks, dock input, maximized workarea/frame geometry,
visible dock movement, and preview position. This evidence is separate from
the native stand-in coverage.

---

## TC VIS-011: Panel-relative edge switches retain one compositor reservation

**Precondition:** A source-built KWin E2E session on the virtual compositor
with a maximized consumer window and the dock in `Always visible` mode with
screen-space reservation enabled.

**Steps:**
1. Record the consumer's initial KWin `MaximizeArea` and frame geometry.
2. Switch the dock from Bottom to Top while the probe is mapped.
3. During the anchor/configure transition, exercise the transient probe
   expose-loss state and sample the consumer's KWin geometry on every
   event-loop turn.
4. Wait for the Top edge to settle and record the final consumer geometry.

**Expected:**
- The probe and dock never commit two positive exclusive zones.
- The maximized consumer's top inset never exceeds the single reservation
  bound (`<= 72 px` in the 1024×768 regression session); it never reaches the
  doubled `144 px` displacement.
- The final consumer geometry settles at one reservation.

**Verification:** The primary oracle is the native KWin CTest
`tests/kwin/test_panel_margin.cpp` `[issue-135]` coverage, which samples the
committed maximized-consumer top inset and asserts `<= 72 px`, never `144 px`.
The Appium SET-006 oracle is separate: it drives the real Settings Top-edge
picker and samples the Settings frame, asserting `y < 140`.
**Automated:** `tests/kwin/test_panel_margin.cpp` `[issue-135]`; the real
Settings control is covered by
`tests/appium/test_06_settings.py::test_set006_screen_edge_top_moves_dock_to_top`.

---

## TC VIS-012: An app demanding attention reveals the hidden dock

**Precondition:** "Show the dock when an app calls" on, "Reveal duration" at 3 s
(`AttentionRevealDuration=3`). A background app window and an active maximized
window that hides the dock. Run in `Auto hide` and `Dodge windows`, on each
screen edge.

**Steps:**
1. Let the background window demand attention (KWin `demandsAttention`).
2. Wait for the reveal duration to pass without clearing the attention.
3. Send a notification for a pinned or running app in the background.
4. Move "Reveal duration" to the infinity stop ("Once I answer",
   `AttentionRevealDuration=0`), demand attention again, wait, then activate
   the window.
5. Turn on Do Not Disturb and repeat step 1; turn it off again.
6. While the dock is revealed, move the pointer onto it and away again, and
   press the "Toggle Dock" shortcut.
7. Toggle the attention of one window on and off every second.
8. With two outputs and docks on all screens, repeat step 1.
9. Turn the setting off and repeat step 1.

**Expected:**
- The dock slides in over the maximized window and the app's icon plays the
  configured attention animation. The active window and keyboard focus never
  change.
- With a set time the dock hides after it, once, even if the attention stays
  pending; several apps extend one reveal. With "Once I answer" it stays
  until the last attention is cleared.
- Do Not Disturb keeps the dock hidden; attention still pending when it ends
  reveals the dock.
- The dock stays while the pointer is on it. "Toggle Dock" hides it and
  acknowledges the current attention.
- Repeated attention keeps the dock shown instead of sliding it in and out.
- Every dock that shows the task is revealed.
- Unread messages from before Krema or the app started do not reveal the dock.
- With the setting off (the default) the dock stays hidden.

**Verification:** AT-SPI dock state, KWin active window, screenshots.
**Automated:** `tests/appium/test_07_visibility.py::test_vis012_attention_reveals_the_hidden_dock_for_the_set_time`,
`test_vis012_attention_holds_the_dock_until_cleared`, and
`test_vis012_attention_leaves_the_dock_hidden_by_default` cover steps 1, 2, 4,
and 9 on the bottom edge. `tests/unit/test_attention_reveal.cpp` covers the
timing, notification, Do Not Disturb, dismissal, and repeat rules.
`tests/integration/test_attention_tracker.cpp` (ctest `krema_launcher_entry_tests`)
covers unread Slack and Ferdium messages from before Krema, the tray, or the app
started, and tray items that answer late or not at all, and
`tests/qml/tst_dockitem_indicators.qml` the animation held back by Do Not Disturb. The other
edges, step 6, and step 8 are manual checks.

---

## TC VIS-013: Minimizing a window shows the hidden dock for a moment

**Precondition:** "Show the dock when a window is minimized" on
(`RevealOnMinimize=true`), KWin's Magic Lamp effect on. Two windows, one of
them covering the dock. Run in `Auto hide` and `Dodge windows`.

**Steps:**
1. Minimize the window that does not cover the dock.
2. Wait two seconds.
3. Restore the window from the dock.
4. Minimize it again and press the "Toggle Dock" shortcut at once.
5. Minimize it again and move the pointer onto the dock.
6. With a dock on each of two monitors, minimize a window on each of them.
7. Choose "Current desktop only" under Displays & Desktops, switch to another
   desktop, and minimize the window from there with a script.
8. Restart Krema while the window is minimized.
9. Minimize the window while an app calls (VIS-012), with both settings on.
10. With a dock on each of two monitors in `Auto hide`, bring about each row of
    the table below and press "Toggle Dock", then press it again.
11. In "Follow active display" with "Active window focus", minimize the active
    window while the next window is on the other monitor. Also move the focus
    there and back within 0.3 s, with and without minimizing.
12. Turn the setting off and repeat step 1.

**Expected:**
- Step 1: the dock slides in over the covering window at once, and the
  minimized window flies to its icon.
- Step 2: the dock hides again.
- Step 3: restoring a window does not show the dock by itself.
- Step 4: the dock hides and stays hidden.
- Step 5: the dock stays while the pointer is on it.
- Step 6: only the dock the window flies to comes out.
- Step 7: the dock stays hidden, since it has no icon for the window.
- Step 8: the dock stays hidden.
- Step 9: the dock stays until both the animation and the attention are over.
  "Toggle Dock" ends both.
- Step 10: the first press hides every dock that is held out for an app or a
  window, also under the pointer, and shows no other one. It acknowledges the
  attention. Without such a dock, as at the second press, it shows or hides the
  primary dock (in "Follow active display" the one on the active monitor).

  | Held out | First press |
  |---|---|
  | One dock, for a minimized window | hides that dock |
  | The same, with the pointer on it | hides that dock |
  | Both docks, for an app | hides both |
  | The same, with the pointer on one of them | hides both |
  | Both for an app, one also for a minimized window | hides both |
  | One for an app or a minimized window; the other never hides | hides that one |

  With a single dock this is what the shortcut always did.
- Step 11: the dock stays on its monitor until the window has arrived, then
  moves to the monitor with the focus. When the focus is back in time, it stays.
- Step 12: the dock stays hidden (the default).

**Verification:** KWin window state, dock state, video.
**Automated:** `tests/kwin/test_minimize_reveal.cpp` (ctest
`krema_minimize_reveal_tests`) covers steps 1 to 4 and 6 to 12 without the
effect; it compares step 6 with the icon KWin animates into.
`tests/appium/test_07_visibility.py::test_vis013_minimizing_a_window_shows_the_hidden_dock_for_a_moment`
covers steps 1 and 2 in both modes. Step 5 and the animation are manual checks.

---
