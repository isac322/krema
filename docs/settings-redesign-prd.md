# Settings Window Design

> Status: Implemented. Replaces the slider-and-form design of October 2026.

## Philosophy

**The dock is the control.** A settings page is a stage holding the user's own dock on the user's own wallpaper. You change the dock by
taking hold of it: pull a corner and the icons grow, pull two icons apart and the gap opens, carry the dock to another screen edge, move
the lamp and the shadow answers. You understand a setting by doing it, not by reading a number.

1. **One hero per page.** The stage takes the top half of the page and owns the page's primary settings. Nothing competes with it.
2. **Grab the thing itself.** A value with a physical counterpart (size, distance, corner, position, light) is changed by dragging that
   counterpart. A slider with a number next to it is never the primary control.
3. **Choices are pictures of their result**, never text-only combo boxes.
4. **Time is a timeline.** Delays and durations are moments you drag, with a live "try it" area that uses the real delay.
5. **Numbers exist, but wait to be asked.** The "Exact Values" button in the page header (Ctrl+E) opens an inspector with a numeric field for
   every value of the page. It is closed by default. Without it no pixel, millisecond or factor is shown anywhere on the page.
6. **Nothing is scary.** Every change applies live and can be undone (Ctrl+Z / Ctrl+Shift+Z); every page can return to its defaults.
7. **Quiet chrome.** One accent colour, hairlines instead of boxes, generous space, motion only as an answer to the user.
8. **The dock is the control, never a puzzle.** Handles are visible before the first touch, common choices stay one click away, and during a
   drag the handle stays under the pointer.
9. **Everything also works by keyboard and screen reader.** Each handle is an accessible slider named after its setting.

## Pages

