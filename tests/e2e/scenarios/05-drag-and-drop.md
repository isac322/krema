# Drag and Drop

## Features
- dnd-reorder: Drag dock items to reorder position
- dnd-click-policy-isolation: Drag release preserves window state for all six click-policy pairs
- dnd-pin-membership: Reordering preserves pinned membership; enabled separation clamps drops to the source zone
- dnd-visual-feedback: The icon follows the pointer and the others make room for it
- dnd-remove: Drag an app off the dock and pause to remove it
- dnd-hold-menu: Press and hold an icon to open its menu
- dnd-file-drop: Drop file onto app icon to open with that app
- dnd-task-zones: Separation constrains drags to the source zone and preserves free reorder when disabled
- dnd-resize: Dragging a divider resizes the dock
- dnd-trash: Files dropped on the Trash item are trashed; the item itself can be dragged anywhere

## Affected Files
- src/qml/main.qml
- src/config/krema.kcfg
- src/qml/DockItem.qml
- src/qml/DockCell.qml
- src/qml/DockIcon.qml
- src/qml/DragGhost.qml
- src/qml/DockDivider.qml
- src/shell/draglayer.h
- src/shell/draglayer.cpp
- src/shell/dockview.h
- src/shell/dockview.cpp
- src/models/dockactions.h
- src/models/dockactions.cpp
- src/models/dockmodel.h
- src/models/dockitemsmodel.h
- src/models/dockitemsource.h
- src/models/recentapps.h
- src/models/recentapps.cpp
- src/models/dockitemsmodel.cpp
- src/models/trashmanager.h
- src/models/trashmanager.cpp
- src/models/dockmodel.cpp
- src/shell/dockvisibilitycontroller.h
- src/shell/dockvisibilitycontroller.cpp

**Tier:** Tier 2 (Appium) for real drag input and KWin state. Tier 1 QML
tests cover the shared `main.qml` drag and hit-testing seam. Tier 3 reuses
the Appium cases against installed packages.
The internal-drag cases check drag release state; DND-007 also exercises
external MIME delivery and the task context menu's pin action.


---

## TC DND-001: Drag Reorder Dock Items

**Precondition:** Dock visible with 3+ items.
**Important:** The drag starts once the pointer moves the system drag distance
(10px) with the button down; no hold is needed. Without that motion, holding for
800ms opens the menu instead (DND-011).
**Steps:**
1. Show dock and note item order in the AT-SPI tree
2. Move the pointer to the first item center
3. Wait 300ms
4. Press the left button on the first item
5. Move the pointer right at once, to the third item position (>10px)
6. Check that the two items in between slid one slot to the left
7. Screenshot — verify that the icon is at the pointer, over an empty slot
8. Release the button
9. Wait 300ms
10. Check the AT-SPI tree — item order changed

**Expected:**
- During drag: the icon follows the pointer at the point where it was grabbed; the other icons slide aside and leave a gap at the drop position
- On release: the icon flies into the gap
- After drop: item moved to new position, order persists
- AT-SPI button order reflects new arrangement
- The window that was active before the drag is active again (the dock holds keyboard interactivity only while dragging)

**Verification:** AT-SPI (button order changed), screenshot (drag ghost visible during drag)

**Automated:** tests/appium/test_05_drag.py::test_dnd_001_drag_reorders_dock_items

---

## TC DND-002: Reorder Persists After Restart

**Precondition:** DND-001 completed (items reordered).
**Steps:**
1. Note current item order (screenshot)
2. Restart krema
3. Wait 2000ms for startup
4. Screenshot — verify order preserved

**Expected:**
- Pin order saved to KConfig
- After restart, dock items appear in the reordered position

**Verification:** screenshot (same order after restart)

**Automated:** tests/appium/test_05_drag.py::test_dnd_002_reorder_persists_after_restart

---

## TC DND-003: Drag Visual Feedback

**Precondition:** Dock with multiple items, visible.
**Steps:**
1. Press the left button on a dock item
2. Wait 400ms (less than the 800ms for the menu)
3. Move the pointer slowly to the right (>10px, step by step)
4. Screenshot — capture mid-drag state
5. Release the button at the new position

