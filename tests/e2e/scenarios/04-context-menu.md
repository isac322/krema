# Context Menu

## Features

- ctx-clear-notifications: Clear watcher unread notifications for the selected app
  without touching another app or a visible Unity LauncherEntry count
- ctx-pin-unpin: Toggle pin/unpin app in dock
- ctx-new-instance: Launch new instance from menu ("Open New Window")
- ctx-window-actions: Move to Desktop, Show in Activities and More, as in Plasma's task manager
- ctx-window-list: The windows of a group, to switch to one
- ctx-recent-files: Recent files of the app from KDE's activity history
- ctx-mute: Mute an app that has an audio stream, unless both the speaker badge and the media controls of previews are off: Krema does not connect to the audio server then
- ctx-layout: Groups and entries off, moved, out of More, and entries of the user's own (Settings > Right-Click Menu)
- ctx-close: Close all windows of the app
- ctx-settings: Open settings dialog from the dock menu and from every app menu
- ctx-quit: Quit Krema from the empty-area dock menu only
- ctx-app-name: App name shown as header in menu
- ctx-task-zones: Pin and unpin live tasks between zones without duplicate dock items
- ctx-desktop-actions: The app's .desktop file actions (e.g. "New Private Window") launch from the menu
- ctx-hover-hold: Hovered item keeps its zoom and its window preview stays closed while the menu is open
- ctx-trash: Open and Empty Trash from the menu of the Trash item, and undo the last drop on it
- ctx-keyboard-dock: Shift+F10 or Shift+Menu opens dock actions during keyboard navigation

## Affected Files
- src/shell/dockshell.cpp
- src/config/menulayout.h
- src/config/menulayout.cpp
- src/models/dockcontextmenu.h
- src/models/dockcontextmenu.cpp
- src/models/dockactions.h
- src/models/dockactions.cpp
- src/models/desktopactions.h
- src/models/desktopactions.cpp
- src/models/windowactions.h
- src/models/windowactions.cpp
- src/models/recentfiles.h
- src/models/recentfiles.cpp
- src/qml/main.qml
- src/shell/settingswindow.h
- src/shell/settingswindow.cpp
- src/qml/SettingsDialog.qml
- src/config/krema.kcfg
- src/models/dockmodel.h
- src/models/trashmanager.h
- src/models/trashmanager.cpp
- src/models/trashundo.h
- src/models/trashundo.cpp
- src/models/dockmodel.cpp
- src/shell/previewcontroller.h
- src/shell/previewcontroller.cpp
- src/platform/pointerfocustracker.h
- src/platform/pointerfocustracker.cpp

**Tier:** Tier 2 (Appium/KWin). The left-click policy settings do not change
right-click menu contents, entry ordering, Pin/Unpin, Open New Window, Close,
Settings, About, or Quit behavior.

**Automation note:** General Settings and reservation tests use Focus Dock,
wait for KWin compositor keyboard focus, then press Shift+F10. CTX-006/010/012
and SET-008's second-output reopen retain real padding right-clicks, and
application-menu tests retain item right-clicks. Reruns of the revised helpers
and migrated Settings entry paths are pending.


---

## TC CTX-001: Right-Click Opens Context Menu

**Precondition:** Dock visible with a running app.
**Note:** The native QMenu is not in the AT-SPI tree (README pattern 7). Choose
entries with the keyboard (Down/Return) or by position on a screenshot.
**Steps:**
1. Show dock and move the pointer to the target item (README "Showing a hidden dock for mouse tests")
2. Right-click the dock item
3. Wait 300ms
4. Screenshot — verify context menu visible

**Expected:**
- Native KDE context menu appears (QMenu / Breeze styled)
- A corner of the menu is at the pointer, on every edge. Where the dock reserves
  screen space, KWin keeps the menu out of it, next to the panel
- Menu header shows app name
- Menu items (top to bottom), in the order of Plasma's task manager: AppName,
  [Windows of a group], [Recent Files], [the app's .desktop actions, see
  CTX-008], [Mute], Open New Window, [Move to Desktop], [Show in Activities],
  Pin/Unpin, More (running apps), [Clear Notifications], [Remove from Dock and
  Never Keep This App of a recently closed app, see DND-RECENT], separator,
  Krema Settings..., separator, Close or Close All (running apps). Entries in
  brackets appear only when they apply. "Actions" titles the rest when one of the first two sections is there.