| Id | Title | Stage (primary) | Below the stage |
|---|---|---|---|
| `items` | Dock Items | The dock with the user's pinned apps in three groups, Pinned, Running and End. Drag an item to its place or off the dock (`PinnedLaunchers`, `TrashSlot`, `AppMenuPosition`), click between two groups for a divider (`SeparateLaunchers`, `SeparateRest`), pull its space apart (`DividerMargin`), pull the last recent app (`RecentAppsCount`), drag folders and files among each other or off the dock (`DockFolders`), click a folder for its view | One toggle card per kind of item (`AppMenuEnabled`, `ShowRecentApps`, `BackgroundPlayers`, `ShowMinimizedWindows`, `ShowTrash`) and "Pin an app…"; "Add a folder…" and view tiles for the chosen folder (`DockFolders`); options of the recent apps (`RecentAppsCount`, `RecentAppsExcluded`); divider cards, `DividerMarginsSeparate` |
| `menu` | Right-Click Menu | The menu of an app, open above its icon in the user's dock, made by `MenuLayout` like the real one. Drag a group to its place (`MenuGroups`) or out of the menu (`MenuHidden`); click one to open its entries below | The entries of the selected group: a switch each, a drag to order them (`MenuOrder`) and to take them out of More (`MenuInline`), the number of recent files (`MenuRecentCount`), the user's own (`MenuOwn`); "Start from" with three complete menus; one toggle card per group and "Add an entry…" |
| `icons` | Size & Zoom | Drag the dock's corner: `IconSize`. Drag the gap between two icons: `IconSpacing`. Drag the crown of the magnified icon: `MaxZoomFactor`. Pull the zoom curve over the icons wider or narrower, by the handle on its flank or anywhere on the curve: `ZoomSpreadFactor` | Three zoom presets (`ZoomStyle`, `ZoomShape` and `ZoomSpreadFactor` together, recognised by their values), and under "Fine-tune the curve" (a `Disclosure`, open when no preset matches): tiles that draw `ZoomShape`, where Custom opens an editor with two Bezier points on the curve (`ZoomCurve`), a track for `ZoomSpreadFactor`, and `ZoomStyle` tiles ("Making room"); `ShrinkToFit` tiles of a full dock ("Too many icons"); `ZoomAnimationPreset` tiles that play the zoom and how it follows a pointer flick, "Custom" opens a curve editor (`ZoomIn/OutDuration`, `ZoomIn/OutEasing`; on its plateau the zoom's mark is pulled away from the pointer's: `ZoomFollowDelay`) |
| `layout` | Position | Whole screen: carry the dock to an edge (`Edge`). Close-up: lift the dock off the edge (`Floating`, `FloatingMargin`) | `FloatingMarginReference` tiles |
| `panelstyle` | Look | Close-up dock; drag the panel corner (`CornerRadius`, or `GlassCornerRadius` for Liquid Glass); while the border is on, pull the panel edge (`BorderWidth`) | `BackgroundStyle` tiles, `BackgroundOpacity` material track (Acrylic has an `AcrylicBlur` track too; Liquid Glass has a `GlassDiffusion` track instead, and brings its own rim and colour), colour row (`UseSystemColor`, `UseAccentColor`, `TintColor`), None and Outline tiles (`BorderEnabled`), border color swatches (`BorderColorSource`, `BorderColor`), Round and Smooth corner tiles (`CornerShape`, or `GlassCornerShape` for Liquid Glass), icon presence (`IconOpacityActive/Inactive/Minimized`), icon fit (`IconScale`, `IconNormalization`) |
| `shadow` | Light & Shadow | 3D scene drawn with the dock's own shadow shader (no shadow maps): lamp position (`ShadowLightX/Y`), stem = height (`ShadowLightZ`), halo = softness (`ShadowLightRadius`), lift the dock (`ShadowElevation`) and its icons off it (`ShadowIconElevation`), wheel = strength (`ShadowIntensity`) | `ShadowEnabled` in the header, light mood presets, `ShadowColor` swatches |
| `animations` | Attention & Badges | Dock with an app that shows all five decorations; drag one to a slot around the icon or off it to hide it, click one to select it (`BadgeDecoration`, `WindowDecoration`, `StatusDecoration`, `ProgressDecoration`, `AudioDecoration`) | Complete looks; the selected decoration's style, background, colours, size and, behind "More", font, weight and alignment; `AttentionAnimation` tiles, `AttentionAnimationDuration` timeline |
| `behavior` | Behavior | Playground: a miniature desktop with a window you can drag over the dock and a dock that really hides (`VisibilityMode`) | mode tiles, `ReserveScreenSpace`, `DodgeActiveOnly`, `ShowDelay`/`HideDelay` timeline, `RevealTriggerLocation` tiles, `RevealOnMinimize` and `RevealOnAttention` with the `AttentionRevealDuration` timeline (both acted out on the stage), `SingleWindowClickAction`, `GroupedWindowClickAction` tiles |
| `monitors` | Displays & Desktops | The user's monitors; click one to put the dock there (`SelectedOutputs`) | `MonitorMode` tiles, `FollowActiveTrigger`, `ScreenTransition`, `VirtualDesktopMode` tiles, `OtherDesktopOpacity` material track |
| `preview` | Window Previews | Preview popup over the dock, with the real media controls and a speaker badge on the app that plays; drag its corner (`PreviewThumbnailSize`) | `PreviewEnabled` in the header, `PreviewStyle` cards, four animation presets (`PreviewOpenMotion`, `PreviewSwitchMotion`, `PreviewWindowMotion` and `PreviewPickMotion` together, recognised by their values) whose pictures act them out, and under "Fine-tune the animation" (a `Disclosure`, open when no preset matches) one row of cards for each of them and a track for `PreviewMotionSpeed` with a picture that plays at that speed; `PreviewMediaControls` toggle card, `PreviewHoverDelay`/`PreviewHideDelay` timeline with a live try-it area |
| `about` | About | | Krema and KDE |

The Dock Items page alone decides what is in the dock; no other page has a setting for that. Settings still opens on Size & Zoom.

`PinnedLaunchers`, `DockFolders` and `TrashSlot` are also changed on the dock itself. A pin, a drop or a move there shows in the open page and is not an undo step in Settings. Restore Defaults leaves `PinnedLaunchers` and `DockFolders` alone, as they are the user's apps and folders. The three are items and places, not measures, so they have no Exact Values row.