**Expected:**
- Pressed item: darkens smoothly
- Dragged item: its slot is empty; the icon follows the pointer, opaque and in rest size
- Other items: slide to leave the gap at the drop position; base scale (zoom eases out for the drag)

**Verification:** AT-SPI (positions of the other items), screenshot (icon at the pointer, empty gap)

**Automated:** tests/appium/test_05_drag.py::test_dnd_003_drag_shows_ghost_and_gap
**Automated (ICON-009 raw drag ghost):** `tests/appium/test_05_drag.py::test_icon009_drag_ghost_uses_raw_client_artwork` (requires a DRM-capable KWin capture session)

---

## TC DND-004: Cancel Drag Returns to Original Position

**Precondition:** Dock with multiple items.
**Steps:**
1. Screenshot — capture initial order
2. Start dragging an item
3. Press Escape, or release outside the dock area
4. Wait 300ms
5. Screenshot — verify original order restored
6. Drag an unpinned running app out of the dock and release it, 30 times

**Expected:**
- The icon flies back to its original position and the gap closes there
- No reorder occurs
- The window that was active before the drag is active again
- After step 6 the dock still responds

**Verification:** screenshot (order unchanged)

**Automated:** tests/appium/test_05_drag.py::test_dnd_004_repeated_drags_out_of_the_dock_keep_it_responsive (step 6)

**Automated:** tests/appium/test_05_drag.py::test_dnd_004_drag_released_outside_dock_keeps_order (drag outside the dock; an unpinned task never offers removal)

**Automated:** tests/appium/test_05_drag.py::test_dnd_004_escape_cancels_drag (Escape while dragging; the dock grabs layer-shell keyboard interactivity for the drag)

---

## TC DND-005: Drag release preserves window state across click policies

**Precondition:** Run the six policy pairs:
`single0-group0`, `single0-group1`, `single0-group2`, `single1-group0`,
`single1-group1`, and `single1-group2`. Use grouped `Alpha`/`Beta`, single
`Solo`, and unrelated `Focus` fixture windows.

**Steps:**
1. Start a real drag from a grouped or single dock item.
2. Release inside the dock, outside the dock, and after leaving and
   re-entering the dock.
3. Compare every fixture window's active/minimized state with the pre-drag
   map, and inspect the popup state.

**Expected:**
- The base matrix has 72 scenarios (six policy pairs × 12 source/release
  cases); the separate held-left/right release-order controls are not included
  in that base count.
- Drag hit testing follows the current zoomed item bounds.
- Release does not invoke a configured minimize, activation, or explicit
  preview action.
- No preview popup opens after a drag release.

**Verification:** KWin active/minimized state for every fixture window,
AT-SPI item geometry, and popup visibility. Visual drag capture requires the
existing DRM/vgem path.
**Automated (Tier 2):** `tests/appium/test_05_drag.py::test_dnd005_release_inside_outside_and_exit_reenter_preserves_window_state`
(six policy pairs × 12 source/release cases = 72 base scenarios) and
`test_dnd005_chord_release_order_preserves_window_state` (24 held-left/right
release-order controls).

---

## TC DND-006: Task-Zone Drag Boundaries

**Precondition:** Populate both zones with at least two pinned tasks and two unpinned running tasks. Run the check once with `Separate pinned and running apps` enabled and once with it disabled.

**Steps:**
1. With separation enabled, drag a pinned task to another position within the pinned zone and release.
2. Drag that pinned task toward the unpinned zone and release beyond the divider.
3. Drag an unpinned running task within its own zone, then drag it toward the pinned zone and release beyond the divider.
4. After each release, inspect the gap, ordered dock buttons, and each app's pin membership.
5. Disable separation and repeat one pinned-to-unpinned and one unpinned-to-pinned drag.

**Expected:**
- With separation enabled, within-zone drags reorder only tasks in the source zone.
- A cross-boundary release clamps to the nearest valid position in the source zone; the gap and any accessible drag announcement identify that clamped position.
- Cross-boundary dragging with separation enabled does not auto-pin or unpin the task, and no duplicate item appears.
- With separation disabled, the existing free reorder behavior permits the cross-zone moves without an artificial boundary.

