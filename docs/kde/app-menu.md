# Application List and Menu (KService)

Verified against the KF 6 headers in `/usr/include/KF6/KService/` and a running
KWin 6.8 session. Krema uses it in `src/models/appmenumodel.cpp` and
`src/shell/appmenucontroller.cpp`; the surface is `src/shell/dockpopup.cpp`, which
the folder popup shares.

## Applications

- `KApplicationTrader::query(filter)` returns every application whose
  `OnlyShowIn`/`NotShowIn` matches the desktop. It includes `NoDisplay=true`
  entries: filter with `KService::noDisplay()`.
- `KServiceGroup::root()` is the XDG application menu
  (`<XDG_MENU_PREFIX>applications.menu`). `groupEntries(options)` and
  `serviceEntries(options)` list one level; nested groups need recursion.
- An application no category claims is missing from the menu tree but not from
  the trader. KMenuEdit "deletes" an entry by moving it to the `.hidden`
  group, whose `noDisplay()` is true.
- `KSycoca::databaseChanged()` is emitted after installs and removals. Services
  read before stay valid objects (`KService::Ptr` is reference counted).

## Layer-shell popup with a text field

- The preview rule (one surface holds the keyboard, others are driven through
  properties) does not work for a search field: input methods need the real
  `wl_keyboard`/text-input focus. The app menu therefore is the only surface
  with `KeyboardInteractivityExclusive`; the dock's own is off while it is open.
- Mapping such a surface makes KWin activate it. Unmapping it makes KWin
  activate the previously active window, unlike switching an existing surface to
  `KeyboardInteractivityNone` (see `wayland-layer-shell.md`).
- On a Top/Overlay surface `Exclusive` does not stop KWin from activating a
  window the user clicks, so "click outside" is seen as `QWindow::activeChanged`.
- When the last focused window of the process loses the keyboard focus, the
  application state turns inactive and Qt Quick ends the mouse grabs of every
  window (`QGuiApplication::applicationStateChanged` ->
  `QQuickDeliveryAgentPrivate::handleWindowDeactivate`). Closing a popup so
  cancelled clicks on the dock, which never has the focus. `DockView` detaches
  itself from that signal.
- A closing popup gives up its input region and keyboard interactivity in the
  call that closes it. An animation may never run (a `Behavior` target changed
  back before its first tick changes nothing), so it must not decide this.
- KWin activates a mapped layer surface only when its committed interactivity
  changes from `None`. A menu opened again before a frame has committed the
  `None` of `close()` would never get the keyboard back from the dock, so
  `DockPopup::openAt()` commits it first.
- `QWindow::isActive()` runs behind the compositor: after `hide()`, the enter and
  leave events of the old surface are still on their way, and QtWayland applies
  them only after a sync of its own. A popup mapped again before that takes them
  for focus changes of the new surface. Neither a delay nor the first frame
  tells them apart; `afterCompositorCaughtUp()` does.
- The same holds when a context menu closes: KWin hands the focus back only after
  its popup is gone, and the chosen action runs before that on the GUI thread.
- Qt closes every popup when the application becomes inactive. A right click that
  closes the app menu makes it inactive for a moment. While the focus window is
  hidden, that news is still to come, and `DockContextMenu` waits for it with
  `afterCompositorCaughtUp()` before it shows a menu.
  A press, the app menu opening, or the dock or item going away meanwhile cancels
  the menu.
- QtWayland moves its focus one round trip after `wl_keyboard.enter`, and enables
  text input on the surface only then. If Krema is busy meanwhile, Qt drops the
  keys that are already there, and an input method never sees them: Hangul comes
  out as Latin letters. `KeyboardHandoff` enables text input before the surface
  has the focus (KWin accepts that with `text-input-v2`) and moves Qt's focus in
  the `enter` event. Do not queue and replay keys instead: they and the text of
  an input method overtake each other.
- QtWayland discards text of an input method until the compositor has confirmed
  the text field. So the menu ignores Return and Menu in that time while the
  search is empty. Never Escape: closing the menu harms nothing, and staying open
  locks the user in.
- Keys pressed before KWin activates the menu go to the window that had the
  focus. The dock ignores them: it cannot know what an input method would have
  made of them. Only Escape is clear: the menu closes as soon as it is active.
- A focus change made synchronously overtakes key events that Qt has already
  queued. The window still gets those, but has no focus item any more, so its QML
  does not. That is why `DockPopup` filters the Escape on the dock window.
- QtWayland sends a `QContextMenuEvent` with every Menu key press, at the pointer.
  A text field under it opens its own menu (Qt 6.9 and later), which then blocks a
  `Shortcut` for that key.
- Hide a Qt Quick window that is shown again with `WindowHider`, not `hide()`
  ([lesson 30](lessons-learned.md)).
- Input methods: text being composed is not in `TextField.text`; add
  `preeditText`. While composing, a consonant sits at the end of a syllable
  before it moves on to the next one, so Hangul is compared letter by letter.
- `KGlobalAccel`: deleting the `QAction` only makes the shortcut inactive. Its
  key and its entry in `kglobalshortcutsrc` stay, `isGlobalShortcutAvailable()`
  reports the key as taken, and kglobalacceld 6.3 to 6.6 refuse it to other
  applications (`GlobalShortcut::setKeys()`). `removeAllShortcuts()` unregisters
  the action, which frees the key and forgets it. Krema keeps the user's key in
  `kremarc` (`[Shortcuts] toggle-app-menu`) while the button is off. Since 6.7
  two actions can hold the same key, so a restored key must be checked first.
- A `QMenu` over the surface takes the focus and returns it with a round-trip.