A new kind of item needs an entry in `ItemsPage.kinds` for its card and one in `ItemsStage.zones` for its place; `places()` in `dockitems.js` says where it can be dragged.

The Right-Click Menu page has no list of groups or entries of its own: names, icons, notes, separators and presets come from `MenuLayout` (`src/config/menulayout.cpp`), which the real menu is built from as well. A new entry there shows up on the page. Restore Defaults and the presets leave `MenuOwn` alone. While there is little room, the stage shortens the examples, then the rows down to the small font, then it scrolls; the group that is selected, hovered or belongs to the card under the pointer stays in view.

## Component contract (`src/qml/settings/`)

Colours come from `Kirigami.Theme`, sizes from `Kirigami.Units`; every string is wrapped in `i18n()`. Each file starts with the SPDX header.
Animations use `Kirigami.Units.shortDuration/longDuration` and stop while `page.windowActive` is false.

### `SettingsPage` (page root)

```qml
SettingsPage {
    id: page
    title: i18n("Size & Zoom")
    subtitle: i18n("Take hold of the dock and shape it")   // one short sentence
    settingKeys: ["IconSize", "IconSpacing"]               // kcfg names; scope of "Restore Defaults"
    hint: i18n("Drag a corner to resize")                  // short coaching line on the stage's bottom; "" hides
    mainSwitch: null                                       // optional Component shown in the header right (page on/off)
    stageHeight: Kirigami.Units.gridUnit * 20              // default
    stage: Component { Item { /* fills the hero */ } }     // full-bleed, rounded and clipped by the page
    exactValues: [                                         // rows of the inspector
        { key: "iconSize", label: i18n("Icon size"), from: 24, to: 96, step: 1, decimals: 0, scale: 1, suffix: i18n("px") }
    ]                                                      // key = DockSettings property; shown = stored * scale; enabled optional
    SettingsGroup { ... }                                  // default children, stacked below the stage
}
// readonly: page.windowActive (bool), page.secondaryTextColor (color), page.exactValuesShown (bool), page.stageItem
```

### `SettingsGroup`

`title`, `description` (optional), default children stacked in a rounded card with hairlines between visible children. `flat: true` = no card.

### `SettingRow`

`text`, `description`, default child = trailing control. `SwitchRow { text; description; checked; onToggled: (checked) => ... }` is the same row with a switch;
accessible role check box named `text`.

### `StageHandle` (grab handle on a stage)

```qml
StageHandle {
    settingName: i18n("Icon size")      // accessible name, tooltip
    value: DockSettings.iconSize; minimumValue: 24; maximumValue: 96; stepSize: 1
    axis: Qt.Vector2D(0, -1)            // direction (parent coordinates) in which the value grows
    pixelsPerUnit: 1.0                  // drag distance per value unit
    valueText: i18n("Large")            // words, shown in a bubble while dragging; the number replaces it when exact values are shown
    kind: StageHandle.Dot               // Dot | HorizontalGrip | VerticalGrip | Corner
    onMoved: (value) => DockSettings.iconSize = value   // already clamped and snapped to stepSize
}
```
x/y is the handle's centre anchor (`centerX`, `centerY` properties). At least 32 px hit area, hover and pressed scale, focus ring, arrow keys (Shift = 10 steps),
Home/End, wheel only while focused. A handle whose path bends gives it as `path: value => point`; a drag then takes the step closest to the pointer. `pressed`, `hovered`, `active` (either or focused) are readable. The pointer offset at press is kept: the value never jumps.
An owner with a larger grab area (the zoom curve) calls `grab()` and `release()` and sets the value while `pressed`; focus, Escape and the bubble work as on the handle.
Handles on one stage keep their centres 34 px apart on one axis at every value, so that none covers another.
A screen's own `MaxZoomFactor` is named on the zoom stage. While the page's zoom is off, the stage draws that screen's curve, so the spread stays editable.

### `ChoiceCard`

