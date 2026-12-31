# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""E2E automation of tests/e2e/scenarios/06-settings.md (SET-001..SET-034).

The real Kirigami settings window is driven with real pointer and
keyboard input (KWin fake-input) and located through AT-SPI. Every test
checks both directions: the UI change is persisted to kremarc and it takes
effect on the running dock (AT-SPI item geometry/visibility, KWin surface
geometry, rendered pixels).

AT-SPI facts this relies on (probed in this harness):

* The settings frame is ``frame[@name='Settings']``; its sidebar is the
  ``list[@name='Settings pages']`` whose ``list_item`` children described
  "Settings page: <name>" are the pages (the checked one is shown). Pages
  are named after their entry and loaded one at a time next to the sidebar;
  Size & Zoom is the default page.
* A page has a fixed header (title, optional main switch, Undo, Redo,
  Restore Defaults, Exact Values), a stage below it that shrinks but stays
  pinned, and groups that scroll below and under the stage.
* Pickers (ChoiceCards, swatches, the Screen edge zones, the badges
  on the stage, the easings) are ``radio_button`` elements named after the option,
  inside the picker's group element (``*[@name=<setting>]``); the selected
  option has the ``checked`` state.
* Handles, tracks and timelines are ``slider[@name=<setting>]`` whose
  ``value`` is the setting. They are driven like a user: a click on the knob
  focuses the slider without changing it, then keys step it.
* Cards that are a setting of their own are ``check_box`` elements.
* Exact Values (Ctrl+E) is a group of ``spin_button[@name=<setting>]``.
* Rows below the fold have no ``showing`` state and a 0x0 rect until the page
  is wheel-scrolled.
* The last swatch of a colour row opens a popover inside the window: a group
  (``*[@name='Choose tint color']``) of sliders that apply live. Its text
  field "Hex value" is there only while Exact Values is open.

SET-008 and SET-012 need two outputs and run in their own session:
``KREMA_E2E_OUTPUT_COUNT=2 tests/appium/run-e2e.sh -m outputs``.
SET-013 also has a two-output shared-dock case; SET-012's subset test uses
``KREMA_E2E_OUTPUT_COUNT=3``.
"""

from __future__ import annotations

import locale
import math
import os
import signal
import struct
import subprocess
import time
from pathlib import Path
from typing import Callable

import pyatspi
import pytest
from gi.repository import GLib

from krema_e2e import config as kcfg
from krema_e2e import dbus, env, kwin, shortcuts
from krema_e2e import input as inp
from krema_e2e import preview as pv
from krema_e2e.krema import (
    PAGE_ROLE,
    PREVIEW_XPATH,
    SETTINGS_PAGES_XPATH,
    SETTINGS_SIDEBAR_XPATH,
    TOOLBAR_XPATH,
    DOCK_CONTEXT_MENU_ENTRIES,
    Krema,
    Rect,
    has_state,
    painted_rect,
)
from krema_e2e.shortcuts import invoke_shortcut
from krema_e2e.tree import Tree
from krema_e2e.waits import WAIT_LIMIT, WaitTimeout, wait_stable, wait_until
from krema_e2e.windows import TestWindow, TestWindows

SETTINGS = "//frame[@name='Settings']"
SIDEBAR = SETTINGS_PAGES_XPATH
SETTINGS_TITLE = "Settings — Krema"
PAGES = [
    "Dock Items",
    "Right-Click Menu",
    "Size & Zoom",
    "Position",
    "Look",
    "Light & Shadow",
    "Attention & Badges",
    "Behavior",
    "Displays & Desktops",
    "Window Previews",
    "About",
]
ICON_SIZE_SLIDER = f"{SETTINGS}//slider[@name='Icon size']"
W, H = env.SCREEN_WIDTH, env.SCREEN_HEIGHT
#: Dock-only context menu, shared by all settings entry points.
ENTRIES = DOCK_CONTEXT_MENU_ENTRIES


# --------------------------------------------------------------------- helpers
def settings_windows(krema: Krema) -> list[kwin.Window]:
    return [w for w in krema.windows() if w.normal_window and not w.skip_taskbar and w.title.startswith("Settings")]


def sample_settings_y(krema: Krema, duration: float = 1.0) -> list[int]:
    """Sample the Settings frame from KWin during a layer-surface transition."""
    samples: list[int] = []
    deadline = time.monotonic() + duration
    while time.monotonic() < deadline:
        windows = settings_windows(krema)
        if windows:
            samples.append(windows[0].y)
        time.sleep(0.01)
    return samples


#: Thickness of krema's edge strips (kEdgeTriggerThickness): the Follow Active
#: Mouse trigger maps one on each inactive output. They are not docks.
EDGE_TRIGGER_PX = 4


def dock_surfaces(krema: Krema) -> list[kwin.Window]:
    """Mapped dock surfaces of this krema (layer-shell, full output width,
    anchored to the bottom edge, taller than an edge strip), sorted left to right."""
    out = [
        w
        for w in krema.windows()
        if w.skip_taskbar
        and not w.desktops
        and w.client_width == W
        and w.client_y + w.client_height == H
        and w.client_height > EDGE_TRIGGER_PX
    ]
    return sorted(out, key=lambda w: w.client_x)

def _item_has_description(krema: Krema, name: str, part: str) -> bool:
    item = krema.item_accessible(name)
    if item is None:
        return False
    item.clear_cache()
    return part in (item.description or "")


def preview_surfaces(krema: Krema) -> list[kwin.Window]:
    """Pre-shown bottom-edge preview layer surfaces above the dock band."""
    return sorted(
        [
            w
            for w in krema.windows()
            if w.skip_taskbar
            and not w.desktops
            and w.client_width == W
            and w.client_y + w.client_height < H - EDGE_TRIGGER_PX
            and w.client_height > EDGE_TRIGGER_PX
        ],
        key=lambda w: w.client_x,
    )


def click_el(krema: Krema, el, surface: str = "settings", button: str = "left") -> None:
    target = krema.screen_rect(el, surface).center
    if surface == "settings" and target[0] >= W:
        inp.move_path(inp.line(kwin.cursor_pos(), target, 8), step_ms=20)
        inp.click(button=button)
    else:
        inp.click(*target, button=button)


def focus_search(krema: Krema) -> None:
    """Click into the search field and wait for its focus: see inp.click()
    about keys after a click."""
    search = krema.wait_for(f"{SETTINGS}//text[@name='Search settings']")
    # Not while krema still lays out a page or window that has just opened: the
    # field may move away from the click.
    settled_rect(krema, search)
    click_el(krema, search)
    wait_until(lambda: has_state(search, "focused"), message="the click to reach the search field")


def holds(predicate: Callable[[], bool], duration: float, message: str) -> None:
    """Assert ``predicate`` stays true for ``duration`` seconds (polled)."""
    deadline = time.monotonic() + duration
    while time.monotonic() < deadline:
        assert predicate(), message
        time.sleep(0.05)


def current_page(krema: Krema) -> str | None:
    """Name of the checked sidebar entry, i.e. the shown page."""
    entry = krema.find(f"{SIDEBAR}[contains(@states, 'checked')]")
    return entry.get_attribute("name") if entry is not None else None


def page_viewport(krema: Krema) -> Rect:
    """Surface-local rect of the current page that the pointer can reach: the
    page without what lies below the screen or behind a bottom dock."""

    def shown_page():
        page = krema.find(f"{SETTINGS}//{PAGE_ROLE}[@name='{current_page(krema)}']")
        return page if page is not None and has_state(page, "showing") and Rect.of(page).width else None

    view = Rect.of(wait_until(shown_page, message="settings page"))
    bottom = H
    if int(config_value(krema, "Edge") or kcfg.EDGE_BOTTOM) == kcfg.EDGE_BOTTOM:
        # 16 px: the panel's padding around its icons, with some slack.
        bottom = min([H, *(r.y - 16 for r in krema.screen_rects(krema.items()))])
    top = krema.to_screen(view, "settings").y
    return Rect(view.x, view.y, view.width, min(view.height, bottom - top))


def pinned_bottom(krema: Krema, view: Rect) -> int:
    """Where the scrolled groups come out from under the page's pinned stage.

    The stage has no accessible of its own: SettingsPage.qml puts it two grid
    units (subtitle and margin) below the header buttons and shrinks it to
    11 grid units. The sidebar is 13 grid units wide. Two units are slack."""
    button = krema.find(f"{SETTINGS}//button[@name='Restore Defaults']")
    if button is None or not has_state(button, "showing"):
        return view.y
    r = Rect.of(button)
    unit = Rect.of(krema.wait_for(SETTINGS_SIDEBAR_XPATH)).width / 13
    return r.y + r.height + round(15 * unit)


def scroll_into_view(krema: Krema, xpath: str):
    """Bring ``xpath`` of the settings page fully into view, clear of the
    pinned stage and at rest, as keyboard navigation does: a page shows the
    control that gets the focus. Else, and in the tests of the wheel, with
    :func:`wheel_into_view`."""
    view = page_viewport(krema)
    top = pinned_bottom(krema, view)
    el = krema.wait_for(xpath)
    for focus in (lambda: True, el.focus):
        if focus():
            r = settled_rect(krema, el)
            if in_view(el, r, top, view.y + view.height):
                return el
    return wheel_into_view(krema, xpath)


def settled_rect(krema: Krema, el) -> Rect:
    # Decide on the settled position only: each wheel step animates and a new
    # step during the animation adds to its end value, so acting on a
    # mid-animation rect overshoots and can oscillate around the target forever.
    return wait_stable(lambda: Rect.of(el), duration=0.3, at_rest=krema.at_rest)


def in_view(el, r: Rect, top: int, bottom: int) -> bool:
    return has_state(el, "showing") and bool(r.width) and r.y >= top and r.y + r.height <= bottom


def wheel_into_view(krema: Krema, xpath: str):
    """Wheel-scroll the settings page until ``xpath`` is fully visible, clear of
    the pinned stage and at rest."""
    view = page_viewport(krema)
    bottom = view.y + view.height
    # The page's left margin is empty for its whole height, so a wheel there
    # never reaches a focused slider, which would step.
    wheel_at = krema.to_screen(Rect(view.x + 8, view.y + view.height // 2, 1, 1), "settings")[:2]
    el = krema.wait_for(xpath)
    top = pinned_bottom(krema, view)
    r = settled_rect(krema, el)
    if in_view(el, r, top, bottom):
        return el
    if r.width == 0 or r.y + r.height <= bottom:
        # Unscrolled, the stage covers nothing: header, stage and first groups.
        inp.scroll(*wheel_at, dy=-15 * 40)
        r = settled_rect(krema, el)
        if in_view(el, r, view.y, bottom):
            return el
    notch = 0.0  # how far one notch scrolls the page, once a step has shown it
    for _ in range(60):
        below = r.width == 0 or r.y + r.height > bottom
        # As far as the element needs, by the distance of the earlier steps.
        # Until that is known, four notches while far away; one notch once the
        # element is within half a page, so a step can not jump over the
        # visible window.
        gap = (r.y + r.height - bottom) if below else (top - r.y)
        if r.width and notch:
            notches = max(1, math.ceil(gap / notch))
        else:
            notches = 1 if r.width and gap < view.height // 2 else 4
        before = r
        inp.scroll(*wheel_at, dy=15 * notches if below else -15 * notches)
        r = settled_rect(krema, el)
        if in_view(el, r, top, bottom):
            return el
        if before.width and r.width:
            # The largest: a step that the end of the page cut short is no measure.
            notch = max(notch, abs(r.y - before.y) / notches)
    raise AssertionError(f"could not scroll {xpath} into view (last rect {r})")


def open_page(krema: Krema, name: str) -> None:
    """Show page ``name`` through its Settings sidebar entry."""
    item = krema.wait_for(f"{SIDEBAR}[@name='{name}']")
    if has_state(item, "checked"):
        return

    def ready():
        if not has_state(item, "showing") or not has_state(item, "sensitive"):
            return None
        rect = krema.screen_rect(item, "settings")
        surface = krema.surface_rect("settings")
        if rect.width <= 0 or rect.height <= 0 or surface is None:
            return None
        return rect if surface.contains(*rect.center) else None

    wait_stable(ready, duration=0.2, accept=lambda rect: rect is not None, interval=0.05, at_rest=krema.at_rest)
    for attempt in range(2):
        click_el(krema, item)
        try:
            # Short only for the first click: a second one follows it.
            wait_until(lambda: current_page(krema) == name, timeout=WAIT_LIMIT if attempt else 5, message=f"page {name} selected")
            return
        except WaitTimeout:
            if attempt == 1:
                raise


# The decorations on the stage of Attention & Badges and their kremarc keys.
ICON_BADGES = "Around the icon"
DECORATIONS = {
    "Notification badge": "BadgeDecoration",
    "Open windows": "WindowDecoration",
    "Tray icon": "StatusDecoration",
    "Task progress": "ProgressDecoration",
    "Speaker badge": "AudioDecoration",
}


def card_xpath(group: str, option: str | None = None) -> str:
    """Radio button ``option`` (all options when None) of the picker ``group``."""
    xpath = f"{SETTINGS}//*[@name='{group}']//radio_button"
    return xpath + (f"[@name='{option}']" if option is not None else "")


def card_names(krema: Krema, group: str) -> list[str]:
    return [e.get_attribute("name") for e in krema.find_all(card_xpath(group))]


def current_card(krema: Krema, group: str) -> str | None:
    """The checked option of picker ``group``; None unless exactly one is checked."""
    checked = [e.get_attribute("name") for e in krema.find_all(card_xpath(group)) if has_state(e, "checked")]
    return checked[0] if len(checked) == 1 else None


def pick(krema: Krema, group: str, option: str) -> None:
    """Select ``option`` of the picker ``group`` with a real click and wait
    until it is the only checked one."""
    click_el(krema, scroll_into_view(krema, card_xpath(group, option)))
    wait_until(lambda: current_card(krema, group) == option, message=f"{group} to select {option}")


def slider_value(el) -> float:
    return float(el.get_attribute("value"))


def timeline_knob(hi: float) -> Callable[[float, Rect], int]:
    """Knob position on a Timeline of range 0..``hi``, for :func:`focus_slider`:
    a square root scale from 40 px after the start to 14 px before the end."""
    return lambda value, r: round(r.x + 40 + math.sqrt(value / hi) * (r.width - 54))


def focus_slider(krema: Krema, xpath: str, knob: Callable[[float, Rect], int] | None = None):
    """Give the slider at ``xpath`` keyboard focus with a real click on its
    knob, which must not change the value; returns the slider.

    A stage handle is all knob, so its centre is clicked. On a longer slider
    a click beside the knob jumps there: pass ``knob``, the knob's x for a
    value and the slider's rect."""
    el = scroll_into_view(krema, xpath)
    before = slider_value(el)
    r = krema.screen_rect(el, "settings")
    inp.click(knob(before, r) if knob else r.center[0], r.center[1])
    wait_until(lambda: has_state(krema.wait_for(xpath), "focused"), message=f"{xpath} focused")
    after = wait_stable(lambda: slider_value(krema.wait_for(xpath)), duration=0.2, at_rest=krema.at_rest)
    assert after == before, f"{xpath}: a click on the knob changed {before} to {after}"
    return krema.wait_for(xpath)


def open_color_popover(krema: Krema, group: str, title: str) -> str:
    """Open the popover ``title`` with the last swatch of colour row
    ``group``; returns its xpath. Keyboard focus starts on "Saturation"."""
    popover = f"{SETTINGS}//*[@name='{title}']"
    click_el(krema, scroll_into_view(krema, f"({card_xpath(group)})[last()]"))
    wait_until(
        lambda: has_state(krema.wait_for(f"{popover}//slider[@name='Saturation']"), "focused"),
        message=f"{title} open with keyboard focus",
    )
    return popover


def tab_to(krema: Krema, xpath: str) -> None:
    """Press Tab until ``xpath`` has keyboard focus."""
    for _ in range(5):
        inp.key("tab")
        try:
            # Focus on another control is a normal answer: press Tab again.
            wait_until(lambda: has_state(krema.wait_for(xpath), "focused"), timeout=1, message=f"{xpath} focused")
            return
        except WaitTimeout:
            continue
    raise AssertionError(f"Tab does not reach {xpath}")


def close_color_popover(krema: Krema, popover: str) -> None:
    """Escape closes the popover and leaves Settings open."""
    inp.key("escape")
    wait_until(
        lambda: not any(has_state(el, "showing") for el in krema.find_all(f"{popover}//slider")),
        message="colour popover closed",
    )
    assert settings_windows(krema), "Escape in the colour popover closed Settings"


def custom_color_selected(krema: Krema, group: str) -> bool:
    """Whether the last swatch of ``group``, any other colour, is the checked one."""
    checked = [has_state(e, "checked") for e in krema.find_all(card_xpath(group))]
    return checked[-1:] == [True] and checked.count(True) == 1


def close_settings(krema: Krema) -> None:
    """Close the settings window with a real Alt+F4 (KWin's Window Close)."""
    (win,) = settings_windows(krema)
    kwin.activate(win.internal_id)
    wait_until(lambda: (kwin.active_window() or win).internal_id == win.internal_id and kwin.active_window() is not None)
    inp.key("alt", "f4")
    wait_until(lambda: not settings_windows(krema), message="settings window to close")


def raise_settings(krema: Krema) -> None:
    """Bring the open settings window to the front again."""
    (win,) = settings_windows(krema)
    kwin.activate(win.internal_id)
    wait_until(lambda: (w := kwin.active_window()) is not None and w.internal_id == win.internal_id, message="Settings window in front")


def reveal_dock(krema: Krema, name: str) -> None:
    """Show an auto-hidden dock with a real bottom-edge hover (x far from items)."""
    inp.move(60, H - 1)
    wait_until(lambda: has_state(krema.item(name), "showing"), message="dock to show on edge hover")
    # Wait for the slide-in to finish so item coordinates are final.
    wait_until(
        lambda: (r := Rect.of(krema.item(name))).y >= 0 and r.y + r.height <= krema.surface_rect("dock").height,
        message="dock item inside its surface",
    )
    wait_stable(lambda: Rect.of(krema.item(name)), at_rest=krema.at_rest)


def pointer_to_center() -> None:
    inp.move(W // 2, H // 3)


def item_width(krema: Krema, name: str) -> int:
    return Rect.of(krema.item(name)).width


def zoomed_width(krema: Krema, name: str, rest: Rect) -> int:
    """Drawn width of item ``name`` whose unzoomed rect is ``rest``."""
    return painted_rect(Rect.of(krema.item(name)), rest).width


def hover_ready(k: Krema, name: str = "Alpha") -> None:
    """Glide onto dock item ``name`` and wait until the panel registers the
    hover (the item zooms beyond its icon size). The dock resolves clicks
    through ``root.hoveredIndex`` (main.qml onClicked), so a click that
    arrives before the hover was processed is ignored; a real user always
    hovers first."""
    icon = int(k.read_config().get("General", {}).get("IconSize", 48))
    # wait_for_item: while krema builds a Settings window (Settings... then
    # straight to another menu, SET-009) an AT-SPI query of the dock can
    # briefly return no items at all.
    item = k.screen_rect(k.wait_for_item(name))
    px, py = kwin.cursor_pos()
    if Rect(item.x - item.width, item.y - item.height, 3 * item.width, 3 * item.height).contains(px, py):
        # The pointer is still on the item (a context menu chosen with the
        # keyboard just closed), so the item is zoomed and, after
        # PreviewHoverDelay, its preview is open; while the preview lives
        # (also when the pointer rests on it, just above the dock) the item
        # stays zoomed. With Qt < 6.9 a zoomed item's rect keeps the unzoomed
        # size (painted_rect), so it cannot serve as ``rest``: move away until
        # the preview is gone first.
        k.move_away()
    rest = wait_stable(lambda: Rect.of(k.wait_for_item(name)), at_rest=k.at_rest)
    k.hover_item(name)
    wait_until(lambda: zoomed_width(k, name, rest) > icon, message=f"dock item {name} hovered (zoomed)")


def open_menu(k: Krema) -> kwin.Window:
    return k.open_dock_context_menu()


def open_settings(k: Krema, name: str = "Alpha") -> kwin.Window:
    """Wait for fixture ``name``, then open Settings through the keyboard menu."""
    k.wait_for_item(name)
    win = k.open_settings()
    k.move_away()
    return win


def config_value(krema: Krema, key: str) -> str | None:
    return krema.read_config().get("General", {}).get(key)


def atspi_actions(krema: Krema, role: str, name: str) -> list[str]:
    """AT-SPI action names of krema's first ``role`` named ``name`` (the
    WebDriver only exposes Press/Toggle/SetFocus through click())."""
    desktop = pyatspi.Registry.getDesktop(0)
    app = next(a for a in desktop if a is not None and a.get_process_id() == krema.pid)
    node = pyatspi.findDescendant(app, lambda n: n.getRoleName() == role and n.name == name)
    assert node is not None, f"{role} {name!r} not in krema's AT-SPI tree"
    action = node.queryAction()
    return [action.getName(i) for i in range(action.nActions)]


def panel_band(krema: Krema, tag: str) -> list[tuple[int, int, int]]:
    """Screenshot pixels of the dock panel's flat background left of the
    leftmost item (between the panel's rounded left edge, found on the item's
    centre row, and the icon). Only the black desktop is behind it. The left
    side is used because an open Settings window adds krema's own item on the
    right."""
    img = krema.screenshot(tag, krema.surface_rect("dock"))
    ir = min(krema.screen_rects(krema.items()), key=lambda r: r.x)
    cy = ir.y + ir.height // 2
    x = ir.x - 1
    while x > 0 and sum(img.getpixel((x, cy))) > 30:
        x -= 1
    left, right = x + 4, ir.x - 2
    assert right - left >= 3, f"no panel padding left of {ir}: panel starts at x={x}"
    return list(img.crop((left, ir.y + 14, right, ir.y + ir.height - 14)).getdata())


def mean(px: list[tuple[int, int, int]]) -> tuple[float, float, float]:
    return tuple(sum(p[i] for p in px) / len(px) for i in range(3))  # type: ignore[return-value]


def is_grainy(px: list[tuple[int, int, int]]) -> bool:
    """Whether noise spreads a flat colour over several levels. How many depends
    on the tint: the three channels of a grey one round alike."""
    return max(px.count(colour) for colour in set(px)) < len(px) / 2


def requires_capture() -> None:
    if not kwin.can_capture():
        pytest.fail("screenshot oracle needs KWin OpenGL (/dev/dri); run in the Lima VM with vgem")


# ------------------------------------------------------------------- SET-001
@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE})
def test_set001_settings_opens_once_with_labelled_controls_and_keeps_dock_shown(krema: Krema, apps: TestWindows) -> None:
    alpha = apps.open("Alpha")
    reveal_dock(krema, "Alpha")
    assert settings_windows(krema) == []
    app_windows_before = [w for w in kwin.app_windows() if w.pid == krema.pid]

    win = open_settings(krema)

    # A separate toplevel window: exactly one more krema app window.
    app_windows_after = [w for w in kwin.app_windows() if w.pid == krema.pid]
    assert len(app_windows_after) == len(app_windows_before) + 1
    assert win.title == SETTINGS_TITLE and win.normal_window
    # Sidebar pages in order, the first shown by default.
    wait_until(lambda: [e.get_attribute("name") for e in krema.find_all(SIDEBAR)] == PAGES, message="sidebar pages")
    assert current_page(krema) == "Size & Zoom"
    assert krema.find(f"{SETTINGS}//{PAGE_ROLE}[@name='Size & Zoom']") is not None
    # Stage handles are sliders named after their setting.
    size = krema.find(ICON_SIZE_SLIDER)
    assert size is not None and slider_value(size) == 48.0
    # Zoom style picker: Krema's own by default, the fine-tuning folded.
    assert card_names(krema, ZOOM_STYLE) == ZOOM_PRESETS
    assert current_card(krema, ZOOM_STYLE) == "Krema"
    assert not fine_tuning_open(krema)
    assert current_card(krema, ZOOM_ANIMATION) == "Natural"
    for role, name in (("slider", "Zoom factor"), ("slider", "Icon size"), ("slider", "Icon spacing")):
        actions = atspi_actions(krema, role, name)
        assert {"Increase", "Decrease"} <= set(actions), f"{role} {name!r} actions: {actions}"
    krema.screenshot("settings-dialog")

    # The dock stays shown while the dialog is open (auto-hide would hide it).
    pointer_to_center()
    holds(lambda: has_state(krema.item("Alpha"), "showing"), 1.5, "auto-hide dock hid while Settings is open")

    # Settings... again raises the same window instead of opening a second one.
    kwin.activate(alpha.internal_id)
    wait_until(lambda: kwin.active_window() is not None and kwin.active_window().internal_id == alpha.internal_id)
    open_menu(krema)
    krema.choose_context_menu_entry("Settings...", ENTRIES)
    wait_until(
        lambda: kwin.active_window() is not None and kwin.active_window().internal_id == win.internal_id,
        message="existing Settings window to be raised and activated",
    )
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id]
    assert has_state(krema.item("Alpha"), "showing")
    assert current_page(krema) == "Size & Zoom", "re-raising Settings must keep the shown page"

    # Another page through the sidebar: the attention animation and badge
    # pickers are radio-button cards with their defaults selected.
    open_page(krema, "Attention & Badges")
    assert card_names(krema, "Attention animation") == ["None", "Bounce", "Wiggle", "Pulse", "Glow", "Dot color", "Blink"]
    assert current_card(krema, "Attention animation") == "Wiggle"
    assert card_names(krema, ICON_BADGES) == list(DECORATIONS)
    assert current_card(krema, ICON_BADGES) == "Notification badge"
    assert card_names(krema, "Looks") == ["Krema", "Numbers", "Calm", "Large"]
    assert current_card(krema, "Looks") == "Krema"
    assert krema.find(f"{SETTINGS}//slider[@name='Zoom factor']") is None, "the first page must be replaced"


