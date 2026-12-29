# Preview Popup

## Features
- preview-hover-open: Preview popup opens on mouse hover over grouped app
- preview-explicit-click: Group1 opens a popup on click independently of hover
- preview-click-target: The selected thumbnail activates/restores only its window
- preview-pending-hide: Re-entry retargets the pending popup hide
- preview-thumbnail-click: Click thumbnail to activate that window
- preview-close-button: Close button on thumbnail closes the window
- preview-multi-window: Multiple thumbnails shown for grouped windows
- preview-single-window: Single thumbnail for single-window app
- preview-mouse-leave-close: Preview closes when mouse leaves
- preview-live-thumbnail: PipeWire-based live window thumbnails
- preview-fast-pointer-entry: Pointer entering a popup reported visible by AT-SPI keeps it open past the hide delay
- preview-slow-pointer-transfer: The animation reserve keeps continuous dock-to-preview and return movement alive at the default hide delay
- preview-task-index: Preview thumbnails keep their initial displayed order and exact native targets after pinned/running partitioning

## Affected Files
- src/app/application.cpp
- src/qml/main.qml
- src/config/krema.kcfg
- src/models/dockactions.h
- src/models/dockactions.cpp
- src/qml/PreviewPopup.qml
- src/qml/PreviewThumbnail.qml
- src/qml/MediaControls.qml
- src/qml/SpeakerBadge.qml
- src/models/appmedia.cpp
- src/models/mediasession.cpp
- src/models/mprisplayers.cpp
- src/models/backgroundapps.cpp
- src/models/dockitemsmodel.cpp
- src/utils/mediaowner.cpp
- src/utils/processinfo.cpp
- src/shell/previewcontroller.h
- src/shell/previewcontroller.cpp
- src/models/dockmodel.h
- src/models/dockmodel.cpp
- tests/qml/tst_preview_popup.qml

**Tier:** Tier 2 (Appium) for real pointer, AT-SPI, KWin, and PipeWire
observations. Tier 1 QML tests cover tooltip suppression and popup lifecycle
seams. Tier 3 reuses the Appium cases against installed packages.
The existing keyboard preview and context-menu paths remain covered by
scenarios 01 and 04; this file adds only the explicit mouse-preview path.

## QA coverage

| Case | Path covered | Automated test |
|---|---|---|
| QA-PREV-01 | Fast entry at AT-SPI visibility, current popup/KWin coordinates, visibility past the existing hide delay | `test_qa_prev01_atspi_visible_popup_accepts_fast_pointer_entry` |
| QA-PREV-02 | Shown-popup geometry and element-origin pointer input after a first geometry read while hidden; existing hidden 0x0 preserved | `test_qa_prev02_popup_geometry_after_a_hidden_first_read` (parameters `rect`, `element-origin`) |
| QA-PREV-03 | Slow continuous transfer and return through the zoom/bounce reserve at zoom 1.6/2.0, Bottom/Right, with the default 200 ms hide delay; departure still dismisses | `test_02_mouse.py::test_mouse017_slow_pointer_transfer_between_zoomed_dock_and_preview` |
| PREV-003 / PREV-004 | Thumbnail activation and precise close-button input after layout/paint stability | `test_prev003_clicking_a_thumbnail_activates_that_window`, `test_prev004_close_button_closes_that_window` |
| PREV-004 | Keyboard Delete closes the focused window | `test_prev004_delete_key_closes_focused_thumbnail_window` |
| PREV-005 | Pointer leave closes outside the popup; configured hide delay is respected | `test_prev005_preview_closes_when_pointer_leaves`, `test_prev005_close_on_leave_is_delayed` |
| PREV-005 | A neighbouring task row re-centres the dock without reopening a preview under a stale pointer position | `test_prev005_preview_stays_closed_when_a_task_row_appears_while_leaving` |
| PREV-001 / VIS-009 | Reservation ON/OFF and four-edge inward popup geometry relative to the resting dock item, including Floating ON; geometry-only coverage with no DRM thumbnail-pixel assertion | `tests/appium/test_08_reservation.py::test_prev_reservation_hover_popup_stays_inward_of_resting_dock_item` |
| PREV-011 | Two/three default thumbnails fit the native Left/Right surface; last-thumbnail clicks select the exact client rather than the window underneath; live group/single reuse; horizontal control | `test_11_preview_surface.py::test_prev011_grouped_preview_surface_tracks_two_three_and_single_layouts` |