**Verification:** AT-SPI item order and drag feedback, persisted pin membership, and the post-release task order for both option states.
**Automated (native Tier 2 coverage):** `tests/appium/test_09_task_zones.py::test_tzone005_on_reorders_inside_both_zones_and_clamps_cross_boundary`, `tests/appium/test_09_task_zones.py::test_tzone006_off_allows_real_cross_zone_reorder_without_auto_pin` (both pinned-to-running and running-to-pinned directions; exact nearest-valid source-zone positions and membership asserted; gap/drag ghost/paint remain unverified)

---

## TC DND-007: External launcher drops reject unknown files and preserve valid launchers

**Preconditions:** Run source-built Krema in the Appium suite's real KWin
Wayland session. Install two deterministic desktop entries in the private XDG
applications directory and refresh KService before starting Krema. Prepare a
symlink to one installed entry, a valid but unknown local `.desktop` file, a
regular copy with a repeated `.desktop.desktop` suffix, and a regular document.
The external drag source is `tests/appium/tools/krema-test-window --drag-source`.

**Steps:**
1. Record Krema's process state, ordered dock items, and persisted launcher URLs.
2. Use real pointer press/hold/move/release input to start
   `krema-test-window --drag-source`, which emits a real Qt `QDrag` with a
   `text/uri-list` payload. Drop the unknown local file and repeated-suffix
   copy onto the dock.
3. Drop the installed entry and symlink onto the dock, then drop the installed
   entry again to check duplicate suppression.
4. Drop the regular document onto the accepted application's icon and inspect
   the receipt from its installed `Exec` command.
5. Open a fixture window with the unknown local `.desktop` path as its app ID.
   Verify that KWin received that local identity, then choose **Pin to Dock**
   through the real context menu.
6. Compare process liveness, AT-SPI item names and pin descriptions, and
   persisted launcher URLs after each operation.
7. Close the unknown-local task and restart Krema. Verify that rejected pins
   remain absent and accepted launcher identities and order persist.

**Expected:**
- Krema and the unknown-local fixture task remain alive through rejected pin attempts.
- Unknown local files, including the repeated-suffix copy, are not pinned.
- Installed entries and symlinks pin under their canonical installed
  `applications:<menuId>` identities, with one dock item per application.
- The installed target's `Exec` receives the document's exact path and content hash.
- Rejected attempts leave persisted launcher state and AT-SPI pin state unchanged.
- Local URI text remains usable if Qt's Wayland portal returns a transfer token
  as a non-local URL; rejected desktop drops do not launch an error dialog.
- Repeated accepted drops add no duplicate launcher.
- Accepted launcher identities and order survive restart; the rejected task
  leaves no launcher after it closes or Krema restarts.

**Verification:** Process liveness, real external `QDrag` start/finish and
`text/uri-list` records, KWin fixture identity, AT-SPI item names and pin
descriptions, exact persisted launcher URLs, installed `Exec` document receipt
(path and SHA-256), and restart state.

**Automated (Tier 2):**
- `tests/appium/test_05_external_drop.py::test_dnd007_unknown_local_task_pin_is_rejected`
- `tests/appium/test_05_external_drop.py::test_dnd007_external_launcher_and_document_drops`

**Native action-layer coverage:** `tests/kwin/test_grouped_activation.cpp`
(`krema_grouped_activation_tests`), cases
`Rejecting unresolved desktop drops preserves launcher state` and
`Accepted desktop drops resolve to the installed launcher`.
These native cases cover validation and launcher state; the Appium functions
above cover real MIME delivery and context-menu input.

The native C++ `krema-test-window --drag-source` fixture creates the external
Qt `QDrag` from real pointer input; the tests do not synthesize MIME events in
Qt Quick. The stdlib Python helper `tests/appium/tools/desktop_drop_source.py`
is used only as the installed desktop entry's document receipt process.
The real KWin external-boundary path was exercised for PRs #137/#155. The
original SIGSEGV was not reproduced, and paint, cursor appearance, screenshot,
and video capture were not verified.