# ------------------------------------------------------------------- SET-002
@pytest.mark.kremarc({"PinnedLaunchers": [], "MaxZoomFactor": 1.6})
def test_set002_icon_size_slider_resizes_dock_live_and_keeps_zoom_proportion(krema: Krema, apps: TestWindows) -> None:
    max_zoom = 1.6
    apps.open("Alpha")
    # apps.open waits for KWin only; the dock item follows through krema's task model.
    krema.wait_for_item("Alpha")
    pid = krema.pid

    def peak_width(rest: Rect) -> int:
        """Peak item width with the pointer on the item's centre (``rest``:
        the item's unzoomed rect).

        zoomCentre applies MaxZoomFactor only when the pointer is exactly on
        the centre; an offset scales the factor down. The item's centre moves
        as it zooms (and by more relative to its size at 48 px than at 69 px,
        which is what made the naive ratio noisy), so the pointer is
        re-centred until the rect stops moving."""

        def centre() -> tuple[int, int]:
            return krema.to_screen(painted_rect(Rect.of(krema.item("Alpha")), rest)).center

        krema.hover_item("Alpha")  # enter with a glide, not a teleport
        for _ in range(8):
            inp.move(*centre())
            if wait_stable(centre, duration=0.3, at_rest=krema.at_rest) == inp.pointer_position():
                break
        return wait_stable(lambda: zoomed_width(krema, "Alpha", rest), duration=0.3, at_rest=krema.at_rest)

    rest = wait_stable(lambda: Rect.of(krema.item("Alpha")), duration=0.3, at_rest=krema.at_rest)
    assert rest.width == 48
    zoomed_before = peak_width(rest)
    krema.move_away()
    wait_until(lambda: zoomed_width(krema, "Alpha", rest) == 48, message=lambda: f"zoom reset (width {zoomed_width(krema, 'Alpha', rest)})")

    open_settings(krema)
    slider = focus_slider(krema, ICON_SIZE_SLIDER)
    # One and ten 1 px steps: every key press resizes the dock.
    for key, expected in (("right", 49), ("up", 50), ("pageup", 60), ("pageup", 70), ("left", 69)):
        inp.key(key)
        wait_until(lambda: slider_value(slider) == expected, message=f"slider at {expected}")
        wait_until(lambda: item_width(krema, "Alpha") == expected, message=f"dock item {expected}px wide")

    wait_until(lambda: config_value(krema, "IconSize") == "69", message="icon size saved")
    assert krema.pid == pid and krema.is_running(), "icon size change must not restart krema"
    zoomed_after = peak_width(wait_stable(lambda: Rect.of(krema.item("Alpha")), duration=0.3, at_rest=krema.at_rest))
    # The item width is an integer, so the ratio is off by at most ~0.5/base;
    # a residual pointer offset of <=1 px lowers it by <0.03. 0.05 is safe.
    for base, zoomed in ((48, zoomed_before), (69, zoomed_after)):
        assert abs(zoomed / base - max_zoom) <= 0.05, f"{base}px icon zooms to {zoomed}px, expected ~{max_zoom}x"
    assert zoomed_after > zoomed_before