- About Krema, Quit, and Quit Krema never appear in an application's menu

**Verification:** screenshot only (menu visible with expected entries)
**Automated:** tests/appium/test_04_context_menu.py::test_ctx001_right_click_opens_native_menu_at_the_item (QMenu is outside AT-SPI), ::test_ctx001_menu_opens_at_the_pointer (four edges). tests/integration/test_settings_lifecycle.cpp [context-menu] checks that the menu of a launcher ends with Krema Settings... and have no other dock-wide action.

---

## TC CTX-010: Empty Dock Space Opens Dock Actions

**Precondition:** Dock visible; repeat with a running app and an empty dock.
**Steps:**
1. Right-click empty dock padding (or the separator between pinned and running apps).
2. Verify the native menu lists Settings..., About Krema, separator, Quit Krema.
3. Dismiss with Escape; verify the dock resumes its normal hover/visibility behavior.
4. Reopen and select Settings...; verify the settings window opens. Repeat with About Krema and verify the About page opens.
5. Reopen and select Quit Krema.

**Expected:**
- Empty space opens dock actions, even without any app icons.
- The menu keeps the dock visible until dismissed, just like a task menu.
- Quit Krema exits the dock cleanly and leaves application windows untouched.
- App icons still open their own menus, with no quit action.
- Pointer routing works at all four edges, including after keyboard navigation.

**Verification:** Native menu labels, settings window, dock exit status, remaining app windows.
**Automated:** tests/appium/test_04_context_menu.py::test_ctx010_quit_krema_is_in_the_dock_menu (empty/running-app variants), ::test_ctx010_about_krema_is_the_second_dock_entry, ::test_ctx006_settings_entry_opens_the_settings_window; tests/integration/test_settings_lifecycle.cpp [context-menu] (native labels, task/background pointer routing, interaction lock); tests/qml/tst_dock_main.qml::test_rightClickRoutesToTaskOrDock (four edges, keyboard selection), ::test_emptyDockRightClick. Docker E2E and visual evidence remain pending until run/captured.

---

## TC CTX-011: Keyboard Access to Dock Actions

**Steps:**
1. Focus the dock with Meta+Alt+D, first with apps present, then with no icons.
2. Press Shift+F10 (or Shift+Menu).
3. Choose Settings... using Down, Return.
4. Repeat and dismiss with Escape; on a populated dock, press Menu without Shift.

**Expected:** The dock menu opens and Settings is reachable without a mouse, regardless of task count. Menu without Shift retains application actions for a focused task and opens dock actions when the dock is empty.

**Automated:** tests/appium/test_04_context_menu.py::test_ctx011_keyboard_opens_dock_settings; tests/qml/tst_dock_main.qml::test_keyboardMenus (empty and populated variants); tests/integration/test_settings_lifecycle.cpp [context-menu][keyboard] (idle empty dock receives compositor focus).

## TC CTX-012: Dock Menu After Hover Zoom

**Steps:**
1. Show two pinned launchers and hover the leading launcher until it magnifies.
2. Leave the entire dock surface and wait for hover zoom to retract.
3. Approach the leading inner padding from the desktop side and right-click.
4. Select Settings..., then check both the settings window and saved pins.
5. Repeat for Parabolic and In place zoom, spacing 0/4/64, and all four edges.
6. Repeat with a running app whose window preview is open, on all four edges and on a second output's dock.

**Expected:** The dock menu opens and Settings appears; application pinning is unchanged. The click remains inside the panel but outside delegate hit spans, including the secondary span when wide spacing expands a primary hit slot. If clearing hover auto-hides the dock, restore visibility without keyboard-selecting an icon before approaching the padding.

**Automated:** tests/appium/test_04_context_menu.py::test_ctx012_padding_after_zoom_opens_dock_settings (24 pointer-interaction cases with an Always Visible fixture; Settings-window and saved-pin checks verify the routing effect); tests/appium/test_04_context_menu.py::test_ctx012_dock_menu_opens_after_an_open_preview (four edges); tests/appium/test_04_context_menu.py::test_ctx012_dock_menu_opens_after_an_open_preview_on_the_second_output; tests/appium/test_context_menu_geometry.py (inner padding and neutral-point constraints). The AutoHide visibility-restoration clause above remains manual. Rerunning the current helper is pending.

---

## TC CTX-013: App Menu Opens Settings