Existing preview behavior tests are in `tests/appium/test_03_preview.py`. The
reservation preservation regression is in `tests/appium/test_08_reservation.py`,
and PREV-011 surface containment is in `tests/appium/test_11_preview_surface.py`.
QA-PREV-01 records both sides: the pre-fix run failed after a 33 ms entry,
while the fixed run passed three fresh opens. Its fast path complements,
rather than replaces, the existing pixel/layout waits.

---

## QA-PREV-03: Slow Transfer Through the Animation Reserve

**Precondition:** A grouped running app; Bottom or Right dock, 48 px icons,
zoom 1.6 or 2.0, 8 px floating margin, and the default 200 ms preview hide delay.

**Steps:**
1. Hover the app until its preview is visible.
2. Move continuously outward at 100 px/s into the near edge of the preview.
3. Keep the pointer there for 500 ms, then return continuously at the same speed
   to the source item and dwell for another 500 ms.
4. Repeat the outward movement diagonally toward another thumbnail and dwell.
5. Move outside both dock and preview.

**Expected:** The dock and preview input regions meet across the animation
reserve. The preview stays visible during both transfers and both dwells.
Blank reserve space does not activate an app. Leaving the corridor starts
the configured hide delay and dismisses the preview.

**Automated (Tier 2):** `tests/appium/test_02_mouse.py::test_mouse017_slow_pointer_transfer_between_zoomed_dock_and_preview`
**Automated (blank-space input, Tier 1):** `tests/qml/tst_dock_main.qml::test_previewTransferIsNotItemHover`

---

## TC PREV-001: Preview Opens on Hover

**Precondition:** App with 1+ open windows. Dock visible.
**Steps:**
1. Show dock (README "Showing a hidden dock for mouse tests")
2. Move the pointer to the running app's dock item
3. Wait 1000ms (preview trigger delay + animation)
4. Check the krema AT-SPI tree — look for PopupMenu with name "Preview for <AppName>"
5. Screenshot — verify preview popup visible with live PipeWire thumbnails

**Expected:**
- Preview popup appears above dock (dock is bottom-positioned)
- AT-SPI: `[popup menu] "Preview for <AppName>"` with `showing`, `visible` states
- Contains: `[label] "<AppName>"`, `[separator]`, `[button] "<Title>"` per window
- Each thumbnail button contains: `[button] "Close <Title>"`, `[label] "<Title>"]`
- Live PipeWire thumbnails visible in screenshot

**Verification:** AT-SPI (PopupMenu present with correct name), screenshot (popup with thumbnails)

**Automated:** tests/appium/test_03_preview.py::test_prev001_hover_opens_preview_above_dock_with_live_thumbnails
**Automated (ICON-008 raw icon until the first frame):** `tests/appium/test_03_preview.py::test_icon008_preview_without_frames_preserves_raw_artwork` (pixels; requires a DRM-capable KWin capture session), `tests/qml/tst_preview_popup.qml::test_rawIconStandsInUntilTheFirstFrame`
**Automated (reservation regression, native Tier 2 coverage):** `tests/appium/test_08_reservation.py::test_prev_reservation_hover_popup_stays_inward_of_resting_dock_item` (geometry-only; no DRM thumbnail-pixel assertion)

---

## TC PREV-002: Multiple Thumbnails for Grouped Windows