Existing API (`text`, `description`, `available`, `unavailableReason`, `previewHeight`, `checked`, `chosen()`), restyled. `ChoiceRow { name; columns; ChoiceCard {} ... }`
lays cards out in equal columns on one line where they fit and is the accessible group called `name`.
With `toggle: true` a card is a setting of its own: a click turns it on or off, its picture shows the current state, and its accessible role is check box. With `isButton: true` a click only sends `chosen()`, and the role is button.

### `Disclosure` (settings most people never need)
`Disclosure { text; description; expanded; ... }`: a line that unfolds its children. The page opens it when a search or an undo leads inside (`highlightRequested`, `historyStepping`), and scrolls along while the user opens it (`onUnfolding: page.reveal(...)`).

### `VisualTrack` (a sweep whose track shows the result)

`settingName`, `value`, `from`, `to`, `stepSize`, `track: Component` (fills the rounded track, drawn under the knob), `startLabel`, `endLabel`, `moved(value)`. Accessible slider.

### `Timeline` (delays)

```qml
Timeline {
    startLabel: i18n("Pointer reaches the edge"); startIcon: "input-mouse"
    endLabel: i18n("Dock appears")
    settingName: i18n("Show delay"); value: DockSettings.showDelay; from: 0; to: 2000; stepSize: 50
    infiniteAtZero: false              // the zero stop reads `infiniteText` ("Until I look") and sits at the far end
    words: (value) => string           // optional, default "Immediately" / "Quick" / "Relaxed" / "Slow"; lastingWords() for seconds
    onMoved: (value) => ...
    function play()                    // runs a playhead from start to marker in real time; signal reached()
}
```

### `SwatchRow`

`settingName`, `colors: [color]`, `current: color`, `showAlphaChannel`, `picked(color)`; the last item is a "More…" well opening `ColorPopover` (field, hue strip, recent colours; hex value only while exact values are shown).
Leading options without a colour value (system, accent) go in `options: [{ id, text, color }]` with `currentOption` and `optionPicked(id)`. With `showAlphaChannel` a translucent swatch lies on checkers.

### `MiniDock`, `DesktopStage`

Kept. `MiniDock.playingIndex` is the app with the speaker badge. Every MiniDock draws the dock's own `DecorationLayer` through `MiniDockDecorations`; a page that draws its own copy of an icon (`hiddenIconIndex`) places one above it. `MiniDock.apps` defaults to `SettingsWindow.previewApps` (the user's pinned apps, padded with common ones) and exposes `iconItemAt(index)`. `zoneBoundary` and `restBoundary` place the dividers, with `zoneOpening` and `restOpening` for how far they are open. `MiniDock.appMenuPosition` adds the app menu button: -1 none (default), 0 at the start, 1 at the end.
`callingIndex` and `callPlaying` make one app call: badge plus one and the configured attention animation (`AttentionIconSample`).

### Decorations

`Decorations` (a `DecorationSet`) holds one `Decoration` per kind: open windows, notification badge, tray icon, task progress and speaker badge. Each is stored as one kremarc entry that lists only what differs from the default look (`slot=left;style=dot`); what is not valid is dropped on load. The badge and indicator entries of older releases are read once (`DecorationsMigrated`) and kept, so that an older version still finds them. `decorationlayout.js` keeps decorations apart and readable: those of one side shrink together, then stand in a second row, then numbers become a dot or a bar. `DecorationHandles` are the hands on them on a stage, `DecorationControls` the settings of the selected one. An `exactValues` entry with `target` and `property` edits a decoration instead of a `DockSettings` property. Decorations belong to applications: a background player has all but the open windows, while the Trash and the app menu button have none.

### `SettingsWindow` (C++ context object) additions

`previewApps` (list of `{icon, fallback, name, state, windows, badge, padding}`), `canUndo`, `canRedo`, `undo()`, `redo()`, `restoreDefaults(keys)`, `isDefault(keys)` with the
notifying property `revision` (bump = re-evaluate). A continuous drag is one undo step.