**Precondition:** Dock visible; repeat with a pinned launcher that is not running and with a running app.

**Steps:**
1. Right-click the app's icon.
2. Choose Krema Settings....

**Expected:** The settings window opens with keyboard focus. The app is neither launched, closed nor unpinned.

**Automated:** tests/appium/test_04_context_menu.py::test_ctx013_app_menu_opens_settings (launcher and running-app variants)

---

## TC CTX-002: Pin/Unpin Toggle

**Precondition:** Running app that is NOT pinned.
**Steps:**
1. Right-click on the unpinned running app's dock item
2. Click "Pin to Dock" menu item
3. Wait 300ms
4. Close the app (all windows)
5. Wait 1000ms
6. `screenshot` — verify icon remains in dock (pinned, no indicator dot)

**Expected:**
- After pinning: icon stays in dock even when app is closed
- No indicator dot (app not running)
- Pin state persists (saved to config)

**Verification:** screenshot (icon present without indicator), config file check
**Automated:** tests/appium/test_04_context_menu.py::test_ctx002_pin_keeps_the_app_in_the_dock_after_it_closes

---

## TC CTX-003: Unpin Removes Closed App

**Precondition:** Pinned app that is NOT running.
**Steps:**
1. Right-click on the pinned (not running) app
2. Click "Unpin from Dock"
3. Wait 300ms
4. `screenshot` — verify icon removed from dock

**Expected:**
- Icon disappears from dock immediately
- If app was running, icon stays until app closes

**Verification:** screenshot (icon gone)
**Automated:** tests/appium/test_04_context_menu.py::test_ctx003_unpin_removes_a_closed_app, tests/appium/test_04_context_menu.py::test_ctx003_unpinned_running_app_stays_until_it_closes

---

## TC CTX-004: Open New Window Launch

**Precondition:** App already running (e.g., kcalc).
**Steps:**
1. Count the app's windows in the window list
2. Right-click the app's dock item
3. Click "Open New Window"
4. Wait 2000ms
5. Check the window list — window count increased

**Expected:**
- New app window launched
- Bounce animation on dock icon

**Verification:** window list (count +1)
**Automated:** tests/appium/test_04_context_menu.py::test_ctx004_new_instance_launches_another_window

---

## TC CTX-005: Close All Windows

**Precondition:** App with 2+ open windows.
**Steps:**
1. Note the app's windows in the window list
2. Right-click the app's dock item
3. Click "Close All"
4. Wait 1000ms
5. Check the window list — all windows of that app are closed

**Expected:**
- All windows of the app are closed
- If app was pinned, icon remains (no indicator)
- If app was not pinned, icon removed

**Verification:** window list (no windows for that app)
**Automated:** tests/appium/test_04_context_menu.py::test_ctx005_close_closes_every_window_of_an_unpinned_app, tests/appium/test_04_context_menu.py::test_ctx005_close_keeps_a_pinned_app_without_indicator

---

## TC CTX-006: Settings Opens Dialog

**Precondition:** Dock visible.
**Steps:**
1. Right-click empty dock space (CTX-010 steps)
2. Choose "Settings..." (keyboard, or click its position on a screenshot)
3. Wait 1500ms (settings window creation)
4. Check the window list — a krema settings window appears
5. Screenshot — verify settings dialog
6. Check the AT-SPI tree for the "Icon size" control

**Expected:**
- Settings window titled "Settings" opens as separate window, on the Size & Zoom page
- Sidebar pages: Size & Zoom, Position, Look, Light & Shadow, Attention & Badges, Behavior, Displays & Desktops, Window Previews, About
- Stage with dock handles above grouped cards of card pickers, switches, and timelines
- Settings UI is fully accessible via AT-SPI

**Verification:** window list (krema window count +1), AT-SPI (page list, handles, card pickers), screenshot (dialog layout)

**Automated:** tests/appium/test_04_context_menu.py::test_ctx006_settings_entry_opens_the_settings_window

---

## TC CTX-007: Pin and Unpin Reconciles the Task Zone

**Precondition:** Turn on `Divider after pinned apps` (Settings, Dock Items). Start one unpinned running app and keep at least one pinned running app in the dock.

**Steps:**
1. Record the ordered dock buttons and identify the pinned/running boundary.
2. Right-click the unpinned app and choose `Pin to Dock`.
3. Wait for the dock to settle, then inspect the ordered buttons and the app's accessible description.
4. Right-click the same running app and choose `Unpin from Dock`.
5. Wait for the dock to settle, then close all windows of that app and inspect the dock again.