---

## TC DND-008: Drag on a Busy Machine

**Steps:**
1. Pin four apps and press the last icon.
2. While Krema is too busy to respond, move the pointer over its neighbors.
3. Once Krema responds again, move to the first icon and release.

**Expected:** The pressed icon moves to the front; its neighbors keep their order.

**Automated (Tier 2):** `tests/appium/test_05_drag.py::test_dnd008_drag_on_a_busy_machine_moves_the_pressed_item`

---

## TC DND-009: Drop Files on Trash and Move the Trash Item

**Precondition:** `ShowTrash=true`; two pinned launchers; a disposable file outside the Trash.

**Steps:**
1. Drag the file onto the Trash item and hold it there.
2. Release it.
3. Drag the Trash item between the two launchers and release.
4. Restart Krema.

**Expected:**
- While the file is over Trash the item is highlighted and labeled "Move to Trash".
- The file moves to the Trash and the item changes from "Empty" to "Contains items".
  A `.desktop` file is trashed too, not pinned.
- With Ctrl or Shift held, or for a symbolic link, nothing is trashed.
- Dragged text is refused and does not bring up a hidden dock.
- The Trash item starts at the end of the dock and stays where it was dragged, also
  after the restart (`TrashSlot`). The launcher order does not change.

**Verification:** Home trash directory, AT-SPI item order and description, kremarc

**Automated:**
- tests/appium/test_13_trash.py::test_trash_receives_a_file_and_is_emptied
- tests/appium/test_13_trash.py::test_trash_refuses_drags_that_do_not_give_the_file_away
- tests/appium/test_13_trash.py::test_trash_judges_the_drop_when_it_happens
- tests/appium/test_13_trash.py::test_trash_takes_a_file_after_a_key_was_pressed_and_released
- tests/appium/test_13_trash.py::test_no_key_over_a_resting_pointer_ends_a_drag_as_move
- tests/appium/test_13_trash.py::test_dock_without_trash_refuses_move_only_drags
- tests/appium/test_13_trash.py::test_flatpak_does_not_offer_the_trash
- tests/appium/test_13_trash.py::test_dock_refuses_dragged_text
- tests/appium/test_13_trash.py::test_dragged_text_does_not_bring_up_the_dock
- tests/appium/test_13_trash.py::test_trash_needs_the_portal_to_know_the_files
- tests/appium/test_13_trash.py::test_trash_leaves_dragged_links_and_their_targets_alone
- tests/appium/test_13_trash.py::test_trash_takes_a_file_from_a_resting_pointer
- tests/appium/test_13_trash.py::test_app_and_trash_take_a_file_after_one_jump
- tests/appium/test_13_trash.py::test_trash_slipping_away_before_the_release_takes_nothing
- tests/appium/test_13_trash.py::test_drops_beside_trash_never_report_move
- tests/appium/test_13_trash.py::test_file_drag_brings_the_dock_to_the_other_output (two outputs)
- tests/appium/test_13_trash.py::test_trash_is_moved_by_drag_and_stays
- tests/appium/test_13_trash.py::test_trash_pressed_on_a_busy_machine_is_what_moves
- tests/kwin/test_launch_in_place.cpp ("Trash keeps its place among launchers, windows and restarts", "A running app keeps its side of Trash while another desktop is shown", "A starting app stays where it was dropped when its window arrives", "Rows stay put during a drag and are repaired after it", "A failed start leaves no place for a later one"); tests/qml/tst_dock_main.qml (`test_dragFollowsItsItem`, `test_dragEndsWithItsItem`, `test_dropCountsAfterWaitingRepair`)

---

## TC DND-RECENT: Closed Apps Stay in the Dock

**Precondition:** `ShowRecentApps=true`, `RecentAppsCount=3`; one pinned app; three other apps running.

**Steps:**
1. Close the first and the second of the other apps.
2. Click the second closed app, then the first.
3. Close an app and drag its icon over a running app, then among the pinned apps.
4. Close another app and drag its icon off the dock until "Remove" shows, then release.
5. Close four apps one after the other.
6. Restart Krema.
7. Right-click a closed app and choose **Never Keep This App**. Open and close that app.