**Precondition:** App with 2+ open windows (e.g., 2 Dolphin windows).
**Steps:**
1. Hover over the grouped app's dock item
2. Wait 800ms
3. Check the AT-SPI tree — count Button elements inside PopupMenu
4. Screenshot — verify multiple thumbnails

**Expected:**
- Number of thumbnails matches number of open windows
- Each thumbnail has `Accessible.role: Button` with window title
- Thumbnails arranged horizontally

**Verification:** AT-SPI (button count = window count), screenshot (layout)

**Automated:** tests/appium/test_03_preview.py::test_prev002_grouped_app_shows_one_thumbnail_per_window_in_a_row

---

## TC PREV-003: Click Thumbnail Activates Window

**Precondition:** Preview popup open with multiple thumbnails (PREV-002).
**Important:** AT-SPI coordinates are surface-local; convert them to screen coordinates (README pattern 5).
**Steps:**
1. Note window title of second thumbnail from the AT-SPI tree
2. Convert the second thumbnail's center to screen coordinates
3. Move the pointer from the dock onto the popup gradually (README pattern 8) and click the second thumbnail
4. Wait 500ms
5. Check the AT-SPI tree — preview popup closed (0x0 size)

**Expected:**
- Clicked window becomes active/focused
- Preview popup closes after activation (popup reverts to 0x0)
- Dock may auto-hide (Auto hide / Dodge windows)

**Verification:** AT-SPI (popup 0x0), active window (clicked window in foreground)

**Automated:** tests/appium/test_03_preview.py::test_prev003_clicking_a_thumbnail_activates_that_window

---

## TC PREV-004: Close Button Closes Window

**Precondition:** Preview popup open with at least 2 thumbnails.
**Note:** Close button is small (22x22); the click needs precise coordinate
conversion. The keyboard path (TC KBD-007) is an alternative.
**Steps (mouse):**
1. Find the "Close <title>" button in the AT-SPI tree (22x22) and convert its center to screen coordinates
2. Move the pointer from the dock onto the preview gradually (README pattern 8)
3. Click the close button center
4. Wait 500ms
5. Check the window list — window count decreased

**Steps (keyboard):**
1. Open preview via keyboard (Down arrow from dock item in keyboard mode)
2. Navigate to target thumbnail (Left/Right arrows)
3. Press Delete
4. Wait 500ms
5. Check the window list — window count decreased
6. Check the AT-SPI tree — thumbnail removed

**Expected:**
- Window is closed
- Thumbnail removed from preview
- If 1+ windows remain, preview stays open with remaining thumbnails
- If 0 windows remain, preview closes and keyboard returns to dock

**Verification:** window list (window count decreased), AT-SPI (thumbnail removed)

**Automated:** tests/appium/test_03_preview.py::test_prev004_close_button_closes_that_window, tests/appium/test_03_preview.py::test_prev004_delete_key_closes_focused_thumbnail_window, tests/appium/test_03_preview.py::test_prev004_closing_last_window_closes_preview_and_returns_to_dock

---

## TC PREV-005: Preview Closes on Mouse Leave

**Precondition:** Preview popup open.
**Steps:**
1. Verify preview popup visible (popup has `showing` state in the AT-SPI tree)
2. Move the pointer far away from dock and preview (e.g., center of screen)
3. Wait 500ms (close delay)
4. Check the AT-SPI tree — popup reverted to 0x0 (hidden state)

**Expected:**
- Preview popup closes after mouse leaves both dock item and preview area
- Close has a small delay (hidePreviewDelayed, not instant)
- Popup element remains in AT-SPI tree but with 0x0 size and no `showing` state

**Note:** Moving the pointer from dock to preview must be gradual (README pattern 8).
A direct jump to a distant point triggers hidePreviewDelayed immediately.

**Verification:** AT-SPI (popup 0x0, no `showing`)

**Automated:** tests/appium/test_03_preview.py::test_prev005_preview_closes_when_pointer_leaves, tests/appium/test_03_preview.py::test_prev005_close_on_leave_is_delayed