**Expected:**
- Pinning the running app moves its single existing button into the pinned zone; it does not add a second button or change the app's running state.
- Unpinning moves that same button into the unpinned running zone while the window remains open.
- Closing the now-unpinned app removes its button; no stale pinned launcher or duplicate task remains.
- The divider and every neighboring task retain a stable order after each reconciliation.

**Verification:** AT-SPI ordered button names/descriptions and KWin window state after Pin, Unpin, and Close; persisted pin membership in the configuration.
**Automated (native Tier 2 coverage):** `tests/appium/test_09_task_zones.py::test_tzone003_grouped_instances_keep_one_pinned_slot_and_close_differently`, `tests/appium/test_09_task_zones.py::test_tzone004_pin_and_unpin_use_real_context_menu_and_preserve_membership` (no DRM or painted-divider claim)

---

## TC CTX-008: Desktop File Actions

**Precondition:** An app whose .desktop file declares actions
(`Actions=new-draft;hidden;_SEPARATOR_;open-inbox;`, where `hidden` has
`NoDisplay=true`, `new-draft` has an icon and `open-inbox` has none, and the
`[Desktop Action …]` groups are written in another order), installed in
`~/.local/share/applications` before Krema starts. Each action launches the
app with a distinct window title.
**Steps:**
1. Pin the app (kremarc `PinnedLaunchers`) with no window running
2. Right-click its dock item — screenshot the menu
3. Choose "Open Inbox"
4. Check the window list — one new window of the app, titled by that action
5. Right-click the now-running item and choose "Unpin from Dock"
6. Unpinned, open two windows of the app (one grouped item), right-click the
   item and choose "New Draft"
7. Check the window list — one more window, titled by that action; the item
   reports 3 windows

**Expected:**
- Below the app-name header: "New Draft" (with its icon), a separator,
  "Open Inbox", then the other entries, which keep
  their order below
- Labels are the localized `Name` of each action; hidden (`NoDisplay`)
  actions are not shown; the order is the `Actions=` key's
- Choosing an action launches exactly that action's command (window title),
  for a pinned launcher, a running window and a grouped app alike
- Pin/Unpin and the other existing entries keep working after the actions
- An app without actions (the CTX-001..006 fixture) shows the unchanged menu
- A failed launch is reported as a KDE notification; Krema keeps running

