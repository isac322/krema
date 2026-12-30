# App Menu

## Features
- app-menu-button: optional dock button, off by default, at the start or end of the dock
- app-menu-popup: searchable, categorized list of the installed applications
- app-menu-keyboard: full use without a pointer
- app-menu-pin: pin and unpin applications from the menu

## Affected Files
- src/qml/main.qml
- src/qml/AppMenuButton.qml
- src/qml/DockCell.qml
- src/qml/AppMenuPopup.qml
- src/shell/dockpopup.h
- src/shell/dockpopup.cpp
- src/shell/appmenucontroller.h
- src/shell/appmenucontroller.cpp
- src/shell/dockshell.h
- src/shell/dockshell.cpp
- src/models/appmenumodel.h
- src/models/appmenumodel.cpp
- src/models/desktopactions.h
- src/models/desktopactions.cpp
- src/models/dockactions.h
- src/models/dockactions.cpp
- src/models/dockcontextmenu.h
- src/models/dockcontextmenu.cpp
- src/utils/popupplacement.h
- src/app/application.cpp
- src/config/krema.kcfg

The settings are covered by SET-031 in 06-settings.md. All cases assume
`AppMenuEnabled=true`.

---

## TC MENU-001: Open, search and launch

**Steps:**
1. Click the app menu button.
2. Type part of an application's name.
3. Press Return.

**Expected:**
- The menu opens with the search field focused; typing filters at once.
- The first match is selected; Return launches it, closes the menu and the
  launched window becomes active.

**Automated:** `tests/appium/test_13_app_menu.py::test_menu001_click_search_and_launch`;
filtering, ranking and categories: `tests/unit/test_app_menu_model.cpp`.

---

## TC MENU-002: Dismiss

**Precondition:** An application window is active.

**Steps:**
1. Open the menu, type a search, press Escape twice.
2. Open the menu, click the button again.
3. Open the menu, click another window.
4. Open the menu, right-click its button and choose "Settings...". Hold the right
   button for about 0.1 s, and try slightly different times.
5. Open the menu, click a task in the dock, holding the button for a moment.
6. Open and close the menu again within a few milliseconds, many times. Then close
   it and toggle it an odd number of times just as it disappears.
7. With a dock on each of two outputs, open one menu and press the other dock.
8. Press the menu button, slide onto a task while holding, release. Do it with the
   menu closed and with the menu open.
9. Open the menu from a zoomed icon, click a window just above the panel where the
   menu does not cover it.
10. Type a search, close the menu with its shortcut and open it again at once.

**Expected:**
- The first Escape clears the search, the second closes the menu.
- Each way closes the menu. After 1 and 2 the previous window is active again.
- In 4 the dock's menu stays usable by mouse and keyboard and Settings opens.
- In 5 the task is activated as well. The space above the panel that zoomed
  icons used belongs to the windows below again.
- In 6 the previous window is active and no menu surface is left each time. After an
  odd number of toggles the menu is open and stays open. The dock keeps responding.
- In 7 the menu closes; pressing the other dock's button moves it there.
- In 8 only the menu opens or closes; the task is neither activated nor dragged.
- In 9 the menu closes and the window gets the click.
- In 10 the search is empty and the first application selected.

**Automated:** `tests/appium/test_13_app_menu.py::test_menu002_dismissing_returns_focus`,
`test_menu002_dock_menu_replaces_the_app_menu`,
`test_menu002_a_held_click_on_a_task_still_activates_it`,
`test_menu002_dock_releases_its_zoom_area_after_the_menu`,
`test_menu002_quick_reopen_and_close_leaves_no_surface`,
`test_menu002_quick_toggles_end_open`,
`test_menu002_zoom_area_is_free_while_the_menu_is_open`,
`test_menu002_reopened_while_closing_starts_over`,
`test_menu002_button_press_slid_onto_a_task_does_not_activate_it`;
a press on the dock: `tests/qml/tst_dock_main.qml::test_appMenuClosesWhenTheDockIsPressed`,
`test_dockPressClosesAnotherDocksMenu`,
`test_appMenuButtonPressNeverReachesATask`.

---

## TC MENU-003: Keyboard only, pin to dock

**Steps:**
1. Press Meta+Alt+D, move to the app menu button, press Return.
2. Search for an application, press Menu, choose "Pin to Dock".
3. Press Escape twice.
4. On a machine under load, open the menu from the dock and type a name as soon as
   the menu shows. Repeat with an input method, e.g. in Hangul mode.

**Expected:**
- The button is one step beyond the task at its end of the dock; focus still
  starts on the first task.
- The application appears in the dock and in `PinnedLaunchers`; the menu stays
  open and usable until Escape.
- In 4 the search has the name. With an input method its beginning may be missing,
  but Hangul never turns into Latin letters, and Return never starts another
  application.

**Automated:** `tests/appium/test_13_app_menu.py::test_menu003_keyboard_only_pin`,
`tests/qml/tst_dock_main.qml::test_appMenuButtonByKeyboard`.

---

## TC MENU-004: Placement

**Steps:**
1. On each screen edge, with the button at the start and at the end, open the menu.

**Expected:**
- The menu is completely on the dock's output, beside the dock, centred on the
  button as far as the output allows.

**Automated:** `tests/appium/test_13_app_menu.py::test_menu004_opens_beside_the_dock_on_every_edge`,
`tests/unit/test_popup_placement.cpp`.

---

## TC MENU-005: Hiding dock

**Precondition:** Visibility mode Auto hide.

**Steps:**
1. Reveal the dock, open the menu, move the pointer into it and wait.
2. Close the menu with Escape.

**Expected:**
- The dock stays while the menu is open and hides after it closed.

**Automated:** `tests/appium/test_13_app_menu.py::test_menu005_auto_hidden_dock_stays_while_open`.

---

## TC MENU-006: The button is no task

**Expected:**
- Task indices (Meta+1..9), reordering, wheel, middle click and drops treat
  the dock as if the button were not there. It zooms with its neighbours.

**Automated:** `tests/qml/tst_dock_main.qml` (`test_appMenuButton*`).

---

## TC MENU-007: Input method

**Precondition:** A Hangul input method (kime) is active.

**Steps:**
1. Open the menu and type "계산기" and "파일".
2. While a syllable is being composed press Backspace, an arrow key, Escape, Return.
3. Click outside while composing and open the menu again.

**Expected:**
- The syllable being composed is shown and searched after every key; an
  application whose name is being typed never drops out of the list.
- The keys act as they do without composition. No text is left in 3.

**Automated:** matching: `tests/unit/test_app_menu_model.cpp`. The input method
itself is a manual check.