---

## QA-PREV-01: Fast Pointer Entry After AT-SPI Visibility

**Precondition:** A running app with one or more windows. Dock visible.
**Steps:**
1. Before hovering, look up the in-process AT-SPI popup and its already mapped
   KWin preview surface, avoiding webdriver tree lookups in the timed path.
2. Hover the running app's dock item and poll the popup every 5 ms until it has
   `showing` and `visible` states and a non-zero rect inside that surface.
3. Convert the current popup centre to screen coordinates using the KWin
   surface origin; do not wait for settled geometry or painted pixels.
4. Move there immediately, followed by one short motion within the same rect.
   The KWin test holds the popup's first frame back until the pointer is there.
5. Keep the pointer there and assert that the popup remains visible for another
   500 ms, beyond the hide delay.
6. Repeat three fresh preview opens.

**Expected:**
- The current popup/surface coordinate is valid when derived from AT-SPI and
  KWin geometry.
- Fast pointer entry from the dock reaches the popup's active input region.
- The popup remains visible past the hide delay while the pointer rests inside.

**Verification:** AT-SPI `showing`/`visible` states and geometry, KWin preview
surface geometry, real pointer input, and a bounded visibility hold. This
covers the fast AT-SPI-visible-to-pointer-entry path only; it does not claim
stationary-pointer recovery or that every timing race is eliminated.

**Note:** This regression intentionally does not call
`preview.wait_on_screen`: the existing thumbnail-click, close-button, and
outside-close tests retain that wait for layout and painted-pixel stability.

**Automated:** tests/appium/test_03_preview.py::test_qa_prev01_atspi_visible_popup_accepts_fast_pointer_entry; tests/kwin/test_preview_setting.cpp "The pointer can enter the preview before its first frame"

---

## QA-PREV-02: Popup geometry after a first hidden read

**Precondition:** A fresh Krema session with two windows grouped under one
running app. The pointer is outside the dock and the preview starts hidden.

**Steps:**
1. Find the hidden preview popup and read its geometry once. Qt may return
   empty bounds or reject the lookup; this step primes the interface cache
   without requiring either provider-specific result.
2. Hover the app and wait for the popup's `showing` state, two thumbnails,
   and a stable preview surface. Read the surface's separate AT-SPI frame
   and KWin geometry, not the shown popup's rect.
3. Run each consumer in a fresh session: read the same popup element's rect,
   or send a W3C pointer move with that element as its origin.
4. Check that the shown popup has positive bounds wholly inside its KWin
   surface. For the element-origin case, verify KWin's cursor is at the
   requested point inside the popup.
5. Move away. The same popup element must report 0x0 and no `showing` state,
   preserving the existing hidden-after-shown behavior.

**Expected:** An earlier hidden lookup cannot leave the shown popup stuck
with a cached missing Component. Neither shown operation is caught or
retried by the test. A genuinely missing interface still uses the normal
webdriver error path.

**Verification:** Real Qt/AT-SPI and public WebDriver calls, KWin surface
geometry and cursor position. On arm64 Fedora 44 and Leap 16.0, both cases
failed at their shown operation with the original webdriver and passed
with `component-interface-cache.patch`; PREV-003 and PREV-005 remained passing.

**Automated:** `tests/appium/test_03_preview.py::test_qa_prev02_popup_geometry_after_a_hidden_first_read` (parameters `rect`, `element-origin`)

---

## TC PREV-006: Single Window Preview

**Precondition:** App with exactly 1 open window.
**Steps:**
1. Hover over that app's dock item
2. Wait 800ms
3. Check the AT-SPI tree — popup with 1 thumbnail
4. Screenshot

**Expected:**
- Preview shows single thumbnail with window title
- Close button present on the thumbnail
- Click activates the single window

**Verification:** AT-SPI (1 Button in PopupMenu), screenshot

