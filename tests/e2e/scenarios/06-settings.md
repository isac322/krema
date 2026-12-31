# Settings UI

## Features
- settings-window: Sidebar of 10 pages (Dock Items, Size & Zoom, Position, Look, Light & Shadow, Attention & Badges, Behavior, Displays & Desktops, Window Previews, About), settings search, Exact Values inspector (Ctrl+E), undo/redo, one window per open
- settings-launch-again: Launching Krema while it runs opens or raises Settings
- settings-icons: Icon size, spacing, zoom factor as dock handles on a live stage (real wallpaper, miniature dock with real theme icons), zoom style cards, zoom animation tiles with a Custom curve editor for zoom-in/zoom-out timing and the follow delay
- settings-layout: Screen edge picked on the stage, floating, effective per-screen Floating state, floating margin handle, gap reference (screen edge or panels), corner radius
- settings-visual-pickers: Card pickers (ChoiceCard) and screen edge radios that work by mouse, keyboard, and AT-SPI
- settings-click-actions: Independent single and grouped left-click choices
- settings-click-persistence: Six policy pairs apply live, save, and restore
- settings-behavior: Visibility mode cards, reservation, dodge and delay controls, reveal trigger (screen edge or dock position), showing the hidden dock when an app calls or a window is minimized
- settings-monitors: Monitor mode cards, selected display switches and temporary fallback, follow trigger, screen transition, virtual desktop display mode (Displays & Desktops page)
- settings-reserve-screen-space: Independent Always Visible reservation switch applies to maximized windows live and persists
- settings-dock-items: One page arranges the pinned apps, the Trash, the app menu button, recent apps, players and dividers
- settings-separate-launchers: Optional pinned/running sections apply live and persist without duplicating running pinned apps
- settings-preview: Preview enable/disable, thumbnail size, media controls in previews
- settings-persist: Settings saved to KConfig and restored on restart
- settings-live-preview: Changes apply in real-time without restart
- settings-open-windows: Dots or number of open windows at the screen edge, applied live and saved
- settings-tint-color: Custom tint color selection through the Tint color swatch row
- settings-background-style: Style cards (Match Plasma, Transparent, Tinted, Acrylic, Liquid Glass) with live previews; Blur track of Acrylic
- settings-corner-shape: Round and Smooth cards, for Liquid Glass apart from the other styles
- settings-liquid-glass: Liquid Glass card, Diffusion track, note where the glass cannot refract
- settings-border: Optional panel border: None and Outline tiles, width handle on the stage, color swatches with opacity
- settings-shadow: 3D light-source scene (drag lamp, wheel height, Shift+wheel softness, drag dock elevation), real shadow on the live dock, Exact Values for every number, shadow color

