# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""The krema process under test: isolated start/stop/restart, lookup in its
accessibility tree (:mod:`krema_e2e.tree`), surface-local -> screen
coordinates, and input sugar for dock items."""

from __future__ import annotations

import json
import os
import re
import signal
import subprocess
import urllib.request
from pathlib import Path
from typing import Any, Iterable, Mapping, NamedTuple, Sequence

from appium import webdriver
from appium.options.common.base import AppiumOptions
from PIL import Image

from . import config as kcfg
from . import dbus, env, kwin
from . import input as inp
from .shortcuts import invoke_shortcut
from .tree import PLUGIN_PATH, Element, Tree
from .waits import WAIT_LIMIT, wait_stable, wait_until

#: XPath of the dock tool bar and its items (see tests/e2e/README.md).
#: From the root in child steps only, so that a lookup does not read the levels
#: below, e.g. the controls of an open Settings window.
DOCK_FRAMES_XPATH = "/*/frame"
_TOOLBAR = "tool_bar[@name='Krema Dock']"
TOOLBAR_XPATH = f"{DOCK_FRAMES_XPATH}/{_TOOLBAR}"
ITEMS_XPATH = TOOLBAR_XPATH + "/button"
PREVIEW_XPATH = "//popup_menu"
THUMBNAILS_XPATH = PREVIEW_XPATH + "/button"
#: The Settings window's frame (SettingsDialog.qml, title "Settings").
SETTINGS_XPATH = "/*/frame[@name='Settings']"
#: AT-SPI role of a Kirigami/QQC2 Page: QQuickPage::accessibleRole() is
#: PageTab before Qt 6.11 and Pane (AT-SPI "panel") since. Each settings
#: page (settings/SettingsPage.qml) is named after its sidebar entry.
PAGE_ROLE = "panel" if env.QT_VERSION >= (6, 11) else "page_tab"
#: The Settings window's sidebar ListView (Accessible.List "Settings pages").
SETTINGS_SIDEBAR_XPATH = SETTINGS_XPATH + "//list[@name='Settings pages']"
#: The sidebar's page entries (checkable ItemDelegates; the checked one is the
#: shown page), matched by their description.
SETTINGS_PAGES_XPATH = SETTINGS_SIDEBAR_XPATH + "//list_item[starts-with(@description, 'Settings page: ')]"

#: Compiled QML and shaders, shared by every krema of the session.
COMPILE_CACHE = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "krema-e2e"

#: Path of the data home of every krema of the session: a link to its own. The
#: database of desktop files is only valid for the paths it was built from.
DATA_HOME = COMPILE_CACHE / "data"

#: Default kremarc for tests: nothing pinned, so the dock shows only what the
#: test opens. Override per test via Krema(config=...).
DEFAULT_CONFIG: dict[str, Any] = {"PinnedLaunchers": []}


class Rect(NamedTuple):
    x: int
    y: int
    width: int
    height: int

    @property
    def center(self) -> tuple[int, int]:
        return (self.x + self.width // 2, self.y + self.height // 2)

    def contains(self, px: int, py: int) -> bool:
        return self.x <= px < self.x + self.width and self.y <= py < self.y + self.height

    @staticmethod
    def of(element: Element) -> "Rect":
        r = element.rect
        return Rect(int(r["x"]), int(r["y"]), int(r["width"]), int(r["height"]))


#: Qt < 6.9 reports an item's AT-SPI extents as its transformed top-left
#: corner with its untransformed size (qtdeclarative itemScreenRect used
#: mapToScene(0, 0) + item size; 6.9 maps the whole rect with
#: mapRectToScene). Dock items zoom through a Scale transform, so there a
#: zoomed item keeps its base width and height and only its origin moves.
EXTENTS_IGNORE_SCALE: bool = env.QT_VERSION < (6, 9)


def painted_rect(rect: Rect, rest: Rect) -> Rect:
    """Where a bottom-edge dock item is drawn, from its AT-SPI ``rect`` and
    ``rest``, the same item's rect while unzoomed (both in the same
    coordinates, surface-local or screen).

    DockCell.qml scales the item about the centre of its bottom side, then
    translates it along the dock by its zoom offset (the Parabolic style
    pushes neighbours aside). With Qt >= 6.9 ``rect`` already is the
    transformed rect and is returned as is. With older Qt
    (:data:`EXTENTS_IGNORE_SCALE`) ``rect`` is the transformed top-left corner
    with the unscaled size, so the zoom factor s comes from how far the corner
    rose above the resting one (the horizontal shift mixes scale and offset and
    is not used). Up to double size that is height * (s - 1). Past it only the
    icon, as wide as the item, adds to it: the strip for the indicator dots
    below keeps its double size (DockCell.maxIndicatorScale).
    """
    if not EXTENTS_IGNORE_SCALE:
        return rect
    assert (rect.width, rect.height) == (rest.width, rest.height), f"{rect} and rest rect {rest} differ in size"
    rise = rest.y - rect.y
    scale = 1 + rise / rest.height if rise <= rest.height else 2 + (rise - rest.height) / rest.width
    return Rect(rect.x, rect.y, round(rest.width * scale), round(rest.height * scale))



class Frame(NamedTuple):
    """An element as krema drew it, ``ms`` after :meth:`Krema.watch`."""

    ms: int
    showing: bool
    rect: Rect


class Krema:
    """One krema instance with private XDG dirs under ``home``.

    ``config`` (see krema_e2e.config.write_kremarc for the format) is written
    to ``$XDG_CONFIG_HOME/kremarc`` before the first start; ``None`` writes
    DEFAULT_CONFIG, ``{}`` writes nothing (krema's built-in defaults).
    """

    def __init__(self, home: Path, config: Mapping[str, Any] | None = None, name: str = "krema") -> None:
        self.home = Path(home)
        self.name = name
        self.process: subprocess.Popen | None = None
        self.tree: Tree | None = None
        self._driver: webdriver.Remote | None = None
        self._starts = 0
        for d in ("config", "data", "cache", "state"):
            (self.home / d).mkdir(parents=True, exist_ok=True)
        cfg = DEFAULT_CONFIG if config is None else config
        if cfg:
            self.write_config(cfg)

    # ---------------------------------------------------------------- lifecycle
    @property
    def config_path(self) -> Path:
        return self.home / "config" / "kremarc"

    @property
    def pid(self) -> int:
        assert self.process is not None, "krema is not running"
        return self.process.pid

    @property
    def log_path(self) -> Path:
        return env.artifact_path(f"{self.name}/krema-{self._starts}.log")

    def environment(self) -> dict[str, str]:
        """The environment of this krema, also for a tool that prepares its
        data before the start (kbuildsycoca6)."""
        COMPILE_CACHE.mkdir(parents=True, exist_ok=True)
        data = self.home / "data"
        if not DATA_HOME.is_symlink() or DATA_HOME.readlink() != data:
            DATA_HOME.unlink(missing_ok=True)
            DATA_HOME.symlink_to(data)
        e = dict(os.environ)
        e.update(
            XDG_CONFIG_HOME=str(self.home / "config"),
            XDG_DATA_HOME=str(DATA_HOME),
            XDG_CACHE_HOME=str(self.home / "cache"),
            XDG_STATE_HOME=str(self.home / "state"),
            QT_ACCESSIBILITY="1",
            QT_LINUX_ACCESSIBILITY_ALWAYS_ON="1",
            QT_QPA_PLATFORM="wayland",
            QT_LOGGING_RULES="krema.*=true",
            # Compiled QML and shaders depend on the installed files alone. The
            # first krema of the session compiles them, as after an upgrade;
            # the later ones find them, like every other start on a desktop.
            QML_DISK_CACHE_PATH=str(COMPILE_CACHE / "qml"),
            MESA_SHADER_CACHE_DIR=str(COMPILE_CACHE / "mesa"),
        )
        if not (data / "applications").exists():
            # Without desktop files of its own it needs no database of its own
            # either. KDE rebuilds a shared one that no longer fits.
            e["KDESYCOCA"] = str(COMPILE_CACHE / "ksycoca")
        return e

    def start(self) -> None:
        """Launch krema, connect to its accessibility tree and wait until the
        dock tool bar exists and KWin has mapped the dock."""
        assert self.process is None, "already running"
        # KDBusService(Unique): a previous instance must be gone first.
        wait_until(lambda: not dbus.has_name("org.kde.krema"), message="previous krema to release org.kde.krema")
        self._starts += 1
        log = open(self.log_path, "wb")
        socket = self.home / "tree.sock"
        plugin = {"QT_PLUGIN_PATH": PLUGIN_PATH, "QT_QPA_GENERIC_PLUGINS": f"kremaaccessibletree:{socket}"}
        self.process = subprocess.Popen([env.KREMA_BINARY], env={**self.environment(), **plugin}, stdout=log, stderr=subprocess.STDOUT)
        log.close()

        def connected() -> bool:
            if self.is_running():
                self.tree = Tree(self.pid, socket)
            return True

        wait_until(connected, interval=0.02, message="krema's accessibility tree")
        self._assert_running()
        # One poll for both conditions: the dock frame XPath in surface_rect
        # matches only a frame whose child is the dock tool bar, so a surface
        # rect means the tool bar is in the tree too.
        wait_until(
            lambda: self.surface_rect("dock"),
            message=lambda: "dock surface mapped by KWin" if self.find(TOOLBAR_XPATH) is not None else "dock tool bar",
        )
        # KWin tells a new surface about the pointer that rests on it, and to
        # krema that is a pointer that moves: it would end a keyboard
        # navigation that a test starts before.
        wait_stable(lambda: self.surface_rect("dock"), duration=0.3, at_rest=self.at_rest)
        # With 800 ms a stall after the press of a click or drag opens the menu.
        self.set_press_and_hold(600_000)

    def stop(self, kill: bool = False) -> None:
        """Quit the webdriver session and terminate krema (SIGTERM, then
        SIGKILL). ``kill``: at once, when nobody reads what it would save."""
        if self._driver is not None:
            try:
                self._driver.quit()
            except Exception:  # noqa: BLE001 - teardown
                pass
            self._driver = None
        if self.tree is not None:
            self.tree.close()
            self.tree = None
        if self.process is not None:
            if self.process.poll() is None:
                self.process.send_signal(signal.SIGKILL if kill else signal.SIGTERM)
                try:
                    self.process.wait(WAIT_LIMIT)
                except subprocess.TimeoutExpired:
                    self.process.kill()
                    self.process.wait(WAIT_LIMIT)
            self.process = None

    def restart(self) -> None:
        """stop() + start(); XDG dirs and kremarc are preserved."""
        self.stop()
        self.start()

    def is_running(self) -> bool:
        return self.process is not None and self.process.poll() is None

    @property
    def driver(self) -> webdriver.Remote:
        """A webdriver session on krema's real AT-SPI tree, attached on first
        use. A lookup there takes tens of ms: only for what :attr:`tree` does
        not do, such as AT-SPI actions."""
        if self._driver is None:
            self._assert_running()
            options = AppiumOptions()
            options.set_capability("app", str(self.pid))
            # Also the window in which the webdriver looks for the pid on the bus.
            options.set_capability("timeouts", {"implicit": 15000})
            self._driver = webdriver.Remote(command_executor=env.WEBDRIVER_URL, options=options)
            # One lookup pass per request; helpers poll with wait_until instead.
            request = urllib.request.Request(
                f"{env.WEBDRIVER_URL}/session/{self._driver.session_id}/timeouts/implicit_wait",
                data=json.dumps({"ms": 50}).encode(),
                headers={"Content-Type": "application/json"},
                method="POST",
            )
            urllib.request.urlopen(request, timeout=WAIT_LIMIT).read()
        return self._driver

    def at_rest(self) -> bool:
        """See :meth:`Tree.at_rest`; for ``wait_stable(at_rest=...)``."""
        assert self.tree is not None, "krema is not running"
        return self.tree.at_rest()

    def watch(self, element: Element) -> None:
        """Record ``element`` at every frame krema draws from now on, for
        :meth:`frames`. For what is on screen only for a moment: a busy
        machine looks too late."""
        assert self.tree is not None
        self.tree.watch(element.id)

    def frames(self) -> list[Frame]:
        """Different states of the watched element so far, oldest first."""
        assert self.tree is not None
        return [
            Frame(ms, "showing" in node.get("states").split(", "), Rect(*(int(node.get(k)) for k in ("x", "y", "width", "height"))))
            for ms, node in self.tree.watched()[1]
        ]

    def pointer_moved(self) -> int:
        """When krema first got a motion or leave of the pointer, in ms after
        :meth:`watch`; -1 if not yet. Call :meth:`at_rest` before ``watch``,
        so that earlier motion is over."""
        assert self.tree is not None
        return self.tree.watched()[0]

    def set_press_and_hold(self, ms: int) -> None:
        """How long the left button has to rest on an item to open its menu
        (Qt's mousePressAndHoldInterval, 800 ms). :meth:`start` makes it 10
        minutes; tst_dock_main.qml tests the menu."""
        assert self.tree is not None
        self.tree.ask(f"hold {ms}")

    def _assert_running(self) -> None:
        if not self.is_running():
            code = None if self.process is None else self.process.returncode
            raise RuntimeError(f"krema is not running (exit code {code}); see {self.log_path}")

    # ------------------------------------------------------------------ config
    def write_config(self, settings: Mapping[str, Any]) -> None:
        """(Over)write kremarc. Takes effect on the next (re)start."""
        kcfg.write_kremarc(self.config_path, settings)

    def read_config(self) -> dict[str, dict[str, str]]:
        """Parse the current kremarc: ``{group: {key: raw value}}``."""
        return kcfg.read_kremarc(self.config_path)

    # ------------------------------------------------------------------ lookup
    def find(self, xpath: str) -> Element | None:
        """First element matching ``xpath`` in krema's accessibility tree, or
        None. Tag names are AT-SPI role names with '_' for ' ' (tool_bar,
        button, popup_menu, frame, label, ...); attributes: name, description,
        states."""
        found = self.find_all(xpath)
        return found[0] if found else None

    def find_all(self, xpath: str) -> list[Element]:
        assert self.tree is not None, "krema is not running"
        return self.tree.find_all(xpath)

    def wait_for(self, xpath: str) -> Element:
        return wait_until(lambda: self.find(xpath), message=f"{xpath} in krema's accessibility tree")

    def toolbar(self) -> Element:
        return self.wait_for(TOOLBAR_XPATH)

    def items(self) -> list[Element]:
        """Dock item buttons in visual order.

        An app that starts first has a launch placeholder, which bears the app's
        name. The item of its window, which bears the title, replaces it."""
        return self.find_all(ITEMS_XPATH)

    def item_names(self) -> list[str]:
        """Accessible names of the dock items in order. Resolved apps use the
        .desktop Name (``Krema Test Window``); pinned launchers whose desktop
        file is missing show the desktop id (``org.kde.dolphin.desktop``)."""
        return [item.found.get("name") for item in self.items()]

    def item(self, name: str) -> Element | None:
        return self.find(f"{ITEMS_XPATH}[@name={_xpath_str(name)}]")

    def wait_for_item(self, name: str) -> Element:
        return wait_until(lambda: self.item(name), message=lambda: f"dock item {name!r} (have {self.item_names()})")

    def item_accessible(self, name: str) -> Any | None:
        """Dock item ``name`` as a pyatspi Accessible (the node :meth:`item`
        finds), or None. Call ``clear_cache()`` on it before reading states
        (libatspi may cache them)."""
        import pyatspi  # noqa: PLC0415 - only in-process readers need it

        app = next((a for a in pyatspi.Registry.getDesktop(0) if a is not None and a.get_process_id() == self.pid), None)
        if app is None:
            return None
        toolbar = pyatspi.findDescendant(app, lambda n: n.getRoleName() == "tool bar" and n.name == "Krema Dock")
        if toolbar is None:
            return None
        return next((c for c in toolbar if c is not None and c.getRoleName() == "button" and c.name == name), None)

    def wait_for_settled_item(self, name: str) -> None:
        """Wait until the item of a new window has its place. The dock takes it
        out and in again while its details arrive, and an item that comes
        meanwhile gets the place before it."""
        wait_stable(self.item_names, at_rest=self.at_rest, accept=lambda names: name in names)

    def wait_for_no_item(self, name: str) -> None:
        wait_until(lambda: self.item(name) is None, message=f"dock item {name!r} to disappear")

    def focused_item(self) -> str | None:
        """Name of the dock item with the AT-SPI ``focused`` state."""
        el = self.find(f"{ITEMS_XPATH}[contains(@states, 'focused')]")
        return el.get_attribute("name") if el is not None else None

    def wait_keyboard_focus(self, surface: str = "dock") -> None:
        """Wait until KWin gives krema's ``surface`` keyboard focus (its
        window is KWin's active window).

        Keyboard navigation marks a dock item focused in the AT-SPI tree as
        soon as krema's QML enters it, before KWin has applied the layer
        surface's exclusive keyboard interactivity (wl_keyboard.enter follows
        with the next commit). A key sent in between goes to the previously
        active window, so wait for this before the first key."""

        def has_focus() -> bool:
            frame = self.find(self._frame_xpath(surface))
            w = kwin.active_window()
            return (
                frame is not None
                and w is not None
                and w.pid == self.pid
                and (w.client_width, w.client_height) == (Rect.of(frame).width, Rect.of(frame).height)
            )

        wait_until(has_focus, message=f"KWin keyboard focus on krema's {surface} surface")

    def preview_popup(self) -> Element | None:
        """The preview ``[popup menu]`` (exists while hidden, with 0x0 size)."""
        return self.find(PREVIEW_XPATH)

    def preview_visible(self) -> bool:
        """Whether a preview is open on any output: each dock has its own."""
        return any(has_state(el, "showing") and el.rect["width"] > 0 for el in self.find_all(PREVIEW_XPATH))

    def thumbnails(self) -> list[Element]:
        """Thumbnail buttons of the preview popup (name = window title)."""
        return self.find_all(THUMBNAILS_XPATH)

    def settings(self) -> Element | None:
        """The Settings window's AT-SPI frame (None until opened)."""
        return self.find(SETTINGS_XPATH)

    def page_source(self) -> str:
        """Krema's whole accessibility tree as XML."""
        assert self.tree is not None, "krema is not running"
        return self.tree.xml().decode()

    # ---------------------------------------------------------------- geometry
    def windows(self) -> list[kwin.Window]:
        """KWin windows owned by this krema (dock, preview, settings, ...)."""
        return [w for w in kwin.windows() if w.pid == self.pid]

    def _frame_xpath(self, surface: str) -> str:
        return {
            "dock": f"{DOCK_FRAMES_XPATH}[{_TOOLBAR}]",
            "preview": f"/*/frame[.{PREVIEW_XPATH}]",
            "settings": SETTINGS_XPATH,
        }[surface]

    def surface_rect(self, surface: str = "dock") -> Rect | None:
        """Screen geometry of a krema surface ("dock", "preview" or
        "settings"): KWin's client geometry of the krema window whose size
        matches the surface's AT-SPI frame. None while unmapped."""
        frame = self.find(self._frame_xpath(surface))
        if frame is None:
            return None
        fr = Rect(**frame.found_rect)
        for w in self.windows():
            if (w.client_width, w.client_height) == (fr.width, fr.height):
                return Rect(w.client_x, w.client_y, w.client_width, w.client_height)
        return None

    def to_screen(self, rect: Rect, surface: str = "dock") -> Rect:
        """Convert a surface-local AT-SPI rect to global screen coordinates.

        Secondary-output Settings children already include their output's
        horizontal offset; primary-output and dock/preview children remain local.
        """
        return self._to_screen([rect], surface)[0]

    def _to_screen(self, rects: Iterable[Rect], surface: str) -> list[Rect]:
        origin = wait_until(lambda: self.surface_rect(surface), message=f"{surface} surface geometry")
        output_x = (origin.x // env.SCREEN_WIDTH) * env.SCREEN_WIDTH
        shift = output_x if surface == "settings" else 0
        return [
            Rect(origin.x + r.x - (shift if r.x >= shift else 0), origin.y + r.y, r.width, r.height) for r in rects
        ]

    def screen_rect(self, element: Element, surface: str = "dock") -> Rect:
        return self.to_screen(Rect.of(element), surface)

    def screen_rects(self, elements: Iterable[Element], surface: str = "dock") -> list[Rect]:
        """``screen_rect`` of several elements of one surface, whose own
        geometry is looked up once for all of them."""
        return self._to_screen([Rect.of(e) for e in elements], surface)

    def item_rects(self, names: Iterable[str] | None = None) -> dict[str, Rect]:
        """Screen rect of every dock item by name, in dock order; with
        ``names``, of those items, waiting for each to exist."""
        wanted = None if names is None else list(names)

        def lookup() -> dict[str, Rect]:
            return {item.found.get("name"): Rect(**item.found_rect) for item in self.items()}

        def complete() -> dict[str, Rect] | None:
            found = lookup()
            return {name: found[name] for name in wanted} if all(name in found for name in wanted) else None

        rects = lookup() if wanted is None else wait_until(complete, message=lambda: f"dock items {wanted} (have {self.item_names()})")
        return dict(zip(rects, self._to_screen(rects.values(), "dock"), strict=True))

    def item_center(self, name: str) -> tuple[int, int]:
        """Screen coordinates of the centre of dock item ``name``."""
        return self.screen_rect(self.wait_for_item(name)).center

    def wait_for_windows(self) -> None:
        """Wait until the dock shows every window that KWin lists. An item that
        arrives later moves the others, or takes the middle of an empty dock,
        between the choice of a place and the click there."""

        def missing() -> list[str]:
            items = self.items()
            names = {item.found.get("name") for item in items}
            # The item of several windows bears the app's name and their number.
            counts = (re.search(r"\b(\d+) windows?\b", item.found.get("description") or "") for item in items)
            titles = [w.title for w in kwin.app_windows() if w.title not in names]
            docks = len(self.find_all(TOOLBAR_XPATH))  # each shows every window
            return titles if len(titles) * docks > sum(int(c[1]) for c in counts if c) else []

        wait_until(lambda: not missing(), message=lambda: f"an item for every window (without: {missing()}, items: {self.item_names()})")

    def settled_item_center(self, name: str) -> tuple[int, int]:
        """``item_center`` once it stops moving. Adding or removing an item
        animates the panel width (main.qml ``Behavior on width``) and shifts
        its neighbours; pointer input aimed at a moving centre lands on the
        wrong item. That animation starts with the change, so 0.3 s is enough
        (tests/appium/README.md)."""
        self.wait_for_windows()
        return wait_stable(lambda: self.item_center(name), duration=0.3, at_rest=self.at_rest)

    # ------------------------------------------------------------------- input
    def hover_item(self, name: str, steps: int = 5, step_ms: int = 40, *, at: tuple[int, int] | None = None) -> None:
        """Glide the pointer onto item ``name`` from just above the dock
        (gradual, so enter/hover handlers run like with a real mouse).
        ``at`` is the item's centre when the caller has just seen it at rest."""
        x, y = at or self.settled_item_center(name)
        dock = self.surface_rect("dock") or Rect(0, env.SCREEN_HEIGHT - 1, env.SCREEN_WIDTH, 1)
        start = (x, max(0, dock.y - 40))
        # Teleport to ``start`` and glide down in one inputsynth run.
        inp.move_path([start, *inp.line(start, (x, y), steps)], step_ms)

    def click_item(self, name: str, button: str = "left") -> None:
        """Real pointer click on the centre of dock item ``name``."""
        inp.click(*self.settled_item_center(name), button=button)

    def scroll_item(self, name: str, dy: int = 15) -> None:
        inp.scroll(*self.settled_item_center(name), dy=dy)

    def move_away(self, close_preview: bool = True) -> None:
        """Glide the pointer to the top centre, away from the dock.

        Hovering a task item opens its preview popup after ``PreviewHoverDelay``;
        while that popup is alive the item still counts as hovered and stays
        zoomed. When ``close_preview`` is set (the default) this waits for the
        preview to be dismissed, so the dock truly returns to its rest state.
        """
        inp.move_path(inp.line((env.SCREEN_WIDTH // 2, env.SCREEN_HEIGHT - 1), (env.SCREEN_WIDTH // 2, 20), 4), 20)
        if close_preview:
            wait_until(lambda: not self.preview_visible(), message="preview to close after moving away")


    # ------------------------------------------------------------ context menu
    def open_context_menu(self, name: str) -> kwin.Window:
        """Right-click item ``name`` and wait for the QMenu popup. Qt keeps
        popup menus out of the AT-SPI tree, so the result is the KWin window
        (its geometry is the menu's screen rect)."""
        before = {w.internal_id for w in self.windows()}
        self.click_item(name, button="right")
        return wait_until(
            lambda: next((w for w in self.windows() if w.internal_id not in before and not w.normal_window), None),
            message=f"context menu of {name!r}",
        )

    def choose_context_menu_entry(self, label: str, entries: list[str]) -> None:
        """Activate ``label`` in the open context menu with the keyboard
        (Down x position, Return). ``entries`` are the enabled entries in
        order, see :func:`context_menu_entries`."""
        for _ in range(entries.index(label) + 1):
            inp.key("Down")
        inp.key("Return")

    def open_dock_context_menu(self, *, surface: Rect | None = None, items: Sequence[Element] | None = None) -> kwin.Window:
        """Clear hover zoom, then approach the visible row's inner padding.

        The caller must keep the dock visible throughout this pointer route.
        This works with an empty dock too. Pass the surface and its items when
        targeting another output.
        """
        self.wait_for_windows()
        before = {w.internal_id for w in self.windows()}
        area = surface or wait_until(lambda: self.surface_rect(), message="dock geometry")
        settings = self.read_config().get("General", {})
        edge = int(settings.get("Edge", kcfg.EDGE_BOTTOM))
        dock_items = self.items() if items is None else items
        output = Rect(
            (area.center[0] // env.SCREEN_WIDTH) * env.SCREEN_WIDTH,
            0,
            env.SCREEN_WIDTH,
            env.SCREEN_HEIGHT,
        )
        first = None
        if dock_items:
            # Leave the whole surface, not just a resting icon slot: an
            # InPlace icon can cover the resting panel while magnified.
            inp.move_path(inp.line(kwin.cursor_pos(), dock_menu_neutral_point(edge, output), 12), 15)
            wait_until(lambda: not self.preview_visible(), message="preview to close before dock menu")
            icon = int(settings.get("IconSize", 48))

            def unzoomed() -> Rect | None:
                rect = self.screen_rect(dock_items[0])
                extent = rect.width if edge <= kcfg.EDGE_BOTTOM else rect.height
                return rect if extent == icon else None

            wait_until(unzoomed, message="dock zoom to retract")

            def stable_visible_rest() -> Rect | None:
                rect = self.screen_rect(dock_items[0])
                extent = rect.width if edge <= kcfg.EDGE_BOTTOM else rect.height
                assert (
                    has_state(dock_items[0], "showing")
                    and rect.width > 0
                    and rect.height > 0
                    and area.contains(rect.x, rect.y)
                    and area.contains(rect.x + rect.width - 1, rect.y + rect.height - 1)
                    and output.contains(rect.x, rect.y)
                    and output.contains(rect.x + rect.width - 1, rect.y + rect.height - 1)
                ), f"dock item {rect} is hidden or outside area/output; caller must keep the dock visible: area={area}, output={output}"
                return rect if extent == icon else None
            first = wait_stable(stable_visible_rest, duration=0.15, accept=lambda rect: rect is not None, at_rest=self.at_rest)
        target = dock_padding_target(area, settings, first)
        assert area.contains(*target) and output.contains(*target), (
            f"dock padding target {target} outside area/output: area={area}, output={output}, first={first}, edge={edge}"
        )
        inp.move_path(inp.line(kwin.cursor_pos(), target, 12), 15)
        inp.click(*target, button="right")
        return wait_until(
            lambda: next((w for w in self.windows() if w.internal_id not in before and not w.normal_window and not w.special_window and not w.skip_taskbar), None),
            message="dock context menu",
        )

    def open_dock_context_menu_keyboard(self) -> kwin.Window:
        """Focus the dock through KGlobalAccel and send Shift+F10.

        Wait for compositor keyboard focus before sending real key input, and
        return the newly mapped native menu reported by KWin.
        """
        invoke_shortcut("focus-dock")
        self.wait_keyboard_focus()
        before = {w.internal_id for w in self.windows()}
        inp.key("Shift", "F10")
        return wait_until(
            lambda: next((w for w in self.windows() if w.internal_id not in before and not w.normal_window and not w.special_window and not w.skip_taskbar), None),
            message="keyboard-opened dock context menu",
        )

    def open_settings(self) -> kwin.Window:
        """Open Settings through the keyboard dock menu and await activation."""
        self.open_dock_context_menu_keyboard()
        self.choose_context_menu_entry("Settings...", DOCK_CONTEXT_MENU_ENTRIES)
        win = wait_until(
            lambda: next((w for w in self.windows() if w.normal_window and not w.skip_taskbar and w.title.startswith("Settings")), None),
            message="Settings window",
        )
        # Post-restart Wayland activation can leave Settings mapped but inactive; use
        # the existing KWin test setup to activate it before input.
        if (active := kwin.active_window()) is None or active.internal_id != win.internal_id:
            kwin.activate(win.internal_id)
        wait_until(
            lambda: (active := kwin.active_window()) is not None and active.internal_id == win.internal_id,
            message="Settings window to become active",
        )
        return win

    def screenshot(self, name: str, area: tuple[int, int, int, int] | None = None) -> Image.Image:
        """Screen image (RGB, screen coordinates), also saved as PNG to
        ``artifacts/<krema name>/<name>.png``. With ``area`` only that part is
        captured and the rest is black; see :func:`kwin.screenshot`."""
        return kwin.screenshot(env.artifact_path(f"{self.name}/{name}.png"), area)


def has_state(element: Element, state: str) -> bool:
    """Whether ``element`` currently has the AT-SPI ``state`` (``focused``,
    ``showing``, ``visible``, ``focusable``, ``sensitive``, ``active``...)."""
    return str(element.get_attribute(state)).lower() == "true"


class DescriptionChanges:
    """Collects AT-SPI ``object:property-change:accessible-description``
    events in arrival order: every description an element takes on, including
    states too short for a page_source() poll to see (a dock item's
    "Starting" launch feedback). Pumped on the default GLib main context like
    :class:`krema_e2e.preview.Announcements`."""

    EVENT = "object:property-change:accessible-description"

    def __init__(self) -> None:
        import pyatspi  # noqa: PLC0415 - only this helper needs it

        self._registry = pyatspi.Registry
        self._events: list[tuple[str, str]] = []
        self._registry.registerEventListener(self._on_event, self.EVENT)

    def _on_event(self, event) -> None:  # noqa: ANN001 - pyatspi event
        app = event.host_application.name if event.host_application is not None else ""
        self._events.append((app, str(event.any_data)))

    def texts(self, app: str | None = None) -> list[str]:
        """Descriptions received so far (from application ``app``)."""
        from gi.repository import GLib  # noqa: PLC0415

        ctx = GLib.MainContext.default()
        while ctx.iteration(False):
            pass
        return [text for a, text in self._events if app is None or a == app]

    def close(self) -> None:
        self._registry.deregisterEventListener(self._on_event, self.EVENT)


def context_menu_entries(
    pinned: bool, is_window: bool, has_notifications: bool = False, desktop_actions: Sequence[str] = (), windows: Sequence[str] = (), installed: bool = True
) -> list[str]:
    """Enabled entries of a dock item's context menu in order (the disabled
    app-name header and separators are skipped by keyboard navigation);
    mirrors src/models/dockcontextmenu.cpp. ``desktop_actions`` are the
    visible desktop-file actions of the app, in their Actions= order;
    ``windows`` the titles of a group's windows; a window of an app that is not
    ``installed`` cannot open another one. The E2E session has one
    virtual desktop and activity, and its test apps have no recent files, so
    those entries are missing."""
    entries = [*windows, *desktop_actions]
    if installed:
        entries.append("Open New Window")
    entries.append("Unpin from Dock" if pinned else "Pin to Dock")
    if is_window:
        entries.append("More")
    if has_notifications:
        entries.append("Clear Notifications")
    entries.append("Krema Settings...")
    if is_window:
        entries.append("Close All" if windows else "Close")
    return entries


#: Enabled entries of the "More" submenu of a normal window (Plasma 6.8).
MORE_MENU_ENTRIES = ["Move", "Resize", "Maximize", "Minimize", "Keep Above Others", "Keep Below Others", "Fullscreen", "No Titlebar and Frame", "Hide from Screencast"]


DOCK_CONTEXT_MENU_ENTRIES = ["Settings...", "About Krema", "Quit Krema"]


def dock_menu_neutral_point(edge: int, output: Rect) -> tuple[int, int]:
    """Middle of the output edge opposite the dock.

    A pointer that rests on an open preview keeps it open and the dock zoomed.
    No preview reaches this point, whatever its size and whether or not it is
    open yet: PreviewController::applyEdgeLayout keeps kScreenPadding (8 px)
    free there.
    """
    x, y = output.center
    if edge == kcfg.EDGE_TOP:
        return x, output.y + output.height - 1
    if edge == kcfg.EDGE_BOTTOM:
        return x, output.y
    if edge == kcfg.EDGE_LEFT:
        return output.x + output.width - 1, y
    if edge == kcfg.EDGE_RIGHT:
        return output.x, y
    raise ValueError(f"unknown dock edge {edge}")


def dock_padding_target(area: Rect, settings: Mapping[str, Any], first: Rect | None = None) -> tuple[int, int]:
    """Inner leading corner beside an observed, fully unzoomed delegate.

    Approach from the desktop side so the pointer never crosses an icon.
    The secondary coordinate is outside the delegate's hit span, even when
    large spacing extends the primary hit slot across the panel's padding.
    """
    edge = int(settings.get("Edge", kcfg.EDGE_BOTTOM))
    if first is not None:
        assert (
            first.width > 0
            and first.height > 0
            and area.contains(first.x, first.y)
            and area.contains(first.x + first.width - 1, first.y + first.height - 1)
        ), f"dock item {first} is outside dock surface {area}"
        if edge == kcfg.EDGE_TOP:
            return first.x - 4, first.y + first.height + 4
        if edge == kcfg.EDGE_LEFT:
            return first.x + first.width + 4, first.y - 4
        return first.x - 4, first.y - 4
    icon = int(settings.get("IconSize", 48))
    floating = str(settings.get("Floating", "true")).lower() == "true"
    margin = int(settings.get("FloatingMargin", 8)) if floating else 0
    depth = margin + icon / 2
    if edge == kcfg.EDGE_TOP:
        return area.center[0], round(area.y + depth)
    if edge == kcfg.EDGE_BOTTOM:
        return area.center[0], round(area.y + area.height - depth)
    if edge == kcfg.EDGE_LEFT:
        return round(area.x + depth), area.center[1]
    return round(area.x + area.width - depth), area.center[1]


def _xpath_str(s: str) -> str:
    if "'" not in s:
        return f"'{s}'"
    if '"' not in s:
        return f'"{s}"'
    return "concat(" + ", \"'\", ".join(f"'{p}'" for p in s.split("'")) + ")"