**Automated:** tests/appium/test_03_preview.py::test_prev006_single_window_preview

---

## TC PREV-007: Preview Popup Accessible Announce

**Precondition:** Screen reader support active (Accessible.announce available, Qt >= 6.8).
**Steps:**
1. Hover to trigger preview popup
2. Check the announcement (AT-SPI announcement event or log)

**Expected:**
- `Accessible.announce` fires with preview count message
  (e.g., "2 windows for Dolphin")

**Verification:** AT-SPI (announcement text), logs

**Automated:** tests/appium/test_03_preview.py::test_prev007_opening_preview_announces_window_count

---

## TC PREV-008: Explicit group click shows all thumbnails

**Precondition:** Grouped-window action `Show window previews`, hover previews
disabled, and a grouped app with at least three child windows.

**Steps:**
1. Click the grouped dock item.
2. Confirm every child title appears in the popup without activating the group.
3. Click a minimized child thumbnail.
4. Inspect the selected and unselected children after the popup closes.

**Expected:**
- One popup shows all child thumbnails.
- The selected thumbnail activates and restores only its target.
- Other children keep their existing minimized state.
- Repeated explicit clicks keep one popup.

**Verification:** AT-SPI popup and thumbnail state, KWin active/minimized
state, and live thumbnail pixels. PipeWire/Screenshot2 checks require DRM/vgem.
**Automated (Tier 2):** `tests/appium/test_03_preview.py::test_prev008_explicit_group_click_shows_all_thumbnails_and_selected_child_closes`.

---

## TC PREV-009: Re-entering retargets a pending explicit-preview hide

**Precondition:** Grouped-window action `Show window previews`; two grouped
apps; the first popup is open and its hide delay is pending.

**Steps:**
1. Move from the first group toward the second group and let the first hide
   remain pending.
2. Re-enter the second group and click it.
3. Wait beyond the first hide delay, then select a thumbnail in the second
   popup.

**Expected:**
- The second explicit click retargets the visible popup.
- The first pending hide does not close the second popup.
- The selected second-group child activates and the popup closes.

**Verification:** AT-SPI popup visibility, thumbnail titles, and KWin active
state. PipeWire/Screenshot2 checks require DRM/vgem.
**Automated (Tier 2):** `tests/appium/test_03_preview.py::test_prev009_explicit_group_pending_hide_retargets_after_reenter`.

---

## TC PREV-010: Grouped Preview Order and Native Targets Survive Partitioning

**Precondition:** Turn on `Divider after pinned apps` (Settings, Dock Items). Use a grouped app with three uniquely titled open windows for the bottom dock, or two for the left dock. Keep another pinned running app and another unpinned running app present so both task zones are populated.

**Steps:**
1. Use `list_windows` and the fixture records to identify the grouped app's exact window count and unique `(PID, internal_id, title)` identities. KWin enumeration supplies the identity set, not the preview order; its stacking order and fixture creation order are not a TasksModel child-order oracle.
2. Open the grouped app's preview after the dock has settled. Check that its thumbnail count and unique titles match the independently recorded windows, then record the displayed left-to-right identity sequence from `accessibility_tree` as the initial baseline.
3. Hover the unpinned app across the divider, then return to the group. Require the same full baseline sequence without recapturing or sorting it.
4. For every displayed slot, make the unpinned app active and verify its exact native identity. Click its dock item only if that window is not already active, to avoid toggling minimization. Reopen the grouped preview, retarget across the divider and back, and require the unchanged baseline on each grouped reopen or return. Move the real pointer to that slot's thumbnail center, including the last displayed slot, and click.
5. Unpin the other pinned running app and wait for the dock partition to reconcile. Repeat every slot selection against the original baseline.
6. Repin that other app, wait for reconciliation, and repeat every slot selection against the same original baseline.