**Verification:** window list (new window's app id and title), kremarc
(pinned membership), AT-SPI (item name and window count), screenshot (labels and icons)
**Automated:** tests/appium/test_04_context_menu.py::test_ctx008_pinned_launcher_launches_the_chosen_desktop_action, tests/appium/test_04_context_menu.py::test_ctx008_grouped_windows_launch_the_chosen_desktop_action (order and NoDisplay are verified by effect: a wrong position launches a window with another title; labels, icons and the launch-error notification are screenshot/manual only). Resolution (Actions= order, NoDisplay, separators, localized names, applications:/local/absolute-path desktop files) is unit-tested in tests/unit/test_desktop_actions.cpp.

## TC CTX-013: Clear Notifications Is App-Scoped

**Precondition:** The real integration harness has pinned Konsole and Dolphin
launchers. Seed one watcher-unread notification for each app and a visible
Unity LauncherEntry count for Konsole.
**Steps:**
1. Open Konsole's native context menu and inspect its actions.
2. Trigger `Clear Notifications`.
3. Read both watcher unread counts and the Unity count.
4. Reopen Konsole's menu, then open Dolphin's menu.

**Expected:**
- `Clear Notifications` is present for an app with watcher unread and absent
  after that app's watcher unread is cleared.
- Triggering the action clears Konsole's watcher unread count only; Dolphin's
  watcher unread count remains and the visible Unity count remains unchanged.
- Dolphin's menu still offers `Clear Notifications` while Dolphin has watcher
  unread.

**Tier:** Tier 2 (KWin/native QMenu integration).
**Verification:** real `QMenu::actions()` lookup and `QAction::trigger()`;
watcher unread counts and Unity LauncherEntry count.
**Automated:** `tests/integration/test_launcher_entry.cpp` —
`Context menu clears only watcher unread notifications`.

---

## TC CTX-009: Menu Holds the Hovered Item's Zoom and Preview

**Precondition:** `MaxZoomFactor=1.6`, window preview enabled with
`PreviewHoverDelay=300`, seven pinned launchers; the middle one has an open
window, so it is a task with a window preview.
**Steps:**
1. Hover the middle item and wait until its window preview is open; measure
   the item's magnified width.
2. Right-click without moving the pointer and wait for the menu.
3. Watch the item and the preview for about 1.5 s while the menu is open.
4. Press Escape without moving the pointer.
5. Repeat steps 1-2, then click "Open New Window" in the menu with the pointer, so
   the menu closes with the pointer off the dock.

**Expected:**
- The preview closes within about 1 s of the menu opening and does not come
  back, and no tooltip appears, while the menu is open.
- The hovered item stays magnified (within 2 px of its hover width) for as long
  as the menu is open.
- After Escape with the pointer still on the item, the item stays magnified and
  its preview reopens after the normal hover delay.
- After the menu closes with the pointer off the dock, every item returns to
  its rest size and the preview stays closed, like a normal pointer exit.
- Open New Window opens a second window of the targeted app. Its single-window
  title becomes the grouped app name; the zoom check follows that same slot
  under its new name after launch feedback ends. The extra window is cleaned up.
- Variant: Krema starts while no mouse is connected (the seat has no pointer)
  and the mouse is connected afterwards. Already the first menu closed with
  Escape over a hovered item keeps its zoom, like the second one.

**Verification:** KWin (menu window), AT-SPI (preview `showing`, painted item
widths through `painted_rect`), screenshot (menu entry highlight), krema's
`WAYLAND_DEBUG` log (`wl_seat.capabilities` without pointer at start)
**Automated:** tests/appium/test_04_context_menu.py::test_ctx009_zoom_and_hover_hold_while_menu_is_open, tests/appium/test_04_context_menu.py::test_ctx009_zoom_releases_when_menu_closes_away_from_the_dock (skip without ScreenShot2 capture; the tooltip is not asserted), tests/appium/test_04_context_menu.py::test_ctx009_zoom_holds_on_the_first_menu_after_starting_without_a_mouse (variant)

---

## TC CTX-TRASH: Trash Menu Empties the Trash After a Confirmation

**Precondition:** `ShowTrash=true`; one file in the Trash; `kiorc` has `[Confirmations] ConfirmEmptyTrash=false`.

**Steps:**
1. Right-click the Trash item.
2. Choose **Empty Trash** and cancel KDE's confirmation dialog.
3. Choose **Empty Trash** again and confirm.
4. Right-click the Trash item and choose **Krema Settings...**, the last entry.

**Expected:**
- The menu has the header "Trash", the entries Open and Empty Trash and, after a separator
  like in app menus, Krema Settings....
- Canceling keeps the file and the "Contains items" state.
- Confirming removes the file; the item turns to "Empty" and Empty Trash is disabled.
- Krema Settings... opens the settings window with keyboard focus.

**Verification:** Home trash directory, KWin (menu and dialog windows), AT-SPI description of the item

**Automated:** tests/appium/test_13_trash.py::test_trash_receives_a_file_and_is_emptied, ::test_trash_menu_opens_settings

---

## TC CTX-TRASH-UNDO: Trash Menu Undoes the Last Drop

**Precondition:** `ShowTrash=true`; an empty Trash; two disposable files outside the Trash.

**Steps:**
1. Right-click the Trash item.
2. Drag both files together onto the Trash item, then right-click it and choose **Undo: Move 2 Items to Trash**.
3. Drop one of them again. Create a new file with its name in the old place, then choose **Undo: Move "NAME" to Trash**.
4. Remove the new file and choose Undo again.
5. Right-click the Trash item.

**Expected:**
- Steps 1 and 5: the menu has no Undo entry.
- Step 2: both files are back in their folder and the Trash is empty.
- Step 3: a notification says that nothing was restored. The new file is unchanged, the old one stays in the Trash, and Undo is still in the menu.
- Step 4: the old file is back.

**Verification:** Home trash directory and file contents; the menu entries by keyboard navigation

**Automated:** tests/appium/test_13_trash.py::test_trash_menu_undoes_the_last_drop; tests/integration/test_trash_undo.cpp (several drops, replaced files, missing or replaced folder, permissions, unreachable volume, menu texts)

---

## TC CTX-014: Window Actions in the App Menu

**Precondition:** One window of an app; two virtual desktops for steps 3-4, two activities for step 5.

**Steps:**
1. Right-click the item, choose More > Minimize, then again; repeat with Maximize, Keep Above Others, Fullscreen, No Titlebar and Frame.
2. Choose More > Move and More > Resize, move the pointer and click.
3. Choose Move to Desktop > the other desktop, then Move To Current Desktop.
4. Choose Move to Desktop > All Desktops, then New Desktop.
5. Choose Show in Activities > All Activities, then one activity.

**Expected:**
- Each entry changes the window like the same entry of Plasma's task manager; checked entries show the present state.
- Move to Desktop needs more than one desktop, Show in Activities more than one running activity.
- New Desktop makes one desktop and moves all windows of the item there.
- For a group, an activity is added to or removed from each window; its other activities stay.
- A window of the app that opens while the menu is open is left alone, also by Close.
- No Titlebar and Frame and Hide from Screencast are missing on a Plasma that cannot do them.

**Verification:** KWin window state
**Automated:** tests/appium/test_04_context_menu.py::test_ctx014_more_menu_changes_the_window (Minimize, Maximize); tests/kwin/test_grouped_activation.cpp [context-menu] (New Desktop, windows opened later); tests/unit/test_window_actions.cpp (activities); the rest is manual.

---

## TC CTX-015: Windows of a Group

**Precondition:** Two or more windows of one app; one minimized.

**Steps:**
1. Right-click the grouped item.
2. Choose a window; repeat with the minimized one.
3. Open eight or more windows and open the menu again.

**Expected:**
- "Windows" lists every title; the active one is bold, a minimized one says so. The chosen window gets the focus.
- From eight windows on, the list shows five and a submenu holds the others.

**Verification:** KWin active window, screenshot
**Automated:** tests/appium/test_04_context_menu.py::test_ctx015_group_menu_activates_the_chosen_window; tests/kwin/test_grouped_activation.cpp [context-menu]

---

## TC CTX-016: Recent Files

**Precondition:** `kactivitymanagerd` runs. Open several files with Kate, then delete one.

**Steps:**
1. Right-click Kate, with and without a window.
2. Choose a file.
3. Open the menu, delete the first file, then choose it.
4. Put a file on a mount that stops answering into the history; open the menu twice, then choose the file.
5. Choose Forget Recent Files.
6. Set System Settings > Recent Files to remember nothing and open the menu.

**Expected:**
- The five files used last are listed, newest first, without the deleted one. The menu opens as fast as without them.
- The file opens in the app. For the file deleted in step 3 a notification says that it no longer exists.
- The dead mount delays the first menu by about 50 ms and the next ones not at all; the dock keeps working, and a notification reports that the drive does not respond.
- "Forget Recent Downloads" (all listed files are downloads) keeps the other entries of the app.
- After step 5, and in step 6, there is no Recent Files section.

**Verification:** screenshot, KWin window list
**Automated:** tests/unit/test_recent_files.cpp (order, limit, deleted files, privacy setting); the rest is manual.

---

## TC CTX-017: The Menu Follows Its Settings
**Precondition:** Kate runs with two windows and has recent files. Set the menu in Settings > Right-Click Menu.

**Steps:**
1. Turn each group off in turn and open the menu of Kate.
2. Move a group to the top; put Maximize into the menu itself; list two recent files.
3. Add an entry with the command `sh -c 'echo "$0 $1" > /tmp/ids' {app} {pid}`, one that starts an app, and one with a program that does not exist. Choose each. Open the menu of an app without a window.
4. Choose each card of "Start from".
5. Turn every group off.

**Expected:**
- The menu has what the page shows, with the same titles and separators; never two separators in a row, none first or last.
- Without the Recent Files group the activity history is not read; without Sound the audio streams are not looked up.
- The first entry writes `org.kde.kate` and the process ID; it is missing for an app without a window. The missing program is reported by a notification.
- Close the first of two windows while the menu is open, then choose the entry with the process ID: nothing starts and a notification says so.
- With every group off the menu still has the name of the app and Krema Settings....
- The menus of the Trash and of empty dock space do not change.

**Verification:** screenshot, content of the file
**Automated:** tests/unit/test_menu_layout.cpp (order, presets, storage, tokens); tests/integration/test_launcher_entry.cpp [menu-layout] (real menu, own entry); the rest is manual.