# ------------------------------------------------------------------- SET-003
def test_set003_auto_hide_applies_immediately_and_persists(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    pid = krema.pid
    open_settings(krema)
    open_page(krema, "Behavior")
    assert current_card(krema, "Visibility mode") == "Always visible"

    pick(krema, "Visibility mode", "Auto hide")
    wait_until(lambda: config_value(krema, "VisibilityMode") == str(kcfg.AUTO_HIDE), message="kremarc VisibilityMode=1")
    # The auto-hide-only delay rows appear at once: the mode is live in the UI.
    assert krema.find(f"{SETTINGS}//slider[@name='Hide delay']") is not None

    # By design the open Settings dialog holds the dock shown (SET-008).
    pointer_to_center()
    holds(lambda: has_state(krema.item("Alpha"), "showing"), 1.0, "dock hid while Settings is open")
    close_settings(krema)

    # Without a restart the dock now hides when the pointer is away ...
    pointer_to_center()
    wait_until(lambda: not has_state(krema.item("Alpha"), "showing"), message="dock to auto-hide")
    assert Rect.of(krema.item("Alpha")).y >= krema.surface_rect("dock").height, "hidden item must be pushed off the surface"
    # ... and shows again on the screen edge.
    reveal_dock(krema, "Alpha")
    assert krema.pid == pid
    assert config_value(krema, "VisibilityMode") == str(kcfg.AUTO_HIDE)


# ------------------------------------------------------------------- SET-004
def test_set004_acrylic_background_applies_live(krema: Krema, apps: TestWindows) -> None:
    requires_capture()
    apps.open("Alpha")
    krema.move_away()
    before = panel_band(krema, "style-match-plasma")
    assert len(set(before)) <= 3, f"Match Plasma background should be flat: {sorted(set(before))[:10]}"
    assert min(sum(p) for p in before) > 300, "panel background should be opaque-looking over the black desktop"

    open_settings(krema)
    open_page(krema, "Look")
    assert card_names(krema, "Style") == ["Match Plasma", "Transparent", "Tinted", "Acrylic", "Liquid Glass"]
    assert current_card(krema, "Style") == "Match Plasma"
    pick(krema, "Style", "Acrylic")
    wait_until(lambda: config_value(krema, "BackgroundStyle") == "3", message="kremarc BackgroundStyle=3")
    inp.move(W - 20, H // 3)

    # Acrylic = blur + tint + per-pixel noise grain (acrylic.glsl, or panel_fill.frag over KWin's blur).
    def grainy():
        px = panel_band(krema, "style-acrylic")
        return px if is_grainy(px) else None

    after = wait_until(
        grainy,
        message="acrylic noise grain on the dock panel",
    )
    # 60% of the light tint (#fcfcfc) over the black desktop.
    tint = mean(after)
    assert all(abs(c - 0.6 * 252) < 6 for c in tint), f"acrylic has the light tint: {tint}"

    # An older KWin lends its own blur, which the page notices after a moment.
    blur = f"{SETTINGS}//slider[@name='Blur']"
    scroll_into_view(krema, blur)
    if wait_stable(lambda: has_state(krema.wait_for(blur), "enabled"), duration=1.0):
        assert slider_value(focus_slider(krema, blur, lambda _, r: r.x + r.width - 14)) == 30
        inp.key("left")
        wait_until(lambda: config_value(krema, "AcrylicBlur") == "29", message="blur saved")
    assert settings_windows(krema), "style change must not close Settings"


# --------------------------------------------------------------- Liquid Glass
def look_controls(krema: Krema, controls: dict[str, str]) -> set[str]:
    """Which of ``controls`` (name: xpath) the Look page shows from its top to
    the icon opacities. AT-SPI reports a hidden control like one that is
    scrolled away, so the page is scrolled past all of them."""
    view = page_viewport(krema)
    # The page's left margin is empty for its whole height.
    wheel_at = krema.to_screen(Rect(view.x + 8, view.y + view.height // 2, 1, 1), "settings")[:2]
    end = krema.wait_for(f"{SETTINGS}//slider[@name='Active window icon opacity']")
    elements = {name: krema.find_all(xpath) for name, xpath in controls.items()}
    seen: set[str] = set()

    # A control its page hides has no AT-SPI Component, so no rect to read.
    def shown() -> dict[str, list[Rect]]:
        return {name: [Rect.of(el) for el in found if has_state(el, "showing")] for name, found in elements.items()}

    inp.scroll(*wheel_at, dy=-15 * 40)
    for _ in range(40):
        seen |= {name for name, rects in wait_stable(shown, duration=0.3).items() if rects}
        if has_state(end, "showing"):
            return seen
        inp.scroll(*wheel_at, dy=15)
    raise AssertionError("the end of the panel settings is out of reach")


@pytest.mark.kremarc({"PinnedLaunchers": [], "BackgroundStyle": 4})
def test_set_liquid_glass_needs_kwin_6_6(krema: Krema, apps: TestWindows) -> None:
    """On an older KWin the card is there, says why it is of no use and cannot be
    chosen. A choice from before stays saved, with the blur in its place."""
    if kwin.version() >= (6, 6):
        pytest.skip("KWin is new enough for Liquid Glass")
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Look")
    card = card_xpath("Style", "Liquid Glass")
    running = ".".join(map(str, kwin.version()))
    krema.wait_for(f"{card}[@description='Needs KWin 6.6 or newer. This is KWin {running}.']")
    assert current_card(krema, "Style") == "Liquid Glass"
    scroll_into_view(krema, f"{SETTINGS}//*[contains(@name, 'Bending and diffusion need KWin')]")
    assert config_value(krema, "BackgroundStyle") == "4"

    pick(krema, "Style", "Acrylic")
    wait_until(lambda: config_value(krema, "BackgroundStyle") == "3", message="kremarc BackgroundStyle=3")
    click_el(krema, scroll_into_view(krema, card))
    holds(lambda: config_value(krema, "BackgroundStyle") == "3", 1.0, "the unavailable style was saved")
    assert current_card(krema, "Style") == "Acrylic"
    close_settings(krema)


@pytest.mark.kremarc({"PinnedLaunchers": [], "BorderEnabled": True})
def test_set_liquid_glass_applies_live(krema: Krema, apps: TestWindows) -> None:
    """The material brings its own colour and rim: it replaces their controls with
    Diffusion, and the other styles get them back unchanged. Its corners are those
    of the macOS Dock until the handle gives them a radius of their own.
    KWin's effect draws the glass, or else Krema from a stream of the screen in
    buffers of the GPU. Diffusion needs one of them; a note says so without."""
    if kwin.version() < (6, 6):
        pytest.skip("Liquid Glass needs KWin 6.6")
    requires_capture()
    apps.open("Alpha")
    krema.move_away()
    before = mean(panel_band(krema, "glass-before"))
    open_settings(krema)
    open_page(krema, "Look")

    diffusion = f"{SETTINGS}//slider[@name='Diffusion']"
    others = {"opacity", "panel colour", "border", "border width", "corner radius", "corner shape"}
    controls = {
        "diffusion": diffusion,
        "opacity": f"{SETTINGS}//slider[@name='Opacity']",
        "panel colour": card_xpath("Panel color"),
        "border": card_xpath("Panel border"),
        "border width": f"{SETTINGS}//slider[@name='Border width']",
        "corner radius": f"{SETTINGS}//slider[@name='Corner radius']",
        "corner shape": card_xpath("Corner shape"),
    }

    assert look_controls(krema, controls) == others
    assert current_card(krema, "Corner shape") == "Round"

    effect = "krema_material_" + "_".join(map(str, kwin.version()[:3]))
    supported = kwin.effect_supported(effect)
    # Else Krema draws the glass, and nobody would notice that KWin refuses the effect.
    installed = [name for name in kwin.known_effects() if name.startswith("krema_material_")]
    assert supported or not installed, f"KWin {kwin.version()} refuses {installed}"
    pick(krema, "Style", "Liquid Glass")
    wait_until(lambda: config_value(krema, "BackgroundStyle") == "4", message="kremarc BackgroundStyle=4")
    if supported:
        wait_until(lambda: effect in kwin.loaded_effects(), message="Krema to load its KWin effect")
    assert look_controls(krema, controls) == {"diffusion", "corner radius", "corner shape"}

    # Black shows through as 13 (dark) or 38 (light glass), whoever draws it, and
    # with the blur that stands in for it.
    inp.move(W - 20, H // 3)

    def glassy():
        color = mean(panel_band(krema, "glass"))
        return color if max(color) < 60 else None

    after = wait_until(glassy, message="the black desktop shows through the glass")
    assert max(before) - max(after) > 60, f"the panel kept its colour: {before} -> {after}"

    note = f"{SETTINGS}//*[contains(@name, 'Bending and diffusion need KWin')]"
    bends = has_state(scroll_into_view(krema, diffusion), "enabled")
    if effect in kwin.loaded_effects():
        assert bends, "Diffusion is disabled although KWin draws the glass"
    if bends:
        slider = focus_slider(krema, diffusion)
        assert slider_value(slider) == 0.5
        assert not any(has_state(el, "showing") for el in krema.find_all(note))
        inp.key("right")
        wait_until(lambda: float(config_value(krema, "GlassDiffusion") or 0.5) == 0.51, message="diffusion saved")
    else:
        scroll_into_view(krema, note)
        slider = scroll_into_view(krema, diffusion)
        assert not has_state(slider, "enabled")
        # Beside the knob, where a click on an enabled track sets a value.
        r = krema.screen_rect(slider, "settings")
        inp.click(r.x + r.width // 4, r.center[1])
        holds(lambda: config_value(krema, "GlassDiffusion") is None, 1.0, "a disabled Diffusion was saved")
        assert slider_value(krema.wait_for(diffusion)) == 0.5

    # The default icon size makes a panel of 64 px.
    corner = focus_slider(krema, controls["corner radius"])
    assert slider_value(corner) == 22
    inp.key("left")
    wait_until(lambda: config_value(krema, "GlassCornerRadius") == "21", message="the corner radius of the glass saved")
    assert config_value(krema, "CornerRadius") is None

    # So is the shape of its corners.
    assert current_card(krema, "Corner shape") == "Smooth"
    pick(krema, "Corner shape", "Round")
    wait_until(lambda: config_value(krema, "GlassCornerShape") == "0", message="the corner shape of the glass saved")
    assert config_value(krema, "CornerShape") is None

    if effect in kwin.loaded_effects():
        # What a KWin update does to the effect: Krema draws the glass by itself, with
        # libraries that only this part of it needs.
        kwin.unload_effect(effect)
        assert effect not in kwin.loaded_effects()
        inp.move(W - 20, H // 3)
        holds(krema.is_running, 2.0, "Krema ended when KWin dropped the effect")
        wait_until(glassy, message="the glass without the effect")

    pick(krema, "Style", "Acrylic")
    wait_until(lambda: config_value(krema, "BackgroundStyle") == "3", message="kremarc BackgroundStyle=3")
    assert look_controls(krema, controls) == others
    assert current_card(krema, "Panel border") == "Outline"
    assert config_value(krema, "BorderEnabled") == "true"
    pick(krema, "Corner shape", "Smooth")
    wait_until(lambda: config_value(krema, "CornerShape") == "1", message="the corner shape of the other styles saved")
    assert config_value(krema, "GlassCornerShape") == "0"
    close_settings(krema)


# ------------------------------------------------------------------- SET-005
#: kremarc entries that the tests named here see Krema save. Whether Settings
#: shows them after a restart is checked by test_set005 for all of them at once:
#: a restart and a new Settings window for each take seconds of CPU.
EVENING = {  # test_set018_light_mood_and_switch_apply_live_and_persist
    "ShadowLightX": 300,
    "ShadowLightY": -150,
    "ShadowLightZ": 200,
    "ShadowLightRadius": 9.0,
    "ShadowElevation": 28,
    "ShadowIconElevation": 0,
    "ShadowIntensity": 0.4,
}
SAVED = {
    "ShadowEnabled": "true",
    **{key: str(value) for key, value in EVENING.items()},
    "FloatingMarginReference": "0",  # test_set021_floating_margin_reference_choice_autosaves_live_and_persists
    "BadgeDecoration": "background=pill;background-color=#1080ff",  # test_set022_badge_look_applies_and_persists
    "RevealTriggerLocation": "1",  # test_set023_reveal_trigger_choice_is_conditional_autosaves_live_and_persists
    "RevealOnAttention": "true",  # test_set030_attention_reveal_applies_to_hiding_modes_autosaves_and_persists
    "AttentionRevealDuration": "0",
    "WindowDecoration": "style=number",  # test_set034_open_windows_number_is_live_and_persists
    "RevealOnMinimize": "true",  # test_set035_minimize_reveal_applies_to_hiding_modes_autosaves_and_persists
}


def assert_kept_at_exit(krema: Krema, *keys: str) -> None:
    """End Krema and check that it leaves in kremarc what it has saved there."""
    krema.stop()
    assert {key: config_value(krema, key) for key in keys} == {key: SAVED[key] for key in keys}


def test_set005_changed_settings_persist_across_restart(krema: Krema, apps: TestWindows) -> None:
    requires_capture()
    apps.open("Alpha")
    open_settings(krema)
    slider = focus_slider(krema, ICON_SIZE_SLIDER)
    inp.key("pageup")
    for _ in range(6):
        inp.key("right")
    wait_until(lambda: slider_value(slider) == 64.0, message="icon size slider at 64")
    pick(krema, ZOOM_ANIMATION, "Relaxed")
    wait_until(lambda: config_value(krema, "ZoomAnimationPreset") == "2", message="zoom animation preset saved")
    open_page(krema, "Look")
    assert current_card(krema, "Icon size normalization") == "Evened out"
    pick(krema, "Icon size normalization", "As shipped")
    pick(krema, "Style", "Acrylic")
    open_page(krema, "Behavior")
    pick(krema, "Visibility mode", "Auto hide")
    expected = {"IconSize": "64", "ZoomAnimationPreset": "2", "IconNormalization": "false", "BackgroundStyle": "3", "VisibilityMode": "1"}
    saved = wait_until(
        lambda: s if (s := {k: config_value(krema, k) for k in expected}) == expected else None,
        message="all changed settings saved",
    )
    close_settings(krema)

    old_pid = krema.pid
    krema.stop()
    text = krema.config_path.read_text()
    assert text.count("[General]\n") == 1 and not any(f"\n{key}=" in text for key in SAVED), text
    krema.config_path.write_text(text.replace("[General]\n", "[General]\n" + "".join(f"{k}={v}\n" for k, v in SAVED.items())))
    krema.start()
    assert krema.pid != old_pid
    assert {k: config_value(krema, k) for k in saved} == saved

    # Dock appearance matches: auto-hidden, 64 px icons, acrylic panel.
    pointer_to_center()
    wait_until(lambda: not has_state(krema.wait_for_item("Alpha"), "showing"), message="restored auto-hide")
    reveal_dock(krema, "Alpha")
    assert wait_stable(lambda: item_width(krema, "Alpha"), at_rest=krema.at_rest) == 64
    band = panel_band(krema, "restored-acrylic")
    assert is_grainy(band), f"restored panel should show the acrylic grain: {sorted(set(band))}"

    open_settings(krema)
    assert current_page(krema) == "Size & Zoom"
    assert slider_value(krema.wait_for(ICON_SIZE_SLIDER)) == 64.0
    assert current_card(krema, ZOOM_ANIMATION) == "Relaxed"
    open_page(krema, "Look")
    wait_until(lambda: current_card(krema, "Style") == "Acrylic", message="Style shows Acrylic")
    assert current_card(krema, "Icon size normalization") == "As shipped"
    open_page(krema, "Behavior")
    assert current_card(krema, "Visibility mode") == "Auto hide"
    assert has_state(scroll_into_view(krema, card_xpath(REVEAL_TRIGGER, "Dock position")), "checked"), "reveal trigger"
    assert has_state(scroll_into_view(krema, MINIMIZE_SWITCH), "checked"), "reveal for a minimized window"
    assert has_state(scroll_into_view(krema, ATTENTION_SWITCH), "checked"), "reveal for an app that calls"
    assert slider_value(krema.wait_for(ATTENTION_DURATION)) == 0, "until answered"
    open_page(krema, "Position")
    assert current_card(krema, "Measure gap from") == "Screen edge"
    open_page(krema, "Light & Shadow")
    assert current_card(krema, LIGHT_MOOD) == "Evening"
    assert has_state(krema.wait_for(f"{SETTINGS}//check_box[@name='Enable shadow']"), "checked")
    open_page(krema, "Attention & Badges")
    assert current_card(krema, "Background") == "Pill"
    assert custom_color_selected(krema, "Background color")
    pick(krema, ICON_BADGES, "Open windows")
    assert current_card(krema, "Style") == "Number"


# ------------------------------------------------------------------- SET-006
def test_set006_screen_edge_top_moves_dock_to_top(krema: Krema, apps: TestWindows) -> None:
    requires_capture()
    apps.open("Alpha")
    dock = krema.surface_rect("dock")
    assert (dock.y + dock.height, dock.width) == (H, W)
    open_settings(krema)
    open_page(krema, "Position")
    assert card_names(krema, "Screen edge") == ["Top", "Bottom", "Left", "Right"]
    assert current_card(krema, "Screen edge") == "Bottom"

    pick(krema, "Screen edge", "Top")
    transition_y = sample_settings_y(krema)
    assert transition_y, "KWin must expose Settings geometry during the edge transition"
    assert max(transition_y) < 140, f"edge switch must not double the top reservation: y samples={transition_y}"
    wait_until(lambda: config_value(krema, "Edge") == str(kcfg.EDGE_TOP), message="kremarc Edge=0")
    def top_dock():
        r = krema.surface_rect("dock")
        return (r, krema.screen_rect(krema.item("Alpha"))) if r is not None else None

    def top_ready(observation):
        if observation is None:
            return False
        surface, icon = observation
        # No panel is present: the final surface has the original thickness.
        # The panel probe can briefly report the dock's old reservation while
        # the edge change commits. Sample surface and item readiness together.
        return (
            surface == Rect(0, 0, W, dock.height)
            and 0 <= icon.y and icon.y + icon.height <= surface.height
            and icon.width == 48
        )

    top, ir = wait_stable(
        top_dock,
        accept=top_ready,
    )
    assert (top.x, top.width) == (0, W)
    assert not [w for w in krema.windows() if w.skip_taskbar and w.client_y + w.client_height == H], "a dock surface is left at the bottom"

    item = krema.item("Alpha")
    assert has_state(item, "showing")
    assert 0 <= ir.y and ir.y + ir.height <= top.height and ir.width == 48
    img = krema.screenshot("dock-top", ir)
    colors = img.crop((ir.x, ir.y, ir.x + ir.width, ir.y + ir.height)).getcolors(4096)
    assert colors is None or len(colors) > 16, f"icon at the top edge looks blank: {colors}"


# ------------------------------------------------------------------- SET-007
@pytest.mark.kremarc({"PinnedLaunchers": [], "BackgroundStyle": 2})
def test_set007_custom_tint_color_is_applied_and_saved(krema: Krema, apps: TestWindows) -> None:
    requires_capture()
    apps.open("Alpha")
    krema.move_away()
    r0, g0, b0 = mean(panel_band(krema, "tint-system"))
    assert max(r0, g0, b0) - min(r0, g0, b0) < 20, f"system-colour tint should be neutral: {(r0, g0, b0)}"

    open_settings(krema)
    open_page(krema, "Look")
    assert current_card(krema, "Style") == "Tinted"
    assert current_card(krema, "Tint color") == "System"
    popover = open_color_popover(krema, "Tint color", "Choose tint color")
    assert config_value(krema, "UseSystemColor") in ("true", None), "opening the popover must not choose a colour"

    # From the dark blue default to a strong red, applied while the popover is open.
    inp.key("end")
    wait_until(lambda: slider_value(krema.wait_for(f"{popover}//slider[@name='Saturation']")) == 1.0, message="full saturation")
    for _ in range(4):
        inp.key("shift", "up")
    wait_until(lambda: slider_value(krema.wait_for(f"{popover}//slider[@name='Brightness']")) > 0.7, message="brightness raised by 0.4")
    tab_to(krema, f"{popover}//slider[@name='Hue']")
    inp.key("home")

    def saved_red() -> bool:
        r, g, b = bytes.fromhex((config_value(krema, "TintColor") or "").removeprefix("#"))
        return r > 180 and g == b == 0

    wait_until(saved_red, message="red saved as kremarc TintColor")
    wait_until(lambda: config_value(krema, "UseSystemColor") == "false", message="a chosen colour replaces the system colour")
    close_color_popover(krema, popover)
    assert saved_red(), "closing the popover must keep the colour"
    assert custom_color_selected(krema, "Tint color")
    inp.move(W - 20, H // 3)
    r1, g1, b1 = wait_until(
        lambda: (m := mean(panel_band(krema, "tint-custom")))[0] > m[1] + 60 and m[0] > m[2] + 60 and m,
        message="dock panel tinted red",
    )
    # The red has no green/blue: both drop well below the neutral tint.
    assert g1 < g0 - 80 and b1 < b0 - 80, f"panel {(r1, g1, b1)} vs system tint {(r0, g0, b0)}"


# ------------------------------------------------------------------- SET-008
@pytest.mark.outputs(2)
@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE, "MonitorMode": 0})
def test_set008_monitor_mode_all_monitors_from_open_settings(krema: Krema, apps: TestWindows) -> None:
    outputs = kwin.evaluate("report(workspace.screens.map(s => ({name: s.name, x: s.geometry.x, y: s.geometry.y})));")
    assert [(o["x"], o["y"]) for o in outputs] == [(0, 0), (W, 0)], f"expected two side-by-side outputs: {outputs}"
    apps.open("Alpha")
    (primary,) = wait_until(lambda: dock_surfaces(krema) if len(dock_surfaces(krema)) == 1 else None)
    assert primary.client_x == 0
    reveal_dock(krema, "Alpha")
    win = open_settings(krema)
    open_page(krema, "Displays & Desktops")
    assert card_names(krema, "Monitor mode") == ["Primary monitor only", "All monitors", "Follow active screen", "Selected monitors"]
    assert current_card(krema, "Monitor mode") == "Primary monitor only"
    pid = krema.pid

    pick(krema, "Monitor mode", "All monitors")
    wait_until(lambda: config_value(krema, "MonitorMode") == "1", message="kremarc MonitorMode=1")
    docks = wait_until(lambda: d if len(d := dock_surfaces(krema)) == 2 else None, message="one dock per output")
    assert krema.pid == pid and krema.is_running()
    assert [d.client_x for d in docks] == [0, W] and docks[0].output != docks[1].output, docks
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id], "the same dialog stays open"

    # Both docks are shown while the dialog is open, though mode is auto-hide.
    alpha_xpath = TOOLBAR_XPATH + "/button[@name='Alpha']"
    wait_until(lambda: len(krema.find_all(TOOLBAR_XPATH)) == 2, message="two dock tool bars")
    wait_until(
        lambda: len(e := krema.find_all(alpha_xpath)) == 2 and all(has_state(i, "showing") for i in e),
        message="Alpha on both docks",
    )
    pointer_to_center()

    def both_shown() -> bool:
        items = krema.find_all(alpha_xpath)
        return len(items) == 2 and all(has_state(i, "showing") for i in items)

    holds(both_shown, 1.0, "a dock hid while Settings is open")
    krema.screenshot("two-docks-and-settings")

    # Right-click the dock on the second output -> Settings... raises the same dialog.
    # Each dock window is positioned at its screen's top-left, and Qt adds that
    # position to the AT-SPI rects: the second dock's items come out shifted by W.
    first, second = sorted((Rect.of(i) for i in krema.find_all(alpha_xpath)), key=lambda r: r.x)
    assert second == Rect(first.x + W, first.y, first.width, first.height), f"docks lay out differently: {first} {second}"
    x, y = second.center[0], docks[1].client_y + second.center[1]
    assert x >= W
    kwin.activate(apps.open_windows[0].internal_id)

    def second_alpha() -> Rect:
        return max((Rect.of(i) for i in krema.find_all(alpha_xpath)), key=lambda r: r.x)

    # Glide onto the item like a user (a teleport + click in one chain onto
    # the just-created surface was occasionally dropped) and wait until that
    # dock reports the hover (its item zooms) before right-clicking.
    inp.move_path(inp.line((x, docks[1].client_y - 40), (x, y), 5), step_ms=40)
    wait_until(lambda: painted_rect(second_alpha(), second).width > second.width, message="second dock item hovered")
    menu = krema.open_dock_context_menu(
        surface=Rect(*docks[1].client_geometry),
        items=[item for item in krema.items() if Rect.of(item).x >= W],
    )
    assert menu.client_x >= W, f"menu opened on the wrong output: {menu}"
    krema.choose_context_menu_entry("Settings...", ENTRIES)
    wait_until(lambda: kwin.active_window() is not None and kwin.active_window().internal_id == win.internal_id, message="dialog raised")
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id]
    assert current_page(krema) == "Displays & Desktops", "raising the dialog must keep the shown page"

    # Back to primary only, close the dialog: the dock auto-hides again.
    pick(krema, "Monitor mode", "Primary monitor only")
    wait_until(lambda: len(dock_surfaces(krema)) == 1 and dock_surfaces(krema)[0].client_x == 0, message="one dock left")
    close_settings(krema)
    pointer_to_center()
    wait_until(lambda: not has_state(krema.item("Alpha"), "showing"), message="dock to auto-hide after close")

    # Reopening Settings after switching back works: the closed window was
    # destroyed, the new one starts on the default page.
    reveal_dock(krema, "Alpha")
    reopened = open_settings(krema)
    assert len(settings_windows(krema)) == 1 and reopened.title == SETTINGS_TITLE
    wait_until(lambda: current_page(krema) == "Size & Zoom", message="reopened Settings shows the first page")
    assert krema.pid == pid


FOLLOW_ACTIVE = {"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE, "MonitorMode": 2, "ScreenTransition": 2}
ALPHA_ITEMS = TOOLBAR_XPATH + "/button[@name='Alpha']"


def mapped_dock_xs(krema: Krema) -> list[int]:
    return [d.client_x for d in dock_surfaces(krema)]


def shown_alpha(krema: Krema) -> Rect | None:
    """Rect of the one shown Alpha item (x >= W: the second output's dock)."""
    items = [i for i in krema.find_all(ALPHA_ITEMS) if has_state(i, "showing")]
    return Rect.of(items[0]) if len(items) == 1 else None


@pytest.mark.outputs(2)
@pytest.mark.kremarc({**FOLLOW_ACTIVE, "FollowActiveTrigger": 0})
def test_set008_follow_active_mouse_opening_settings_keeps_dock_on_its_screen(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="dock on the primary output")
    reveal_dock(krema, "Alpha")
    open_settings(krema)

    # The open dialog's interaction lock must not count as pointer activity on
    # the other screen's (hidden) dock: the pointer crosses the second output,
    # including its bottom edge, and the dock stays on the primary output.
    inp.move_path(inp.line((W // 2, H // 3), (W + W // 2, H // 3), 10))
    inp.move(W + W // 2, H - 1)
    holds(lambda: mapped_dock_xs(krema) == [0], 1.5, "opening Settings moved the dock to another screen")
    assert has_state(krema.item("Alpha"), "showing"), "dock hid while Settings is open"
    assert len(settings_windows(krema)) == 1


@pytest.mark.outputs(2)
@pytest.mark.kremarc({**FOLLOW_ACTIVE, "FollowActiveTrigger": 0})
def test_set008_follow_active_mouse_trigger_moves_dock_to_the_pointer_screen(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="dock on the primary output")
    inp.move_path(inp.line((W // 2, H // 3), (W + 60, H - 1), 10))
    wait_until(lambda: mapped_dock_xs(krema) == [W], message="dock follows the pointer to the second output")


@pytest.mark.outputs(2)
@pytest.mark.kremarc({**FOLLOW_ACTIVE, "VisibilityMode": kcfg.ALWAYS_VISIBLE})
def test_set008_follow_active_unlock_brings_back_only_the_shown_dock(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="dock on the primary output")
    before = [d.internal_id for d in dock_surfaces(krema)]
    dbus.call("org.freedesktop.DBus", "/", "org.freedesktop.DBus", "RequestName", "su", "org.freedesktop.ScreenSaver", 4)
    try:
        for locked in (True, False):
            dbus.session_bus().emit_signal(
                None, "/ScreenSaver", "org.freedesktop.ScreenSaver", "ActiveChanged", GLib.Variant("(b)", (locked,))
            )
        wait_until(
            lambda: (now := [d.internal_id for d in dock_surfaces(krema)]) and now != before,
            message="new dock surface after unlocking",
        )
        holds(lambda: mapped_dock_xs(krema) == [0], 1.0, "unlocking showed the dock of the other output")
    finally:
        dbus.call("org.freedesktop.DBus", "/", "org.freedesktop.DBus", "ReleaseName", "s", "org.freedesktop.ScreenSaver")


@pytest.mark.outputs(2)
@pytest.mark.kremarc({**FOLLOW_ACTIVE, "FollowActiveTrigger": 1})
def test_set008_follow_active_shortcuts_act_on_the_shown_dock(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="dock on the primary output")

    # Focus trigger: activating a window on the second output moves the dock there.
    # Move first and wait until KWin reports the window on output 2: krema's
    # follow-active watches IsActive dataChanged and reads ScreenGeometry then,
    # so the geometry must be settled before the activation edge.
    beta = apps.open("Beta", app_id=env.TEST_APP2_ID)
    kwin.evaluate(
        f"const w = workspace.windowList().find(w => String(w.internalId) === {beta.internal_id!r});"
        f"w.frameGeometry = {{x: {W + 300}, y: 200, width: 400, height: 300}}; report(true);"
    )
    wait_until(lambda: (w := beta.refresh()) is not None and w.client_x >= W, message="Beta moved to output 2")
    # apps.open returns once KWin maps the window; whether Beta auto-activated
    # already is a coin flip, so a bare activeWindow=w can be a no-op. Activate
    # Alpha first: the second assignment always produces an IsActive edge.
    # krema must see both steps, or the two changes cancel out.
    kwin.activate(apps.open_windows[0].internal_id)
    wait_until(lambda: _item_has_description(krema, "Alpha", "Active"), message="krema to see Alpha active")
    kwin.activate(beta.internal_id)
    wait_until(
        lambda: (aw := kwin.active_window()) is not None and aw.internal_id == beta.internal_id,
        message="Beta active",
    )
    wait_until(lambda: mapped_dock_xs(krema) == [W], message="dock follows the active window")
    inp.move(W + W // 2, H // 3)
    wait_until(lambda: shown_alpha(krema) is None, message="auto-hide dock hidden")

    # Toggle Dock shows the dock on the second output, not the hidden primary one.
    invoke_shortcut("toggle-dock")
    wait_until(lambda: (r := shown_alpha(krema)) is not None and r.x >= W, message="Toggle Dock shows the second output's dock")
    assert mapped_dock_xs(krema) == [W]
    invoke_shortcut("toggle-dock")
    wait_until(lambda: shown_alpha(krema) is None, message="Toggle Dock hides it again")

    # Focus Dock focuses a button of the shown dock.
    invoke_shortcut("focus-dock")
    focused = wait_until(lambda: krema.find(TOOLBAR_XPATH + "/button[contains(@states, 'focused')]"), message="focused dock button")
    assert Rect.of(focused).x >= W, f"Focus Dock focused the hidden primary dock: {Rect.of(focused)}"
    wait_until(lambda: (r := shown_alpha(krema)) is not None and r.x >= W, message="focused dock shown")
    # The item has focus before KWin gives the dock the keyboard; a key sent in between goes to Beta.
    wait_until(
        lambda: (w := kwin.active_window()) is not None and w.pid == krema.pid and w.client_x >= W,
        message="KWin keyboard focus on the second output's dock",
    )
    inp.key("escape")
    wait_until(lambda: krema.focused_item() is None, message="Escape ends keyboard navigation")
    assert mapped_dock_xs(krema) == [W]


# ------------------------------------------------------------------- SET-009
def _quit_via_menu(k: Krema) -> int:
    k.open_dock_context_menu()
    k.choose_context_menu_entry("Quit Krema", DOCK_CONTEXT_MENU_ENTRIES)
    assert k.process is not None
    return k.process.wait(20)


def _assert_clean_exit(k: Krema, code: int) -> None:
    log = Path(k.log_path).read_text(errors="replace")
    assert code == 0, f"krema exit status {code}; log {k.log_path}"
    for marker in ("KCrash", "Segmentation fault", "Aborted", "ASSERT"):
        assert marker not in log, f"crash marker {marker!r} in {k.log_path}"
    wait_until(lambda: not [w for w in kwin.windows() if w.pid == k.process.pid], message="all krema windows gone")


def test_set009_quit_while_settings_is_open_exits_cleanly(tmp_path: Path, apps: TestWindows, request: pytest.FixtureRequest) -> None:
    apps.open("Alpha")
    name = "test_06_settings_set009"
    first = Krema(tmp_path / "home", name=f"{name}-a")
    try:
        # 1. Settings... then immediately Quit (settings window still being created).
        first.start()
        open_menu(first)
        first.choose_context_menu_entry("Settings...", ENTRIES)
        code = _quit_via_menu(first)
        _assert_clean_exit(first, code)
    finally:
        first.stop()

    second = Krema(tmp_path / "home", name=f"{name}-b")
    try:
        # 2. Settings fully drawn, then Quit.
        second.start()
        open_settings(second)
        wait_until(lambda: has_state(second.wait_for(ICON_SIZE_SLIDER), "showing"))
        code = _quit_via_menu(second)
        _assert_clean_exit(second, code)
    finally:
        second.stop()


# ------------------------------------------------------------------- SET-010
#: Pickers of the Size & Zoom page. Zoom animation offers the presets and Custom.
ZOOM_STYLE = "Zoom style"
ZOOM_PRESETS = ["Krema", "Like macOS", "One at a time"]
FINE_TUNING = f"{SETTINGS}//*[@name='Fine-tune the curve']"
CURVE, MAKING_ROOM = "Curve", "Making room"


def fine_tuning_open(krema: Krema) -> bool:
    """Whether it is unfolded. Its cards can still be below the visible part of
    the page, see :func:`scroll_into_view`."""
    return has_state(krema.wait_for(FINE_TUNING), "checked")

ZOOM_ANIMATION = "Zoom animation"
PARABOLIC, IN_PLACE = "Parabolic - neighbors move aside", "In place - icons overlap"


def hovered_middle_layout(krema: Krema) -> tuple[int, int, list[Rect], list[Rect]]:
    """Hover the middle dock item from rest; returns (index, base size, rest
    rects, drawn rects once the zoom settled)."""
    krema.move_away()
    rest = wait_stable(lambda: [Rect.of(e) for e in krema.items()], at_rest=krema.at_rest)
    mid = len(rest) // 2
    krema.hover_item(krema.item_names()[mid])
    drawn = wait_stable(lambda: [painted_rect(Rect.of(e), r0) for e, r0 in zip(krema.items(), rest, strict=True)], duration=0.3, at_rest=krema.at_rest)
    return mid, rest[mid].width, rest, drawn


def centre_shifts(rest: list[Rect], drawn: list[Rect]) -> list[int]:
    return [d.center[0] - r.center[0] for r, d in zip(rest, drawn)]


@pytest.mark.kremarc(
    {
        "PinnedLaunchers": [kcfg.launcher(i) for i in (env.TEST_APP2_ID, "org.kde.kwrite", "org.kde.kfind", "qt6-designer")],
        "MaxZoomFactor": 1.6,
        "PreviewEnabled": False,
    }
)
def test_set010_zoom_style_cards_switch_zoom_live_and_persists(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Size & Zoom")
    parabolic_xpath = card_xpath(MAKING_ROOM, PARABOLIC)
    in_place_xpath = card_xpath(MAKING_ROOM, IN_PLACE)

    click_el(krema, scroll_into_view(krema, FINE_TUNING))
    wait_until(lambda: fine_tuning_open(krema), message="fine-tuning unfolded")

    # Two cards, Parabolic by default.
    assert card_names(krema, MAKING_ROOM) == [PARABOLIC, IN_PLACE]
    assert current_card(krema, MAKING_ROOM) == PARABOLIC
    # Clicking the selected card keeps it selected and the style unchanged.
    click_el(krema, scroll_into_view(krema, parabolic_xpath))
    holds(
        lambda: current_card(krema, MAKING_ROOM) == PARABOLIC and config_value(krema, "ZoomStyle") in ("0", None),
        0.5,
        "re-clicking the checked Parabolic card must keep it selected",
    )
    # Instant zoom keeps the hovered layouts below free of transitions.
    instant_xpath = card_xpath(ZOOM_ANIMATION, "Instant")
    assert has_state(krema.wait_for(instant_xpath), "enabled")
    assert current_card(krema, ZOOM_ANIMATION) == "Natural"
    pick(krema, ZOOM_ANIMATION, "Instant")
    wait_until(lambda: config_value(krema, "ZoomAnimationPreset") == "3", message="instant zoom saved")

    # Parabolic: neighbours move aside.
    mid, base, rest, drawn = hovered_middle_layout(krema)
    shifts = centre_shifts(rest, drawn)
    assert drawn[mid].width >= base * 1.5, f"middle item not zoomed: {drawn[mid]} (rest {rest[mid]})"
    assert shifts[mid - 1] < -2 and shifts[mid + 1] > 2, f"Parabolic: neighbours not pushed aside, centre shifts {shifts}"

    # In place applies live (no restart), persists, and scales icons where they are.
    pid = krema.pid
    pick(krema, MAKING_ROOM, IN_PLACE)
    wait_until(lambda: config_value(krema, "ZoomStyle") == "1", message="kremarc ZoomStyle=1")
    mid, base, rest, drawn = hovered_middle_layout(krema)
    shifts = centre_shifts(rest, drawn)
    assert drawn[mid].width >= base * 1.5, f"middle item not zoomed: {drawn[mid]} (rest {rest[mid]})"
    assert all(abs(s) <= 2 for s in shifts), f"In place: icons moved, centre shifts {shifts}"
    assert drawn[mid - 1].x + drawn[mid - 1].width > drawn[mid].x, f"In place: no overlap with the magnified icon: {drawn}"
    assert krema.pid == pid and krema.is_running(), "zoom style change must not restart krema"

    # Back to Parabolic: 0 persisted (or the key dropped as the default).
    pick(krema, MAKING_ROOM, PARABOLIC)
    wait_until(lambda: config_value(krema, "ZoomStyle") in ("0", None), message="kremarc ZoomStyle=0")
    mid, base, rest, drawn = hovered_middle_layout(krema)
    shifts = centre_shifts(rest, drawn)
    assert shifts[mid - 1] < -2 and shifts[mid + 1] > 2, f"Parabolic again: neighbours not pushed aside, centre shifts {shifts}"
    krema.move_away()

    # Zoom factor 1.0 (Home on the focused handle) disables the zoom cards;
    # raising it again with the arrow keys re-enables them.
    assert has_state(krema.wait_for(parabolic_xpath), "enabled") and has_state(krema.wait_for(in_place_xpath), "enabled")
    focus_slider(krema, f"{SETTINGS}//slider[@name='Zoom factor']")
    inp.key("home")
    wait_until(lambda: float(config_value(krema, "MaxZoomFactor") or 0) == 1.0, message="kremarc MaxZoomFactor=1")
    wait_until(
        lambda: not has_state(krema.wait_for(parabolic_xpath), "enabled") and not has_state(krema.wait_for(in_place_xpath), "enabled"),
        message="zoom style cards disabled at zoom 1.0",
    )
    assert not has_state(krema.wait_for(instant_xpath), "enabled"), "zoom animation presets must be disabled when zoom is off"
    for _ in range(12):  # steps of 0.05
        inp.key("right")
    # 1.6 is the default, so KConfig may drop the key instead of writing it.
    wait_until(lambda: abs(float(config_value(krema, "MaxZoomFactor") or 1.6) - 1.6) < 1e-6, message="kremarc MaxZoomFactor=1.6")
    wait_until(lambda: has_state(krema.wait_for(parabolic_xpath), "enabled"), message="zoom style cards enabled again")
    assert current_card(krema, MAKING_ROOM) == PARABOLIC, "disabling zoom must preserve the zoom style"
    wait_until(lambda: has_state(krema.wait_for(instant_xpath), "enabled"), message="zoom animation presets enabled again")
    assert has_state(krema.wait_for(instant_xpath), "checked"), "disabling zoom must preserve the zoom animation preset"
    assert config_value(krema, "ZoomAnimationPreset") == "3"


# ------------------------------------------------------------------- SET-033

ZOOM_FACTOR_SLIDER = f"{SETTINGS}//slider[@name='Zoom factor']"
ZOOM_SPREAD_SLIDER = f"{SETTINGS}//slider[@name='Zoom spread']"


def drag_slider(krema: Krema, xpath: str, dx: int, dy: int) -> float:
    """Drag the stage handle at ``xpath``; returns its value at rest."""
    r = wait_stable(lambda: krema.screen_rect(scroll_into_view(krema, xpath), "settings"), duration=0.5, at_rest=krema.at_rest)
    x, y = r.center
    inp.drag((x, y), (x + dx, y + dy))
    return wait_stable(lambda: slider_value(krema.wait_for(xpath)), at_rest=krema.at_rest)


@pytest.mark.kremarc(
    {
        "PinnedLaunchers": [kcfg.launcher(i) for i in (env.TEST_APP2_ID, "org.kde.kwrite", "org.kde.kfind", "qt6-designer")],
        "MaxZoomFactor": 1.6,
        "PreviewEnabled": False,
        "ZoomAnimationPreset": 3,
    }
)
def test_set033_pulling_the_curve_changes_the_spread_live_and_persists(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Size & Zoom")
    pid = krema.pid

    def spread() -> float:
        # KConfig may drop a key that is back at its default.
        return float(config_value(krema, "ZoomSpreadFactor") or 1.2)

    def neighbour() -> int:
        mid, base, _rest, drawn = hovered_middle_layout(krema)
        assert drawn[mid].width >= base * 1.5, f"middle item not zoomed: {drawn[mid]}"
        return drawn[mid - 1].width

    assert slider_value(krema.wait_for(ZOOM_SPREAD_SLIDER)) == pytest.approx(1.2)
    normal = neighbour()

    # The left flank of the curve, pulled outwards and past the limit.
    wide = drag_slider(krema, ZOOM_SPREAD_SLIDER, -60, 0)
    assert wide > 1.5
    wait_until(lambda: spread() == pytest.approx(wide), message="kremarc follows the drag")
    assert neighbour() > normal + 3, "a wider curve magnifies the neighbour more"
    krema.move_away()

    # One undo step for the whole drag.
    inp.key("ctrl", "z")
    wait_until(lambda: spread() == pytest.approx(1.2), message="undo returns to the default")
    wait_until(lambda: not button_enabled(krema, "Undo"), message="one undo step for the whole drag")
    inp.key("ctrl", "shift", "z")
    wait_until(lambda: spread() == pytest.approx(wide), message="redo")

    assert drag_slider(krema, ZOOM_SPREAD_SLIDER, 300, 0) == pytest.approx(0.6)
    assert neighbour() < normal - 3, "a narrower curve magnifies the neighbour less"
    krema.move_away()

    # Keyboard.
    focus_slider(krema, ZOOM_SPREAD_SLIDER)
    inp.key("end")
    wait_until(lambda: spread() == pytest.approx(2.4), message="End widens to the maximum")
    assert krema.pid == pid and krema.is_running(), "zoom spread change must not restart krema"

    # Without zoom there is no curve; its width is kept, also over a restart.
    focus_slider(krema, ZOOM_FACTOR_SLIDER)
    inp.key("home")
    wait_until(
        lambda: not any(has_state(el, "showing") for el in krema.find_all(ZOOM_SPREAD_SLIDER)), message="no curve at zoom 1.0"
    )
    inp.key("end")
    wait_until(lambda: float(config_value(krema, "MaxZoomFactor") or 0) == 8.0, message="End zooms to eight times the size")
    krema.restart()
    open_settings(krema)
    open_page(krema, "Size & Zoom")
    wait_until(lambda: slider_value(krema.wait_for(ZOOM_SPREAD_SLIDER)) == pytest.approx(2.4), message="spread restored")
    assert slider_value(krema.wait_for(ZOOM_FACTOR_SLIDER)) == pytest.approx(8.0)
    mid, base, _rest, drawn = hovered_middle_layout(krema)
    assert drawn[mid].width >= base * 7.6, f"eight times the size: {drawn[mid]} (rest {base})"


# --------------------------------------------------------------------------- SET-040
def point_slider(point: str, axis: str) -> str:
    return f"{SETTINGS}//slider[@name='{point} point: {axis}']"


@pytest.mark.kremarc(
    {
        "PinnedLaunchers": [kcfg.launcher(i) for i in (env.TEST_APP2_ID, "org.kde.kwrite", "org.kde.kfind", "qt6-designer")],
        "MaxZoomFactor": 2.0,
        "PreviewEnabled": False,
        "ZoomAnimationPreset": 3,
    }
)
def test_set040_zoom_presets_and_a_curve_of_your_own(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Size & Zoom")
    pid = krema.pid

    def neighbour() -> int:
        mid, base, _rest, drawn = hovered_middle_layout(krema)
        assert drawn[mid].width >= base * 1.8, f"middle item not zoomed: {drawn[mid]}"
        width = drawn[mid - 1].width
        krema.move_away()
        return width

    def points() -> list[int]:
        stored = config_value(krema, "ZoomCurve")
        return [int(value) for value in stored.split(",")] if stored else []

    # Three presets that differ on the dock, each one undo step.
    assert current_card(krema, ZOOM_STYLE) == "Krema"
    normal = neighbour()
    pick(krema, ZOOM_STYLE, "Like macOS")
    wait_until(lambda: config_value(krema, "ZoomShape") == "1" and float(config_value(krema, "ZoomSpreadFactor") or 0) == 1.5, message="macOS preset saved")
    assert neighbour() > normal + 8, "the wide wave magnifies the neighbour more"
    pick(krema, ZOOM_STYLE, "One at a time")
    wait_until(lambda: config_value(krema, "ZoomShape") in ("0", None) and float(config_value(krema, "ZoomSpreadFactor") or 0) == 0.6, message="narrow preset saved")
    assert neighbour() < normal - 8, "the narrow curve leaves the neighbour alone"
    inp.key("ctrl", "z")
    wait_until(lambda: current_card(krema, ZOOM_STYLE) == "Like macOS", message="one undo step for a preset")

    # Custom starts from the curve that was there and matches no preset.
    assert not fine_tuning_open(krema), "a preset leaves the fine-tuning folded"
    click_el(krema, scroll_into_view(krema, FINE_TUNING))
    wait_until(lambda: fine_tuning_open(krema), message="fine-tuning unfolded")
    assert card_names(krema, CURVE) == ["Bell", "Dome", "Straight", "Custom"]
    assert current_card(krema, CURVE) == "Dome"
    wave = neighbour()
    pick(krema, CURVE, "Custom")
    wait_until(lambda: config_value(krema, "ZoomShape") == "3" and len(points()) == 4, message="custom curve saved")
    assert current_card(krema, ZOOM_STYLE) is None
    assert abs(neighbour() - wave) <= 5, "choosing Custom must not change the zoom"

    # The outer point pulled up takes the inner one along; one undo step.
    fitted = points()
    outer = point_slider("Outer", "size")
    x, y = wait_stable(lambda: krema.screen_rect(scroll_into_view(krema, outer), "settings"), duration=0.5, at_rest=krema.at_rest).center
    inp.drag((x, y), (x + 40, y - 400))
    wait_until(lambda: points()[1::2] == [100, 100], message="both points at the full zoom")
    # Krema also saves in the middle of a drag, when a step takes long.
    dragged = wait_stable(points, at_rest=krema.at_rest)
    assert neighbour() > wave, "a broader curve magnifies the neighbour more"
    inp.key("ctrl", "z")
    wait_until(lambda: points() == fitted, message="one undo step for the drag of a point")
    inp.key("ctrl", "shift", "z")
    wait_until(lambda: points() == dragged, message="redo")

    # Keyboard: each axis moves its own slider.
    focus_slider(krema, point_slider("Inner", "size"))
    before = points()[0]
    inp.key("right")
    wait_until(lambda: points()[0] == before + 1, message="Right moves the point away from the pointer")
    inp.key("down")
    wait_until(lambda: points()[1::2] == [99, 99], message="Down takes the outer point along")

    # A preset keeps the points for the next time, also over a restart.
    own = points()
    pick(krema, ZOOM_STYLE, "Krema")
    wait_until(lambda: config_value(krema, "ZoomShape") in ("0", None), message="back to the bell")
    assert points() == own
    pick(krema, CURVE, "Custom")
    wait_until(lambda: config_value(krema, "ZoomShape") == "3", message="custom again")
    assert points() == own
    assert krema.pid == pid and krema.is_running()
    krema.restart()
    open_settings(krema)
    open_page(krema, "Size & Zoom")
    # Unfolded, because no preset has these values.
    wait_until(lambda: current_card(krema, CURVE) == "Custom", message="custom curve restored")
    assert points() == own


# ------------------------------------------------------------------- SET-037

FULL_DOCK = "Too many icons"
KEEP_SIZE, SHRINK = "Keep their size - the ends of the dock leave the screen", "Shrink to fit the screen"


@pytest.mark.kremarc(
    {
        "PinnedLaunchers": [kcfg.launcher(i) for i in (env.TEST_APP2_ID, "org.kde.kwrite", "org.kde.kfind", "qt6-designer")],
        # Six icons, four gaps and the divider with its margins: 957 px of 1024.
        "IconSize": 96,
        "IconSpacing": 64,
        "SeparateLaunchers": True,
        "DividerMargin": 65,
        "PreviewEnabled": False,
    }
)
def test_set037_a_dock_too_long_for_its_screen_shrinks_live(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Size & Zoom")

    def config() -> str | None:
        return config_value(krema, "ShrinkToFit")

    def dock_length() -> tuple[int, int]:
        """Icon size and length of the row along the dock."""
        krema.move_away()
        rects = wait_stable(lambda: [Rect.of(e) for e in krema.items()], duration=0.3, at_rest=krema.at_rest)
        return rects[0].width, rects[-1].x + rects[-1].width - rects[0].x

    # On by default.
    assert card_names(krema, FULL_DOCK) == [SHRINK, KEEP_SIZE]
    assert current_card(krema, FULL_DOCK) == SHRINK
    assert config() is None
    fitted, fitted_length = dock_length()
    room = W - 2 * 44 - 16
    assert fitted < 96 and fitted_length <= room, f"{fitted} px icons over {fitted_length} px do not fit into {room} px"

    pick(krema, FULL_DOCK, KEEP_SIZE)
    wait_until(lambda: config() == "false", message="kremarc ShrinkToFit=false")
    size, length = dock_length()
    assert size == 96
    assert length > room, f"fixture: {length} px"

    inp.key("ctrl", "z")
    wait_until(lambda: current_card(krema, FULL_DOCK) == SHRINK and config() in ("true", None), message="undo")
    assert dock_length() == (fitted, fitted_length)


# ------------------------------------------------------------------- SET-011
ZOOM_IN_DURATION = f"{SETTINGS}//slider[@name='Zoom-in duration']"
ZOOM_OUT_EASING = "Zoom-out easing"


@pytest.mark.kremarc({"PinnedLaunchers": [], "PreviewEnabled": False})
def test_set011_zoom_animation_presets_and_custom_apply_and_persist(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    assert card_names(krema, ZOOM_ANIMATION) == ["Natural", "Quick", "Relaxed", "Instant", "Custom"]
    pick(krema, ZOOM_ANIMATION, "Quick")
    wait_until(lambda: config_value(krema, "ZoomAnimationPreset") == "1", message="kremarc ZoomAnimationPreset=1")
    assert not any(has_state(el, "showing") for el in krema.find_all(ZOOM_IN_DURATION)), "the presets have no timing of their own"

    # Custom stores its preset and shows the curve editor, whose defaults
    # equal Natural.
    pick(krema, ZOOM_ANIMATION, "Custom")
    wait_until(lambda: config_value(krema, "ZoomAnimationPreset") == "4", message="kremarc ZoomAnimationPreset=4")
    duration = focus_slider(krema, ZOOM_IN_DURATION)
    assert slider_value(duration) == 180.0
    assert slider_value(krema.wait_for(FOLLOW_DELAY)) == 70.0
    assert current_card(krema, ZOOM_OUT_EASING) == "Ease in and out"
    for _ in range(2):
        inp.key("up")
    wait_until(lambda: slider_value(duration) == 200.0, message="zoom-in duration changed in 10 ms steps")
    wait_until(lambda: config_value(krema, "ZoomInDuration") == "200", message="kremarc ZoomInDuration=200")
    pick(krema, ZOOM_OUT_EASING, "Linear")
    wait_until(lambda: config_value(krema, "ZoomOutEasing") == "0", message="kremarc ZoomOutEasing=0")

    # Smoke only: hover still magnifies without a restart after the custom
    # edits. Whether the custom timing really drives the dock is covered by
    # tests/qml/tst_dock_main.qml::test_customZoomTimingDrivesProductionDock.
    pid = krema.pid
    hover_ready(krema, "Alpha")
    krema.move_away()
    assert krema.pid == pid and krema.is_running(), "zoom animation change must not restart krema"

    # Back to presets: pick() checks that exactly the chosen card is checked.
    for preset, value in (("Relaxed", "2"), ("Quick", "1")):
        pick(krema, ZOOM_ANIMATION, preset)
        wait_until(lambda: config_value(krema, "ZoomAnimationPreset") == value, message=f"kremarc ZoomAnimationPreset={value}")

    # Clicking the already-checked card keeps it checked and the preset unchanged.
    click_el(krema, scroll_into_view(krema, card_xpath(ZOOM_ANIMATION, "Quick")))
    holds(
        lambda: current_card(krema, ZOOM_ANIMATION) == "Quick" and config_value(krema, "ZoomAnimationPreset") == "1",
        1.0,
        "re-clicking the checked Quick card must keep it checked and ZoomAnimationPreset=1",
    )

    # Custom keeps the custom values.
    pick(krema, ZOOM_ANIMATION, "Custom")
    wait_until(lambda: config_value(krema, "ZoomAnimationPreset") == "4", message="Custom selected again")
    assert slider_value(scroll_into_view(krema, ZOOM_IN_DURATION)) == 200.0
    assert current_card(krema, ZOOM_OUT_EASING) == "Linear"
    close_settings(krema)

    saved = {k: config_value(krema, k) for k in ("ZoomAnimationPreset", "ZoomInDuration", "ZoomOutEasing")}
    assert saved == {"ZoomAnimationPreset": "4", "ZoomInDuration": "200", "ZoomOutEasing": "0"}
    old_pid = krema.pid
    krema.restart()
    assert krema.pid != old_pid
    assert {k: config_value(krema, k) for k in saved} == saved

    open_settings(krema)
    wait_until(lambda: current_card(krema, ZOOM_ANIMATION) == "Custom", message="Custom restored")
    assert slider_value(scroll_into_view(krema, ZOOM_IN_DURATION)) == 200.0
    assert current_card(krema, ZOOM_OUT_EASING) == "Linear"

    pick(krema, ZOOM_ANIMATION, "Natural")
    wait_until(lambda: config_value(krema, "ZoomAnimationPreset") in ("0", None), message="Natural preset saved")
    close_settings(krema)


FOLLOW_DELAY = f"{SETTINGS}//slider[@name='Follow delay']"


@pytest.mark.kremarc({"PinnedLaunchers": [], "PreviewEnabled": False, "ZoomAnimationPreset": 4})
def test_set011_follow_delay_drag_undo_and_restart(krema: Krema, apps: TestWindows) -> None:
    """A Custom animation from before the setting existed stays on the pointer;
    the handle on the curve changes that, live and for good."""
    apps.open("Alpha")
    open_settings(krema)
    handle = focus_slider(krema, FOLLOW_DELAY)
    assert slider_value(handle) == 0.0
    inp.key("up")
    wait_until(lambda: config_value(krema, "ZoomFollowDelay") == "10", message="kremarc ZoomFollowDelay=10")
    inp.key("end")
    wait_until(lambda: config_value(krema, "ZoomFollowDelay") == "1000", message="kremarc ZoomFollowDelay=1000")
    wait_until(lambda: not button_enabled(krema, "Redo") and button_enabled(krema, "Undo"), message="an undo step")
    time.sleep(0.8)  # the drag must not join the keyboard's undo step

    hover_ready(krema, "Alpha")
    krema.move_away()

    x, y = krema.screen_rect(scroll_into_view(krema, FOLLOW_DELAY), "settings").center
    inp.drag((x, y), (x - 200, y))
    wait_until(lambda: slider_value(krema.wait_for(FOLLOW_DELAY)) == 0.0, message="dragged back onto the pointer")
    wait_until(lambda: config_value(krema, "ZoomFollowDelay") == "0", message="kremarc ZoomFollowDelay=0")
    inp.key("ctrl", "z")
    wait_until(lambda: slider_value(krema.wait_for(FOLLOW_DELAY)) == 1000.0, message="the drag is one undo step")

    # The default is not written to kremarc; it must not be taken for an old
    # Custom animation on the next start.
    focus_slider(krema, FOLLOW_DELAY)
    inp.key("home")
    for _ in range(7):
        inp.key("up")
    wait_until(lambda: slider_value(krema.wait_for(FOLLOW_DELAY)) == 70.0, message="follow delay 70 ms")
    wait_until(lambda: config_value(krema, "ZoomFollowDelay") in ("70", None), message="kremarc ZoomFollowDelay=70")
    close_settings(krema)
    krema.restart()
    open_settings(krema)
    assert slider_value(scroll_into_view(krema, FOLLOW_DELAY)) == 70.0
    close_settings(krema)


# ------------------------------------------------------------------- QA-CLK-002 / QA-CLK-011
SINGLE_CLICK_ROW = "Single window click action"
GROUPED_CLICK_ROW = "Grouped window click action"
SINGLE_CLICK_CHOICES = ("Activate window", "Minimize active window")
GROUPED_CLICK_CHOICES = ("Cycle through windows", "Show window previews", "Minimize active window")


def click_item_on_output(krema: Krema, name: str, output_x: int = 0) -> None:
    """Click the real item on one output; AT-SPI includes its horizontal offset."""
    xpath = TOOLBAR_XPATH + f"/button[@name='{name}']"

    def item_rect() -> Rect | None:
        return next(
            (
                Rect.of(item)
                for item in krema.find_all(xpath)
                if has_state(item, "showing") and output_x <= Rect.of(item).center[0] < output_x + W
            ),
            None,
        )

    dock = wait_until(
        lambda: next((d for d in dock_surfaces(krema) if d.client_x == output_x), None),
        message=f"dock on output at {output_x}",
    )
    rect = wait_until(item_rect, message=f"{name} on output at {output_x}")
    inp.move(rect.center[0], dock.client_y + rect.center[1])
    rect = wait_stable(item_rect, duration=0.3, at_rest=krema.at_rest)
    inp.click(rect.center[0], dock.client_y + rect.center[1])


def visible_preview(krema: Krema):
    """The shown popup, including when another output's popup is hidden first."""
    return next(
        (popup for popup in krema.find_all(PREVIEW_XPATH) if has_state(popup, "showing") and Rect.of(popup).width > 0),
        None,
    )


def assert_click_action_effects(
    krema: Krema,
    single_action: int,
    grouped_action: int,
    solo: TestWindow,
    alpha: TestWindow,
    beta: TestWindow,
    output_x: int = 0,
) -> None:
    """Observe KWin window state and the actual popup, not action dispatch."""
    krema.move_away(close_preview=False)
    wait_until(lambda: visible_preview(krema) is None, message="all output previews closed before the next click")
    kwin.activate(solo.internal_id)
    wait_until(solo.is_active, message="Solo active before its dock click")
    click_item_on_output(krema, "Solo", output_x)
    if single_action == 1:
        wait_until(lambda: (w := solo.refresh()) is not None and w.minimized, message="active Solo minimized")
        assert visible_preview(krema) is None, "the grouped preview choice must not apply to Solo"
        click_item_on_output(krema, "Solo", output_x)
        wait_until(
            lambda: (w := solo.refresh()) is not None and w.active and not w.minimized,
            message="minimized Solo restored and activated",
        )
    else:
        holds(
            lambda: (w := solo.refresh()) is not None and w.active and not w.minimized and visible_preview(krema) is None,
            0.5,
            "Activate window must keep the active single window unminimized",
        )

    krema.move_away()
    for target in (alpha, beta, solo):
        kwin.activate(target.internal_id)
        wait_until(target.is_active, message=f"{target.title} active during MRU setup")
        assert wait_stable(target.is_active, duration=0.5), f"{target.title} active during MRU setup"
    wait_until(
        lambda: _item_has_description(krema, "Solo", "Active")
        and not _item_has_description(krema, env.TEST_APP_NAME, "Active"),
        message="dock model to observe Solo backgrounding the group",
    )
    assert wait_stable(
        lambda: _item_has_description(krema, "Solo", "Active")
        and not _item_has_description(krema, env.TEST_APP_NAME, "Active"),
        duration=0.5,
    ), "dock model to observe Solo backgrounding the group"
    if grouped_action == 0:
        for target in (beta, alpha, beta):
            click_item_on_output(krema, env.TEST_APP_NAME, output_x)
            wait_until(target.is_active, message=f"group click cycles to {target.title}")
            assert not alpha.refresh().minimized and not beta.refresh().minimized
            assert visible_preview(krema) is None
    elif grouped_action == 1:
        click_item_on_output(krema, env.TEST_APP_NAME, output_x)
        wait_until(lambda: visible_preview(krema), message="explicit grouped preview opens")
        wait_until(
            lambda: {
                label.get_attribute("name")
                for label in krema.find_all(pv.THUMB_XPATH + "/label")
                if has_state(label, "showing")
            }
            == {"Alpha", "Beta"},
            message="both group windows in the shown popup",
        )
        click_item_on_output(krema, env.TEST_APP_NAME, output_x)
        assert visible_preview(krema) is not None and solo.is_active(), "repeated preview clicks must not activate a group child"
        assert not alpha.refresh().minimized and not beta.refresh().minimized
        if output_x == 0:
            # The existing painted-popup oracle is limited to the primary output.
            popup = visible_preview(krema)
            pv.wait_on_screen(krema, popup)
            target = pv.screen_rect(krema, krema.wait_for(pv.thumb_xpath("Alpha") + "[contains(@states, 'showing')]")).center
            pv.glide_into(krema, target)
            inp.click()
            wait_until(alpha.is_active, message="chosen preview thumbnail activates Alpha")
            wait_until(lambda: visible_preview(krema) is None, message="thumbnail activation closes the popup")
    else:
        kwin.activate(beta.internal_id)
        wait_until(beta.is_active, message="Beta active before grouped minimize")
        click_item_on_output(krema, env.TEST_APP_NAME, output_x)
        wait_until(lambda: (w := beta.refresh()) is not None and w.minimized, message="only the active group child minimized")
        assert not alpha.refresh().minimized and not solo.refresh().minimized
        assert visible_preview(krema) is None
        kwin.activate(beta.internal_id)
        wait_until(beta.is_active, message="Beta restored for the next output or restart")
    krema.move_away(close_preview=False)
    wait_until(lambda: visible_preview(krema) is None, message="shown output preview closes after leaving")


@pytest.mark.parametrize(
    ("single_action", "grouped_action"),
    [
        pytest.param(
            single,
            grouped,
            id=f"single-{single}-group-{grouped}",
            marks=pytest.mark.kremarc(
                {
                    "PinnedLaunchers": [],
                    "PreviewEnabled": False,
                    "SingleWindowClickAction": 1 - single,
                    "GroupedWindowClickAction": (grouped + 1) % 3,
                }
            ),
        )
        for single in range(2)
        for grouped in range(3)
    ],
)
def test_clk002_click_action_combinations_apply_live_persist_and_restore(
    krema: Krema, apps: TestWindows, single_action: int, grouped_action: int
) -> None:
    alpha = apps.open("Alpha")
    beta = apps.open("Beta")
    solo = apps.open("Solo", app_id=env.TEST_APP2_ID)
    krema.wait_for_item(env.TEST_APP_NAME)
    open_settings(krema, "Solo")
    open_page(krema, "Behavior")
    original_group = (grouped_action + 1) % 3
    assert current_card(krema, SINGLE_CLICK_ROW) == SINGLE_CLICK_CHOICES[1 - single_action]
    assert current_card(krema, GROUPED_CLICK_ROW) == GROUPED_CLICK_CHOICES[original_group]
    pid = krema.pid

    pick(krema, SINGLE_CLICK_ROW, SINGLE_CLICK_CHOICES[single_action])
    assert current_card(krema, GROUPED_CLICK_ROW) == GROUPED_CLICK_CHOICES[original_group]
    wait_until(
        lambda: int(config_value(krema, "SingleWindowClickAction") or 0) == single_action
        and int(config_value(krema, "GroupedWindowClickAction") or 0) == original_group,
        message="the single choice saves without changing the grouped choice",
    )
    pick(krema, GROUPED_CLICK_ROW, GROUPED_CLICK_CHOICES[grouped_action])
    assert current_card(krema, SINGLE_CLICK_ROW) == SINGLE_CLICK_CHOICES[single_action]
    wait_until(
        lambda: int(config_value(krema, "SingleWindowClickAction") or 0) == single_action
        and int(config_value(krema, "GroupedWindowClickAction") or 0) == grouped_action,
        message="both independent click choices saved",
    )
    close_settings(krema)
    assert_click_action_effects(krema, single_action, grouped_action, solo, alpha, beta)
    assert krema.pid == pid, "both choices must take effect without restarting the dock"

    # That Settings shows these choices after a start is checked above, by the
    # case that starts with them.
    krema.restart()
    krema.wait_for_item("Solo")
    assert_click_action_effects(krema, single_action, grouped_action, solo, alpha, beta)


@pytest.mark.outputs(2)
@pytest.mark.kremarc(
    {"PinnedLaunchers": [], "PreviewEnabled": False, "MonitorMode": 0, "SingleWindowClickAction": 0, "GroupedWindowClickAction": 0}
)
def test_clk002_all_screens_share_live_click_choices_and_recreated_dock_restores_them(krema: Krema, apps: TestWindows) -> None:
    alpha = apps.open("Alpha")
    beta = apps.open("Beta")
    solo = apps.open("Solo", app_id=env.TEST_APP2_ID)
    open_settings(krema, "Solo")
    open_page(krema, "Behavior")
    pick(krema, SINGLE_CLICK_ROW, SINGLE_CLICK_CHOICES[1])
    pick(krema, GROUPED_CLICK_ROW, GROUPED_CLICK_CHOICES[1])
    open_page(krema, "Displays & Desktops")
    pick(krema, "Monitor mode", "All monitors")
    wait_until(lambda: mapped_dock_xs(krema) == [0, W], message="both All monitors docks mapped")
    close_settings(krema)  # it would be in front of the previews
    for output_x in (0, W):
        assert_click_action_effects(krema, 1, 1, solo, alpha, beta, output_x)

    open_settings(krema, "Solo")
    open_page(krema, "Behavior")
    pick(krema, GROUPED_CLICK_ROW, GROUPED_CLICK_CHOICES[2])
    assert current_card(krema, SINGLE_CLICK_ROW) == SINGLE_CLICK_CHOICES[1]
    wait_until(
        lambda: config_value(krema, "SingleWindowClickAction") == "1" and config_value(krema, "GroupedWindowClickAction") == "2",
        message="shared independent settings saved",
    )
    for output_x in (0, W):
        assert_click_action_effects(krema, 1, 2, solo, alpha, beta, output_x)

    raise_settings(krema)
    open_page(krema, "Displays & Desktops")
    pick(krema, "Monitor mode", "Primary monitor only")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="secondary dock removed")
    pick(krema, "Monitor mode", "All monitors")
    wait_until(lambda: mapped_dock_xs(krema) == [0, W], message="secondary dock recreated")
    open_page(krema, "Behavior")
    assert current_card(krema, SINGLE_CLICK_ROW) == SINGLE_CLICK_CHOICES[1]
    assert current_card(krema, GROUPED_CLICK_ROW) == GROUPED_CLICK_CHOICES[2]
    close_settings(krema)
    assert_click_action_effects(krema, 1, 2, solo, alpha, beta, W)


@pytest.mark.parametrize(
    ("hover_enabled", "grouped_action"),
    [
        pytest.param(
            hover,
            grouped,
            id=f"hover-{int(hover)}-group-{grouped}",
            marks=pytest.mark.kremarc(
                {
                    "PinnedLaunchers": [],
                    "PreviewEnabled": not hover,
                    "PreviewThumbnailSize": 200,
                    "PreviewHoverDelay": 500,
                    "PreviewHideDelay": 200,
                    "GroupedWindowClickAction": (grouped + 1) % 3,
                }
            ),
        )
        for hover in (False, True)
        for grouped in range(3)
    ],
)
def test_clk011_preview_controls_follow_hover_and_explicit_group_choice(
    krema: Krema, apps: TestWindows, hover_enabled: bool, grouped_action: int
) -> None:
    apps.open("Alpha")
    apps.open("Beta")
    apps.open("Solo", app_id=env.TEST_APP2_ID)
    open_settings(krema, "Solo")
    open_page(krema, "Behavior")
    pick(krema, GROUPED_CLICK_ROW, GROUPED_CLICK_CHOICES[grouped_action])
    open_page(krema, "Window Previews")
    switch_xpath = f"{SETTINGS}//check_box[@name='Show window previews on hover']"
    switch = scroll_into_view(krema, switch_xpath)
    click_el(krema, switch)
    wait_until(lambda: has_state(krema.wait_for(switch_xpath), "checked") == hover_enabled, message="hover previews changed")
    wait_until(
        lambda: (config_value(krema, "PreviewEnabled") or "true").lower() == str(hover_enabled).lower(),
        message="hover preview setting saved",
    )

    preview_controls_enabled = hover_enabled or grouped_action == 1
    for label, enabled, key, knob, step in (
        ("Thumbnail width", preview_controls_enabled, "PreviewThumbnailSize", None, 20),
        ("Hide delay", preview_controls_enabled, "PreviewHideDelay", timeline_knob(1000), 50),
        ("Hover delay", hover_enabled, "PreviewHoverDelay", timeline_knob(2000), 50),
    ):
        xpath = f"{SETTINGS}//slider[@name='{label}']"
        # Not scrolled to: the sample popup and its handle fade out with the previews.
        wait_until(
            lambda: has_state(krema.wait_for(xpath), "enabled") == enabled,
            message=f"{label} availability to match how previews can be opened",
        )
        if enabled:
            slider = focus_slider(krema, xpath, knob)
            old_value = slider_value(slider)
            inp.key("right")
            wait_until(lambda: slider_value(slider) == old_value + step, message=f"{label} changed through the UI")
            wait_until(lambda: int(config_value(krema, key) or 0) == int(old_value + step), message=f"{label} saved")
    close_settings(krema)

    krema.hover_item(env.TEST_APP_NAME)
    if not preview_controls_enabled:
        holds(lambda: not krema.preview_visible(), 0.8, "disabled hover previews must not open on a group")
        return
    if not hover_enabled:
        holds(lambda: not krema.preview_visible(), 0.8, "explicit preview mode must not enable hover previews")
        krema.click_item(env.TEST_APP_NAME)
    wait_until(krema.preview_visible, message="preview opens through the enabled interaction")
    wait_until(lambda: set(pv.thumb_titles(krema)) == {"Alpha", "Beta"}, message="group preview children")
    # Pictures are as high as a 16:10 window of the chosen width. The card adds 40 px.
    height = wait_stable(lambda: Rect.of(krema.wait_for(pv.thumb_xpath("Alpha"))).height, at_rest=krema.at_rest)
    assert height == 220 * 10 // 16 + 40, f"UI-selected thumbnail width was not applied to the real popup: {height}"
    started = time.monotonic()
    inp.move(W // 2, 20)
    wait_until(lambda: not krema.preview_visible(), message="popup closes using its UI-selected hide delay")
    elapsed = time.monotonic() - started
    assert elapsed >= 0.25 * 0.95, f"popup closed before the selected 250 ms hide delay: {elapsed:.3f}s"
# ------------------------------------------------------------------- SET-012
@pytest.mark.outputs(2)
@pytest.mark.no_krema_autostart
def test_set012_selected_monitors_toggle_keeps_settings_open(krema: Krema, apps: TestWindows) -> None:
    outputs = kwin.evaluate("report(workspace.screens.map(s => ({name: s.name, x: s.geometry.x, y: s.geometry.y})));")
    assert [(o["x"], o["y"]) for o in outputs] == [(0, 0), (W, 0)], outputs
    first, second = [o["name"] for o in outputs]
    krema.write_config(
        {"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE, "MonitorMode": 0, "SelectedOutputs": [first]}
    )
    krema.start()
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="primary-only control dock")
    reveal_dock(krema, "Alpha")
    win = open_settings(krema)
    open_page(krema, "Displays & Desktops")

    # Healthy existing-mode control before exercising the new native option.
    pick(krema, "Monitor mode", "All monitors")
    wait_until(lambda: mapped_dock_xs(krema) == [0, W], message="all-monitors control docks")
    pick(krema, "Monitor mode", "Selected monitors")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="only the saved selected output")

    second_xpath = f"{SETTINGS}//check_box[@name='{second}']"
    click_el(krema, scroll_into_view(krema, second_xpath))
    wait_until(lambda: has_state(krema.wait_for(second_xpath), "checked"), message="second output selected")
    wait_until(lambda: mapped_dock_xs(krema) == [0, W], message="both selected docks mapped")
    retained_dock = next(d for d in dock_surfaces(krema) if d.output == second)
    retained_preview = wait_until(
        lambda: next((p for p in preview_surfaces(krema) if p.output == second), None),
        message="new output's preview surface",
    )
    wait_until(
        lambda: len(items := krema.find_all(ALPHA_ITEMS)) == 2 and all(has_state(i, "showing") for i in items),
        message="new selected dock inherits Settings interaction lock",
    )
    pointer_to_center()
    holds(
        lambda: len(items := krema.find_all(ALPHA_ITEMS)) == 2 and all(has_state(i, "showing") for i in items),
        1.0,
        "a newly selected dock hid while Settings is open",
    )
    first_xpath = f"{SETTINGS}//check_box[@name='{first}']"
    click_el(krema, scroll_into_view(krema, first_xpath))
    wait_until(lambda: not has_state(krema.wait_for(first_xpath), "checked"), message="first output deselected")
    wait_until(lambda: mapped_dock_xs(krema) == [W], message="exactly one dock on output 2")
    (dock,) = dock_surfaces(krema)
    assert dock.output == second and dock.client_x == W, dock
    assert dock.internal_id == retained_dock.internal_id, "deselecting another output rebuilt the retained dock"
    wait_until(
        lambda: len(previews := preview_surfaces(krema)) == 1
        and previews[0].output == second
        and previews[0].internal_id == retained_preview.internal_id,
        message="only the retained output's original preview surface",
    )
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id], "originating dock removal closed Settings"
    wait_until(
        lambda: (active := kwin.active_window()) is not None and active.internal_id == win.internal_id,
        message="the same Settings window remains focused",
    )
    wait_until(
        lambda: config_value(krema, "MonitorMode") == "3" and kcfg.as_list(config_value(krema, "SelectedOutputs") or "") == [second],
        message="selected output names persisted exactly",
    )
    pointer_to_center()
    holds(lambda: has_state(krema.wait_for_item("Alpha"), "showing"), 1.0, "retained dock lost Settings interaction lock")
    close_settings(krema)
    wait_until(lambda: shown_alpha(krema) is None, message="selected dock auto-hides once Settings closes")

    # Cold restart must restore mode 3 and the exact output name, not clamp it.
    old_pid = krema.pid
    krema.restart()
    assert krema.pid != old_pid and krema.is_running()
    wait_until(lambda: mapped_dock_xs(krema) == [W], message="restarted selected dock on output 2")
    assert config_value(krema, "MonitorMode") == "3"
    assert kcfg.as_list(config_value(krema, "SelectedOutputs") or "") == [second]
    assert not settings_windows(krema)

    # The pointer is on unselected output 1. Focus Dock still targets output 2.
    pointer_to_center()
    invoke_shortcut("focus-dock")
    wait_until(lambda: krema.focused_item() == "Alpha", message="selected dock keyboard navigation")
    (dock,) = dock_surfaces(krema)
    wait_until(
        lambda: (active := kwin.active_window()) is not None and active.internal_id == dock.internal_id,
        message="KWin keyboard focus on selected output's dock",
    )
    inp.key("Up")
    wait_until(krema.preview_visible, message="selected output's preview opens through keyboard navigation")
    (preview,) = wait_until(
        lambda: p if len(p := preview_surfaces(krema)) == 1 else None,
        message="one preview surface for the one selected output",
    )
    assert preview.output == second and preview.client_x == W, preview
    wait_until(
        lambda: krema.find("//popup_menu/button/label[@name='Alpha']") is not None,
        message="selected dock's preview contains the actual app window",
    )


FALLBACK_WARNING = SETTINGS + "//*[contains(@name, 'temporary dock') and contains(@name, 'primary')]"
#: Shown after a click on the last connected display that has the dock.
REFUSAL_MESSAGE = SETTINGS + "//*[contains(@name, 'at least one display') and not(contains(@name, 'temporary'))]"
DISCONNECTED_OUTPUT = "KREMA-disconnected-output"


def selected_outputs(krema: Krema) -> list[str]:
    return kcfg.as_list(config_value(krema, "SelectedOutputs") or "")


def fallback_warning_visible(krema: Krema) -> bool:
    return any(has_state(el, "showing") for el in krema.find_all(FALLBACK_WARNING))


def assert_last_output_stays_selected(krema: Krema, name: str) -> None:
    """A click on ``name``, the only display with the dock, changes nothing."""
    saved = selected_outputs(krema)
    (dock,) = dock_surfaces(krema)
    xpath = f"{SETTINGS}//check_box[@name='{name}']"
    click_el(krema, scroll_into_view(krema, xpath))
    wait_until(
        lambda: any(has_state(el, "showing") for el in krema.find_all(REFUSAL_MESSAGE)),
        message="the reason the last display stays selected",
    )
    holds(
        lambda: has_state(krema.wait_for(xpath), "checked")
        and selected_outputs(krema) == saved
        and [d.internal_id for d in dock_surfaces(krema)] == [dock.internal_id],
        1.0,
        "the last display with the dock was deselected",
    )
    assert not fallback_warning_visible(krema), "a refused click must not claim a temporary dock"


def set_output_selected(krema: Krema, name: str, selected: bool) -> None:
    xpath = f"{SETTINGS}//check_box[@name='{name}']"
    row = scroll_into_view(krema, xpath)
    if has_state(row, "checked") != selected:
        click_el(krema, row)
    wait_until(
        lambda: has_state(krema.wait_for(xpath), "checked") == selected,
        message=f"output {name} selected={selected}",
    )


@pytest.mark.outputs(2)
@pytest.mark.no_krema_autostart
@pytest.mark.parametrize("saved_names", [[], [DISCONNECTED_OUTPUT]], ids=["empty", "disconnected"])
def test_set012_selected_monitors_fallback_warns_and_keeps_saved_names(
    krema: Krema, apps: TestWindows, saved_names: list[str]
) -> None:
    outputs = kwin.evaluate("report(workspace.screens.map(s => ({name: s.name, x: s.geometry.x, y: s.geometry.y})));")
    assert [(o["x"], o["y"]) for o in outputs] == [(0, 0), (W, 0)], outputs
    first, second = [o["name"] for o in outputs]
    assert DISCONNECTED_OUTPUT not in (first, second)
    krema.write_config(
        {"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE, "MonitorMode": 3, "SelectedOutputs": saved_names}
    )
    krema.start()
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="one temporary primary dock")
    assert dock_surfaces(krema)[0].output == first
    reveal_dock(krema, "Alpha")
    win = open_settings(krema)
    open_page(krema, "Displays & Desktops")
    assert current_card(krema, "Monitor mode") == "Selected monitors"
    scroll_into_view(krema, FALLBACK_WARNING)
    wait_until(lambda: fallback_warning_visible(krema), message="temporary primary fallback warning")
    assert selected_outputs(krema) == saved_names, "fallback rewrote the user's saved selection"
    for name in (first, second):
        assert not has_state(krema.wait_for(f"{SETTINGS}//check_box[@name='{name}']"), "checked")

    if saved_names:
        missing_xpath = f"{SETTINGS}//check_box[@name='{DISCONNECTED_OUTPUT}']"
        assert has_state(krema.wait_for(missing_xpath), "checked"), "saved disconnected output is not removable"
        # Real native toggle, then the unavailable entry disappears rather
        # than leaving an unremovable stale screen entry. The selection is
        # empty now: still one fallback, and the primary is not invented.
        click_el(krema, scroll_into_view(krema, missing_xpath))
        wait_until(lambda: selected_outputs(krema) == [], message="disconnected name removed from kremarc")
        wait_until(lambda: krema.find(missing_xpath) is None, message="removed disconnected output disappears")
        # Also longer than the 600 ms that join changes into one undo step.
        holds(
            lambda: mapped_dock_xs(krema) == [0] and fallback_warning_visible(krema) and selected_outputs(krema) == [],
            1.0,
            "pruning must keep one primary fallback and its warning",
        )

    # A live selection removes fallback and its warning without closing the
    # dialog whose originating primary dock has just been destroyed.
    set_output_selected(krema, second, True)
    wait_until(lambda: mapped_dock_xs(krema) == [W], message="live selection replaces primary fallback")
    wait_until(lambda: selected_outputs(krema) == [second], message="only the user's live selection saved")
    wait_until(lambda: not fallback_warning_visible(krema), message="no warning for a connected selected output")
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id]

    assert_last_output_stays_selected(krema, second)

    # Clicks cannot empty the selection any more, undoing the choice can.
    inp.key("ctrl", "z")
    wait_until(lambda: selected_outputs(krema) == [], message="empty selection restored without inventing primary")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="empty selection restores exactly one fallback")
    wait_until(lambda: fallback_warning_visible(krema), message="empty selection warning returns")
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id]


@pytest.mark.outputs(2)
@pytest.mark.no_krema_autostart
def test_set012_other_monitor_modes_keep_the_disconnected_selection(krema: Krema, apps: TestWindows) -> None:
    krema.write_config(
        {"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE, "MonitorMode": 3, "SelectedOutputs": [DISCONNECTED_OUTPUT]}
    )
    krema.start()
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="one temporary primary dock")
    first = dock_surfaces(krema)[0].output
    reveal_dock(krema, "Alpha")
    open_settings(krema)
    open_page(krema, "Displays & Desktops")
    wait_until(lambda: fallback_warning_visible(krema), message="temporary primary fallback warning")
    missing_xpath = f"{SETTINGS}//check_box[@name='{DISCONNECTED_OUTPUT}']"

    pick(krema, "Monitor mode", "All monitors")
    wait_until(lambda: mapped_dock_xs(krema) == [0, W], message="old all-monitors mode remains healthy")
    assert selected_outputs(krema) == [DISCONNECTED_OUTPUT]
    # The message fades out.
    wait_until(lambda: not fallback_warning_visible(krema), message="no selected-mode warning in All monitors")
    assert not any(has_state(el, "showing") for el in krema.find_all(missing_xpath)), "the disconnected output escaped Selected mode"
    pick(krema, "Monitor mode", "Primary monitor only")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="old primary-only mode remains healthy")
    assert selected_outputs(krema) == [DISCONNECTED_OUTPUT]

    # Choosing the mode by hand starts from the displays that show the dock
    # now, so nothing moves, and remembers the disconnected one.
    pick(krema, "Monitor mode", "Selected monitors")
    wait_until(lambda: selected_outputs(krema) == [first, DISCONNECTED_OUTPUT], message="selection starts from the shown dock")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="the dock on the same display")
    assert has_state(krema.wait_for(f"{SETTINGS}//check_box[@name='{first}']"), "checked")
    assert not fallback_warning_visible(krema), "no warning while a connected output is selected"
    # A disconnected display does not count as one that shows the dock.
    assert_last_output_stays_selected(krema, first)
    click_el(krema, scroll_into_view(krema, missing_xpath))
    wait_until(lambda: selected_outputs(krema) == [first], message="the disconnected name can still be removed")


@pytest.mark.outputs(3)
@pytest.mark.no_krema_autostart
def test_set012_selected_subset_preserves_docks_and_routes_shortcuts(krema: Krema, apps: TestWindows) -> None:
    outputs = kwin.evaluate("report(workspace.screens.map(s => ({name: s.name, x: s.geometry.x, y: s.geometry.y})));")
    assert [(o["x"], o["y"]) for o in outputs] == [(0, 0), (W, 0), (2 * W, 0)], outputs
    first, second, third = [o["name"] for o in outputs]
    # Save the opposite of compositor order to prove shortcut routing does
    # not accidentally follow list insertion or unordered-map iteration.
    krema.write_config(
        {"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE, "MonitorMode": 0, "SelectedOutputs": [third, second]}
    )
    krema.start()
    apps.open("Alpha")
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="primary-only control on three outputs")
    reveal_dock(krema, "Alpha")
    win = open_settings(krema)
    open_page(krema, "Displays & Desktops")
    pick(krema, "Monitor mode", "Selected monitors")
    wait_until(lambda: mapped_dock_xs(krema) == [W, 2 * W], message="selected subset excludes primary")
    assert [d.output for d in dock_surfaces(krema)] == [second, third]
    wait_until(
        lambda: [p.output for p in preview_surfaces(krema)] == [second, third],
        message="one correctly aligned preview surface per selected output",
    )
    assert selected_outputs(krema) == [third, second]
    assert not has_state(krema.wait_for(f"{SETTINGS}//check_box[@name='{first}']"), "checked")
    retained = next(d for d in dock_surfaces(krema) if d.output == third)
    retained_preview = next(p for p in preview_surfaces(krema) if p.output == third)

    set_output_selected(krema, second, False)
    wait_until(lambda: mapped_dock_xs(krema) == [2 * W], message="deselected output removed from subset")
    assert dock_surfaces(krema)[0].internal_id == retained.internal_id, "selection update rebuilt unrelated dock"
    wait_until(
        lambda: len(previews := preview_surfaces(krema)) == 1 and previews[0].internal_id == retained_preview.internal_id,
        message="selection update retains unrelated preview and removes deselected preview",
    )
    set_output_selected(krema, second, True)
    wait_until(lambda: mapped_dock_xs(krema) == [W, 2 * W], message="selected subset restored")
    assert next(d for d in dock_surfaces(krema) if d.output == third).internal_id == retained.internal_id
    wait_until(lambda: selected_outputs(krema) == [third, second], message="exact ordered selected names autosaved")
    assert [w.internal_id for w in settings_windows(krema)] == [win.internal_id]
    pointer_to_center()
    wait_until(
        lambda: len(items := krema.find_all(ALPHA_ITEMS)) == 2 and all(has_state(i, "showing") for i in items),
        message="restored selected dock inherits open Settings lock",
    )
    holds(
        lambda: len(items := krema.find_all(ALPHA_ITEMS)) == 2 and all(has_state(i, "showing") for i in items),
        1.0,
        "selected subset hid while Settings was still open",
    )

    close_settings(krema)
    pointer_to_center()
    wait_until(
        lambda: len(items := krema.find_all(ALPHA_ITEMS)) == 2 and all(not has_state(i, "showing") for i in items),
        message="both selected docks auto-hide after Settings closes",
    )
    # Pointer on unselected primary output: first live compositor output
    # wins, even though the saved selection starts with output 3.
    invoke_shortcut("focus-dock")
    wait_until(
        lambda: krema.find(TOOLBAR_XPATH + "/button[contains(@states, 'focused')]"),
        message="a selected dock button focused from unselected output",
    )
    target = next(d for d in dock_surfaces(krema) if d.output == second)
    wait_until(
        lambda: (active := kwin.active_window()) is not None and active.internal_id == target.internal_id,
        message="Focus Dock selects output 2 rather than saved-list-first output 3",
    )
    assert mapped_dock_xs(krema) == [W, 2 * W]
    inp.key("Escape")
    wait_until(lambda: krema.focused_item() is None, message="Escape leaves selected dock keyboard navigation")


# ------------------------------------------------------------------- SET-015
RESERVE_SWITCH = f"{SETTINGS}//check_box[@name='Reserve screen space']"


@pytest.mark.parametrize(
    "reserved",
    [
        pytest.param(False, marks=pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.ALWAYS_VISIBLE, "ReserveScreenSpace": False}), id="off"),
        pytest.param(True, marks=pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.ALWAYS_VISIBLE, "ReserveScreenSpace": True}), id="on"),
    ],
)
def test_set015_reservation_switch_is_native_conditional_and_autosaves(
    krema: Krema, apps: TestWindows, reserved: bool
) -> None:
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Behavior")
    switch = scroll_into_view(krema, RESERVE_SWITCH)
    assert has_state(switch, "checked") == reserved
    assert "Toggle" in atspi_actions(krema, "check box", "Reserve screen space")
    pid = krema.pid
    click_el(krema, switch)
    wait_until(
        lambda: has_state(krema.wait_for(RESERVE_SWITCH), "checked") == (not reserved),
        message="reservation switch toggled",
    )
    wait_until(
        lambda: kcfg.as_bool(config_value(krema, "ReserveScreenSpace") or "true") == (not reserved),
        message="reservation change autosaved before Settings closes",
    )
    for mode in ("Auto hide", "Dodge windows"):
        pick(krema, "Visibility mode", mode)
        assert not any(has_state(row, "showing") for row in krema.find_all(RESERVE_SWITCH)), (
            f"reservation switch must not be available in {mode}"
        )
        assert kcfg.as_bool(config_value(krema, "ReserveScreenSpace") or "true") == (not reserved)
    pick(krema, "Visibility mode", "Always visible")
    assert has_state(scroll_into_view(krema, RESERVE_SWITCH), "checked") == (not reserved)
    close_settings(krema)
    pointer_to_center()
    holds(lambda: has_state(krema.wait_for_item("Alpha"), "showing"), 1.0, "the dock hid in Always visible once Settings closed")
    assert krema.pid == pid, "changing visibility policy must not restart Krema or discard the reservation preference"


# ------------------------------------------------------------------- SET-022 / QA-28..QA-31
def badge_spec(krema: Krema, name: str = "Notification badge") -> str:
    """The stored look of a decoration; empty is the default."""
    return config_value(krema, DECORATIONS[name]) or ""


def stage_badge(krema: Krema, name: str) -> tuple[int, int]:
    return krema.screen_rect(scroll_into_view(krema, card_xpath(ICON_BADGES, name)), "settings").center


def drag_badge(krema: Krema, name: str, dx: int, dy: int) -> None:
    start = stage_badge(krema, name)
    inp.press("left", *start)
    inp.move_path(inp.line(start, (start[0] + dx, start[1] + dy), 16), step_ms=20)
    time.sleep(0.2)
    inp.release("left")


#: The pages in three tests: one Settings window for a few of them, and short
#: enough to run beside the others.
WHEEL_PAGES = [[page for page in PAGES if page != "About"][first::3] for first in range(3)]


@pytest.mark.parametrize("pages", WHEEL_PAGES, ids=[f"{pages[0]} and others" for pages in WHEEL_PAGES])
def test_wheel_scrolls_the_page_to_its_last_control_and_back(krema: Krema, apps: TestWindows, pages: list[str]) -> None:
    """The other tests move through a page by focus, see scroll_into_view()."""
    apps.open("Alpha")
    open_settings(krema)
    for page in pages:
        open_page(krema, page)
        controls = f"({SETTINGS}//{PAGE_ROLE}[@name='{page}']//*[contains(@states, 'focusable')][@width > 0][not(self::scroll_bar)])"
        last = f"{controls}[last()]"
        at_top = settled_rect(krema, krema.wait_for(last))
        wheel_into_view(krema, last)
        view = page_viewport(krema)
        inp.scroll(*krema.to_screen(Rect(view.x + 8, view.y + view.height // 2, 1, 1), "settings")[:2], dy=-15 * 40)
        assert settled_rect(krema, krema.wait_for(last)) == at_top, page


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_set022_badges_move_hide_and_come_back(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    focus_search(krema)
    # Also by the names that badge settings had in earlier releases.
    for query in ("badge position", "badge display", "auto edge aware", "speaker", "running indicator", "percent"):
        inp.key("ctrl", "a")
        inp.type_text(query)
        wait_until(
            lambda: (names := [e.get_attribute("name") for e in krema.find_all(SIDEBAR)])
            and "Attention & Badges" in names
            and "Light & Shadow" not in names,
            message=f"Attention & Badges filtered by search query {query!r}",
        )
    inp.key("ctrl", "a")
    inp.key("BackSpace")
    wait_until(lambda: len(krema.find_all(SIDEBAR)) >= 8, message="all settings pages restored after clearing search")
    open_page(krema, "Attention & Badges")
    assert card_names(krema, ICON_BADGES) == list(DECORATIONS)
    pick(krema, ICON_BADGES, "Open windows")
    focus_search(krema)
    inp.type_text("use accent color")
    # Every letter filters the sidebar again, with new entries.
    wait_stable(lambda: [entry.id for entry in krema.find_all(SIDEBAR)], duration=0.2, at_rest=krema.at_rest)
    click_el(krema, krema.wait_for(f"{SIDEBAR}[@name='Attention & Badges']"))
    wait_until(lambda: current_card(krema, ICON_BADGES) == "Notification badge", message="the result selects its badge")
    # Selects the text by keys alone: see inp.click() about keys after a click.
    inp.key("ctrl", "f")
    inp.key("BackSpace")
    wait_until(lambda: len(krema.find_all(SIDEBAR)) >= 8, message="search cleared")

    # Down the icon's right side, to its lower corner.
    icon = stage_badge(krema, "Tray icon")
    badge = stage_badge(krema, "Notification badge")
    drag_badge(krema, "Notification badge", 0, icon[1] - badge[1])
    wait_until(lambda: badge_spec(krema) == "slot=bottom-right", message="dropped place saved")
    time.sleep(0.8)  # changes less than 600 ms apart are one undo step

    # Far off the icon it is hidden; a button on the stage brings it back.
    drag_badge(krema, "Notification badge", 250, -20)
    wait_until(lambda: "shown=false" in badge_spec(krema), message="badge hidden")
    time.sleep(0.8)

    def bring_back() -> None:
        button = krema.wait_for(f"{SETTINGS}//button[@name='Show Notification badge']")
        settled_rect(krema, button)  # the page can still scroll
        click_el(krema, button)

    bring_back()
    wait_until(lambda: badge_spec(krema) == "slot=bottom-right", message="badge back in its place")
    time.sleep(0.8)
    inp.key("ctrl", "z")
    wait_until(lambda: "shown=false" in badge_spec(krema), message="showing it undone")
    inp.key("ctrl", "z")
    wait_until(lambda: badge_spec(krema) == "slot=bottom-right", message="hiding it undone")
    inp.key("ctrl", "z")
    wait_until(lambda: badge_spec(krema) == "", message="the move undone")

    # The same from the keyboard.
    click_el(krema, scroll_into_view(krema, card_xpath(ICON_BADGES, "Notification badge")))
    inp.key("Down")
    wait_until(lambda: badge_spec(krema) == "slot=right", message="arrow key moves the badge")
    inp.key("Home")
    wait_until(lambda: badge_spec(krema) == "slot=auto", message="Home follows the screen edge")
    inp.key("Delete")
    wait_until(lambda: "shown=false" in badge_spec(krema), message="Delete hides the badge")
    bring_back()
    wait_until(lambda: badge_spec(krema) == "slot=auto", message="badge shown again")


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_set022_badge_look_applies_and_persists(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Attention & Badges")
    pick(krema, "Looks", "Large")
    wait_until(lambda: "size=1.25" in badge_spec(krema), message="complete look saved")
    pick(krema, "Looks", "Krema")
    wait_until(lambda: not any(badge_spec(krema, name) for name in DECORATIONS), message="default look saved")

    # Only what fits the style is offered.
    assert has_state(scroll_into_view(krema, card_xpath("Background color", "Automatic")), "checked")
    pick(krema, "Style", "Dot")
    wait_until(lambda: badge_spec(krema) == "style=dot", message="dot saved")
    assert not any(has_state(el, "visible") for el in krema.find_all(card_xpath("Background")))
    pick(krema, "Style", "Number")
    pick(krema, "Background", "Pill")
    wait_until(lambda: badge_spec(krema) == "background=pill", message="pill saved")

    inp.key("ctrl", "e")
    popover = open_color_popover(krema, "Background color", "Choose a color")
    tab_to(krema, f"{popover}//*[@name='Hex value']")
    inp.key("ctrl", "a")
    inp.type_text("#1080ff")
    inp.key("enter")
    wait_until(lambda: custom_color_selected(krema, "Background color"), message="custom colour selected")
    close_color_popover(krema, popover)
    wait_until(lambda: badge_spec(krema) == SAVED["BadgeDecoration"], message="custom colour saved")
    assert_kept_at_exit(krema, "BadgeDecoration")


@pytest.mark.kremarc(
    {
        "PinnedLaunchers": [],
        "BadgePosition": 1,
        "BadgeDisplayMode": 1,
        "BadgeUseAccentColor": "false",
        "BadgeCustomColor": "#1080ff",
        "StatusDecoration": "slot=nowhere;size=1e99",
    }
)
def test_set022_older_and_invalid_settings_are_converted(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    wait_until(
        lambda: badge_spec(krema) == "slot=top-left;style=dot;background-color=#1080ff",
        message="badge settings of an older release converted",
    )
    # An older version still finds its own entry.
    assert config_value(krema, "BadgePosition") == "1"
    open_settings(krema)
    open_page(krema, "Attention & Badges")
    assert current_card(krema, "Style") == "Dot"


# --------------------------------------------------------------------- SET-018

LIGHT_MOOD = "Light mood"
SHADOW_DEFAULTS = {
    "ShadowLightX": 0.0,
    "ShadowLightY": -150.0,
    "ShadowLightZ": 500.0,
    "ShadowLightRadius": 5.0,
    "ShadowElevation": 15.0,
    "ShadowIconElevation": 0.0,
    "ShadowIntensity": 0.3,
}


def shadow_value(krema: Krema, key: str) -> float:
    return float(config_value(krema, key) or SHADOW_DEFAULTS[key])


def shadow_values(krema: Krema) -> dict[str, float]:
    return {key: shadow_value(krema, key) for key in SHADOW_DEFAULTS}


def light_slider(name: str) -> str:
    return f"{SETTINGS}//*[@name='Light position']//slider[@name='{name}']"


def light_center(krema: Krema, name: str) -> tuple[int, int]:
    """Screen centre of a handle of the 3D scene once the scene is at rest."""
    r = wait_stable(lambda: krema.screen_rect(krema.wait_for(light_slider(name)), "settings"), duration=0.5, at_rest=krema.at_rest)
    assert r.width > 0, f"{name} has no place in the scene"
    return r.center


@pytest.mark.kremarc({"PinnedLaunchers": [], "ShadowEnabled": True})
def test_set018_light_scene_gestures_shape_the_shadow(krema: Krema, apps: TestWindows) -> None:
    """Dragging the lamp, its height grip and the dock, and the wheel, change
    exactly the values they stand for; one drag is one undo step."""
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Light & Shadow")

    def changed(*keys: str) -> dict[str, float]:
        """Values after a gesture, which changed ``keys`` and nothing else."""
        nonlocal before
        # A busy krema handles the queued pointer motion late and in bursts, and
        # saves nothing meanwhile. at_rest() answers once it has handled all of
        # the gesture, with the release.
        wait_until(lambda: shadow_values(krema) != before, message=f"{keys} to change")
        after = wait_stable(lambda: shadow_values(krema), at_rest=krema.at_rest)
        assert {k for k in after if after[k] != before[k]} == set(keys), f"{before} -> {after}"
        before = after
        return after

    before = shadow_values(krema)
    start = dict(before)
    x, y = light_center(krema, "Light X")
    inp.drag((x, y), (x - 80, y))
    lamp = light_center(krema, "Light X")  # once krema has handled the drag
    handle = slider_value(krema.wait_for(light_slider("Light X")))
    moved = wait_until(lambda: values if (values := shadow_values(krema))["ShadowLightX"] == handle else None, message="handle value saved")
    assert moved["ShadowLightX"] < -20, f"the light must follow the pointer to the left: {moved}"
    assert {k for k in moved if moved[k] != before[k]} <= {"ShadowLightX", "ShadowLightY"}
    assert abs(lamp[0] - (x - 80)) <= 12, f"the lamp must stay under the pointer: {lamp} vs {(x - 80, y)}"
    inp.key("ctrl", "z")
    wait_until(lambda: shadow_values(krema) == start, message="one undo step for the lamp drag")
    before = dict(start)

    x, y = light_center(krema, "Light height")
    inp.drag((x, y), (x, y - 30))
    assert changed("ShadowLightZ")["ShadowLightZ"] > start["ShadowLightZ"]

    x, y = light_center(krema, "Panel elevation")
    inp.drag((x, y), (x, y - 25))
    assert changed("ShadowElevation")["ShadowElevation"] > start["ShadowElevation"]

    x, y = light_center(krema, "Icon elevation")
    inp.drag((x, y), (x, y - 15))
    assert changed("ShadowIconElevation")["ShadowIconElevation"] > 0

    # Down past the end of the range: the dock lies flat, the icons stay up.
    x, y = light_center(krema, "Panel elevation")
    inp.drag((x, y), (x, y + 120))
    assert changed("ShadowElevation")["ShadowElevation"] == 0

    # The wheel over the scene is the light's strength, not page scrolling.
    x, y = light_center(krema, "Light X")
    inp.scroll(x, y, dy=-15)
    assert changed("ShadowIntensity")["ShadowIntensity"] > start["ShadowIntensity"]


def test_set018_light_mood_and_switch_apply_live_and_persist(krema: Krema, apps: TestWindows) -> None:
    """The lamp turns the shadow on, a mood sets the whole light as one undo
    step, and both are saved. test_set005 starts with them."""
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Light & Shadow")
    assert config_value(krema, "ShadowEnabled") in (None, "false")

    lamp = f"{SETTINGS}//button[@name='Turn on the light']"
    wait_stable(lambda: krema.screen_rect(krema.wait_for(lamp), "settings"), duration=0.5, at_rest=krema.at_rest)
    click_el(krema, krema.wait_for(lamp))
    wait_until(lambda: config_value(krema, "ShadowEnabled") == "true", message="shadow on")

    before = wait_stable(lambda: shadow_values(krema), duration=0.5)
    pick(krema, LIGHT_MOOD, "Evening")
    wait_until(lambda: shadow_values(krema) == EVENING, message="Evening light saved")
    inp.key("ctrl", "z")
    wait_until(lambda: shadow_values(krema) == before, message="a mood is one undo step")
    inp.key("ctrl", "shift", "z")
    wait_until(lambda: shadow_values(krema) == EVENING, message="redo")
    assert_kept_at_exit(krema, "ShadowEnabled")
    assert shadow_values(krema) == EVENING


@pytest.mark.kremarc({"PinnedLaunchers": [], "ShadowEnabled": True, "ShadowElevation": 0, "ShadowIconElevation": 5})
def test_set018_light_mood_keeps_a_flat_layer_flat(krema: Krema, apps: TestWindows) -> None:
    """Icons that cast a shadow without the panel still do after picking a mood."""
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Light & Shadow")
    pick(krema, LIGHT_MOOD, "Studio")
    wait_until(lambda: shadow_value(krema, "ShadowIconElevation") == 12, message="the mood's icon height")
    assert shadow_value(krema, "ShadowElevation") == 0
    assert current_card(krema, LIGHT_MOOD) == "Studio"


# --------------------------------------------------------------------- SET-019


def test_set019_display_and_desktop_options_are_conditional_and_autosave(krema: Krema, apps: TestWindows) -> None:
    """Follow trigger and transition show only in Follow Active mode, the
    other-desktop opacity only while dimming; every pick is saved live."""
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Displays & Desktops")

    def shown(xpath: str) -> bool:
        return any(has_state(el, "visible") and has_state(el, "showing") for el in krema.find_all(xpath))

    def saved(key: str, value: str) -> None:
        wait_until(lambda: config_value(krema, key) == value, message=f"kremarc {key}={value}")

    opacity = f"{SETTINGS}//slider[@name='Other desktop opacity']"
    for option, value in (("Show all windows", "0"), ("Current desktop only", "2")):
        pick(krema, "Display mode", option)
        saved("VirtualDesktopMode", value)
        wait_until(lambda: not shown(opacity), message=f"no opacity in {option}")
    pick(krema, "Display mode", "Dim other desktops")
    wait_until(lambda: config_value(krema, "VirtualDesktopMode") in (None, "1"), message="dimming saved")
    scroll_into_view(krema, opacity)

    assert not krema.find_all(card_xpath("Follow trigger", "Mouse position")) or not shown(
        card_xpath("Follow trigger", "Mouse position")
    )
    pick(krema, "Monitor mode", "Follow active screen")
    saved("MonitorMode", "2")
    pick(krema, "Follow trigger", "Mouse position")
    saved("FollowActiveTrigger", "0")
    for option, value in (("Slide", "1"), ("Instant", "2")):
        pick(krema, "Screen transition", option)
        saved("ScreenTransition", value)

    pick(krema, "Monitor mode", "Primary monitor only")
    wait_until(lambda: not shown(card_xpath("Screen transition", "Slide")), message="transition hidden again")


# ------------------------------------------------------------------- SET-023
REVEAL_TRIGGER = "Reveal trigger"
#: Indices follow the kcfg RevealTriggerLocation (0 Screen edge, 1 Dock position).
REVEAL_TRIGGER_CHOICES = ("Screen edge", "Dock position")


def reveal_trigger_shown(krema: Krema) -> bool:
    return any(has_state(card, "showing") for card in krema.find_all(card_xpath(REVEAL_TRIGGER)))


@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.ALWAYS_VISIBLE})
def test_set023_reveal_trigger_choice_is_conditional_autosaves_live_and_persists(krema: Krema, apps: TestWindows) -> None:
    """The "Reveal trigger" picker exists only in hide-capable modes, offers
    Screen edge (the default) and Dock position, autosaves the choice live and
    keeps it while Always visible hides the picker. test_set005 starts with it."""
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Behavior")
    assert not reveal_trigger_shown(krema), "the reveal trigger must not be available in Always visible"
    assert config_value(krema, "RevealTriggerLocation") is None
    pid = krema.pid

    for mode in ("Dodge windows", "Auto hide"):
        pick(krema, "Visibility mode", mode)
        card = scroll_into_view(krema, card_xpath(REVEAL_TRIGGER, "Screen edge"))
        assert has_state(card, "enabled"), f"the reveal trigger is adjustable in {mode}"
        assert has_state(card, "checked"), f"a fresh configuration reveals from the screen edge ({mode})"

    assert card_names(krema, REVEAL_TRIGGER) == list(REVEAL_TRIGGER_CHOICES)
    pick(krema, REVEAL_TRIGGER, "Dock position")
    wait_until(lambda: config_value(krema, "RevealTriggerLocation") == "1", message="reveal trigger autosaved as Dock position")

    pick(krema, "Visibility mode", "Always visible")
    assert not reveal_trigger_shown(krema), "the reveal trigger hides again in Always visible"
    assert config_value(krema, "RevealTriggerLocation") == "1", "Always visible keeps the saved reveal trigger"
    pick(krema, "Visibility mode", "Auto hide")
    assert has_state(scroll_into_view(krema, card_xpath(REVEAL_TRIGGER, "Dock position")), "checked"), "the picker comes back with its choice"
    assert krema.pid == pid, "the reveal trigger must apply without restarting Krema"
    assert_kept_at_exit(krema, "RevealTriggerLocation")


# ------------------------------------------------------------------- SET-025
def wait_icon_size(krema: Krema, size: int) -> None:
    """The handle, kremarc and the dock all follow icon size ``size``."""
    wait_until(lambda: slider_value(krema.wait_for(ICON_SIZE_SLIDER)) == size, message=f"icon size handle at {size}")
    # KConfig may drop a key that is back at its default.
    wait_until(lambda: int(config_value(krema, "IconSize") or 48) == size, message=f"kremarc IconSize={size}")
    wait_until(lambda: item_width(krema, "Alpha") == size, message=f"dock item {size}px wide")


def test_set025_exact_value_entry_applies_live(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    wait_icon_size(krema, 48)
    field_xpath = f"{SETTINGS}//*[@name='Exact Values']//spin_button[@name='Icon size']"
    assert not any(has_state(el, "showing") for el in krema.find_all(field_xpath)), "numbers are shown on request only"

    inp.key("ctrl", "e")
    wait_until(lambda: has_state(krema.wait_for(field_xpath), "showing"), message="Exact Values to open")
    # The inspector slides in, or the window widens for it.
    wait_stable(lambda: krema.screen_rect(krema.wait_for(field_xpath), "settings"), at_rest=krema.at_rest)
    click_el(krema, krema.wait_for(field_xpath))
    wait_until(lambda: has_state(krema.wait_for(f"{field_xpath}/text"), "focused"), message="the click to reach the field")
    inp.key("ctrl", "a")
    inp.type_text("72")
    inp.key("enter")
    wait_icon_size(krema, 72)
    assert float(krema.wait_for(field_xpath).get_attribute("value")) == 72.0


# ------------------------------------------------------------------- SET-026
def button_enabled(krema: Krema, name: str) -> bool:
    return has_state(krema.wait_for(f"{SETTINGS}//button[@name='{name}']"), "enabled")


def test_set026_stage_drag_is_one_undo_step(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    wait_icon_size(krema, 48)
    assert not button_enabled(krema, "Undo") and not button_enabled(krema, "Redo")

    # Up and to the right: away from the bottom dock's middle, icons grow.
    x, y = krema.screen_rect(scroll_into_view(krema, ICON_SIZE_SLIDER), "settings").center
    inp.drag((x, y), (x + 60, y - 20))
    dragged = int(wait_stable(lambda: slider_value(krema.wait_for(ICON_SIZE_SLIDER)), at_rest=krema.at_rest))
    assert dragged > 49, f"the drag must pass several values, got {dragged}"
    wait_icon_size(krema, dragged)
    assert button_enabled(krema, "Undo")

    inp.key("ctrl", "z")
    wait_icon_size(krema, 48)
    wait_until(lambda: not button_enabled(krema, "Undo"), message="one undo step for the whole drag")

    inp.key("ctrl", "shift", "z")
    wait_icon_size(krema, dragged)
    wait_until(lambda: not button_enabled(krema, "Redo"), message="nothing left to redo")
    assert button_enabled(krema, "Undo")


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_set026_quitting_during_a_drag_keeps_its_value(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    wait_icon_size(krema, 48)
    x, y = krema.screen_rect(scroll_into_view(krema, ICON_SIZE_SLIDER), "settings").center
    inp.press("left", x, y)
    try:
        inp.move_path(inp.line((x, y), (x + 60, y - 20), 12), step_ms=20)
        dragged = int(wait_stable(lambda: slider_value(krema.wait_for(ICON_SIZE_SLIDER)), at_rest=krema.at_rest))
        assert dragged > 49
        krema.stop()
    finally:
        inp.release("left")
    assert config_value(krema, "IconSize") == str(dragged)


# ------------------------------------------------------------------- SET-027
@pytest.mark.kremarc({"PinnedLaunchers": [], "IconSize": 64, "ZoomStyle": 1, "BackgroundStyle": 3})
def test_set027_restore_defaults_resets_only_the_shown_page(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    wait_icon_size(krema, 64)
    assert current_card(krema, MAKING_ROOM) == IN_PLACE

    click_el(krema, scroll_into_view(krema, f"{SETTINGS}//button[@name='Restore Defaults']"))
    wait_icon_size(krema, 48)
    wait_until(lambda: current_card(krema, MAKING_ROOM) == PARABOLIC, message="default zoom style")
    wait_until(lambda: config_value(krema, "ZoomStyle") in ("0", None), message="kremarc ZoomStyle=0")
    wait_until(lambda: not button_enabled(krema, "Restore Defaults"), message="nothing left to restore")
    assert config_value(krema, "BackgroundStyle") == "3", "another page's setting must be kept"

    # The whole reset is one step.
    inp.key("ctrl", "z")
    wait_icon_size(krema, 64)
    wait_until(lambda: current_card(krema, MAKING_ROOM) == IN_PLACE, message="zoom style back")


# --------------------------------------------------------------------------- SET-034


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_set034_open_windows_number_is_live_and_persists(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    others = [apps.open("Beta"), apps.open("Gamma")]
    name = env.TEST_APP_NAME
    wait_until(lambda: _item_has_description(krema, name, "3 windows"), message="group of three windows")

    open_settings(krema, name)
    open_page(krema, "Attention & Badges")
    pick(krema, ICON_BADGES, "Open windows")
    assert current_card(krema, "Style") == "Dots"
    pick(krema, "Style", "Number")
    wait_until(lambda: badge_spec(krema, "Open windows") == "style=number", message="open windows style autosaved")

    inp.key("ctrl", "z")
    wait_until(lambda: current_card(krema, "Style") == "Dots", message="undo brings the dots back")
    pick(krema, "Style", "Number")
    click_el(krema, scroll_into_view(krema, f"{SETTINGS}//button[@name='Restore Defaults']"))
    wait_until(lambda: current_card(krema, "Style") == "Dots", message="Restore Defaults covers the setting")
    pick(krema, "Style", "Number")
    wait_until(lambda: badge_spec(krema, "Open windows") == "style=number", message="open windows style autosaved again")
    close_settings(krema)

    apps.close(others.pop())
    wait_until(lambda: _item_has_description(krema, name, "2 windows"), message="count follows a closed window")

    old_pid = krema.pid
    krema.restart()
    assert krema.pid != old_pid
    assert badge_spec(krema, "Open windows") == SAVED["WindowDecoration"]
    wait_until(lambda: _item_has_description(krema, name, "2 windows"), message="count restored")
    apps.close(others.pop())
    wait_until(lambda: any(_item_has_description(krema, n, "1 window") for n in krema.item_names()), message="single window counted")


def launch_again(krema: Krema) -> None:
    """Start krema a second time; it hands over to the running one and ends."""
    assert subprocess.run([env.KREMA_BINARY], env=krema.environment(), timeout=WAIT_LIMIT).returncode == 0


def settings_windows(krema: Krema) -> list[kwin.Window]:
    return [w for w in krema.windows() if w.title == SETTINGS_TITLE]


def focused_settings(krema: Krema) -> kwin.Window | None:
    return next((w for w in settings_windows(krema) if w.active and not w.minimized), None)


@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE})
def test_set028_launching_krema_again_opens_settings(krema: Krema) -> None:
    pid = krema.pid
    assert settings_windows(krema) == []
    launch_again(krema)
    first = wait_until(lambda: focused_settings(krema), message="Settings after launching Krema again")
    launch_again(krema)
    holds(lambda: [w.internal_id for w in settings_windows(krema)] == [first.internal_id], 1.0, "one Settings window")
    assert krema.pid == pid and krema.is_running()


# Application launchers pass an activation token, this launch does not. Without
# one Qt 6.8 asks for the focus only after Krema has received input.
@pytest.mark.skipif(env.QT_VERSION < (6, 9), reason="raising a window without an activation token requires Qt >= 6.9")
@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.AUTO_HIDE})
def test_set028_launching_krema_again_raises_open_settings(krema: Krema, apps: TestWindows) -> None:
    launch_again(krema)
    first = wait_until(lambda: focused_settings(krema), message="Settings after launching Krema again")

    apps.open("Alpha")
    wait_until(lambda: focused_settings(krema) is None, message="Alpha to take the focus")
    launch_again(krema)
    wait_until(lambda: focused_settings(krema), message="Settings to come to the front")

    kwin.set_minimized(first.internal_id, True)
    wait_until(lambda: focused_settings(krema) is None, message="Settings to minimize")
    launch_again(krema)
    wait_until(lambda: focused_settings(krema), message="Settings to be restored")
    assert [w.internal_id for w in settings_windows(krema)] == [first.internal_id]


# ------------------------------------------------------------------- SET-029
def border_run(krema: Krema, tag: str, color: tuple[int, int, int]) -> int:
    """Height in pixels of the ``color`` line at the top of the dock panel,
    in the padding above the middle of the first item."""
    img = krema.screenshot(tag, krema.surface_rect("dock"))
    ir = min(krema.screen_rects(krema.items()), key=lambda r: r.x)
    x = ir.x + ir.width // 2
    return sum(
        max(abs(a - b) for a, b in zip(img.getpixel((x, y)), color)) <= 6 for y in range(ir.y - 12, ir.y + 2)
    )


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_set029_panel_border_applies_live_and_persists(krema: Krema, apps: TestWindows) -> None:
    """The panel border is off by default, applies live with every control, is
    independent of the background style and survives a restart."""
    requires_capture()
    apps.open("Alpha")
    width = f"{SETTINGS}//slider[@name='Border width']"
    gold = (0xD9, 0xA4, 0x41)
    open_settings(krema)
    open_page(krema, "Look")
    pid = krema.pid

    assert current_card(krema, "Panel border") == "None"
    assert not any(has_state(el, "showing") for el in krema.find_all(width))
    pick(krema, "Panel border", "Outline")
    wait_until(lambda: config_value(krema, "BorderEnabled") == "true", message="border autosaved")
    assert current_card(krema, "Border color") == "Accent"

    pick(krema, "Border color", "Gold")
    wait_until(lambda: config_value(krema, "BorderColorSource") == "2", message="custom source autosaved")
    wait_until(lambda: config_value(krema, "BorderColor") == "#d9a441", message="colour autosaved")
    inp.move(W - 20, H // 3)
    wait_until(lambda: border_run(krema, "border-1px", gold) == 1, message="1 px border on the dock")

    # The popover's opacity makes the border translucent.
    next_undo_step()
    popover = open_color_popover(krema, "Border color", "Choose border color")
    tab_to(krema, f"{popover}//slider[@name='Opacity']")
    inp.key("home")
    wait_until(lambda: config_value(krema, "BorderColor") == "#00d9a441", message="opacity saved with the colour")
    close_color_popover(krema, popover)
    assert custom_color_selected(krema, "Border color")
    inp.key("ctrl", "z")
    wait_until(lambda: config_value(krema, "BorderColor") == "#d9a441", message="opaque again")

    # Into the panel of the bottom dock: thicker, and one undo step.
    x, y = krema.screen_rect(krema.wait_for(width), "settings").center
    inp.drag((x, y), (x, y + 90))
    wait_until(lambda: config_value(krema, "BorderWidth") == "6", message="border width autosaved")
    inp.key("ctrl", "z")
    wait_until(lambda: slider_value(krema.wait_for(width)) == 1, message="the drag undone in one step")
    inp.key("ctrl", "shift", "z")
    wait_until(lambda: slider_value(krema.wait_for(width)) == 6, message="the drag redone")
    inp.move(W - 20, H // 3)
    wait_until(lambda: border_run(krema, "border-6px", gold) == 6, message="6 px border on the dock")

    pick(krema, "Style", "Transparent")
    wait_until(lambda: config_value(krema, "BackgroundStyle") == "1", message="Transparent autosaved")
    inp.move(W - 20, H // 3)
    wait_until(lambda: border_run(krema, "border-transparent", gold) == 6, message="border without a background")

    assert krema.pid == pid
    close_settings(krema)
    krema.restart()
    krema.wait_for_item("Alpha")
    krema.move_away()
    wait_until(lambda: border_run(krema, "border-restart", gold) == 6, message="border restored after restart")


# ------------------------------------------------------------------- SET-030
ATTENTION_SWITCH = f"{SETTINGS}//check_box[@name='Show the dock when an app calls']"
ATTENTION_DURATION = f"{SETTINGS}//slider[@name='Reveal duration']"


@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.ALWAYS_VISIBLE})
def test_set030_attention_reveal_applies_to_hiding_modes_autosaves_and_persists(krema: Krema, apps: TestWindows) -> None:
    """The attention reveal is disabled in Always visible and off by default.
    Its timeline follows the switch, saves live and ends at "Once I answer"
    (stored as 0). test_set005 starts with both."""

    def enabled(xpath: str) -> bool:
        return has_state(krema.wait_for(xpath), "enabled")

    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Behavior")
    assert not enabled(ATTENTION_SWITCH), "Always visible has no hidden dock to reveal"
    assert not enabled(ATTENTION_DURATION)

    pick(krema, "Visibility mode", "Auto hide")
    switch = scroll_into_view(krema, ATTENTION_SWITCH)
    assert enabled(ATTENTION_SWITCH)
    assert not has_state(switch, "checked"), "the attention reveal is off by default"
    assert not enabled(ATTENTION_DURATION), "the timeline waits for the switch"
    click_el(krema, switch)
    wait_until(lambda: config_value(krema, "RevealOnAttention") == "true", message="attention reveal autosaved")
    wait_until(lambda: enabled(ATTENTION_DURATION), message="timeline enabled")

    # The infinite stop takes the last 14 % of the line.
    slider = focus_slider(krema, ATTENTION_DURATION, lambda v, r: round(r.x + 40 + 0.86 * math.sqrt(v / 60) * (r.width - 54)))
    before = slider_value(slider)
    inp.key("right")
    wait_until(lambda: config_value(krema, "AttentionRevealDuration") == str(int(before) + 1), message="duration autosaved")
    inp.key("end")
    wait_until(lambda: config_value(krema, "AttentionRevealDuration") == "0", message="until answered autosaved as 0")
    krema.wait_for(f"{ATTENTION_DURATION}[contains(@description, 'Once I answer')]")
    assert_kept_at_exit(krema, "RevealOnAttention", "AttentionRevealDuration")


# ------------------------------------------------------------------- SET-035
MINIMIZE_SWITCH = f"{SETTINGS}//check_box[@name='Show the dock when a window is minimized']"


@pytest.mark.kremarc({"PinnedLaunchers": [], "VisibilityMode": kcfg.ALWAYS_VISIBLE})
def test_set035_minimize_reveal_applies_to_hiding_modes_autosaves_and_persists(krema: Krema, apps: TestWindows) -> None:
    """The minimize reveal is disabled in Always visible and off by default. It
    is one undo step and reaches the real dock at once. test_set005 starts with it."""

    def state(name: str) -> bool:
        return has_state(krema.wait_for(MINIMIZE_SWITCH), name)

    alpha = apps.open("Alpha")
    krema.wait_for_item("Alpha")
    open_settings(krema)
    open_page(krema, "Behavior")
    assert not state("enabled"), "Always visible has no hidden dock to reveal"

    pick(krema, "Visibility mode", "Auto hide")
    switch = scroll_into_view(krema, MINIMIZE_SWITCH)
    assert state("enabled")
    assert not state("checked"), "the minimize reveal is off by default"
    click_el(krema, switch)
    wait_until(lambda: config_value(krema, "RevealOnMinimize") == "true", message="minimize reveal autosaved")
    inp.key("ctrl", "z")
    wait_until(lambda: not state("checked"), message="undone in one step")
    inp.key("ctrl", "shift", "z")
    wait_until(lambda: state("checked"), message="redone")

    click_el(krema, krema.wait_for(f"{SETTINGS}//button[@name='Restore Defaults']"))
    wait_until(lambda: not state("checked"), message="off by Restore Defaults")
    wait_until(lambda: config_value(krema, "RevealOnMinimize") in ("false", None), message="default autosaved")
    inp.key("ctrl", "z")
    wait_until(lambda: state("checked"), message="Restore Defaults undone")
    wait_until(lambda: config_value(krema, "VisibilityMode") == str(kcfg.AUTO_HIDE), message="mode restored with it")
    wait_until(lambda: config_value(krema, "RevealOnMinimize") == SAVED["RevealOnMinimize"], message="switch saved again")

    # The search leads from another page to the switch.
    open_page(krema, "Look")
    focus_search(krema)
    inp.type_text("magic lamp")
    wait_until(lambda: [e.get_attribute("name") for e in krema.find_all(SIDEBAR)] == ["Behavior"], message="only Behavior found")
    inp.key("Return")
    wait_until(lambda: current_page(krema) == "Behavior", message="Behavior opened by the search")

    # Within the page, below its stage. The page cannot know where KWin placed
    # the window, so unlike page_viewport() this ignores a dock in front of it.
    page = Rect.of(krema.wait_for(f"{SETTINGS}//{PAGE_ROLE}[@name='Behavior']"))

    def in_view() -> bool:
        r = Rect.of(krema.wait_for(MINIMIZE_SWITCH))
        return bool(r.width) and r.y >= pinned_bottom(krema, page) and r.y + r.height <= page.y + page.height

    wait_until(in_view, message="switch scrolled into view by the search")
    inp.key("Escape")
    close_settings(krema)

    def showing() -> bool:
        return has_state(krema.wait_for_item("Alpha"), "showing")

    wait_until(lambda: not showing(), message="dock hidden without Settings")
    krema.watch(krema.wait_for_item("Alpha"))
    kwin.set_minimized(alpha.internal_id, True)
    wait_until(lambda: any(f.showing for f in krema.frames()), message="a frame with the dock out for the minimized window")
    wait_until(lambda: not showing(), message="dock hidden again")
    assert_kept_at_exit(krema, "RevealOnMinimize")


def item_card(name: str) -> str:
    """Card of Dock Items that shows a kind of item in the dock."""
    return f"{SETTINGS}//*[@name='Show in the dock']//check_box[@name='{name}']"


def stage_item(name: str) -> str:
    """Item of the dock on the stage of Dock Items."""
    return f"{SETTINGS}//*[@name='Items in the dock']//button[@name='{name}']"


def stage_order(krema: Krema, names: tuple[str, ...]) -> list[str]:
    """``names`` as the stage of Dock Items shows them, from left to right."""
    found = {name: krema.find(stage_item(name)) for name in names}
    return sorted((name for name, el in found.items() if el is not None), key=lambda name: krema.screen_rect(found[name], "settings").x)


def next_undo_step() -> None:
    time.sleep(0.8)  # changes less than 600 ms apart are one undo step


APP_MENU = item_card("App menu")


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_set031_app_menu_cards_apply_live_as_one_step_and_persist(krema: Krema, apps: TestWindows) -> None:
    def shows(*names: str) -> None:  # the Settings window's own item aside
        wait_until(
            lambda: tuple(n for n in krema.item_names() if n in ("App Menu", "Alpha")) == names,
            message=f"dock items {names}",
        )

    def saved(enabled: bool, position: int) -> None:
        # KConfig may drop a key that is back at its default.
        wait_until(
            lambda: ((config_value(krema, "AppMenuEnabled") or "false") == str(enabled).lower()
                     and int(config_value(krema, "AppMenuPosition") or 0) == position),
            message=f"kremarc AppMenuEnabled={enabled}, AppMenuPosition={position}",
        )

    def click_card() -> None:
        click_el(krema, scroll_into_view(krema, APP_MENU))

    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    shows("Alpha")
    open_settings(krema)
    open_page(krema, "Dock Items")
    assert not has_state(krema.wait_for(APP_MENU), "checked")

    click_card()
    shows("App Menu", "Alpha")
    saved(True, 0)
    next_undo_step()

    # On the stage it snaps to the other end.
    click_el(krema, krema.wait_for(stage_item("App menu")))
    inp.key("ctrl", "Right")
    shows("Alpha", "App Menu")
    saved(True, 1)
    next_undo_step()
    inp.key("ctrl", "z")
    shows("App Menu", "Alpha")
    inp.key("ctrl", "z")
    shows("Alpha")
    assert not has_state(krema.wait_for(APP_MENU), "checked")
    wait_until(lambda: not button_enabled(krema, "Undo"), message="one undo step per change")
    inp.key("ctrl", "shift", "z")
    inp.key("ctrl", "shift", "z")
    shows("Alpha", "App Menu")

    # Its place is kept while it is off.
    click_card()
    shows("Alpha")
    saved(False, 1)
    click_card()
    shows("Alpha", "App Menu")
    close_settings(krema)

    krema.restart()
    krema.wait_for_item("Alpha")
    shows("Alpha", "App Menu")
    open_settings(krema)
    open_page(krema, "Dock Items")
    assert has_state(krema.wait_for(APP_MENU), "checked")
    click_el(krema, scroll_into_view(krema, f"{SETTINGS}//button[@name='Restore Defaults']"))
    wait_until(lambda: not has_state(krema.wait_for(APP_MENU), "checked"), message="Restore Defaults to turn it off")
    shows("Alpha")
    saved(False, 0)


def test_set031_app_menu_shortcut_survives_turning_the_button_off(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    action = "toggle-app-menu"
    key = 0x10000000 | 0x04000000 | 0x4A  # Meta+Ctrl+J

    def saved_key() -> str | None:
        return krema.read_config().get("Shortcuts", {}).get(action)

    def show_button(shown: bool) -> None:
        if settings_windows(krema):
            raise_settings(krema)
        else:
            open_settings(krema)
            open_page(krema, "Dock Items")
        if has_state(krema.wait_for(APP_MENU), "checked") != shown:
            click_el(krema, scroll_into_view(krema, APP_MENU))
        wait_until(lambda: (action in shortcuts.shortcut_names()) == shown, message=f"shortcut to follow {shown}")
        krema.at_rest()  # answers after the key of the new action, which krema sets next

    def key_toggles_menu() -> None:
        def menu() -> bool:
            return any(w.active and not w.dock and w.title != SETTINGS_TITLE for w in krema.windows())

        inp.key("meta", "ctrl", "j")
        wait_until(menu, message="the key to open the menu")
        inp.key("meta", "ctrl", "j")
        wait_until(lambda: not menu(), message="the key to close the menu")

    show_button(True)
    assert shortcuts.shortcut_keys(action) == []
    shortcuts.set_shortcut_keys(action, [key])
    key_toggles_menu()

    # Off: the key does nothing and is free for others.
    show_button(False)
    assert shortcuts.key_available(key)
    before = {w.internal_id for w in krema.windows()}
    inp.key("meta", "ctrl", "j")
    holds(lambda: {w.internal_id for w in krema.windows()} <= before, 0.5, "the key opened something while the button is off")

    show_button(True)
    key_toggles_menu()
    assert saved_key() is None

    # The same across a restart while off.
    show_button(False)
    krema.restart()
    assert action not in shortcuts.shortcut_names()
    assert shortcuts.key_available(key)
    show_button(True)
    key_toggles_menu()

    # Another application takes the key meanwhile: it keeps it.
    show_button(False)
    with shortcuts.other_application_holding(key):
        show_button(True)
        assert shortcuts.shortcut_keys(action) == []
        show_button(False)
        show_button(True)
        assert shortcuts.shortcut_keys(action) == []
    krema.restart()
    wait_until(lambda: shortcuts.shortcut_keys(action) == [key], message="the key to come back once it is free")
    key_toggles_menu()

    # A key the user removed does not come back.
    shortcuts.set_shortcut_keys(action, [])
    show_button(False)
    show_button(True)
    assert shortcuts.shortcut_keys(action) == []

    # Turned off while Krema was not running: no entry is left to hold the key.
    shortcuts.set_shortcut_keys(action, [key])
    krema.stop()
    text = krema.config_path.read_text()
    assert "AppMenuEnabled=true" in text
    krema.config_path.write_text(text.replace("AppMenuEnabled=true", "AppMenuEnabled=false"))
    krema.start()
    wait_until(lambda: action not in shortcuts.shortcut_names(), message="the left-over shortcut to go")
    assert shortcuts.key_available(key)
    show_button(True)
    key_toggles_menu()


# --------------------------------------------------------------------- SET-032


def media_card(krema: Krema, name: str):
    return krema.wait_for(f"{SETTINGS}//check_box[@name='{name}']")


@pytest.mark.kremarc({"PinnedLaunchers": [], "GroupedWindowClickAction": 0})
def test_set032_media_card_applies_persists_and_undoes(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "Window Previews")
    cards = {"Media controls": "PreviewMediaControls"}
    for name, key in cards.items():
        assert has_state(media_card(krema, name), "checked"), f"{name} is on by default"
        click_el(krema, scroll_into_view(krema, f"{SETTINGS}//check_box[@name='{name}']"))
        wait_until(lambda n=name: not has_state(media_card(krema, n), "checked"), message=f"{name} switched off")
        wait_until(lambda k=key: config_value(krema, k) == "false", message=f"{key} saved")
        time.sleep(0.8)  # changes less than 600 ms apart are one undo step

    for undone, name in enumerate(reversed(cards), start=1):
        inp.key("ctrl", "z")
        wait_until(lambda n=name: has_state(media_card(krema, n), "checked"), message=f"{name} is back")
        others = list(cards)[: len(cards) - undone]
        assert not any(has_state(media_card(krema, other), "checked") for other in others), "one step per click"

    # A click or the keyboard opens previews all the same, so the cards stay usable.
    click_el(krema, krema.wait_for(f"{SETTINGS}//check_box[@name='Show window previews on hover']"))
    wait_until(lambda: config_value(krema, "PreviewEnabled") == "false", message="hover previews off")
    for name, key in cards.items():
        click_el(krema, scroll_into_view(krema, f"{SETTINGS}//check_box[@name='{name}']"))
        wait_until(lambda k=key: config_value(krema, k) == "false", message=f"{name} works without hover previews")


@pytest.mark.parametrize("edge", [pytest.param(e, marks=pytest.mark.kremarc({"PinnedLaunchers": [], "Edge": e}))
                                  for e in range(4)])
def test_set032_thumbnail_handle_follows_the_pointer(krema: Krema, apps: TestWindows, edge: int) -> None:
    """The media controls keep a small preview's popup wide, so the handle's path bends."""
    apps.open("Alpha")
    launch_again(krema)
    wait_until(lambda: focused_settings(krema), message="Settings")
    open_page(krema, "Window Previews")
    xpath = f"{SETTINGS}//slider[@name='Thumbnail width']"

    def handle() -> tuple[int, int]:
        return krema.screen_rect(krema.wait_for(xpath), "settings").center

    start = wait_stable(handle, at_rest=krema.at_rest)
    assert slider_value(krema.wait_for(xpath)) == 240
    focus_slider(krema, xpath)
    inp.key("End")
    wait_until(lambda: slider_value(krema.wait_for(xpath)) == 320, message="largest preview")
    end = wait_stable(handle, at_rest=krema.at_rest)
    inp.key("ctrl", "z")
    wait_until(lambda: slider_value(krema.wait_for(xpath)) == 240, message="back at the start")
    wait_stable(handle, at_rest=krema.at_rest)

    inp.press("left", *start)
    try:
        inp.move_path(inp.line(start, end, 12), 40)
        wait_until(lambda: slider_value(krema.wait_for(xpath)) == 320, message="the drag to reach the largest size")
        x, y = wait_stable(handle, at_rest=krema.at_rest)
        assert math.hypot(x - end[0], y - end[1]) <= 3, "the handle is under the pointer"
    finally:
        inp.release("left")
    inp.key("ctrl", "z")
    wait_until(lambda: slider_value(krema.wait_for(xpath)) == 240, message="the drag is one undo step")


# --------------------------------------------------------------------- SET-038

PINNED = (env.TEST_APP_NAME, env.TEST_APP2_NAME)


@pytest.mark.kremarc({"PinnedLaunchers": [kcfg.launcher(env.TEST_APP_ID), kcfg.launcher(env.TEST_APP2_ID)]})
def test_set038_dock_items_are_arranged_on_the_stage(krema: Krema) -> None:
    def dock_order() -> list[str]:  # the Settings window's own item aside
        return [name for name in krema.item_names() if name in (*PINNED, "Trash")]

    def shows(*names: str) -> None:
        wait_until(lambda: dock_order() == list(names), message=f"dock items {names}")
        wait_until(lambda: stage_order(krema, (*PINNED, "Trash")) == list(names), message=f"stage items {names}")

    def center(name: str) -> tuple[int, int]:
        el = krema.wait_for(stage_item(name))
        return wait_stable(lambda: krema.screen_rect(el, "settings"), duration=0.3, at_rest=krema.at_rest).center

    first, second = PINNED
    krema.open_settings()
    open_page(krema, "Dock Items")
    krema.move_away()
    shows(first, second)

    # A drag is one step, and nothing moves in the dock before the release.
    x, y = center(first)
    inp.drag((x, y), (center(second)[0] + 5, y))
    shows(second, first)
    next_undo_step()
    inp.key("ctrl", "z")
    shows(first, second)
    wait_until(lambda: not button_enabled(krema, "Undo"), message="one undo step for the drag")

    # Off the dock it is gone, and Undo brings it back.
    x, y = center(second)
    inp.drag((x, y), (x, y - 90))
    shows(first)
    next_undo_step()
    inp.key("ctrl", "z")
    shows(first, second)

    # A change on the dock itself shows here and is no step to undo.
    inp.drag(krema.settled_item_center(first), krema.settled_item_center(second), steps=12, step_ms=30, hold_ms=0)
    krema.move_away()
    shows(second, first)
    assert not button_enabled(krema, "Undo")

    # The space in front of the end takes a divider.
    click_el(krema, scroll_into_view(krema, item_card("Trash")))
    shows(second, first, "Trash")
    next_undo_step()
    space = f"{SETTINGS}//*[@name='Items in the dock']//check_box[@name='Divider before the end']"
    click_el(krema, krema.wait_for(space))
    krema.wait_for("//separator[@name='Apps and other items separator']")
    wait_until(lambda: config_value(krema, "SeparateRest") == "true", message="SeparateRest saved")
    next_undo_step()
    slider = krema.wait_for(f"{SETTINGS}//slider[@name='Space around dividers'][@width > 0]")
    x, y = wait_stable(lambda: krema.screen_rect(slider, "settings"), duration=0.3, at_rest=krema.at_rest).center
    inp.drag((x, y), (x + 20, y))
    wait_until(lambda: int(config_value(krema, "DividerMargin") or 27) > 50, message="a wider margin saved")
    next_undo_step()

    # Players come and go with their card.
    assert has_state(krema.wait_for(item_card("Players")), "checked")
    click_el(krema, scroll_into_view(krema, item_card("Players")))
    wait_until(lambda: config_value(krema, "BackgroundPlayers") == "false", message="BackgroundPlayers saved")

    close_settings(krema)
    krema.restart()
    wait_until(lambda: dock_order() == [second, first, "Trash"], message="the order after a restart")
    krema.wait_for("//separator[@name='Apps and other items separator']")


@pytest.mark.kremarc({"PinnedLaunchers": [kcfg.launcher(env.TEST_APP_ID)]})
def test_set039_right_click_menu_is_arranged_on_the_stage(krema: Krema, apps: TestWindows) -> None:
    apps.open("Alpha")
    krema.wait_for_item("Alpha")

    def real_height() -> int:
        """Height of the menu that a right click on the app opens."""
        height = krema.open_context_menu("Alpha").height
        inp.key("Escape")
        return height

    def group(name: str) -> str:
        return f"{SETTINGS}//*[@name='Groups in the menu']//button[@name='{name}']"

    def center(name: str) -> tuple[int, int]:
        el = krema.wait_for(group(name))
        return wait_stable(lambda: krema.screen_rect(el, "settings"), duration=0.3, at_rest=krema.at_rest).center

    def click_group(name: str, *, selects: bool) -> None:
        """Click a group and wait until that selected it or took the selection
        back. Either moves the menu on the stage, and with it the other groups."""
        inp.click(*center(name))
        wait_until(
            lambda: ("Its entries are shown below" in (krema.wait_for(group(name)).get_attribute("description") or "")) == selects,
            message=f"{name} {'selected' if selects else 'no longer selected'}",
        )

    def saved(key: str) -> list[str]:
        return kcfg.as_list(config_value(krema, key) or "")

    full = real_height()
    krema.open_settings()
    open_page(krema, "Right-Click Menu")

    # A drag moves a group, and one out of the menu removes it, each in one step.
    x, y = center("Krema Settings")
    inp.drag((x, y), (x + 5, center("Window")[1] - 30))
    wait_until(lambda: saved("MenuGroups").index("krema") < saved("MenuGroups").index("window"), message="the moved group saved")
    next_undo_step()
    x, y = center("Krema Settings")
    inp.drag((x, y), (x + 200, y))
    wait_until(lambda: saved("MenuHidden") == ["krema"], message="the removed group saved")
    wait_until(lambda: krema.find(group("Krema Settings")) is None, message="the group gone from the stage")
    card = f"{SETTINGS}//*[@name='Show in the menu']//check_box[@name='Krema Settings']"
    assert not has_state(krema.wait_for(card), "checked")
    next_undo_step()
    inp.key("ctrl", "z")
    krema.wait_for(group("Krema Settings"))
    inp.key("ctrl", "z")
    wait_until(lambda: not saved("MenuGroups") and not saved("MenuHidden"), message="both steps undone")
    next_undo_step()

    # Two moves are two steps, however quickly they follow each other.
    click_group("Window", selects=True)
    default = saved("MenuGroups")
    inp.key("alt", "Down")
    inp.key("alt", "Down")
    wait_until(lambda: saved("MenuGroups") != default, message="the moves saved")
    inp.key("ctrl", "z")
    once = wait_stable(lambda: saved("MenuGroups"), duration=0.5)
    assert once != default
    inp.key("ctrl", "z")
    wait_until(lambda: saved("MenuGroups") == default, message="both moves undone")
    click_group("Window", selects=False)

    # A click opens the entries of a group below the stage.
    click_group("Window Actions", selects=True)
    click_el(krema, scroll_into_view(krema, f"{SETTINGS}//button[@name='Show in the menu itself: Maximize']"))
    wait_until(lambda: saved("MenuInline") == ["maximize"], message="Maximize out of More")
    next_undo_step()

    pick(krema, "Start from", "Short")
    wait_until(lambda: saved("MenuHidden") and not saved("MenuInline"), message="the short menu saved")
    close_settings(krema)
    assert real_height() < full
    krema.restart()
    krema.wait_for_item("Alpha")
    assert real_height() < full


# -------------------------------------------------------------------- SET-042
def write_catalog(path: Path, messages: dict[tuple[str, str], str]) -> None:
    """Write a gettext catalog; the keys are (context, text)."""
    entries = {b"": b"Content-Type: text/plain; charset=UTF-8\n"}
    entries |= {f"{context}\4{text}".encode(): translation.encode() for (context, text), translation in messages.items()}
    originals = sorted(entries)
    count = len(originals)
    data, tables = b"", ([], [])
    for table, strings in zip(tables, (originals, [entries[key] for key in originals])):
        for string in strings:
            table += [len(string), 28 + 16 * count + len(data)]
            data += string + b"\0"
    header = struct.pack("<7I", 0x950412DE, 0, count, 28, 28 + 8 * count, 0, 28 + 16 * count)
    path.parent.mkdir(parents=True)
    path.write_bytes(header + struct.pack(f"<{4 * count}I", *tables[0], *tables[1]) + data)


def has_locale(name: str) -> bool:
    before = locale.setlocale(locale.LC_MESSAGES)
    try:
        locale.setlocale(locale.LC_MESSAGES, name)
    except locale.Error:
        return False
    locale.setlocale(locale.LC_MESSAGES, before)
    return True


@pytest.mark.no_krema_autostart
@pytest.mark.skipif(not has_locale("en_US.UTF-8"), reason="gettext translates nothing in the C locale")
def test_set042_language_is_chosen_and_applied_by_a_restart(
    krema: Krema, apps: TestWindows, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setenv("LANG", "en_US.UTF-8")
    monkeypatch.delenv("LC_ALL", raising=False)
    monkeypatch.delenv("LANGUAGE", raising=False)
    # A language that no package brings along: krema may come without its catalogs.
    write_catalog(
        krema.home / "data/locale/eo/LC_MESSAGES/krema.mo",
        {
            ("NOT SHOWN, level of this translation: maintained, reviewed or machine, see po/README.md", "source"): "machine",
            ("the name of your language, in your language", "English"): "Esperanto",
            ("@title:window", "Settings"): "Agordoj",
            ("@title page of settings, noun", "About"): "Pri",
        },
    )
    krema.start()
    apps.open("Alpha")
    open_settings(krema)
    open_page(krema, "About")
    krema.wait_for(f"{SETTINGS}//*[@name='The original text']")

    box = f"{SETTINGS}//combo_box[@name='Language of Krema']"
    restart = f"{SETTINGS}//button[@name='Restart Krema']"

    def offered() -> bool:
        button = krema.find(restart)
        return button is not None and has_state(button, "visible")

    assert not offered()
    click_el(krema, scroll_into_view(krema, box))
    entry = krema.wait_for("//list_item[@name='Esperanto']")
    assert entry.get_attribute("description") == "AI-translated"
    wait_stable(lambda: krema.screen_rect(entry, "settings"), duration=0.3, at_rest=krema.at_rest)
    click_el(krema, entry)
    wait_until(lambda: config_value(krema, "Language") == "eo", message="the language saved")
    wait_until(offered, message="the restart offered")
    inp.key("ctrl", "z")
    wait_until(lambda: not offered() and not config_value(krema, "Language"), message="the choice undone")
    inp.key("ctrl", "shift", "z")
    wait_until(offered, message="the choice redone")

    pid, old = krema.pid, krema.tree
    click_el(krema, scroll_into_view(krema, restart))
    wait_until(lambda: any(w.title == "Agordoj — Krema" for w in krema.windows()), message="Settings in the new language")
    assert krema.is_running() and krema.pid == pid
    old.close()
    krema.tree = Tree(pid, krema.home / "tree.sock")
    krema.wait_for("//frame[@name='Agordoj']//*[@name='Pri']")
    krema.wait_for("//frame[@name='Agordoj']//*[@name='Esperanto']")

    # Applications keep the language of Plasma. KI18n leaves an empty LANGUAGE,
    # which counts as none.
    before = {w.pid for w in kwin.app_windows()}
    krema.click_item("Alpha", button="middle")
    launched = wait_until(
        lambda: next((w for w in kwin.app_windows() if w.app_id == env.TEST_APP_ID and w.pid not in before), None),
        message="window of the new instance",
    )
    environment = Path(f"/proc/{launched.pid}/environ").read_bytes()
    os.kill(launched.pid, signal.SIGTERM)
    variables = dict(entry.split(b"=", 1) for entry in environment.split(b"\0") if entry)
    assert not variables.get(b"LANGUAGE") and b"KREMA_SETTINGS_PAGE" not in variables