**Expected:**
- The preview has exactly one thumbnail for each independently identified group window, with no missing or duplicate title or native identity.
- Every grouped reopen and return preserves the initial displayed identity sequence, even when another app's pin transition changes the group's dock slot.
- Every physical thumbnail click activates that slot's exact `(PID, internal_id, title)` identity and closes the popup; it never activates an adjacent task or a different child in the group.
- Every selected thumbnail center lies inside both the native input surface and the interactive popup. The last displayed slot is selected by its baseline identity, not by fixture creation order.
- Pin/unpin transitions preserve the group identities, correct pinned launcher membership, expected dock order, and populated divider.

**Verification:** Independent fixture/KWin identity sets and counts, AT-SPI thumbnail names and measured left-to-right order, unchanged full baseline identities on every grouped reopen or return, real pointer coordinates, KWin active identities after every slot selection, and popup closure.
**Automated (strict feature coverage):** `tests/appium/test_10_task_zone_input.py::test_prev010_last_thumbnail_and_other_app_pin_transitions` exercises all three horizontal slots and both vertical slots before and after other-app unpin/repin transitions. It retains strict single-action vertical hover and physical last-center input reachability. The native preview surface follows the laid-out popup extent within available output space. PREV-010 checks partition order and exact native activation with center-point input reachability; PREV-011 separately verifies whole-popup and whole-thumbnail containment. Image/RHI/DRM and default timing remain unverified.

---

## TC PREV-012: Media controls act on the previewed application

**Precondition:** Two media players run, each with a window, an MPRIS service and an audio stream.

**Steps:**
1. Hover the first player's dock item.
2. Click play/pause twice, the 10-second buttons, and next; drag the position slider. Rest on the speaker button, drag the slider that opens above it, scroll over the button, click it.
3. Hover the second player's dock item.
4. Quit the second player while its preview is open.
5. With "Current desktop only", play media in a browser that shares its process with a web app on another desktop, then hover the browser.
6. Open eight large thumbnails of one player's application, more than the screen is wide.
7. In the preview's keyboard navigation, press the dedicated Play and Pause media keys while the player plays and while it is paused.

**Expected:**
- In step 5 the browser gets controls and a speaker badge only when its own window title names the track.
- In step 6 every control lies on the screen and works.
- In step 7 Play never pauses and Pause never starts playback.
- The preview shows the hovered player's track, position and volume. Only that player reacts.
- The volume slider opens and closes without moving another control and without changing the popup's size, for narrow and wide previews. The speaker icon and the bar below it show mute state and level while it is closed.
- An application that plays sound without a player has the speaker button and a slider in one row.
- A slider held outside the popup keeps the popup open. The player gets one seek, on release.
- Buttons for actions the player does not support are disabled or absent; a live stream has an empty, inactive position bar.
- The popup keeps its size while track, length and position arrive or change.
- When a player closes its stream on pause, the buttons keep their place.
- A player that stops answering on D-Bus does not stall the dock.
- The controls and the popup go away with the player.

**Verification:** MPRIS properties and `pactl list sink-inputs` after each action.
**Automated:** `tests/integration/test_app_media.cpp` (ctest `krema_app_media_tests`) drives real MPRIS services on a private bus, `tests/unit/test_media_owner.cpp` covers ownership, `tests/qml/tst_media_controls.qml` the controls. Audio streams need an audio server and are a manual check.

---

## TC PREV-013: Speaker badge and minimized window previews

**Precondition:** An application plays audio and video in a window.

**Steps:**
1. Look at its dock icon, then click the speaker badge twice.
2. Minimize the window and hover the dock icon.
3. Stop playback.

**Expected:**
- The badge appears while audio plays, in the top corner that the notification badge does not use. A click toggles mute and neither activates nor minimizes the window.
- The preview of the minimized window keeps moving, and the window stays minimized.
- The badge fades out after playback stops.