**Expected:**
- Step 1: each icon stays where it is and loses its window mark
- Step 2: the app starts and its icon stays in the same place
- Step 3: over a running app it only changes places; among the pinned apps it is pinned there
- Step 4: the icon disappears
- Step 5: the last three stay, the oldest is gone
- Step 6: the same three icons stand behind the running apps
- Step 7: its icon is gone and does not come back
- Dialogs of the system and Krema's own windows never leave an icon, nor does an app whose window is on another desktop

**Automated:** `tests/appium/test_14_recent_apps.py::test_closed_app_stays_reopens_in_place_and_leaves`, `tests/kwin/test_launch_in_place.cpp` (`[recent]`), `tests/integration/test_recent_apps.cpp`, `tests/unit/test_dock_item_sources.cpp` ("Placed items stand among the tasks"), `tests/qml/tst_dock_main.qml` (`test_closedAppIsDraggedAmongTasks`)

---

## TC DND-010: Drag an App off the Dock

**Precondition:** One pinned app that is not running, one that is, and one running app that is not pinned.
**Steps:**
1. Drag the pinned app's icon more than an icon size away from the dock and release at once
2. Drag it off again, wait until "Remove" shows above it, and move back over the dock
3. Drag it off again, wait for "Remove", and release
4. Repeat step 3 with the running pinned app
5. Drag the unpinned running app off the dock and wait

**Expected:**
- Off the dock, the icon stays visible at the pointer anywhere on the screen, and the gap closes while the dock shrinks
- Step 1: the icon flies back to its slot; pins are unchanged
- Step 2: "Remove" goes away and a gap opens at the pointer
- Step 3: the icon disappears and the app is no longer pinned
- Step 4: the icon flies back; the app is unpinned and leaves the dock when it closes
- Step 5: "Remove" never shows

**Verification:** screenshot, `PinnedLaunchers` in kremarc
**Automated (Tier 1):** `tests/qml/tst_dock_main.qml::test_dragOutRemovesOnlyAfterPause`

---

## TC DND-011: Press and Hold Opens the Menu

**Steps:**
1. Press the left button on an icon and hold it still for 800ms
2. Release the button and press Escape
3. Drag the same icon to another slot

**Expected:**
- The icon's context menu opens while the button is held and stays open after the release
- The app is not activated
- The drag in step 3 works on the first press

**Verification:** screenshot, AT-SPI (order after step 3)
**Automated (Tier 1):** `tests/qml/tst_dock_main.qml::test_heldPressOpensMenu` (steps 1-2; the menu's pointer grab needs a real session)

---

## TC DND-012: Resize the Dock from a Divider

**Precondition:** A divider in the dock: pinned and unpinned apps with
`SeparateLaunchers`, or the Trash at the end with `SeparateRest`.
**Steps:**
1. Move the pointer onto a divider: the resize cursor appears and no app is
   hovered
2. Click it, and press and release it with a movement of a few pixels
3. Press and move away from the screen edge, then back towards it
4. Release, and restart Krema
5. Repeat and press Escape before the release
6. Repeat with Settings open and press Ctrl+Z there

**Expected:**
- Step 2 changes nothing and opens nothing
- The icons follow the pointer at once, without zoom, between 24 and 96 px or
  the size at which the dock still fits on the screen
- The release saves `IconSize` once; it survives the restart
- Escape brings the old size back and saves nothing; so does another window
  taking the keyboard focus, as Escape would no longer arrive
- The whole drag is one undo step

**Automated:** `tests/appium/test_09_task_zones.py::test_tzone008_end_divider_stands_alone_and_resizes_the_dock`
(four edges, restart), `tests/qml/tst_dock_main.qml` (`test_dragSeparatorToResize`,
`test_clickOnASeparatorChangesNothing`, `test_escapeEndsTheResizeWithoutAChange`,
`test_focusLossEndsTheResizeWithoutAChange`),
`tests/kwin/test_preview_setting.cpp` (the surface keeps its depth)