## Affected Files
- src/qml/settings/SettingsPage.qml
- src/qml/settings/DesktopStage.qml
- src/qml/settings/MiniDock.qml
- src/qml/settings/AttentionIconSample.qml
- src/qml/settings/MiniDockDecorations.qml
- src/qml/settings/DecorationHandles.qml
- src/qml/settings/DecorationControls.qml
- src/qml/settings/SampleDecorations.qml
- src/qml/settings/FontList.qml
- src/qml/DecorationLayer.qml
- src/qml/decorationlayout.js
- src/config/decorations.cpp
- src/config/decorationsettings.cpp
- src/qml/settings/ShadowScene3D.qml
- src/qml/settings/ChoiceCard.qml
- src/qml/settings/SettingsGroup.qml
- src/qml/settings/SettingRow.qml
- src/qml/settings/SwitchRow.qml
- src/qml/settings/ChoiceRow.qml
- src/qml/settings/StageHandle.qml
- src/qml/settings/ValueControl.qml
- src/qml/settings/VisualTrack.qml
- src/qml/settings/Timeline.qml
- src/qml/settings/SwatchRow.qml
- src/qml/settings/ExactValuesPanel.qml
- src/qml/settings/ZoomCurveEditor.qml
- src/qml/settings/AboutPage.qml
- src/app/applanguage.h, src/app/applanguage.cpp
- src/app/restart.h, src/app/restart.cpp
- src/qml/settings/IconsPage.qml
- src/qml/settings/LayoutPage.qml
- src/qml/settings/PanelStylePage.qml
- src/qml/settings/ShadowPage.qml
- src/qml/shadowgeometry.js
- src/qml/IconShadow.qml
- src/style/iconshadow.h
- src/style/iconshadow.cpp
- src/qml/settings/AnimationsPage.qml
- src/qml/settings/MonitorsPage.qml
- src/qml/settings/BehaviorPage.qml
- src/qml/settings/ExcludedApps.qml
- src/qml/settings/ItemsPage.qml
- src/qml/settings/ItemsStage.qml
- src/qml/settings/dockitems.js
- src/qml/settings/AppPicker.qml
- src/qml/dividers.js
- src/qml/settings/PreviewPage.qml
- src/qml/MediaControls.qml
- src/qml/SettingsDialog.qml
- src/qml/main.qml
- src/qml/PanelBackground.qml
- src/qml/panelshape.js
- src/qml/shaders/corner.glsl
- src/qml/shaders/liquid_glass.glsl
- src/qml/shaders/panel_fill.frag
- src/protocols/krema-material-v1.xml
- src/shell/materialbackdrop.h
- src/shell/materialbackdrop.cpp
- src/kwin/material/*
- src/qml/ZoomAnimationProfile.qml
- src/app/application.cpp
- src/models/dockactions.h
- src/models/dockactions.cpp
- src/qml/DockItem.qml
- src/qml/DockCell.qml
- src/models/dockmodel.h
- src/models/dockmodel.cpp
- src/shell/settingswindow.h
- src/shell/settingswindow.cpp
- src/shell/settingshistory.cpp
- src/shell/dockshell.cpp
- src/shell/previewcontroller.cpp
- src/shell/dockview.h
- src/shell/dockview.cpp
- src/platform/kwinpanelwatcher.h
- src/platform/kwinpanelwatcher.cpp
- src/platform/waylanddockplatform.cpp
- src/utils/panelinset.h
- src/utils/pointerglide.h
- src/utils/pointerglide.cpp
- src/shell/multidockmanager.h
- src/shell/multidockmanager.cpp
- src/shell/outputordermonitor.h
- src/shell/outputordermonitor.cpp
- src/models/taskiconprovider.h
- src/models/taskiconprovider.cpp
- src/config/krema.kcfg
- src/config/krema.kcfgc

- src/models/notificationtracker.h
- src/models/notificationtracker.cpp
- tests/appium/test_12_notifications.py
- tests/notification/notify.py
- tests/notification/scenarios.json
- tests/notification/README.md
**Tier:** Tier 2 (Appium) for real settings controls, persistence, and KWin
effects. Tier 1 QML does not replace these settings-control and multi-dock checks.
Tier 3 reuses the Appium cases against installed packages.
The existing context-menu Settings entry, keyboard paths, and multi-monitor
lifecycle remain covered by their original cases. Click-policy, reservation,
and task-section rows check their real controls and consumer effects.

**Automation note:** General Settings and reservation tests use the keyboard
frontdoor: invoke Focus Dock, wait for KWin compositor keyboard focus, press
Shift+F10, and choose Settings. They retain their control, live-update, KConfig,
KWin geometry, and persistence checks. Pointer movement ends dock keyboard
navigation before hide/reveal checks. SET-009 explicitly retains pointer
right-click for both the Settings and Quit menu steps because keyboard reopening
while Settings is active is not portable. CTX-011 covers keyboard dock menus.
The manual scenarios below keep right-click entry to Settings. CTX-006/010/012
and SET-008's second-output reopen continue to test pointer routing. Reruns of
the migrated Settings and reservation entry paths are pending.


---

## TC SET-001: Open Settings Dialog

**Precondition:** Dock visible.
**Steps:**
1. Right-click empty dock space → dock context menu appears
2. Choose "Settings..."
3. Wait 1500ms (settings window creation)
4. Check the window list — krema window count increased
5. Check the AT-SPI tree: frame "Settings", "Search settings" field, list "Settings pages" whose items are, in order, "Dock Items", "Size & Zoom", "Position", "Look", "Light & Shadow", "Attention & Badges", "Behavior", "Displays & Desktops", "Window Previews", "About"; "Size & Zoom" is checked. The Size & Zoom page shows the "Icon size" handle and the "Zoom animation" group: the "Natural" tile is checked
6. Screenshot — verify settings dialog
7. Right-click the dock again → "Settings..." while the dialog is open
8. Check the window list — there is still exactly one settings window (it is raised, not duplicated). Run this on the oldest supported kirigami-addons (1.7.0, Debian 13 / Ubuntu 25.04) as well
9. Click "Displays & Desktops" in the sidebar — the item becomes checked and the page shows the "Monitor mode" cards. Click the checked item again — it stays checked
10. Type "corner" in "Search settings" — the list shows "Look" (matched by the "Corner radius" setting) and keeps the current page's item; clear the field and all entries return
11. Press Escape, then choose "Settings..." again — a new window opens on the Size & Zoom page

**Expected:**
- Settings dialog opens as separate window ("Settings" title, localized)
- Left sidebar: search field, then Dock Items, Size & Zoom, Position, Look, Light & Shadow, Attention & Badges, Behavior, Displays & Desktops, Window Previews, and About (Krema and KDE sections)
- Size & Zoom page shown by default
- Stage with dock handles above grouped cards of card pickers, switches, and timelines
- All controls accessible via AT-SPI (labels, sliders with Increase/Decrease, cards as radio buttons)
- The search matches page names and setting names; the selected page never disappears from the list
- Choosing "Settings..." again raises the same window; the dock stays shown while it is open
- Escape closes the window; the next open creates a fresh window

**Verification:** window list (window count +1), AT-SPI (sidebar list, handles, card pickers), screenshot
**Automated:** tests/appium/test_06_settings.py::test_set001_settings_opens_once_with_labelled_controls_and_keeps_dock_shown checks the sidebar entries in order, the Size & Zoom default, page switching (to Attention & Badges, which shows its "Attention animation" and "Looks" cards and the badges on the stage), and the single window (English session: title "Settings"; the harness image is Fedora 43 with kirigami-addons ≥ 1.8, so the kirigami-addons 1.7.0 / Debian 13 / Ubuntu 25.04 run is out of this harness's scope). A fresh window after close is checked by `test_set005_changed_settings_persist_across_restart` and `test_set008_monitor_mode_all_monitors_from_open_settings` (closed with Alt+F4). The search (step 10) and Escape (step 11) remain manual checks.

---

## TC SET-002: Change Icon Size (Live Preview)

**Precondition:** Settings dialog open, Size & Zoom page active.
**Steps:**
1. Screenshot of dock — capture baseline icon size
2. On the Size & Zoom page, find the "Icon size" handle at the dock's corner (its bubble shows a word; Exact Values shows e.g. "48 px")
3. Change icon size (e.g., increase it)
4. Wait 300ms
5. Screenshot of dock — verify icon size changed

**Expected:**
- Dock icons resize in real-time as the value changes
- No restart required
- The miniature dock on the stage resizes too; while the Icon size handle is hovered, dragged, or focused, the stage shows the value
- Zoom proportions adjust accordingly (the Parabolic zoom style keeps icons separated while scaling)

**Verification:** screenshot comparison (icon size changed)
**Automated:** tests/appium/test_06_settings.py::test_set002_icon_size_slider_resizes_dock_live_and_keeps_zoom_proportion (the Icon size control is a slider: real keyboard Right/Up, dock item width checked after every step)

---

## TC SET-003: Change Visibility Mode

**Precondition:** Settings dialog open, Behavior page.
**Steps:**
1. Current visibility mode: AlwaysVisible ("Always visible" card checked)
2. Click the "Auto hide" card in the "Visibility mode" group (or focus it with Tab and press Space)
3. Wait 500ms
4. Move mouse to center of screen (away from dock)
5. Wait for hide timer
6. Screenshot — verify dock is hidden

**Expected:**
- Only the "Auto hide" card is checked; the "Reserve screen space" switch is hidden and the Show delay and Hide delay timelines appear
- Dock hides when mouse moves away
- Visibility mode change applies immediately
- Setting persists in KConfig

**Verification:** screenshot (dock hidden)
**Automated:** tests/appium/test_06_settings.py::test_set003_auto_hide_applies_immediately_and_persists (the open Settings dialog holds the dock shown by design, see SET-008, so hiding is checked after the dialog is closed with Alt+F4, in the same krema process)

---

## TC SET-004: Change Background Style

**Precondition:** Settings dialog open, Look page.
**Steps:**
1. Screenshot of dock — capture current background
2. Click the "Acrylic" card in the "Style" group
3. Wait 500ms
4. Screenshot of dock — verify background changed
5. Drag the "Blur" track to "Clear"

**Expected:**
- Dock background changes to Acrylic: a blur with fine grain, tinted near white in a light color
  scheme and dark grey in a dark one, or with the accent color if that is chosen. Opacity (60 % by default) says how much
  of it covers what is behind; at 100 % nothing of that shows
- Change applies in real-time
- Only the "Acrylic" card is checked; each card's mini dock previews its own style
- At 0 % Opacity the panel has no color left and still blurs what is behind it, as at 1 %
- At a low Opacity the stage shows the wallpaper through the panel as blurred and as colorful as the dock does, and the
  same shadow around the panel
- Step 5: `AcrylicBlur` goes from 30 to 0. What is behind the dock gets sharper all the way, on the stage too, and is as
  sharp as beside the dock at "Clear". Only Acrylic has the track. Where KWin older than 6.6 lends its blur, the track is
  disabled and a note says so
- The blur strength in System Settings > Desktop Effects > Blur changes nothing about Acrylic, where Krema's KWin effect or
  Krema draws it. The dock with "Match Plasma" follows it, and its preview does once the settings window has the focus
  again

**Verification:** screenshot comparison (background style changed), AT-SPI (card checked state)
**Automated:** tests/appium/test_06_settings.py::test_set004_acrylic_background_applies_live (pixel oracle: the Match Plasma panel is flat, the Acrylic panel shows the acrylic shader's per-pixel noise grain over the same black background); tests/kwin/test_material.cpp for the blur at 0 %

---

## TC SET-005: Settings Persist After Restart

**Precondition:** Changed multiple settings (icon size, zoom animation preset, visibility mode, background style).
**Steps:**
1. Note current settings values
2. Close settings dialog
3. Restart krema
4. Wait 2000ms
5. Open settings dialog
6. Verify all settings match previously set values on the Size & Zoom, Behavior, and Look pages

**Expected:**
- All settings restored from KConfig
- Handles, timelines, checked cards, and switches show the saved values
- Dock appearance matches the saved settings

**Verification:** AT-SPI (control values), screenshot (visual match)
**Automated:** tests/appium/test_06_settings.py::test_set005_changed_settings_persist_across_restart
changes these settings through Settings. Before the restart it adds what the
tests of SET-018, SET-021, SET-022, SET-023, SET-030, SET-034 and SET-035 see
Krema save (`SAVED`), and checks that their pages show it too. Those tests
check that the values are still in `kremarc` once Krema has ended, and do not
open Settings again after a restart.

---

## TC SET-006: Dock Position Change

**Precondition:** Settings dialog open, Position page. Dock currently at Bottom, `Measure gap from: Panels`, with an always-visible panel reserving space on the selected edge.
**Steps:**
1. Click the top edge of the stage in the "Screen edge" group (AT-SPI: radio button "Top"; also selectable with Tab + Space/Return)
2. During the edge transition, sample the Settings window's KWin frame geometry on every event-loop turn
3. Wait 500ms
4. Screenshot — verify dock moved to top of screen

**Expected:**
- Dock repositions to top edge of screen
- Layer-shell anchor updates correctly
- The panel probe and dock never commit two positive reservations at once
- The Settings window's top inset never reaches the doubled reservation bound (`y < 140` in the 1024×768 regression session) and settles at the single reservation
- All items render correctly in new position
- The stage shows the miniature dock on the top edge and only the "Top" radio is checked

**Verification:** screenshot (dock at top), AT-SPI (radio checked state), and the separate Appium Settings-frame geometry oracle.
**Automated:** tests/appium/test_06_settings.py::test_set006_screen_edge_top_moves_dock_to_top drives the real Settings Top-edge switch and asserts `y < 140`; the primary transient probe expose-loss and maximized-consumer top-inset oracle is native `tests/kwin/test_panel_margin.cpp` `[issue-135]`, asserting `<= 72 px` and never `144 px`. The case "A turned dock keeps its depth when KWin answers in between" in the same file covers a late answer of KWin on a turn to the left and right edges and back.
---

## TC SET-007: Tint Color Selection

**Precondition:** Settings dialog open, Look page. Style set to "Tinted", panel colour "System".
**Steps:**
1. Find the "Tint color" swatch row (its swatches are radio buttons; "System" is checked)
2. Activate "More…" (or focus it and press Space). Verify a popover opens inside the window with "Saturation", "Brightness", and "Hue" sliders, and that the tint has not changed yet
3. Change the color with the arrow keys or by dragging in the field and on the hue strip: the dock follows while the popover is open
4. Press Escape: the popover closes, Settings stays open, and the color is kept
5. Screenshot — verify dock background uses new tint color

**Expected:**
- Dock background tint color changes to selected color
- Color saved to KConfig
- "More…" is checked while the color is none of the row's swatches; the style card previews use it

**Verification:** screenshot (tint color changed)
**Automated:** tests/appium/test_06_settings.py::test_set007_custom_tint_color_is_applied_and_saved (the colour is set on the popover's sliders with the keyboard; dragging in the popover remains a manual check)

---

## TC SET-008: Change Monitor Mode From Settings

**Precondition:** Two outputs, monitor mode "Primary display only", settings dialog open, Displays & Desktops page. Visibility mode "Auto hide".
**Steps:**
1. Click the "All displays" card in "Monitor mode"
2. Wait 500ms
3. Check the window list — Krema is still running and one dock window exists per output
4. Screenshot — the settings dialog is still open and docks on both outputs are shown
5. Right-click the dock on the second output → "Settings..."
6. Check the window list — there is still exactly one settings window
7. Click the "Primary display only" card, then close the settings dialog
8. Move the mouse away from the dock and wait for the hide delay

**Expected:**
- Krema does not crash (issue #16); the mode is applied immediately
- The same settings dialog stays open across the change
- Docks created by the change stay visible while the dialog is open and auto-hide after it closes
- All docks open the same settings dialog
- Each output shows its own dock (not two docks stacked on the primary output)
- Reopening Settings after switching back to "Primary display only" works
- In "Follow active display" mode with the mouse trigger, opening Settings does not move the dock to another screen (an open dialog, context menu, preview, drag or keyboard navigation holds the dock on its screen)
- In "Follow active display" mode with the mouse trigger (dialog closed), moving the pointer to the dock edge of another output moves the dock there
- The Toggle Dock / Focus Dock / Meta+N shortcuts act on the currently shown dock, not the hidden primary-screen dock
- In "Follow active display" mode, unlocking the screen brings back only the dock that was shown

**Automated:** `tests/integration/test_settings_lifecycle.cpp` (ctest `krema_integration_tests`)

**Verification:** window list (window counts), screenshot (dialog + docks)
**Automated (E2E, run with `KREMA_E2E_OUTPUT_COUNT=2 tests/appium/run-e2e.sh test_06_settings.py`):** tests/appium/test_06_settings.py::test_set008_monitor_mode_all_monitors_from_open_settings, ::test_set008_follow_active_mouse_opening_settings_keeps_dock_on_its_screen, ::test_set008_follow_active_shortcuts_act_on_the_shown_dock (Toggle Dock and Focus Dock; the dock is moved with the Focus trigger), ::test_set008_follow_active_mouse_trigger_moves_dock_to_the_pointer_screen (pointer at the second output's bottom edge), ::test_set008_follow_active_unlock_brings_back_only_the_shown_dock (the unlock signal is sent by the test). Meta+N is not checked end to end: activating entry N has no per-dock observable result and remains covered by the integration test.

The second-output reopen uses a real padding right-click and requires the
menu's x coordinate to be at least one output width (`x >= W`). SET-008's
initial and post-close Settings opens use the keyboard path described above.

---

## TC SET-009: Quit While Settings Is Open

**Precondition:** Dock visible. Run on Debian 13 or Ubuntu 25.04 as well (Qt 6.8, KF 6.13).
**Steps:**
1. Right-click empty dock space → "Settings...", then immediately right-click empty dock space → "Quit Krema"
2. Start Krema again, open "Settings...", wait until the window is drawn, then right-click empty dock space → "Quit Krema"
3. With two outputs and "Primary monitor only", start Krema again and open Settings. Disable the output with the dock (`kscreen-doctor output.NAME.disable`) and close Settings at once, before the dock appears on the other output

**Expected:**
- Krema exits normally in steps 1 and 2 (exit status 0, no crash report)
- No Settings window remains after exit
- Step 3: Krema keeps running and the dock appears on the remaining output (manual check)

**Verification:** process exit status, window list
**Automated:** tests/appium/test_06_settings.py::test_set009_quit_while_settings_is_open_exits_cleanly (retains the pointer menu for both the Settings and Quit steps; CTX-011 covers keyboard dock menus; Fedora 43 image only; the Debian 13 / Ubuntu 25.04 run is out of this harness's scope; reruns remain pending)

---

## TC SET-010: Zoom Style Cards

**Precondition:** Settings dialog open, Size & Zoom page. Dock visible with multiple items. Zoom factor > 1.0.
**Steps:**
1. Open "Fine-tune the curve" and find the "Making room" group in the AT-SPI tree
2. Verify it holds exactly two radio cards, "Parabolic - neighbors move aside" and "In place - icons overlap", and "Parabolic - neighbors move aside" is checked by default
3. Move the pointer to a middle dock item, wait 200ms, take a screenshot — neighbours are pushed aside and the dock background grows
4. Click the "In place - icons overlap" card, wait 500ms
5. Move the pointer away and back to the middle dock item, wait 200ms
6. Screenshot and AT-SPI bounding boxes — icons magnify in place without moving; bounding-box centres unchanged, magnified icons may overlap
7. Check `~/.config/kremarc` (or the cards after reopening Settings) — `ZoomStyle=1` persisted
8. Click the "Parabolic - neighbors move aside" card, verify `ZoomStyle=0` persisted (or the key is removed as the default)
9. Set the "Zoom factor" handle to 1.0 — verify these cards and the "Zoom animation" controls become disabled
10. Restore zoom factor > 1.0

**Expected:**
- Cards default to "Parabolic - neighbors move aside", exactly one card is checked, and the choice applies live without restart
- "In place - icons overlap" restores in-place zoom: icons scale in place (positions unchanged, overlap allowed)
- "Parabolic - neighbors move aside" pushes neighbours aside and grows the dock background
- Setting persists to `kremarc` as `ZoomStyle` (0 = Parabolic, 1 = In place)
- The cards and "Zoom animation" controls are disabled while zoom factor is 1.0 (no zoom to lay out); the selected zoom animation preset is preserved

**Verification:** AT-SPI (card checked/enabled state, item bounding-box centres), screenshot (Parabolic vs In place zoom), kremarc (`ZoomStyle` key)
**Automated:** tests/appium/test_06_settings.py::test_set010_zoom_style_cards_switch_zoom_live_and_persists

---

## TC SET-011: Zoom Animation Presets and Custom Timing

**Precondition:** Settings dialog open, Size & Zoom page. Dock visible with multiple items. Zoom factor > 1.0 and Zoom style set to Parabolic. Fresh configuration (no `ZoomAnimationPreset` key).
**Steps:**
1. Find the "Zoom animation" group and verify it is one row of tiles: "Natural", "Quick", "Relaxed", "Instant", and "Custom", with "Natural" checked. Hover each tile: a pointer flicks across three icons while they are zoomed; with Natural the zoom arrives 70 ms after it, with the others it stays on it.
2. Move the pointer onto a middle dock item, wait 100ms, capture a screenshot; wait another 150ms and capture again; move the pointer away and repeat. Natural accelerates then decelerates into the peak (180 ms in, 240 ms out at normal animation speed)
3. Select "Quick" and repeat the hover check: the zoom starts fast and decelerates (100 ms ease-out in both directions, the Krema 0.10 behaviour). Verify `ZoomAnimationPreset=1`
4. Select "Relaxed" (300 ms in, 400 ms out, gentle ease in and out) and then "Instant" (hover zoom snaps), checking `ZoomAnimationPreset=2` and `3`
5. Select "Custom". Verify `ZoomAnimationPreset=4` and the curve editor shows the easing curves, a motion preview, and a "Zoom in … ms, zoom out … ms" summary, then "Zoom-in duration", "Zoom-in easing", "Zoom-out duration", "Zoom-out easing", and "Follow delay" with the Natural defaults (180 ms / 240 ms, "Ease in and out", 70 ms)
6. Raise "Zoom-in duration" by two steps (10 ms each) to 200 and choose "Linear" for "Zoom-out easing". Verify `ZoomInDuration=200` and `ZoomOutEasing=0`; the easing choices are exactly "Linear", "Ease in", "Ease out", "Ease in and out", "Gentle ease in and out"
7. Hover a dock item: zoom-in and zoom-out follow the custom durations and curves without a restart
8. Select "Quick": `ZoomAnimationPreset=1`, its tile is checked, and "Natural", "Relaxed", "Instant", and "Custom" are unchecked
9. Select "Relaxed" (`ZoomAnimationPreset=2`), then "Quick" again (`ZoomAnimationPreset=1`): each time only the selected tile is checked. Select the already-checked "Quick" tile once more: it stays checked and `ZoomAnimationPreset` stays 1
10. Select "Custom" again: the custom values are unchanged
11. Click the "In place - icons overlap" zoom style card and repeat a hover check: with Quick, Relaxed or Instant the zoom stays on the pointer; with Natural it glides after it and settles within 70 ms, with Custom within the follow delay.
12. Set "Zoom factor" to 1.0 and verify the whole section is disabled; restore zoom factor > 1.0
13. Drag the zoom's mark on the top of the curve: away from the pointer's mark the bubble names the lag and the icons beside the graph show the zoom that far behind; near the pointer's mark it snaps to "With the pointer" (`ZoomFollowDelay=0`). Release: the preview plays, and the zoom arrives when the playhead passes its mark. Ctrl+Z undoes the whole drag; Home, End and the arrow keys (10 ms) move the mark The marks reach 1000 ms, and 200 ms is past the middle of the way
14. With "Custom" selected, close Settings, restart Krema, and reopen Settings. Verify "Custom" is still checked and its values are restored

**Expected:**
- Preset and custom changes apply to hover zoom immediately in both Parabolic and In place styles; durations are unscaled baselines, so Plasma animation scaling remains active and Plasma "Instant" animation speed still snaps
- Only entering and leaving the dock animate, plus the pointer glide (Natural 70 ms, Custom its follow delay)
- At a slower Plasma animation speed the tiles play the whole flick slower: the zoom still arrives at both ends
- Zoom-in and zoom-out use independent durations and easing; a 0 ms direction snaps
- "Custom" stores `ZoomAnimationPreset=4`; each preset tile stores its own value
- Tile checked state always mirrors the stored preset, including after a Custom → Quick round trip and after clicking the already-checked tile
- The section is disabled while zoom factor is 1.0
- Preset, custom durations, custom easing, and the follow delay persist across restart, also a delay at its default of 70 ms
- A `kremarc` with a Custom animation but no `ZoomFollowDelay` from an older Krema starts with a delay of 0

**Verification:** AT-SPI (tile checked/enabled state, handle and field values, easing choice), screenshot (hover transitions), `kremarc` (`ZoomAnimationPreset`, `ZoomInDuration`, `ZoomOutDuration`, `ZoomInEasing`, `ZoomOutEasing`, `ZoomFollowDelay` keys)
**Automated:** `tests/appium/test_06_settings.py::test_set011_zoom_animation_presets_and_custom_apply_and_persist` covers the Custom curve editor, preset restore with exactly one checked tile (steps 8–9, including re-clicking the checked tile), and restart; its hover check after the custom edits is only a smoke check (hover still zooms, no restart), not a timing check. `test_set011_follow_delay_drag_undo_and_restart` and `tests/qml/tst_zoom_curve_editor.qml` cover the follow delay (step 13), `tests/unit/test_settings_migration.cpp` the upgrade. `tests/qml/tst_dock_main.qml::test_customZoomTimingDrivesProductionDock` covers the custom zoom-in/zoom-out timing driving the production `main.qml` dock (step 7). `test_set001_settings_opens_once_with_labelled_controls_and_keeps_dock_shown`, `test_set005_changed_settings_persist_across_restart`, and `test_set010_zoom_style_cards_switch_zoom_live_and_persists` cover the Natural default, preset persistence, the Instant preset, and the disabled state. `tests/qml/tst_dockitem_zoom.qml::test_scaleEasesInAndSettlesBackOnExit`, `test_zeroDurationSnapsInAndOut`, `test_customInOutDurationsUseConfiguredTimelines`, `test_presetsResolveTimingAndEasing`, `test_naturalEasesInSlowerThanQuick`, `test_zeroZoomInDurationSnapsInButAnimatesOut`, and `test_inPlaceTracksPointerWithoutLag` cover timing, easing, and pointer tracking in both styles. `tests/unit/test_settings_migration.cpp` covers migrating a legacy duration to the Custom preset. The live-dock screenshot checks of the curve shape remain manual.

---

## TC SET-012: Selected Monitors, Fallback, and Shortcut Routing

**Precondition:** Three usable outputs A, B, and C, with A primary. Krema uses Auto hide. Open two windows of one app for preview checks. The two-output automation covers switches, fallback, and persistence; the three-output automation covers a subset that excludes the primary.

**Steps:**
1. Confirm "Primary display only" shows one dock on A and "All displays" shows one dock on each output. Open Settings → Displays & Desktops and record the focused Settings window.
2. Click the "Selected displays" card: A, which shows the dock now, starts selected and nothing moves. Turn C on, then B, then A off. Verify docks and their preview surfaces appear only on B and C, and `kremarc` saves `MonitorMode=3` with `SelectedOutputs` in the exact chosen order C, B.
3. Turn B off and on. Verify C's dock and preview surfaces keep their window identities. The same Settings window stays open and focused; the newly created B dock stays visible while Settings is open. Close Settings and verify both docks auto-hide normally.
4. Put the pointer on unselected A and invoke Focus Dock. Verify it targets B when compositor order is A, B, C, despite saved order C, B. Check Toggle Dock, Meta+N, and Meta+Shift+N use B. Make C primary and verify those actions target C without recreating the retained B/C dock or preview surfaces. Restore A as primary.
5. Disconnect and reconnect unselected A while B and C remain usable. Verify their retained dock and preview surfaces stay on their outputs with the same window identities.
6. Open Settings again. Disconnect B, then C. Verify one temporary dock appears on primary A, the warning appears, and saved names remain C, B. Reconnect B, then C; verify the selected subset returns and the temporary dock and warning disappear without closing Settings.
7. Disconnect C again and turn off its disconnected switch. Verify C is removed from `SelectedOutputs` and its disconnected row disappears. Reconnect C and verify it remains unselected, with no dock.
8. Click B, the last display with the dock. Verify it shakes, "The dock needs at least one display" appears, B stays checked, and `SelectedOutputs` and B's dock do not change.
9. Close Settings, quit Krema, set `SelectedOutputs` to an empty list with `MonitorMode=3` in `kremarc`, and start Krema. Verify one temporary primary dock and the warning, with an empty saved list rather than A being added. Select B: the warning clears and only B has a dock. Press Ctrl+Z: the empty selection, the temporary dock, and the warning return. Select B again.
10. Switch through the other monitor modes. Verify the selected switches and warning are hidden without clearing the saved B name. Return to Selected displays, close Settings, restart Krema, and verify mode 3, the exact B name, its dock placement, and its output-aligned preview restore.

**Expected:**
- Mode 3 selects only exact saved output names that are connected and have non-empty geometry; modes 0, 1, and 2 retain their behavior, and the default remains 0
- Primary changes and unselected topology changes preserve retained selected dock and preview surfaces
- Empty or wholly unavailable selections use one temporary primary dock without changing the saved names; a returning selected output replaces it
- The last connected display that shows the dock cannot be deselected by a click; a disconnected selection does not count as one
- Disconnected selections remain removable, and removing one prevents its dock from returning
- Selection changes preserve the shared, focused Settings window; new docks inherit its interaction lock until the dialog closes
- Shortcut order is selected primary, adopted compositor order, then saved selection order; Focus Dock on an unselected output uses the same fallback
- Mode 3 and exact selected names persist across restart; previews stay aligned with their own output

**Verification:** AT-SPI (native switches, disconnected rows, warning, focused Settings), KWin (mapped dock/preview output and window identity, keyboard focus), `kremarc` (mode and exact name list), KGlobalAccel actions, and output enable/disable or cable reconnection for topology steps.
**Automated:** `tests/appium/test_06_settings.py::test_set012_selected_monitors_toggle_keeps_settings_open` and `test_set012_selected_monitors_fallback_warns_and_keeps_saved_names[empty]` / `[disconnected]` (fallback, warning, refused last display, undo to the empty selection) and `test_set012_other_monitor_modes_keep_the_disconnected_selection` run with two outputs. `test_set012_selected_subset_preserves_docks_and_routes_shortcuts` runs with three outputs. `tests/kwin/test_selected_outputs.cpp` (ctest `krema_selected_output_tests`) covers primary changes, actual virtual-output disable/enable, retained shells, and deterministic routing; `tests/integration/test_settings_lifecycle.cpp` covers the shared Settings lifecycle. Physical cable reconnection remains a manual check.

---

## TC SET-013: Click actions apply live and persist independently

**Precondition:** Settings open on Behavior. The controls show the exact
labels `Single window click action` and `Grouped window click action`.

**Steps:**
1. Exercise all six pairs of `Activate window`/`Minimize active window` and
   `Cycle through windows`/`Show window previews`/`Minimize active window`.
2. Change both controls from their initial values and observe single and
   grouped windows without restarting.
3. Restart Krema, reopen Settings, and repeat the state checks.
4. In a two-output session, choose the `All displays` card on the Displays &
   Desktops page, recreate the second dock, return to Behavior, and verify
   the choices remain shared.

**Expected:**
- Each control applies independently and immediately.
- The saved pair survives restart and remains available to recreated docks.
- Single and grouped consumer effects match the selected pair.

**Verification:** AT-SPI choice-card checked states, `kremarc`, KWin
active/minimized state, popup state, and two-output dock state.
**Automated (Tier 2):** `tests/appium/test_06_settings.py::test_clk002_click_action_combinations_apply_live_persist_and_restore`
(six cases) and
`tests/appium/test_06_settings.py::test_clk002_all_screens_share_live_click_choices_and_recreated_dock_restores_them`
(`outputs(2)`).

Run the multi-screen cases with:
`KREMA_E2E_OUTPUT_COUNT=2 tests/appium/run-e2e.sh -m outputs`.

---

## TC SET-014: Hover controls stay independent from explicit preview

**Precondition:** Settings open on Window Previews. The controls show the exact
labels `Show window previews on hover`, `Thumbnail width`, `Hover delay`, and
`Hide delay`.

**Steps:**
1. Toggle hover previews on and off with each grouped action choice.
2. Observe which controls are enabled and change their values.
3. Close Settings, then open the popup by hover or explicit click according
   to the selected controls.

**Expected:**
- `Thumbnail width` and `Hide delay` are enabled when hover is
  enabled or the grouped action is `Show window previews`.
- `Hover delay` is enabled only when hover previews are enabled.
- Hover-off group1 still opens an explicit popup on click.
- Changed values are saved to `kremarc` and affect popup width/hide behavior
  without restarting.

**Verification:** AT-SPI control enabled state and values, `kremarc`, popup
visibility, labels, and thumbnail width. Visual thumbnail checks require
DRM/vgem capture.
**Automated (Tier 2):** `tests/appium/test_06_settings.py::test_clk011_preview_controls_follow_hover_and_explicit_group_choice`
(six cases).

---

## TC SET-015: Reserve screen space applies live and survives restart

**Precondition:** A fresh configuration, one output without another panel,
and a real fixture window maximized by KWin. Open Settings → Behavior with
visibility mode `Always visible`. Record Krema's process and the fixture
window's identity and frame geometry.

**Steps:**
1. Find the `Reserve screen space` switch. Verify it is checked by default
   and its description explains that maximized windows avoid the dock.
2. Turn it off using the actual switch. Wait for the already-maximized
   fixture's frame to reach the output edge occupied by the dock; do not
   restore/remaximize the fixture or restart Krema.
3. Turn it on. Verify the same fixture frame moves inward to leave the
   panel-bar space while the dock stays visible and the process is unchanged.
4. Turn it off again, close Settings, and restart Krema. Reopen Behavior
   and verify the switch remains off and the maximized fixture uses the
   full output. Check `ReserveScreenSpace=false` in `[General]` in `kremarc`.
5. Select `Auto hide`, then `Dodge windows`. Verify the reservation row is
   hidden in each mode, without clearing the saved value.
6. Return to `Always visible`, turn the switch on, and restart again.
   Verify the checked state and the reserved maximized geometry return.
   A missing `ReserveScreenSpace` key is valid when the default is true.

**Expected:**
- Reservation changes independently of visibility mode; turning it off
  does not hide the Always Visible dock.
- Existing maximized windows reflow in the same session for both directions
  of the toggle; restarting is needed only to check persistence.
- Auto Hide and Dodge Windows do not reserve space, regardless of the saved
  switch value.
- The switch state and observed window bounds agree after restart.

**Verification:** AT-SPI switch state/visibility, `kremarc`, process/window
identity, and KWin output/frame geometry. Record the actual frame bounds,
not only the maximize command or an exclusive-zone setter call. Screenshot
capture is supplementary; missing DRM must not skip geometry checks.
**Automated (Tier 2 native coverage):**
`tests/appium/test_06_settings.py::test_set015_reservation_switch_is_native_conditional_and_autosaves`
checks the native switch, autosave, mode-dependent row visibility, and
retained preference without restarting the process. VIS-009 maps the
maximized geometry and restart checks.

---

## TC SET-016: The divider after pinned apps applies live and persists

**Precondition:** A fresh configuration with two pinned fixture apps and
two unpinned running fixture apps. At least one pinned app is running.
Open Settings → Dock Items.

**Steps:**
1. Find the card `Divider after pinned apps`. Verify the card is off by
   default and its description states that pinned apps, including running
   ones, stay together, with unpinned running apps after the divider.
2. Turn it on using the actual card. Close Settings and read dock items
   in visual order from AT-SPI item centres.
3. Verify pinned apps form the leading section and unpinned running apps
   follow. Verify each running pinned app has one icon in its pinned slot.
   Locate the accessible separator named `Pinned and running apps separator`.
4. Reopen Settings and turn it off. Verify the separator disappears without
   losing apps or changing their pinned membership.
5. Turn it on again, close Settings, and restart Krema. Reopen Settings;
   verify the card is checked, `[General]` saves `SeparateLaunchers=true`,
   and the real dock restores its two sections.
6. Turn it off and restart again. Verify the card is unchecked and the
   ordinary free-reorder behavior returns. An absent key is valid for the
   default false value.
7. Run the pin/unpin, launch/close/group, empty-section, and drag-boundary
   checks linked from the context-menu, mouse, and drag scenarios.

**Expected:**
- The setting changes the current dock without a restart and survives one.
- Running pinned apps stay in the pinned section with one icon per app.
- The divider is shown only when separation is on and both sections contain
  items; the setting does not itself pin an unpinned app.
- With separation off, existing manual ordering remains available.

**Verification:** AT-SPI check box, ordered app names and separator role/state,
KWin fixture windows, `kremarc` membership and setting, and actual input.
Divider paint, hover movement, and hit-testing require the additional
interaction scenarios; a checked card alone is not their proof.
**Automated (Tier 2 native coverage):**
`tests/appium/test_09_task_zones.py::test_tzone001_live_toggle_orders_visible_tasks_and_persists`
checks the live card, ordered sections, saved values, and ON/OFF restarts
on top, bottom, left, and right edges.
`test_tzone002_separator_accessibility_geometry_and_single_zone_visibility`,
`test_tzone003_grouped_instances_keep_one_pinned_slot_and_close_differently`,
and `test_tzone004_pin_and_unpin_use_real_context_menu_and_preserve_membership`
map the separator and app lifecycle checks.
`test_tzone007_fresh_default_separation_is_off` checks the unchecked native
card with a fresh configuration.
The task-section checks remain geometry- and AT-SPI-focused; divider paint,
hover movement, hit-testing, preview image/RHI content, installed-package Tier
3, and drop-ghost appearance require their dedicated environments and remain
unverified here. The PREV-010 vertical fixture intentionally uses two grouped
windows for strict index/pin-transition coverage while the separate
preview-surface fix owns whole-popup/thumbnail containment for wider vertical
previews.

---

## TC SET-017: Visual pickers work from the keyboard and AT-SPI

**Precondition:** Settings dialog open on the Behavior page, keyboard focus in
the window, Orca or an AT-SPI inspector available.

**Steps:**
1. Press Tab until a "Visibility mode" card has focus. Verify the cards are
   AT-SPI radio buttons named "Always visible", "Auto hide", and "Dodge
   windows", with `checkable` and exactly one `checked`.
2. Focus "Auto hide" and press Space; focus "Dodge windows" and press Return.
   Verify each choice applies (`VisibilityMode` in `kremarc`) and only the
   chosen card is checked. Return to "Always visible".
3. Open Position. Tab to the "Screen edge" group: only the checked
   edge is a Tab stop. Press Up, then Down: the dock moves to the top and
   back to the bottom edge, and the "Top"/"Bottom" radio's checked state
   follows.
4. Open Look with Style "Tinted" and a custom panel colour. Tab to the
   "Tint color" swatch row: its swatches are radio buttons. Press Return on
   "More…": the colour popover opens with focus on "Saturation". Press Escape:
   only the popover closes.
5. Open Light & Shadow. Tab to the light position group: AT-SPI reports it
   named "Light position", and its description lists X, Y, height, and radius.
   Tab to the "Light X" handle and press Right and Shift+Right; verify the
   description and the Exact Values fields change accordingly. Tab to the
   "Panel elevation" handle over the dock and press Up, then Shift+Up; verify
   the "Panel elevation" value rises by 1 and then by 10.
6. Tab to a slider such as "Shadow intensity": its accessible name equals the
   visible label and Increase/Decrease actions change the value.

**Expected:**
- Every card picker and the screen edge picker can be operated without a
  mouse, announce their option names, and expose one checked option per group.
- Space or Return selects a card; the arrow keys pick screen edges.
- Color swatches announce the setting and its current color.
- The light source can be moved, raised, and softened, and the panel
  elevation changed, from the keyboard.

**Verification:** AT-SPI (roles, names, `checked`/`focused` states,
descriptions), `kremarc`, screenshot of the dock edge.
**Automated:** none; pointer clicks on the same cards and on the "Top" edge
radio are covered by SET-003, SET-004, SET-006, and SET-010. The keyboard
paths remain manual checks.

---

## TC SET-018: Shadow 3D light scene and exact values

**Precondition:** Settings dialog open on the Shadow page, "Enable shadow"
on, dock visible.

**Steps:**
1. Verify the stage shows the 3D scene: the real Plasma wallpaper in
   perspective, the dock with real theme icons floating above it, and a lamp.
2. Drag the lamp to the left. Verify the lamp stays under the pointer, the
   shadow cast on the wallpaper and the real dock shadow move away from the
   light, and the "Light position" description reports the new X and Y.
   Press Ctrl+Z once: the light is back where it was.
3. With the pointer over the scene, scroll up one notch: the shadow gets
   stronger. Hold Shift and scroll up: the light rises. Drag the grip on the
   lamp's stem for the same, and the ring around the lamp for softness.
4. Drag the dock's grip upward. Verify the panel elevation increases (up to 50)
   and the cast shadow moves farther from the dock. Drag it down to the end:
   the dock lies flat (0) and neither it nor the real panel casts a shadow.
   Drag the icons, or the grip at the dock's other end, upward: the icons
   leave the dock (up to 30) and cast shadows of their own shape on it, in the
   scene and on the real dock. Press Escape during a drag: the height is back.
   Choose "Transparent" on the Look page: the panel's shadow is gone from the
   real dock, the scene and the mood tiles, also with a border; the icons'
   shadows stay. The dock's grip and the "Panel elevation" field are disabled
   and say "Transparent has no panel". Choose "Tinted": the shadow is back at
   the same height.
5. Drag empty space in the scene: the view orbits within a limited angle.
   Double-click the scene: the view returns to its default angle. No shadow
   setting changes.
6. Press Ctrl+E (Exact Values). Verify the inspector lists the "Light X",
   "Light Y", "Light height", "Light radius", "Panel elevation", and "Icon
   elevation" fields with
   the values set above. Change "Light X" in its field and verify the lamp
   moves in the scene.
7. Pick the "Evening" light mood: the whole light changes as one undo step.
   A panel or icons that lie flat (0) stay flat; raised ones get the mood's
   height.
   Turn "Enable shadow" off: the lamp goes out, the controls are disabled and
   the dock shadow disappears. Click the lamp: the shadow is back.
   With "Transparent" a mood lifts the icons, also from 0, and leaves the
   panel's saved height alone.
8. Enter Light X=0, Light Y=-150, Light height=100, Panel elevation=15, and
   Light radius=5 in Exact Values. Verify the dock has continuous shadow edges.
   Repeat with high light height as a control.
9. On bottom and right docks, open a window preview with screen reservation
   and floating disabled. Increase the shadow inset while keeping the pointer
   in the preview's overlapping area. Verify the preview follows the panel;
   its newly exposed edge receives input and its transparent surroundings do
   not. The visible gap remains the requested floating padding: shadow
   overflow enlarges only the containing surface, and the preview margin uses
   the visible panel depth plus animation reserve without a shadow-only
   dead-band. If the requested gap is smaller than the outward shadow, pixels
   may be clipped at the layer-surface/output boundary; reservation and preview
   placement remain at the requested gap. Repeat with settings that constrain
   the preview surface depth, then hide the preview and verify its surface
   stops intercepting pointer input.

**Expected:**
- Scene drags, wheel input, Exact Values fields, and the real dock shadow stay
  in sync live.
- Values persist in `kremarc` (`ShadowLightX`, `ShadowLightY`,
  `ShadowLightZ`, `ShadowLightRadius`, `ShadowElevation`,
  `ShadowIconElevation`, `ShadowIntensity`).
- Low light heights retain projected shadow edges on every dock edge.
- Preview positioning stays aligned with the visible panel and requested animation reserve during shadow changes. Shadow-only changes do not move the preview or change its mask; native layer-shell surface resizes still update the preview mask and content.
  The visible gap and reservation use the requested floating padding; shadow
  overflow does not create a shadow-sized gap. If the requested gap is smaller
  than the outward shadow, pixels may be clipped at the layer-surface/output
  boundary; preview placement remains at the requested gap.

**Verification:** AT-SPI (handle values, "Light position" description, Exact
Values state), screenshot (3D scene, dock shadow), `kremarc`.
**Automated:** `qml_tst_shadow_geometry` covers low-height, extreme valid,
and high-height control projection; `qml_tst_dock_main` covers visible gap
and inward shadow reserve on all edges; `krema_preview_tests` cases
"Preview margins follow the visible panel gap and animation reserve on every
edge" and "Visible preview input follows shadow and native surface resizes"
cover live preview geometry and input masks.
`tests/appium/test_06_settings.py::test_set018_light_scene_gestures_shape_the_shadow`
covers steps 2-4 (without softness and Shift+scroll) and
`::test_set018_light_mood_and_switch_apply_live_and_persist` and
`::test_set018_light_mood_keeps_a_flat_layer_flat` step 7's moods and lamp.
`krema_icon_shadow_tests` compares the drawn icon shadows with the panel's, and
`qml_tst_dock_main` covers that they follow zoom and drag. Transparent in step 4:
`qml_tst_dock_main` (`test_transparentCastsNoPanelShadow`), `krema_panel_margin_tests`
"Transparent keeps no room for a panel shadow" and `krema_integration_tests`
"Transparent disables the panel's height handle and keeps the height". The ring,
Shift+scroll, orbiting, and the look of the scene remain manual checks.

---

## TC SET-019: Displays & Desktops follow, transition, and virtual desktop pickers

**Precondition:** Settings dialog open on the Displays & Desktops page.

**Steps:**
1. Click the "Follow active display" card. Verify the "Follow trigger" radio
   buttons ("Mouse position", "Active window focus", "Composite (focus +
   mouse)") and the "Screen transition" cards ("Fade", "Slide", "Instant")
   appear.
2. Select "Mouse position" and "Slide". Verify `FollowActiveTrigger=0`
   and `ScreenTransition=1` in `kremarc`, and only those options are checked.
3. Click "Primary display only". Verify the follow trigger and transition
   controls are hidden.
4. In the "Display mode" group, click "Dim other desktops". Verify the "Other
   desktop opacity" track appears and dragging it changes the opacity of
   icons for windows on other virtual desktops.
5. Click "Current desktop only", then "Show all windows". Verify the track hides and the dock content follows each mode.

**Expected:**
- Each card group has exactly one checked card and applies live.
- Conditional controls appear only for the mode they belong to.
- Card previews animate only while the page is shown.

**Verification:** AT-SPI (checked state, control visibility), `kremarc`,
dock item opacity/visibility.
**Automated:** `tests/appium/test_06_settings.py::test_set019_display_and_desktop_options_are_conditional_and_autosave`
covers the pickers, their visibility, and saving; the opacity drag and the dock
content per mode remain manual checks. Monitor mode cards and the selected
monitor switches are also covered by SET-008 and SET-012.

---

## TC SET-020: Floating margin sets the floating gap live and persists

**Precondition:** A fresh configuration (no `FloatingMargin` key), one
output without another panel, visibility mode `Always visible`, `Reserve
screen space` on, `Floating` on. A real fixture window maximized by KWin.
Open Settings → Position. Record Krema's process and the fixture
window's identity and frame geometry.

**Steps:**
1. Find the "Floating margin" handle under the "Floating" switch. Verify it
   is an AT-SPI slider named "Floating margin", enabled, with value 8
   (Exact Values shows "8 px").
2. Focus it and press Shift+arrow in the direction that grows it (ten 1 px steps). Verify the value reads 18,
   `FloatingMargin=18` is saved in `[General]` in `kremarc`, the gap between
   the dock panel and the screen edge widens, and the already-maximized
   fixture's frame moves inward by exactly 10 px at the dock edge (the
   reserved strip is the panel bar plus the margin). Do not
   restore/remaximize the fixture or restart Krema.
3. Press Home and End. Verify the handle stops at 1 and 128 px and the
   reserved strip follows; return to 18.
4. Repeat steps 2–3 on the top, left, and right edges using the "Screen
   edge" picker. Before each repetition, press Home and then the growing arrow seven
   times to restore 8 px, and record the new edge's fixture frame as the
   baseline, so step 2 again measures 8 → 18 px.
5. Turn "Floating" off. Verify the effective per-screen Floating state
   makes the visible gap 0 (the dock sits flush against the screen edge),
   the reserved strip shrinks by the full margin, and `FloatingMargin` stays
   18. Turn "Floating" on again and verify the 18 px gap and reserved strip
   return.
6. Select `Auto hide`, then `Dodge windows`, close Settings, and move the
   pointer away. Verify the dock hides fully past the screen edge; reveal it
   from the edge and verify it rests at the 18 px gap. Hovering inside the
   gap and over the panel hits the dock; the input region matches the
   visible panel and the margin, not the empty space beside the panel.
7. Return to `Always visible`, close Settings, and restart Krema. Verify the
   slider shows 18 px and the maximized fixture keeps the 18 px reserved
   strip.
8. With a Plasma panel already reserving the dock's edge, verify the dock
   rests next to that panel and the margin is the distance from the panel,
   not from the screen edge (the default "Measure gap from: Panels";
   SET-021 covers the reference choice). A panel on another edge must not
   change the normal edge gap; SET-021 covers the same-edge panel matrix.

**Expected:**
- The gap follows the handle immediately on all four edges, from 1 to 128 px
  (default 8, the previous fixed gap); no restart is needed.
- With reservation on, the reserved strip is the panel bar plus the requested
  floating margin, and existing maximized windows reflow live. Shadow overflow
  does not add a shadow-sized gap or reservation; it enlarges only the
  containing surface.
- With "Floating" off, the effective per-screen Floating state makes the
  visible gap 0 whatever the configured global margin (the dock is flush with
  its reference); the handle is disabled but keeps its value.
- Auto Hide and Dodge Windows hide the dock completely and reveal it at the
  configured gap.
- The configured global margin persists in `kremarc` as `FloatingMargin` and
  survives restart.

**Verification:** AT-SPI (handle name, value, enabled state),
KWin (maximized frame and work area against the full output), `kremarc`
(`FloatingMargin`), process identity, screenshot of the dock gap when DRM
capture is available.
**Automated (Tier 2):**
`tests/appium/test_08_reservation.py::test_vis009_live_floating_margin_update_maximized_consumer`
covers steps 1, 2, 4, 5, and 7 on all four edges: the fresh 8 px default,
a keyboard step to 18 px with autosave, the maximized fixture's reserved
strip growing by exactly 10 px, the disabled slider and full-margin
shrink with Floating off, the retained value, live application, and the
restored reserved strip after restart. Its shadow checks keep the visible gap
unchanged while shadow containment enlarges the surface.
`tests/unit/test_surface_geometry.cpp` covers the panel-bar and surface
heights for non-default margins.
`tests/kwin/test_panel_margin.cpp` (ctest `krema_panel_margin_tests`, test case `"Floating margin animates the native dock bar on every edge"` `[panel-margin][motion]`) covers the actual KWin global-coordinate dock-bar motion on all four edges: it samples an intermediate 8 px → 48 px change, reverses to 8 px, verifies native bar containment while the allocation envelope grows, observes envelope release after reversal, and requires final convergence. It exercises the native dock bar, not a genuine Plasma panel.
`tests/appium/test_08_reservation.py::test_set021_floating_margin_reference_choice_autosaves_live_and_persists`
covers the End key reaching the 128 px maximum and its reserved strip on the
bottom edge. Step 3's Home key and steps 6 and 8 remain manual checks.

---

## TC SET-021: Floating gap reference measures from panels or the screen edge

**Precondition:** A fresh configuration (no `FloatingMarginReference` or
`FloatingMargin` key), one output, visibility mode `Always visible`,
`Reserve screen space` on, `Floating` on. A real fixture window maximized by
KWin. Open Settings → Position. Record Krema's process and the
fixture window's identity and frame geometry.

**Steps:**
1. Find the "Measure gap from" row next to the "Floating" switch and the
   "Floating margin" handle. Verify the "Measure gap from" choice row is
   enabled, showing "Panels", with the choices "Screen edge" and "Panels".
2. With no Plasma panel on the output, select "Screen edge". Verify
   `FloatingMarginReference=0` is saved in `[General]` in `kremarc`
   immediately, Krema keeps its process, and the dock and the maximized
   fixture's reserved strip do not move: with no panel, Panels is the same
   as the screen edge.
3. Turn "Floating" off. Verify the "Measure gap from" row stays enabled
   while the "Floating margin" handle is disabled. Select "Panels" and
   verify `FloatingMarginReference` returns to the default (`1` or no key).
   Turn "Floating" on again.
4. Press End on the "Floating margin" handle. Verify it reads 128 px,
   `FloatingMargin=128` is saved, and the reserved strip grows by exactly
   120 px from the 8 px default.
5. Select "Screen edge" again, close Settings, and restart Krema. Reopen
   Settings → Position and verify the row shows "Screen edge" and
   the reserved strip is unchanged from before the restart.
6. Add an always-visible Plasma panel (visibility "Always visible", so it reserves space) on the dock's edge. With "Panels", verify the dock rests the margin in px beyond the panel's inner edge (the side facing the screen centre) and the change applies live when the panel is added, resized, or removed. Turn "Floating" off and verify the dock follows the visible same-edge panel surface flush to its inner edge. Resize the visible panel through 48 px → 72 px → 48 px and verify the dock follows each depth update. Select "Screen edge" and verify the dock moves back to the margin from the screen edge, overlapping the panel area. Then reveal a Dodge/Auto-hide panel with no exclusive zone and verify its visible edge-touching frame is followed.
7. Put the panel into "Auto hide" or "Dodge windows" and exercise both its hidden and revealed states. With "Panels", verify a hidden panel frame is ignored and the dock returns to the screen-edge reference; when the panel is visible again, its edge-touching frame is followed. Interrupt a hide/reveal or resize transition and verify the dock settles at the current visible panel depth without a stale gap or overlap. For a visible panel that reserves no exclusive zone, apply the same visible-frame rule.
8. Run Krema where KWin scripting is unavailable (for example, the KWin Scripting D-Bus interface is missing). Verify that with "Panels" the dock falls back to the screen edge and Settings still works.

**Expected:**
- "Panels" is the default; with no visible same-edge panel surface, it places the dock exactly as "Screen edge" does.
- With an always-visible panel on the same edge, the gap is measured from the panel's inner edge; a visible edge-touching panel frame also contributes when its exclusive zone is zero.
- Hidden auto-hide and dodge panel frames are ignored; when such a panel is visible, its same-edge frame is followed.
- The choice applies live without restarting Krema, also while "Floating" is off, and persists in `kremarc` as `FloatingMarginReference`.
- Panel-depth changes animate the displayed dock edge distance while the native allocation envelope remains sufficient for the transition; previews follow the displayed depth.
- With "Panels" beside a panel, nothing of Krema takes input over the panel.
- In Auto hide and Dodge the hidden dock is revealed from the outer screen edge by default, or from the panel's inner edge with Reveal trigger set to "Dock position" (SET-023).
- "Screen edge" is the v0.12.0 placement: in Always visible, with or without "Reserve screen space", KWin's layer-shell order still decides, so next to a full-width panel that started first the dock rests on that panel's reserved space and the tile says "Shares the edge with panels". In Auto hide and Dodge windows the dock overlaps the panel and the tile says "Ignores panels".
- Without KWin scripting the dock uses the screen edge.

**Verification:** AT-SPI (row name, current choice, enabled state),
`kremarc` (`FloatingMarginReference`, `FloatingMargin`), KWin (maximized
frame and work area against the full output, panel visibility and frame
geometry, dock input region, and preview position), process identity,
and screenshot of the dock beside the Plasma panel when DRM capture is
available.
**Automated (Tier 2):**
`tests/appium/test_08_reservation.py::test_set021_floating_margin_reference_choice_autosaves_live_and_persists`
covers steps 1–5 on the bottom edge.
`tests/kwin/test_panel_margin.cpp` (ctest `krema_panel_margin_tests`)
covers steps 6 and 7 on the bottom edge with a stand-in panel process (a
500x60 `dock` layer surface reserving 44 px, like a floating Plasma panel)
started both before and after Krema: with "Panels" the dock bar rests the
margin beyond the panel surface, live margin changes follow, the panel is
not pushed, KWin's MaximizeArea ends above the dock bar, and the dock's
input region leaves the panel band below it click-through; "Screen edge"
returns to the margin from the screen edge. The no-reservation stand-in
also covers the visible edge-touching zero-zone contract natively: it asserts
`panelDockGap=8` while `reservationCoversDock` remains true. Genuine Plasma
hidden/dodge events remain separate manual/video checks below.
The same suite's "Panels mode uses same-edge panels and screen
references across all dock edges" case covers the 4×4 native panel matrix, so
unrelated panel edges do not change the normal edge gap. Resizing a real
Plasma panel, "Floating" off beside a panel, and step 8 (no KWin scripting)
remain manual checks. The source-built KWin E2E runs on a virtual compositor;
it does not reproduce the user's physical desktop.

**Manual:** In a genuine Plasma 6 session, repeat the panel cases with
"Floating" off and panel heights 48 px → 72 px → 48 px on Top, Bottom,
Left, and Right. Exercise Dodge/Auto-hide hide and reveal, including an
interrupted hide/reveal or resize transition. Observe the dock's displayed
edge, the maximized window's work area and frame, panel click delivery, and
an open preview while the panel depth changes. The native stand-in panel
tests above do not provide this genuine-Plasma evidence.

---

## TC SET-022: Place and look of the badges around an icon

**Precondition:** Fresh configuration, a running app, Settings open on Attention & Badges.

**Steps:**
1. Search for "badge position", "speaker", "running indicator" and "percent"; Attention & Badges stays listed.
2. On the stage, drag the notification badge to the lower right corner. The slots light up during the drag.
3. Drag it far off the icon, click "Show Notification badge", and press Ctrl+Z three times.
4. Select the badge; press Down, Home and Delete, then show it again.
5. Choose the look "Large", then "Krema".
6. Choose the style "Dot", then "Number" with the background "Pill"; pick `#1080ff` as the background color.
7. Restart Krema.
8. Start Krema with `BadgePosition`, `BadgeDisplayMode`, `BadgeUseAccentColor` and `BadgeCustomColor` of an older release and an invalid `StatusDecoration`.

**Expected:**
- The dock follows the drag. A drop saves `BadgeDecoration=slot=bottom-right`; far off the icon the badge is hidden, and it returns to the place it was taken from
- Each gesture is one undo step; arrow keys move the badge, Home lets it follow the screen edge, Delete hides it
- "Krema" is the default look and stores nothing
- Only backgrounds that fit the style are offered; text stays readable on every background unless its color was chosen
- Decorations in one slot stand side by side, on every screen edge, icon size and zoom
- The look survives a restart; settings of an older release keep their look, and invalid entries become defaults

**Verification:** AT-SPI (selection, buttons), `kremarc`, a changed process identity after restart
**Automated:** `tests/appium/test_06_settings.py::test_set022_badges_move_hide_and_come_back`, `::test_set022_badge_look_applies_and_persists`, `::test_set022_older_and_invalid_settings_are_converted`; `tests/qml/tst_decorations.qml` (every slot, all in one slot, contrast, drag, keyboard); `tests/unit/test_decorations.cpp` (stored form, migration)

---

## TC SET-023: Reveal trigger chooses where a hidden dock beside a panel is revealed

**Precondition:** A fresh configuration (no `RevealTriggerLocation` key), one
output, visibility mode `Always visible`, "Measure gap from" set to "Panels".
Open Settings → Behavior. Record Krema's process.

**Steps:**
1. In "Always visible", verify there is no "Reveal trigger" row.
2. Select "Dodge windows", then "Auto hide". In both, verify a choice row
   named "Reveal trigger" appears below "Hide delay", enabled, showing
   "Screen edge".
3. Open the row. Verify the choices are exactly "Screen edge" and "Dock
   position", in that order. Select "Dock position" and verify
   `RevealTriggerLocation=1` is saved in `[General]` in `kremarc`
   immediately and Krema keeps its process.
4. Select "Always visible". Verify the row disappears and
   `RevealTriggerLocation=1` stays saved.
5. Close Settings and restart Krema. Reopen Settings → Behavior, select
   "Auto hide" and verify the row shows "Dock position".
6. Add an always-visible Plasma panel (it reserves space) on the dock's edge
   and set "Reveal trigger" back to "Screen edge", "Auto hide". With the
   dock hidden, move the pointer onto the panel away from the screen edge:
   the dock stays hidden and the panel takes clicks. Push the pointer
   against the outer screen edge over the panel: the dock is revealed while
   a click there still reaches the panel. Move up across the panel onto the
   dock: the dock stays shown, also with "Hide delay" at 0 ms.
7. Select "Dock position". With the dock hidden, push the pointer against
   the outer screen edge: the dock stays hidden. Move the pointer to the
   panel's inner edge (the side facing the screen centre): the dock is
   revealed.
8. Run without KWin scripting (for example, the KWin Scripting D-Bus
   interface is missing). Verify panel-relative placement is unavailable and
   both reveal choices use the dock surface's screen-edge strip.

**Expected:**
- The row is shown only in "Auto hide" and "Dodge windows"; "Screen edge"
  is the default.
- The choice applies live without restarting Krema and persists in
  `kremarc` as `RevealTriggerLocation`.
- With "Screen edge", the outer screen edge reveals the dock even where an
  always-visible panel occupies it, and Krema never takes the panel's
  input. With "Dock position", only the strip past the panel reveals it.
- Without a panel on the dock's edge both choices behave the same: the
  reveal strip is at the screen edge.

**Verification:** AT-SPI (row presence, name, choices, current choice),
`kremarc` (`RevealTriggerLocation`), process identity, KWin (pointer
position), panel click delivery, dock visibility.
**Automated (Tier 2):**
`tests/appium/test_06_settings.py::test_set023_reveal_trigger_choice_is_conditional_autosaves_live_and_persists`
covers steps 1–5. `tests/kwin/test_panel_margin.cpp` (ctest
`krema_panel_margin_tests`) covers steps 6 and 7 on the bottom edge with a
stand-in panel process that logs the clicks it receives and real pointer
motion and clicks through KWin's fake-input protocol: with "Screen edge" the
hidden dock's input region shrinks to a 1x1 placeholder, the panel band does
not reveal it, the outer screen edge does, both panel clicks reach the
panel, and the dock stays shown after the move onto it; with "Dock
position" the screen edge does not reveal it and the inner-edge strip does.
The 0 ms "Hide delay" crossing and step 8 remain manual checks.

---

## TC SET-024: External notification watcher lifecycle

**Preconditions:** A fresh configuration, a running test window titled
`Alpha`, and the private Appium session D-Bus. The E2E test launches the
test-owned `tests/notification/notify.py serve` process, which owns
`org.freedesktop.Notifications` and forwards watcher calls to Krema's
`/NotificationWatcher`; no Plasma notification server is required.

**Steps:**
1. Start Krema and wait for the `Alpha` dock item.
2. Use the external stimulus to send two persistent notifications with the
   test window's desktop entry and unique run markers.
3. Verify the `Alpha` dock item's AT-SPI description reports `2 notifications`.
4. Close the first ID through the external stimulus and verify the
   description reports `1 notification`; close the second ID and verify the
   notification count is absent.
5. Stop and restart the test-owned notification server. Verify a new
   notification reaches the `Alpha` dock item, then close it.
6. While that restarted server is still running with D-Bus name replacement
   allowed, start a replacement server with `--replace-existing`. Verify the
   real `org.freedesktop.Notifications` `NameOwnerChanged` transition has
   non-empty old and new owners, the replacement receives exactly one watcher
   registration, and its notification reaches the `Alpha` dock item. Close it.
7. With real SNI `NeedsAttention` active, use the native QA config writer to
   set DND `Until` 30 days ahead. Observe tracker activation, then rewrite to a
   short deadline and observe real wall-clock expiry and resumed attention.
   Do not advance or fake the clock. Return the SNI item to `Active`.
8. Pin a `discord.desktop` launcher and open a `discord` test window. Host a
   chat-app StatusNotifierItem with Id `discord_status_icon_1`. Set a red
   top-right tray badge and verify `Unread messages`. Send a notification with
   desktop entry `discord` and verify `1 notification`. Time the popup out
   (`NotificationClosed` reason 1 only, as Plasma does) and verify the count
   stays. Return the tray icon to rest and verify the count and unread state
   clear.
9. Pin a `webcord.desktop` launcher with no window. Host a StatusNotifierItem
   with Id `WebCord_status_icon_1` and set its tooltip to
   `WebCord - 4 mentions`; verify `4 notifications`. Set the tooltip back to
   `WebCord` and verify the badge clears.
10. Pin a `mattermost.desktop` launcher and open a `mattermost` window. Host a
    StatusNotifierItem with Id `mattermost`. Set a red lower-right tray badge and
    verify `Mention notification`; send a `mattermost` notification and verify
    `1 notification`; time the popup out and verify the count stays. Switch the
    tray badge to blue (unread only) and verify the count clears while
    `Unread messages` remains; return the tray icon to rest and verify both clear.
11. Pin an `org.telegram.desktop.desktop` launcher with no window. Host a
    StatusNotifierItem with the updater-style Id
    `org.telegram.desktop._<32 hex>`. Set its tooltip to `Telegram (6)` and
    verify `6 notifications`. With tooltip `Telegram`, set icon name
    `…-attention-symbolic` and verify `Mention notification`, then
    `…-mute-symbolic` and verify `Unread messages`, then `…-panel` and verify
    the badge clears. Open a window titled `Telegram (3)` and verify
    `3 notifications`; close it and verify the count clears.
12. Pin an `io.element.Element.desktop` launcher with no window. Host a
    StatusNotifierItem with Id `element-desktop`. Set tooltip
    `Element [offline] [5] | #room` and verify `5 notifications`; set
    `Element * | #room` and verify `Unread messages`; set `Element | #room`
    with a red top-right icon and verify the badge clears.
13. Pin an `org.ferdium.Ferdium.desktop` launcher and let the stimulus own
    `org.ferdium.Ferdium`. Set indirect 2 and verify `Unread messages`; set
    direct 3 and verify `3 notifications`; send an `org.ferdium.ferdium`
    notification, set both counters to 0, and verify the badge and popup
    count clear.

**Expected Result:**
- A real external `Notify` reaches the running Krema watcher and increments
  the matching dock item's notification count.
- External `CloseNotification` decrements and then clears that count.
- A timed-out Discord popup stays counted while the Discord tray icon shows
  unread, and the count clears as soon as the tray icon returns to rest.
- A WebCord tray tooltip mention count drives the pinned launcher's badge
  without any window, and clears with the tooltip.
- Mattermost keeps a timed-out mention popup counted while its tray shows a
  mention, and drops the count once only unread channels remain.
- Telegram's tray tooltip count reaches the launcher without a window, active
  and muted tray icons map to mention and unread, and a `Telegram (N)` window
  title serves as the count fallback.
- Element's tray tooltip drives highlight and unread state without a window,
  and red icon art alone never shows a mention.
- Ferdium's D-Bus counters drive the badge, and reading direct messages
  clears Ferdium's popup count.
- The owner handover has one non-empty old owner and one non-empty new owner;
  the replacement server re-registers once, and its notification is visible.
- A 30-day DND deadline is accepted and safely armed by the Qt integration
  path; the capture demonstrates only the subsequent real short-deadline
  rewrite and expiry, not 30 days of elapsed time.
- Animation pixels are not part of this deterministic gate.
- Portal forwarding and Jobs consumption are not inferred by this scenario;
  see `tests/notification/scenarios.json` for their explicit limitations.

**Verification:** AT-SPI dock description, real session D-Bus notification IDs,
owner-transition and watcher-registration records, DND tracker log transitions,
and the recorded notification lifecycle.
The real-video owner-handover and DND rewrite evidence is produced by
`tests/appium/record_notifications.py`. Its native
`krema_notification_config_writer` uses typed `QDateTime` writes with
`KConfig::Notify`, sync, and a blocking same-connection D-Bus daemon round
trip; no private notification signal is synthesized. The 30-day timer-arm
old-fail/new-pass guarantee belongs to the Qt 6.8 integration gate, not to
waiting days or merely observing active DND on a newer Qt.

**Regression tier:** The optional
`tests/appium/notification_cleanup_probe.py` plugin exercises current-code
acquisition and teardown failures: real kded module rejection during SNI
setup, missing DND writer, invalid diagnostic config bytes, kded wait timeout,
original scenario failure, and event-artifact write failure. It must verify
resource release, later cleanup and metadata writes, honest failed recording
metadata, and preservation of the exact original exception. Load it explicitly with
`-p notification_cleanup_probe`; it is not part of default collection or CI.
Old/new source-comparison probes remain throwaway merge-evidence artifacts.


**Automated:** `tests/appium/test_12_notifications.py::test_not001_external_watcher_badge_close`
uses `tests/notification/notify.py` for external `Notify`/`CloseNotification`,
and `tests/appium/test_12_notifications.py::test_not002_slack_sni_chat_badge_lifecycle`
verifies Slack `StatusNotifierItem` (`IconPixmap` + `ToolTip`) rest/unread/highlight/read-clear
badge synchronization and desktop toast `Notify` count suppression in a running KWin session.
`test_not003_discord_keeps_expired_popup_count_until_read`,
`test_not004_webcord_tray_tooltip_mentions_without_window`,
`test_not005_mattermost_mention_count_clears_when_mentions_are_read`,
`test_not006_telegram_tray_states_and_title_count`,
`test_not007_element_tray_tooltip_states_without_window`, and
`test_not008_ferdium_dbus_counters_drive_badge_and_clear_popups` cover steps 8
to 13.
SNI, Unity, DND, portal, and Jobs protocol coverage remains in the wire-level
notification catalog; no animation pixel assertion is required here.
`tests/integration/test_notification_tracker.cpp` (`krema_notification_tracker_tests`)
and `tests/qml/tst_dockitem_indicators.qml` (`qml_tst_dockitem_indicators`)
additionally cover StatusNotifierItem `Title`, `AttentionIconName`,
`OverlayIconName`, and `ToolTip` metadata, `sniBadgeIcon` bottom-right
rendering, and accessible tooltip descriptions.

---

## TC SET-025: Exact Values entry

**Precondition:** Fresh configuration, a running app in the dock, Settings open on Size & Zoom.

**Steps:**
1. Verify no number fields are shown.
2. Press Ctrl+E. Verify "Exact Values" opens beside the page with an "Icon size" field showing 48.
3. Select the field's text, type 72, and press Return.

**Expected:**
- The "Icon size" handle and field show 72, `IconSize=72` is saved, and the dock's icons become 72 px wide without a restart

**Verification:** AT-SPI (field and handle values, dock item width), `kremarc` (`IconSize`)
**Automated:** `tests/appium/test_06_settings.py::test_set025_exact_value_entry_applies_live`

---

## TC SET-026: One stage drag is one undo step

**Precondition:** Fresh configuration, a running app in the dock, Settings open on Size & Zoom. "Undo" and "Redo" are disabled.

**Steps:**
1. Drag the "Icon size" handle outwards through several values and release it.
2. Press Ctrl+Z.
3. Press Ctrl+Shift+Z.
4. Drag the handle again and quit Krema (SIGTERM) before letting go.

**Expected:**
- The dock follows the drag, and "Undo" becomes enabled
- One Ctrl+Z restores 48 px and leaves nothing to undo
- One Ctrl+Shift+Z restores the dragged size and leaves nothing to redo
- The handle, `kremarc`, and the dock agree after every step. A drag is saved when the value rests or the button is let go, not at each of its steps
- Step 4: `kremarc` has the size the drag had reached

**Verification:** AT-SPI (handle value, button states, dock item width), `kremarc` (`IconSize`)
**Automated:** `tests/appium/test_06_settings.py::test_set026_stage_drag_is_one_undo_step`, `test_set026_quitting_during_a_drag_keeps_its_value`; `tests/unit/test_settings_history.cpp` covers the history itself, `tests/integration/test_settings_lifecycle.cpp` the other ways a drag can end.

---

## TC SET-027: Restore Defaults resets only the shown page

**Precondition:** `IconSize=64`, `ZoomStyle=1`, and `BackgroundStyle=3` in `kremarc`, a running app in the dock, Settings open on Size & Zoom.

**Steps:**
1. Click "Restore Defaults" in the page header.
2. Press Ctrl+Z.

**Expected:**
- Icon size returns to 48 px and the zoom style to "Parabolic - neighbors move aside", on the page, in `kremarc`, and on the dock; "Restore Defaults" becomes disabled
- `BackgroundStyle`, a setting of the Look page, stays 3
- One Ctrl+Z brings back both changed settings

**Verification:** AT-SPI (handle value, checked card, button state, dock item width), `kremarc`
**Automated:** `tests/appium/test_06_settings.py::test_set027_restore_defaults_resets_only_the_shown_page`

---

## TC SET-028: Launching Krema again opens Settings

**Precondition:** Krema running with an auto-hidden dock, Settings closed.

**Steps:**
1. Launch Krema again, from the application launcher, KRunner, or a terminal.
2. Open another window over Settings, then launch Krema once more.
3. Minimize Settings, then launch Krema once more.

**Expected:**
- Step 1 opens Settings with keyboard focus; the second process exits with status 0
- Steps 2 and 3 bring the same Settings window back to the front; no second one opens
- The running dock is not restarted

**Verification:** KWin window list (active window, window id), process id
**Automated:** `tests/appium/test_06_settings.py::test_set028_launching_krema_again_opens_settings` (step 1), `::test_set028_launching_krema_again_raises_open_settings` (steps 2 and 3, Qt 6.9 or newer)

---

## TC SET-029: Panel border

**Precondition:** A fresh configuration (no `Border*` keys), one output. Record Krema's process. Open Settings -> Look.

**Steps:**
1. Verify the "Border" group has the tiles "None" (checked) and "Outline", and that there is no "Border width" handle on the stage and no "Border color" row.
2. Choose "Outline". Verify `BorderEnabled=true` is saved, a 1 px line in the accent color appears around the dock at once, and the stage, the material tiles, and the "Outline" tile show it too.
3. Drag the "Border width" handle on the panel's edge into the panel. Verify the line grows with the pointer and `BorderWidth=6` is saved at the end. Undo and redo: the drag is one step.
4. Choose "Gold" under "Border color". Verify the dock's border turns that color. Open "More…" and lower the opacity: the border becomes translucent.
5. Choose the "Transparent" material. Verify the border stays at full strength around an otherwise invisible panel.
6. Close Settings and restart Krema. Verify the border and all values are restored.
7. Search for "border width" with "None" chosen. Verify the result points at the tiles and says that it applies to "Outline".
8. Repeat steps 2 and 3 with the dock on each screen edge, and with the largest corner radius. Verify the "Border width" and "Corner radius" handles never cover each other.
9. Open Light & Shadow. Verify the dock in the 3D scene and the light mood tiles show the border in its own color, also while the pointer rests on the dock; only dragging the dock turns its rim to the accent color.
10. Repeat with each material at 100%, 125%, 150% and 200% display scale. Zoom into a screenshot of the corners.
11. Set the width to its maximum and the color to that of the running indicators, with an open window. Verify the indicators stay visible inside the border on each screen edge, also with three windows and a numeric badge at 24 px icons.
12. With "Accent" selected, change the accent color and the color scheme in System Settings.

**Expected:**
- The border is off by default, and turning it on does not change the fill.
- The line has the same whole number of device pixels on all four sides, follows the corner radius, and has neither a second edge nor a halo from the fill, blur or shadow.
- Background opacity does not affect the border.
- Theme and accent color changes apply without a restart.

**Verification:** AT-SPI (controls), `kremarc` (`BorderEnabled`, `BorderWidth`, `BorderColorSource`, `BorderColor`), dock surface screenshot, process identity.

**Automated:** `tests/appium/test_06_settings.py::test_set029_panel_border_applies_live_and_persists` covers steps 1-6 except the stage and tile previews. `tests/qml/tst_dock_main.qml` checks the device-pixel alignment for every edge and five scales, `tests/qml/tst_panel_background.qml` how the border is blended over the fill, and `tests/unit/test_border_color.cpp` the color sources. `tests/kwin/test_material.cpp` checks that the line is even and has no halo on Acrylic. `tests/qml/tst_dockitem_indicators.qml` checks that the indicators keep clear of the border and of the badge for every edge and width. Steps 7 to 12 are manual.

---

## TC SET-030: An app that calls can show the hidden dock

**Precondition:** A fresh configuration (no `RevealOnAttention` or
`AttentionRevealDuration` key), visibility mode `Always visible`. Open
Settings → Behavior.

**Steps:**
1. In "Always visible", look at the group "When an app calls".
2. Select "Auto hide", then switch on "Show the dock when an app calls".
3. Press the play button of the "Reveal duration" timeline and keep the
   pointer on it.
4. Drag the marker to another time, then onto the infinity stop at the end.
   Press play again.
5. Open Exact Values and enter `7` for "Reveal duration", then `0`.
6. Undo each change, then use Restore Defaults.
7. Search for "attention" and "do not disturb".
8. Set the time to the infinity stop again, restart Krema, and reopen the page.

**Expected:**
- Step 1: the group is disabled and says it applies to Auto hide and Dodge
  windows. In both of these it is enabled; the timeline follows its switch.
- Steps 2 and 3: the stage acts the call out. The hidden miniature dock slides
  in, the calling app plays the configured attention animation with its badge
  counting one more, and the dock hides when the playhead arrives after the
  real time. Leaving the play button or resizing the window ends the scene.
- Step 4: at the infinity stop the timeline reads "Once I answer". The scene
  then ends by the pointer clicking the calling app: its window comes to the
  front and the dock hides after the pointer left it.
- `RevealOnAttention` and `AttentionRevealDuration` (seconds, 0 = until the
  attention is cleared) are saved at once; a drag is one undo step.
- Step 7: the search leads to the switch on the Behavior page.
- Step 8: the switch and the infinity stop are restored.

**Verification:** AT-SPI (switch and slider state, value and description),
`kremarc`, screenshots of the stage.
**Automated:** `tests/appium/test_06_settings.py::test_set030_attention_reveal_applies_to_hiding_modes_autosaves_and_persists`
covers step 1, the switch and the timeline of steps 2 and 4, and step 8.
`tests/qml/tst_settings_behavior.qml` covers the resize. The other stage scenes, Exact Values, undo, and search are manual checks. The real dock
is covered by VIS-012.

---

## TC SET-TRASH: Trash Is Shown and Placed on the Stage

**Precondition:** Two pinned launchers, `ShowTrash=false`, Settings open on Dock Items.

**Steps:**
1. Click the card **Trash**.
2. On the stage, drag the Trash in front of the first app. Press Ctrl+Z, then Ctrl+Shift+Z.
3. With the Trash focused, press Ctrl+Right.
4. Drag the Trash in the dock itself to another place.
5. Drag the Trash off the dock on the stage, then press Ctrl+Z.
6. Click "Restore Defaults".

**Expected:**
- Step 1: the Trash appears at the end of the dock and on the stage at once; `ShowTrash=true` is saved
- Step 2: the dock follows on the release, `TrashSlot=0` is saved; the drag is one undo step
- Step 3: the Trash moves behind the first app
- Step 4: the stage follows; "Undo" does not take the move back, as it was not made in Settings
- Step 5: "Remove" shows beside the icon, the card is off, and Ctrl+Z brings the Trash back to its place
- Step 6: the Trash disappears and `TrashSlot` is back to the end
- Escape during a drag puts the Trash back and keeps the window open
- With `A U1 Trash U2` on the dock (only A pinned), Ctrl+Z brings back exactly this order
- After a move on the dock, Ctrl+Z skips the earlier Trash moves made in Settings
- The Window Previews stage opens no preview for the Trash

**Verification:** AT-SPI (card, stage and dock item order), `kremarc` (`ShowTrash`, `TrashSlot`)
**Automated:** `tests/appium/test_13_trash.py::test_show_trash_switch`, `::test_trash_is_placed_in_settings`; `tests/unit/test_settings_history.cpp` (changes made on the dock); `tests/qml/tst_settings_items.qml`

---

## TC SET-RECENT: Recent Apps Are Pictured, Limited and Excluded

**Precondition:** `ShowRecentApps=false`, Settings open on Dock Items.

**Steps:**
1. Click the card **Recent apps**.
2. On the stage, pull the handle below the last recent app to the right. Press Ctrl+Z, then Ctrl+Shift+Z.
3. Click on the track beside **How many stay**.
4. Click **Add App…**, type a part of a name and press Enter.
5. Click the app's button below **Apps not to keep**.
6. Click "Restore Defaults".

**Expected:**
- Step 1: recent apps appear on the stage, and their options below the cards; `ShowRecentApps=true` is saved
- Step 2: the stage and the dock follow during the drag; `RecentAppsCount` is saved and the drag is one undo step
- Step 3: the stage follows
- Step 4: the app is listed with its icon and leaves the dock if it was closed; `RecentAppsExcluded` is saved
- Step 5: the app is no longer listed
- Step 6: the closed apps leave the dock and `RecentApps` is empty. Ctrl+Z turns the setting on again, but the forgotten apps do not return
- An app name with markup such as `<b>` shows as it is written, in the list and on the button

**Automated:** `tests/qml/tst_settings_items.qml` (`test_recentAppsArePicturedAndExcluded`, `test_appNamesAreNoMarkup`)

---

## TC SET-031: App menu button

**Precondition:** Default configuration, one application window open, Settings open on Dock Items.

**Steps:**
1. Click the card **App menu**.
2. On the stage, drag the button to the other end of the dock. Press Ctrl+Z twice, then Ctrl+Shift+Z twice.
3. Turn the card off and on.
4. Close Settings and restart Krema.
5. Open Settings on Dock Items and click "Restore Defaults".
6. Turn the button on, assign a key to "Open App Menu" in System Settings, turn the button off and on. Repeat with a restart of Krema while it is off, and with another application taking the key while it is off.

**Expected:**
- The button is absent by default. It appears at the start of the dock, live, and snaps to either end
- Each change is one undo step
- Turned off and on, it is back at the same end
- `AppMenuEnabled` and `AppMenuPosition` are saved and survive the restart
- Restore Defaults removes the button
- While the button is off, "Open App Menu" is not registered and its key is free for other applications
- Turning the button on brings the key back, also after a restart. If another application took it, that application keeps it; Krema takes it back at a later start or change once it is free

**Verification:** AT-SPI (ordered dock items, card), `kremarc`
**Automated:** `tests/appium/test_06_settings.py::test_set031_app_menu_cards_apply_live_as_one_step_and_persist`, `::test_set031_app_menu_shortcut_survives_turning_the_button_off`

---

## TC SET-032: Media controls on the Window Previews page

**Precondition:** Fresh configuration, a running app in the dock, Settings open on Window Previews.

**Steps:**
1. Look at the stage and at the "Media controls" card.
2. Click the card, then press Ctrl+Z.
3. Turn off "Show window previews on hover" and click the card.
4. With previews on, drag the preview's corner from its default to the largest size, on each screen edge.

**Expected:**
- The card is checked. The preview on the stage has media controls, and its app carries a speaker badge in the top corner that the notification badge does not use
- "Media controls" takes the controls off the stage and off the card's picture, and saves `PreviewMediaControls=false`. The click is one undo step
- The card works without hover previews, too: a click or the keyboard still opens previews
- The corner handle stays under the pointer for the whole drag, and the drag is one undo step

**Verification:** AT-SPI (check box state and description, handle position and value), `kremarc`, screenshots of the stage
**Automated:** `tests/appium/test_06_settings.py::test_set032_media_card_applies_persists_and_undoes`, `::test_set032_thumbnail_handle_follows_the_pointer`

---

## TC SET-033: Pulling the zoom curve wider and narrower

**Precondition:** Settings open on Size & Zoom, at least five dock items, zoom factor > 1.0.

**Steps:**
1. Hover the middle dock item and record the size of its neighbor.
2. Drag the "Zoom spread" handle on the curve's left flank outwards, then hover the dock again.
3. Press Ctrl+Z, then Ctrl+Shift+Z.
4. Drag the handle inwards past the limit and hover the dock again.
5. Focus the handle and press End.
6. Focus the "Zoom factor" handle, press Home, then End.
7. Restart Krema, reopen the page, and hover the middle dock item.

**Expected:**
- The hovered icon reaches the full zoom factor with every spread; its neighbor is larger with a wide curve and smaller with a narrow one
- The curve, the dock on the stage, and the real dock follow the drag; `ZoomSpreadFactor` is saved without a restart and stays between 0.6 and 2.4
- The handle can also be moved by grabbing the curve itself on either flank, and a value close to the default 1.2 snaps to it
- One drag is one undo step
- At zoom factor 1.0 the curve and its handle are gone and the spread is kept; End sets the zoom factor to 8.0
- After the restart both values are back and the hovered icon is eight times its size
- A screen with its own `MaxZoomFactor` keeps the spread editable while the zoom factor of the page is 1.0: the stage draws that screen's curve and names the screen
- The four handles of the stage never cover each other, at any size, spacing, zoom, and spread

**Verification:** AT-SPI (handle values, button states, item bounding boxes), kremarc (`ZoomSpreadFactor`, `MaxZoomFactor`)

**Automated:** `tests/appium/test_06_settings.py::test_set033_pulling_the_curve_changes_the_spread_live_and_persists`; `tests/integration/test_settings_lifecycle.cpp` ("Size & Zoom pictures stay whole and their handles apart at the extremes", "Per-screen icon size and zoom apply to the whole dock and to Settings")

---

## TC SET-037: A dock too long for its screen

**Precondition:** Default configuration, more icons in the dock than the screen edge has room for at their size, Settings open on Size & Zoom.

**Steps:**
1. Find the "Too many icons" group. Verify "Shrink to fit the screen" comes first and is selected.
2. Select "Keep their size", restart Krema, and select "Shrink to fit the screen" again.
3. Open and close an app that is not in the dock.
4. Show the Trash, then turn on "Keep recently closed apps" and change their number. Close apps until the dock fits at the set size.
5. Press Ctrl+Z.
6. With the option on, add always-visible Plasma panels on both neighboring edges, switch one to "Windows Go Below" and back, then remove them. Repeat with Gap measured from the screen edge and with Auto hide.
7. Maximize a window beside the dock, press Restore Defaults, then Ctrl+Z.

**Expected:**
- Step 1: every icon is smaller than its set size, all alike; the whole dock is on the screen with 44 px free at both ends. A dock that would fit but come closer than that shrinks too
- Step 2: the icons have their set size and the ends of the dock leave the screen, also after the restart (`ShrinkToFit=false` is saved); then the dock fits again
- Step 3 (and when a recently closed app that is still in the dock is opened again, without any change of size): the icons shrink and grow by what the new icon needs; the smallest size is 16 px
- Step 4: the Trash and the closed apps need room like any other icon; the icons are never larger than the set size, and `IconSize` does not change
- Step 5: one step back
- Step 6: the dock stays clear of the panels, and takes the room back as soon as a panel reserves nothing or is gone
- Step 7: the window is resized once each time

**Verification:** AT-SPI (card state, item bounding boxes), kremarc (`ShrinkToFit`)

**Automated:** `tests/appium/test_06_settings.py::test_set037_a_dock_too_long_for_its_screen_shrinks_live`; `tests/integration/test_settings_lifecycle.cpp` ("A dock too long for its screen shrinks its icons unless they keep their size", "Restoring and undoing several settings resizes a crowded dock once", "Closed apps and the Trash count in a crowded dock"); `tests/kwin/test_panel_margin.cpp` ("Icons shrink to the length that the panels leave", "Only a long dock watches the panels to fit"); `tests/unit/test_surface_geometry.cpp` ("Icons shrink until the whole dock fits on the screen")

---

## TC SET-034: Open windows shown as dots or a number

**Precondition:** A fresh configuration and three windows of one app.

**Steps:**
1. Open Settings -> Attention & Badges and click the open windows on the stage. Verify the style "Dots" is selected.
2. Select "Number". Verify the app's three dots become the number 3, on the page's stage and on the dock, and `WindowDecoration=style=number` is saved in `kremarc`.
3. Press Ctrl+Z and select "Number" again; click "Restore Defaults" and select "Number" again.
4. Close windows one at a time and verify the number follows down to 1.
5. Restart Krema. Verify the number is still shown and "Number" is selected.

**Expected:**
- The number replaces the dots at the screen edge on every edge and icon size, without changing the dock's thickness; launchers without windows show none
- Active, inactive, minimized and "Dot color" attention states differ
- Notification badges are unaffected and never cover the number, on the dock or on the stages of Attention & Badges, Behavior and Window Previews
- Undo and "Restore Defaults" bring the dots back
- The item's accessible description contains the window count, including "1 window"

**Verification:** AT-SPI (card selection, item description), `kremarc`, and a changed process identity after restart
**Automated:** `tests/appium/test_06_settings.py::test_set034_open_windows_number_is_live_and_persists` covers steps 1-5. `tests/qml/tst_dockitem_indicators.qml` covers the rendered number, states, placement on all four edges and distance from badges.

---

## TC SET-035: Minimizing a window can show the hidden dock

**Precondition:** A fresh configuration (no `RevealOnMinimize` key), visibility
mode `Always visible`, one app window. Open Settings → Behavior.

**Steps:**
1. Look at the group "When a window is minimized".
2. Select "Auto hide", then switch on "Show the dock when a window is minimized"
   and watch the stage. Repeat in "Dodge windows", also with "Only dodge active
   window", and with the dock on each edge.
3. Switch it off or press Ctrl+Z while the stage still acts, or resize the window.
4. Press Ctrl+Z and Ctrl+Shift+Z, then use Restore Defaults.
5. Search for "magic lamp".
6. Select "Auto hide" again, which Restore Defaults undid, switch it on, close
   Settings and minimize the app window.
7. Restart Krema and reopen the page.

**Expected:**
- Step 1: the group is disabled and says it applies to Auto hide and Dodge
  windows. In both of these it is enabled, and off by default.
- Step 2: a pointer clicks the minimize button of the miniature window. The
  hidden miniature dock slides in as the window flies to its icon, and hides
  again. In Dodge windows a second window covers the dock.
- Step 3: the scene ends at once.
- Step 4: the switch is one undo step and is off after Restore Defaults.
- Step 5: the search leads to the switch.
- Step 6: the real dock comes out and hides again, without a restart.
- Step 7: the switch is still on.

**Verification:** AT-SPI (switch state), `kremarc` (`RevealOnMinimize`),
screenshots of the stage.
**Automated:** `tests/appium/test_06_settings.py::test_set035_minimize_reveal_applies_to_hiding_modes_autosaves_and_persists`
covers steps 1 and 4 to 7 in `Auto hide`.
`tests/qml/tst_settings_behavior.qml` covers the scene of step 2 and switching
off in step 3, also by undo. The other edges are manual checks.
The real dock is covered by VIS-013.

---

## TC SET-036: Liquid Glass

**Precondition:** A fresh configuration, one output, windows or a wallpaper with
detail behind the dock. KWin 6.6.4 to 6.8.x that composites with OpenGL, and
Krema's effect built for its minor version. Open Settings → Look and set
a corner radius, an opacity and the "Outline" border.

**Steps:**
1. Click the "Liquid Glass" card in the "Style" group.
2. Look at the page, then open Exact Values (Ctrl+E).
3. Drag the "Diffusion" track to "Clear", then to "Frosted". Pull the panel's
   corner on the stage to both ends, then undo with Ctrl+Z.
4. Move the pointer over the dock. Then select "Auto hide" on the Behavior page,
   close Settings and let the dock hide and come back.
5. Switch between a light and a dark color scheme, and change the wallpaper.
6. Search for "corner radius" and "border width".
7. Choose "Tinted" again.
8. Choose "Liquid Glass", set Diffusion to 80% and restart Krema.
9. Repeat steps 1 to 5 on KWin 6.6 or newer without the effect: not installed, or
   built for another KWin minor version.
10. While the dock is glass, unload the effect and load it again (D-Bus method
    `unloadEffect` and `loadEffect` of `org.kde.kwin.Effects`).
11. Repeat step 1 in a session that composites with QPainter.
12. On a KWin older than 6.6, once with `BackgroundStyle=4` in `kremarc` from
    before and once without: hover the "Liquid Glass" card, then click it.
13. Choose "Liquid Glass" and kill KWin with SIGSEGV within ten seconds. Log in
    again, then once more with another version of Krema.

**Expected:**
- Step 1: only the "Liquid Glass" card is checked, and `BackgroundStyle=4` is
  saved. The dock turns to glass at once: straight lines behind it bend at its
  edges, and the top and bottom edges carry a bright line. No note is shown.
- Step 2: the "Diffusion" track is there, at 50%. Opacity, the panel color, the
  "Border" group and the "Border width" handle are hidden, and Exact Values
  disables their rows and says why. The "Corner radius" handle is there, at the
  radius of the macOS Dock: 22 px for icons of 48 px, 28 px for 64 px.
- Step 3: only the blur changes, not the bend, the colors or the rim.
  `GlassDiffusion` is saved; a drag is one undo step. The corner's handle stays
  under the pointer, the dock's corners follow it from square to half circles, and
  `GlassCornerRadius` is saved. Undo brings the macOS radius back, and so does
  Escape during the drag, which saves nothing.
- Step 4: hovering changes nothing in the glass. The dock slides out and in
  without fading, the glass with it, and leaves nothing behind when hidden.
- Step 5: the glass is light or dark after the color scheme, never after the
  wallpaper. A divider on it is dark on light glass and light on dark glass.
- Step 6: "corner radius" leads to the handle on the stage, "border width" to the
  "Style" group, which says that Liquid Glass brings its own rim.
- Step 7: the corner radius, opacity and border from before are back.
- Step 8: style, corner radius and Diffusion are restored.
- Step 9: everything is as with the effect. Krema draws the glass itself.
- Step 10: the glass looks the same before and after. It goes for a moment at
  most when the effect is unloaded, and not at all when it comes back.
- Step 11: the panel is frosted, with the same colors and rim but no bend. A note
  below the cards says "Bending and diffusion need KWin 6.6 or newer with OpenGL
  compositing." The "Diffusion" track is disabled and a click on it saves
  nothing; Exact Values disables its row with "Needs KWin 6.6 or newer". The dock
  works as usual.
- Step 12: the card is dimmed and hovering it says "Needs KWin 6.6 or newer. This
  is KWin 6.3.6." with the version that runs. A click changes nothing. A style
  from before stays saved and its card checked, and the panel is as in step 11.
- Step 13: after the first login KWin does not load the effect again and Krema
  draws the glass itself. The other version of Krema loads the effect.

**Verification:** AT-SPI (cards, slider, hidden rows, note), `kremarc`
(`BackgroundStyle`, `GlassDiffusion`), dock screenshots over a striped backdrop,
loaded effects of KWin.
**Automated:** `tests/appium/test_06_settings.py::test_set_liquid_glass_applies_live`; `tests/qml/tst_settings_look.qml`
covers the card, the hidden controls and the return of the other controls. When
the glass bends, it also checks one keyboard step of Diffusion and that there is
no note; otherwise the note and the disabled track of step 11.
`test_set_liquid_glass_needs_kwin_6_6` covers step 12 without the tooltip, on the
distributions with an older KWin.
`tests/qml/tst_dock_main.qml` covers the slide without a fade of step 4.
`tests/kwin/test_material.cpp` covers the greys of the effect, step 10 with the
same greys by Krema, the switch to the blur when nobody can draw the glass, and
what Krema remembers for step 13. The
rest are manual checks; see
`docs/kde/kwin-material-effect.md` for how to run them.

---

## TC SET-038: Dock Items Arranges What Is in the Dock

**Precondition:** Two pinned launchers, otherwise the default configuration, Settings open on Dock Items.

**Steps:**
1. On the stage, drag the first app behind the second. Press Ctrl+Z.
2. Drag an app off the dock. Press Ctrl+Z.
3. Click an app: use the arrows and the remove button beside its name. Then use Left and Right, Ctrl with them, and Delete.
4. Reorder, pin and unpin apps in the dock itself.
5. Click **Pin an app…**, type a part of a name and press Enter.
6. Click between Pinned and Running, and in front of End with the Trash on. Repeat with Tab and Space.
7. Pull the handle above a divider, and pull at the space around it.
8. Turn on **Set each divider separately** and pull both. Turn it off and on.
9. Turn each card off and on, and drag its item off the dock.
10. Search for "separate pinned", "app menu button", "background players" and "trash position".
11. Click "Restore Defaults".

**Expected:**
- Every gesture is one undo step, and the dock follows on the release
- Step 4: the stage follows and Undo stays as it was
- Step 5: the app is pinned at the end; apps that are pinned already are not offered
- Step 6: a "+" says that a click adds a divider; it appears in the dock at once. Without the Trash or the app menu at the end there is nothing to click there
- Step 7: the edge stays under the pointer, a click without a pull removes the divider. Numbers show only in Exact Values
- Step 8: both dividers share one margin until the switch is on; the separate ones return with it
- Step 9: a card stays in its place; only what is on has options below
- Step 10: each leads to this page
- Step 11: the pinned apps stay

**Automated:** `tests/appium/test_06_settings.py::test_set038_dock_items_are_arranged_on_the_stage`; `tests/qml/tst_settings_items.qml`; `tests/unit/test_settings_history.cpp`

---

## TC SET-039: Right-Click Menu Arranges the Menu of an App

**Precondition:** Default configuration, one app open, Settings open on Right-Click Menu.

**Steps:**
1. Compare the picture with the menu that a right click on the app opens.
2. Hover the groups. Drag one up, press Escape during the next drag, then drag one out of the menu. Press Ctrl+Z twice.
3. Click "Window Actions". Take Maximize out of More with its button, drag Minimize there, and order the two.
4. Click "Recent Files" and pull "How many".
5. Tab to the menu: Up and Down, Alt with them, Space, Delete.
6. Scroll the page slowly down and up, with and without a selected group.
7. Hover the cards below "Show in the menu" and turn some off and on.
8. Add an entry with the command `kdialog --msgbox` and both inserted IDs, and one that opens an app. Open the menu of a running and of a pinned app that does not run.
9. Choose each card below "Start from".
10. Search for "context menu", "mute" and "custom command". Click "Restore Defaults".

**Expected:**
- Step 1: the same groups, order, separators and texts; the picture shows more groups than an app has, with a note when each appears
- Step 2: the others make room, a dropped group stays where the gap was; each drag is one undo step, Escape changes nothing
- Step 3: the picture follows, also its submenu
- Step 6: menu, submenu, note and icons move as one, and the selected group stays in view
- Step 7: the picture shows the group of the card; a card stays in its place when it is off
- Step 8: the entry with the process ID shows only for the running app; the command gets both values, each inside its argument
- Steps 9 and 10: your own entries stay

**Automated:** `tests/appium/test_06_settings.py::test_set039_right_click_menu_is_arranged_on_the_stage`; `tests/qml/tst_settings_menu.qml`; `tests/unit/test_menu_layout.cpp`

---

## TC SET-040: Zoom Presets and a Curve of Your Own

**Precondition:** Default configuration, at least five dock items, Settings open on Size & Zoom.

**Steps:**
1. Hover the dock with "Krema", "Like macOS" and "One at a time" chosen in turn. Press Ctrl+Z after the last.
2. Point at each preset card.
3. Open "Fine-tune the curve" and choose Bell, Dome, Straight and Custom.
4. Drag the outer point above the inner one, and both into every corner. Press Escape during a drag. Press Ctrl+Z, then Ctrl+Shift+Z.
5. Focus a point and use the arrow keys, Home and End. Open Exact Values.
6. Choose "Krema", then "Custom" again. Restart Krema and open the page.
7. Fold the area, then search for "bezier" and for "making room".
8. Pull the curve on the stage, then use the Spread track.
9. Press Restore Defaults.

**Expected:**
- Step 1: the presets look clearly different on the dock; zoom factor, icon size and spacing stay. A preset is one undo step, and the area stays folded
- Step 2: the zoom runs along the icons of the card once, not with animations turned off
- Step 3: every shape reaches equally far, and the neighbors get different sizes; the first Custom curve looks like the shape that was chosen before. No preset is checked while the values match none, and "Your own" stands beside the title
- Step 4: the other side of the curve, the stage and the dock follow. The curve never rises away from the pointer: the other point is taken along. A drag is one undo step; Escape takes it back
- Step 5: Left and Right change the distance, Up and Down the size. Exact Values lists the four numbers while Custom is chosen
- Step 6: the points are as they were left; the area is open, because no preset matches
- Step 7: the area opens and the control is marked
- Step 8: both change the same value
- Step 9: "Krema" is checked

**Automated:** `tests/appium/test_06_settings.py::test_set040_zoom_presets_and_a_curve_of_your_own`; `tests/unit/test_zoom_calculator.cpp`; `tests/unit/test_settings_migration.cpp`; `tests/integration/test_settings_lifecycle.cpp` ("The fine-tuning of the zoom unfolds when something in it matters")

---

## TC SET-041: Corner Shape

**Precondition:** A fresh configuration, a wallpaper with detail behind the dock,
Settings open on Look with the corner radius at its largest.

**Steps:**
1. With each card of the "Style" group, choose "Smooth" and then "Round" in the
   "Corners" group, with and without the "Outline" border.
2. Pull the panel's corner on the stage from end to end in both shapes.
3. Choose "Round" with "Liquid Glass" and "Smooth" with "Acrylic", switch between
   the two styles, then restart Krema.
4. Repeat step 1 with "Liquid Glass" and "Acrylic" while Krema draws them, without
   its KWin effect.
5. Search for "corner shape". Press Ctrl+Z after a choice.

**Expected:**
- Step 1: dock and stage change at once. Smooth corners start earlier on the sides,
  without a visible begin. Border, blur, tint and shadow follow the same line, and
  nothing of the blur shows outside it.
- Step 2: the handle stays under the pointer. At its end the ends of the dock are
  half circles, with more space beside the outer icons, so that square ones stay on
  the panel.
- Step 3: `GlassCornerShape` and `CornerShape` are saved apart, and each style has
  its own after the restart.
- Step 4: the same pictures as with the effect.
- Step 5: the search leads to the group; undo brings the other shape back.

**Verification:** AT-SPI (cards), `kremarc` (`CornerShape`, `GlassCornerShape`),
dock screenshots.
**Automated:** `tests/appium/test_06_settings.py::test_set_liquid_glass_applies_live`
covers the choices and what is saved in step 3. `tests/kwin/test_material.cpp`
covers both shapes in KWin's effect, `tests/unit/test_border_color.cpp` the blur
region, and `tests/qml/tst_liquid_glass.qml` which style has which shape. The rest
are manual checks.

---

## TC SET-042: Language of Krema

**Precondition:** Krema's translations are installed. Plasma uses English and a
locale other than `C`. An application is pinned.

**Steps:**
1. Open Settings > About and the list "Language of Krema".
2. Choose "Deutsch".
3. Click "Restart Krema".
4. Start the pinned application from the dock.
5. Choose "Wie Plasma" and restart again.
6. With Plasma in Korean, choose "English" and restart. Repeat it with Plasma in
   Dutch, a language that Krema lacks.

**Expected:**
- Step 1: "Same as Plasma" and every installed translation, by its own name and
  with its level.
- Step 2: `Language=de` is saved, and a row offers the restart. Undo takes both back.
- Step 3: the dock comes back as the same process, and Settings opens on About in
  German, also the texts of Kirigami such as the one in the search field.
- Step 4: the application speaks the language of Plasma: its environment has no
  `LANGUAGE`.
- Step 5: English again.
- Step 6: everything is in English, also the texts of Kirigami.

**Verification:** AT-SPI, `kremarc` (`Language`), window title, `/proc/<pid>/environ`.
**Automated:** `tests/appium/test_06_settings.py::test_set042_language_is_chosen_and_applied_by_a_restart`
covers steps 1 to 4 with a small catalog of its own; it needs the locale
`en_US.UTF-8`, which most of the distro images lack. The rest are manual checks.

---

## TC SET-043: Minimized Windows in the Dock

**Precondition:** One minimized window; Settings open on Dock Items.

**Steps:**
1. Click the card **Minimized windows**.
2. Click it again, then drag the small window off the dock in the picture; undo each step.
3. With the Trash and the app menu at the end, move the Trash among the apps and back.
4. Restart Krema with the card on.

**Expected:**
- Step 1: the picture shows a small window in the end zone, in front of the Trash; the real dock shows the minimized window at once; `ShowMinimizedWindows=true` is saved
- Step 2: both turn the setting off; each is one undo step
- Step 3: the small window stays in front of the Trash
- Step 4: the window is shown again

**Automated:** `tests/appium/test_15_minimized_windows.py::test_set043_minimized_windows_card`; `tests/qml/tst_settings_items.qml` (`test_cardsTurnItemsOnAndOff`, `test_minimizedWindowsAreInFrontOfTheTrash`)

---

## TC SET-044: Look and Animation of the Window Preview

**Precondition:** An app with three windows; Settings open on Window Previews.

**Steps:**
1. Click **Floating windows**, then **Cards**, and hover the app after each.
2. Click **Grow**, **Fade** and **None** under Animation, and undo once.
3. Choose **Slide**, open **Fine-tune the animation** and choose **Fade** for "Moving to another app" with everything else on **Slide**.
4. Drag **Speed** to both ends and hover the app after each.
5. With the preview open, close its windows one after the other without moving the pointer; also in a list (seven or more windows) and with the dock at a side.

**Expected:**
- Step 1: `PreviewStyle` is saved, and an open preview changes at once.
- Step 2: each preset sets `PreviewOpenMotion`, `PreviewSwitchMotion`, `PreviewWindowMotion` and `PreviewPickMotion`; one undo takes back a whole preset.
- Step 3: no preset is marked, and "Your own" stands beside the title.
- Step 4: `PreviewMotionSpeed` is saved, the picture beside the slider plays at the speed being set, and so does the real preview.
- Step 5: the preview stays open, and the close button of the next window comes to the pointer, also if the windows are not equally wide. Where the dock or the screen edge is in the way, a click without moving the pointer does nothing.

**Automated:** `tests/qml/tst_preview_popup.qml` (`test_floatingWindowsHaveNoPanel`, `test_speedChangesTheMotion`, `test_closedWindowLeavesInItsPlace`, `test_nextCloseButtonComesToThePointer`, `test_chosenWindowComesForward`), `tests/kwin/test_preview_setting.cpp` ("The preview stays open under the pointer while its windows are closed"). Settings: manual.