**Verification:** Screenshots and `pactl list sink-inputs`.
**Automated:** `tests/qml/tst_dock_main.qml::test_speakerBadgeClickMutesInsteadOfActivating` and `tests/qml/tst_dockitem_indicators.qml::test_speakerBadgeTakesTheFreeCorner`; `tests/appium/test_03_preview.py::test_prev013_window_minimized_before_the_preview_shows_its_content` covers step 2.

---

## TC PREV-014: Many windows and moving dock items

**Precondition:** One application has eight minimized windows with moving content;
another running application sits in front of it in the dock.

**Steps:**
1. Hover the application with eight windows and count the PipeWire video streams (`pw-dump`).
2. Hover the last thumbnail.
3. Quit the application in front while the preview is open.
4. Quit the previewed application.
5. Select an application with the keyboard, open its preview, quit an application in front of it, then press Escape and M.

**Expected:**
- At most four windows are captured. The first three keep moving; the others show their last frame.
- The hovered window's preview moves.
- The preview keeps its windows and controls when its dock item shifts, and closes with its application.
- The preview ends centered on its icon, also when it opens while the icon is still moving.
- M mutes the selected application, not the one now at its old place. When the selected application itself quits, nothing is selected.

**Verification:** `pw-dump`, two screenshots taken a moment apart

**Automated:** `tests/qml/tst_preview_popup.qml::test_streamsAreCappedAndEveryVisibleWindowGetsAFrame`,
`test_streamsNeverOverlapWhileHandedOn`, `tests/qml/tst_dock_main.qml::test_keyboardSelectionFollowsItsTask`,
`test_previewOpenedDuringTheZoomIsOnItsIcon`, `test_previewOfANewItemEndsOnItsIcon`,
`test_thumbnailsOutsideTheScreenAreNotCaptured`, `test_rowShiftKeepsTheSameThumbnails`;
`tests/kwin/test_preview_setting.cpp` (`An open preview stays with its task when dock items move`)

---

## TC PREV-015: Players without a window

**Precondition:** A player that keeps playing when its window is closed (closes to the system tray), started by the desktop.

**Steps:**
1. Not pinned: close its window while it plays. Hover the icon that stays, use the controls, change tracks, pause for a few seconds.
2. Click the icon.
3. Close the window again, then pause for more than ten seconds; play again; quit the player.
4. Drag the icon; drag a pinned icon past it; walk over it with the keyboard; open its context menu and pin it.
5. Pinned: close its window while it plays and hover the launcher.
6. With "Current desktop only", play in a window on another desktop.
7. Start a command line player in a terminal, detach it and close the terminal.
8. Restart Krema while the player plays without a window.
9. Turn on Trash. Drag it from the end in front of the player's icon, behind it and among the tasks; drag a task to every place.
10. Open the preview of a task with the keyboard while a player's icon comes and goes.
11. Open the menu of the last task, quit the task, then choose **Open New Window** or **Pin to Dock**.
12. Turn on the app menu button, at the start and at the end. Press Meta+1 to Meta+9 and walk over all items with the keyboard.

**Expected:**
- The icon stays in place behind the tasks with name and icon of the application, a speaker badge while it is audible, and no indicator dot. Its preview has only the controls. It does not flicker on track changes and short pauses.
- A click brings the window back, and the icon becomes the window's item.
- After a long pause or after quitting, the icon leaves; not while its preview or menu is open.
- It cannot be dragged, does not change the order of the others, and is never saved as a launcher unless it is pinned.
- The launcher carries the badge and its preview has only the controls.
- In step 6 no icon appears; a pinned launcher that is visible carries the badge.
- In step 7 nothing appears.
- After the restart the icon is there again.
- In step 9 Trash is either last, behind the player, or among the tasks; it never stands between two players. No task lands behind a player.
- In step 10 the popup stays above its icon.
- In step 11 nothing happens to the player.
- In step 12 Meta+N counts the tasks, then the players, never Trash or the button. The keyboard reaches every item once.

**Verification:** AT-SPI (dock items and badges), `kremarc` (`PinnedLaunchers`), screenshots
**Automated:** `tests/integration/test_app_media.cpp` (`[background]`), `tests/unit/test_media_owner.cpp`, `tests/unit/test_trash.cpp` (`[background]`: order with Trash), `tests/kwin/test_preview_setting.cpp` (`A player without a window gets an item behind the real tasks`: real task model, separator, pins, Trash, two outputs; `Two players that leave together close the preview of one of them`; `The menu of a task that quit does not act on the item in its place`), `tests/qml/tst_dock_main.qml` (`test_hoverShowsMediaWithoutAWindow`, `test_backgroundPlayerIsNotDragged`, `test_heldBackgroundPlayerOpensItsMenu`, `test_trashDragPassesBackgroundPlayers`, `test_previewFollowsItsItemAfterALayoutChange`, `test_clickOnBackgroundPlayerCountsForThePressedOne`, `test_keyboardReachesBackgroundPlayer`), `tests/qml/tst_media_controls.qml::test_popupOfAnApplicationWithoutWindows`

---

## TC PREV-016: Hostile players and streams

**Precondition:** A genuine player with a window plays.

**Steps:**
1. Start a player whose `DesktopEntry`, `Identity`, title and `kde:pid` name another application.
2. From a sandbox (`bwrap` with a `/.flatpak-info`), start streams whose properties claim the process, the audio process or the sandbox of another application, then mute the genuine application. Repeat with pipewire-pulse older than 1.6.12.
3. Send titles with HTML and line breaks, texts of several megabytes, huge dictionaries, and thousands of signals (also of other interfaces) without answering any question.
4. Hold a transport button while the player's bus name changes its owner, then release.

**Expected:**
- No sandboxed player or stream appears on another application's item, and no click or mute reaches it.
- Texts appear literally and cut; nothing is loaded.
- The dock keeps responding, asks one question at a time, and stops listening to the flood.
- The released button does nothing.

**Verification:** AT-SPI, `pactl list sink-inputs`, D-Bus calls received by the players
**Automated:** `tests/integration/test_app_media.cpp` and `tests/unit/test_media_owner.cpp` (`[security]`), `tests/qml/tst_media_controls.qml` (`test_markupIsShownAsText`, `test_clickBelongsToThePressedPlayer`). Streams need an audio server and are a manual check.

---

## TC PREV-017: Previews fit beside a strongly zoomed dock on a small screen

**Precondition:** Output of 1024x600 or 1366x768, `IconSize=96`, `MaxZoomFactor=4` and `8`, one app with a single window and one with at least four.

**Steps:**
1. Hover the app with one window, then the one with four, and wait for each preview.
2. Move the pointer from the icon onto the preview.
3. Repeat with the dock on all four edges.

**Expected:**
- The whole popup, with the app name and every thumbnail and title, is on screen
- Thumbnails are smaller, or in several rows, only where the size from the settings does not fit
- The preview stays open while the pointer crosses over to it

**Verification:** AT-SPI (popup extents), KWin window list (preview surface), screenshots

**Automated:** `tests/qml/tst_preview_popup.qml::test_popupFitsTheRoomBesideTheDock`

---

## TC PREV-018: Previews leave a realtime limit to live with

**Precondition:** The desktop portal reports a realtime budget (`RTTimeUSecMax` of `org.freedesktop.portal.Realtime`) of 0, as without rtkit; then one of 200000.

**Steps:**
1. Start Krema, open a window and hover its icon until the preview shows the window.
2. Read "Max realtime timeout" in `/proc/<pid of Krema>/limits`.
3. Middle-click the icon and read the environment of the new instance.

**Expected:**
- The limit is not 0: at 0 the kernel kills Krema sooner or later
- The new instance has `DISABLE_RTKIT` only with the budget of 0

**Verification:** `/proc`, a stand-in for the portal

**Automated:** `tests/appium/test_03_preview.py::test_prev018_preview_leaves_a_realtime_limit_to_live_with`
