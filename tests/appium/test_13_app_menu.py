# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""tests/e2e/scenarios/08-app-menu.md (MENU-001..MENU-005): the dock's app menu,
driven with real pointer and key input in a KWin session."""

from __future__ import annotations

import json
import os
import signal
import time

import pytest

from krema_e2e import config as kcfg
from krema_e2e import env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema, Rect, has_state
from krema_e2e.shortcuts import invoke_shortcut
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindows

BUTTON = "App Menu"
MENU_XPATH = f"//popup_menu[@name='{BUTTON}']"
APPS_XPATH = f"{MENU_XPATH}//list[@name='Applications']/list_item"
MENU_ON = {"PinnedLaunchers": [], "AppMenuEnabled": True}


def menu_window(krema: Krema) -> kwin.Window | None:
    """The mapped app menu surface. It is the only krema surface that takes the
    keyboard while no dock navigation runs."""
    return next((w for w in krema.windows() if w.active and not w.dock), None)


def wait_open(krema: Krema) -> kwin.Window:
    return wait_until(lambda: menu_window(krema), message="app menu with keyboard focus")


def wait_closed(krema: Krema) -> None:
    wait_until(lambda: menu_window(krema) is None, message="app menu to close")


def open_with_mouse(krema: Krema) -> kwin.Window:
    krema.click_item(BUTTON)
    return wait_open(krema)


def shown_apps(krema: Krema) -> list[str]:
    return [e.get_attribute("name") for e in krema.find_all(APPS_XPATH) if has_state(e, "showing")]


def search(krema: Krema, text: str, expected: list[str]) -> None:
    inp.type_text(text)
    krema.at_rest()  # answers after the last key; the first few can find the app
    wait_until(lambda: shown_apps(krema) == expected, message=lambda: f"{expected} found (have {shown_apps(krema)})")


def active_app() -> str | None:
    w = kwin.active_window()
    return w.app_id if w else None


@pytest.mark.kremarc(MENU_ON)
def test_menu001_click_search_and_launch(krema: Krema) -> None:
    open_with_mouse(krema)
    search(krema, "krema second", [env.TEST_APP2_NAME])
    inp.key("Return")
    try:
        wait_until(lambda: active_app() == env.TEST_APP2_ID, message="launched app to become active")
        wait_closed(krema)
    finally:
        # Launched by krema: the apps fixture does not know this window.
        launched = {w.pid for w in kwin.app_windows() if w.app_id == env.TEST_APP2_ID}
        for pid in launched:
            os.kill(pid, signal.SIGTERM)
        wait_until(lambda: not launched & {w.pid for w in kwin.app_windows()}, message="launched app to exit")


@pytest.mark.kremarc(MENU_ON)
def test_menu002_dismissing_returns_focus(krema: Krema, apps: TestWindows) -> None:
    window = apps.open("Alpha")
    krema.wait_for_item("Alpha")
    wait_until(window.is_active, message="Alpha active")

    # Escape clears a search first, then closes.
    open_with_mouse(krema)
    search(krema, "krema second", [env.TEST_APP2_NAME])
    inp.key("Escape")
    wait_until(lambda: len(shown_apps(krema)) > 1, message="search to be cleared")
    assert menu_window(krema) is not None
    inp.key("Escape")
    wait_closed(krema)
    wait_until(window.is_active, message="focus back on Alpha after Escape")

    # A second click on the button.
    open_with_mouse(krema)
    krema.click_item(BUTTON)
    wait_closed(krema)
    wait_until(window.is_active, message="focus back on Alpha after the second click")

    # A click on another window, moved clear of the menu.
    moved = kwin.evaluate(
        f"const w = workspace.windowList().find(w => String(w.internalId) === {json.dumps(window.internal_id)});"
        "w.frameGeometry = {x: 0, y: 0, width: w.frameGeometry.width, height: w.frameGeometry.height}; report(true);"
    )
    assert moved
    menu = Rect(*open_with_mouse(krema).client_geometry)
    alpha = window.refresh()
    assert alpha is not None
    outside = (alpha.client_x + 8, alpha.client_y + 8)
    assert not menu.contains(*outside)
    inp.move_path(inp.line(kwin.cursor_pos(), outside, 10), 15)
    inp.click(*outside)
    wait_closed(krema)
    assert window.is_active()


@pytest.mark.kremarc({**MENU_ON, "PreviewEnabled": False})
def test_menu002_a_held_click_on_a_task_still_activates_it(krema: Krema, apps: TestWindows) -> None:
    """The press closes the menu; its surface goes away before the release."""
    alpha = apps.open("Alpha")
    apps.open("Beta", app_id=env.TEST_APP2_ID)
    krema.wait_for_item("Alpha")
    krema.wait_for_item("Beta")
    open_with_mouse(krema)
    menu = menu_window(krema)
    assert menu is not None
    krema.hover_item("Alpha")
    inp.press("left")
    try:
        wait_until(lambda: menu.internal_id not in {w.internal_id for w in krema.windows()}, message="the menu's surface to go")
    finally:
        inp.release("left")
    wait_until(alpha.is_active, message="Alpha active after the held click")
    wait_closed(krema)


@pytest.mark.kremarc(MENU_ON)
@pytest.mark.parametrize("dismiss", [False, True], ids=["opening", "dismissing"])
def test_menu002_button_press_slid_onto_a_task_does_not_activate_it(krema: Krema, apps: TestWindows, dismiss: bool) -> None:
    alpha = apps.open("Alpha")
    beta = apps.open("Beta", app_id=env.TEST_APP2_ID)
    wait_until(beta.is_active, message="Beta active")
    if dismiss:
        open_with_mouse(krema)
    krema.hover_item(BUTTON)
    inp.press("left")
    try:
        time.sleep(0.4)  # past the drag hold time and the closing animation
        inp.move_path(inp.line(kwin.cursor_pos(), krema.settled_item_center("Alpha"), 12), step_ms=20)
    finally:
        inp.release("left")
    time.sleep(0.5)
    assert not alpha.is_active(), "the menu button's press activated the task"
    if dismiss:
        wait_until(beta.is_active, message="Beta active again")
        krema.click_item("Alpha")
        wait_until(alpha.is_active, message="the next click activates the task")
    else:
        assert menu_window(krema) is not None, "the menu stays open"


@pytest.mark.kremarc(MENU_ON)
@pytest.mark.parametrize("mouse", [False, True], ids=["keyboard", "mouse"])
def test_menu002_dock_menu_replaces_the_app_menu(krema: Krema, apps: TestWindows, mouse: bool) -> None:
    """A right click on the button closes the app menu and opens the dock's
    own menu, which has to survive the app menu's surface going away."""
    apps.open("Alpha")
    krema.wait_for_item("Alpha")
    app_menu = open_with_mouse(krema)
    before = {w.internal_id for w in krema.windows()}
    krema.click_item(BUTTON, button="right")
    entries = wait_until(
        lambda: next((w for w in krema.windows() if w.internal_id not in before and not w.normal_window), None),
        message="context menu of the dock",
    )
    assert entries.internal_id != app_menu.internal_id
    time.sleep(0.6)  # past the closing animation
    if mouse:  # "Settings..." is the first entry
        inp.click(entries.client_x + entries.client_width // 2, entries.client_y + 16)
    else:
        inp.key("Down")
        inp.key("Return")
    wait_until(lambda: any("Settings" in w.title for w in kwin.app_windows()), message="Settings to open")
    wait_until(lambda: app_menu.internal_id not in {w.internal_id for w in krema.windows()}, message="app menu surface to go")
    time.sleep(0.5)  # neither surface going away hands the focus back to Alpha
    assert any(w.active and "Settings" in w.title for w in krema.windows()), "Settings has the focus"


@pytest.mark.kremarc({**MENU_ON, "VisibilityMode": kcfg.DODGE_WINDOWS, "DodgeActiveOnly": False, "IconSize": 64, "MaxZoomFactor": 1.8})
def test_menu002_dock_releases_its_zoom_area_after_the_menu(krema: Krema, apps: TestWindows) -> None:
    """The pointer leaves the dock while the menu is open. Afterwards the space
    zoomed icons need above the panel belongs to the window below it again."""
    alpha = apps.open("Alpha")
    beta = apps.open("Beta", app_id=env.TEST_APP2_ID)
    krema.wait_for_item("Beta")
    panel_top = krema.screen_rect(krema.item(BUTTON)).y
    # Alpha ends right above the panel, so the dock stays visible.
    for window, height in ((alpha, panel_top - 12), (beta, 200)):
        kwin.evaluate(
            f"const w = workspace.windowList().find(w => String(w.internalId) === {json.dumps(window.internal_id)});"
            f"w.frameGeometry = {{x: 0, y: 0, width: {env.SCREEN_WIDTH}, height: {height}}}; report(true);"
        )
    wait_until(beta.is_active, message="Beta active")
    open_with_mouse(krema)
    button = krema.screen_rect(krema.item(BUTTON))
    inp.move_path(inp.line(kwin.cursor_pos(), (button.x, env.SCREEN_HEIGHT // 2), 15), 15)
    inp.key("Escape")
    wait_closed(krema)
    wait_until(beta.is_active, message="focus back on Beta")
    # Zoomed icons reach about 75 px above the panel. Stay above the fixture
    # window's own Quit button, which fills its bottom edge.
    inp.click(button.x + button.width // 2, panel_top - 70)
    wait_until(alpha.is_active, message="click above the panel to reach Alpha")


@pytest.mark.kremarc({**MENU_ON, "IconSize": 64, "MaxZoomFactor": 1.8, "PreviewEnabled": False})
def test_menu002_zoom_area_is_free_while_the_menu_is_open(krema: Krema, apps: TestWindows) -> None:
    """The menu opens from a zoomed dock. A click just above the panel, where
    the menu leaves a gap, reaches the window there."""
    alpha = apps.open("Alpha")
    beta = apps.open("Beta", app_id=env.TEST_APP2_ID)
    krema.wait_for_item("Beta")
    for window, height in ((alpha, env.SCREEN_HEIGHT), (beta, 200)):
        kwin.evaluate(
            f"const w = workspace.windowList().find(w => String(w.internalId) === {json.dumps(window.internal_id)});"
            f"w.frameGeometry = {{x: 0, y: 0, width: {env.SCREEN_WIDTH}, height: {height}}}; report(true);"
        )
    kwin.activate(beta.internal_id)
    wait_until(beta.is_active, message="Beta active")
    window = open_with_mouse(krema)
    popup = wait_stable(
        lambda: next((Rect.of(e) for e in krema.find_all(MENU_XPATH) if has_state(e, "showing")), None),
        duration=0.4,
        accept=lambda rect: rect is not None,
        at_rest=krema.at_rest,
    )
    x, y = krema.screen_rect(krema.item(BUTTON)).center[0], window.client_y + popup.y + popup.height + 3
    inp.move_path(inp.line(kwin.cursor_pos(), (x, y), 10), 15)
    inp.click(x, y)
    wait_until(alpha.is_active, message="click beside the panel to reach Alpha")
    wait_closed(krema)


@pytest.mark.kremarc(MENU_ON)
def test_menu002_reopened_while_closing_starts_over(krema: Krema) -> None:
    open_with_mouse(krema)
    for _ in range(3):
        search(krema, "krema second", [env.TEST_APP2_NAME])
        invoke_shortcut("toggle-app-menu")
        invoke_shortcut("toggle-app-menu")
        wait_until(lambda: len(shown_apps(krema)) > 1, message="no search left in the reopened menu")
        wait_open(krema)


@pytest.mark.kremarc(MENU_ON)
def test_menu002_escape_right_after_opening_from_the_dock(krema: Krema, apps: TestWindows) -> None:
    alpha = apps.open("Alpha")
    krema.wait_for_item("Alpha")
    # The dock, or the menu while it takes the keyboard over, gets the Escape.
    for _ in range(5):
        invoke_shortcut("focus-dock")
        krema.wait_keyboard_focus()
        inp.key("Left")
        wait_until(lambda: krema.focused_item() == BUTTON, message="app menu button focused")
        inp.key("Return")
        inp.key("Escape")
        assert wait_stable(lambda: (menu_window(krema) is None, alpha.is_active()), accept=lambda state: state == (True, True), duration=0.5)


@pytest.mark.kremarc(MENU_ON)
def test_menu002_quick_reopen_and_close_leaves_no_surface(krema: Krema, apps: TestWindows) -> None:
    alpha = apps.open("Alpha")
    wait_until(alpha.is_active, message="Alpha active")
    open_with_mouse(krema)
    inp.key("Escape")
    wait_until(alpha.is_active, message="Alpha active after the first close")
    surfaces = len(krema.windows())
    # Closed again before the opening animation has moved: the menu once stayed
    # mapped, invisible and holding the keyboard.
    for step in range(40):
        invoke_shortcut("toggle-app-menu")
        time.sleep(step % 20 / 1000)
        invoke_shortcut("toggle-app-menu")
        wait_until(
            lambda: len(krema.windows()) == surfaces and alpha.is_active(),
            message=f"menu gone and Alpha active after cycle {step}",
        )


@pytest.mark.kremarc(MENU_ON)
@pytest.mark.parametrize("lead_ms", [90, 100, 110, 120, 140])
def test_menu002_quick_toggles_end_open(krema: Krema, apps: TestWindows, lead_ms: int) -> None:
    alpha = apps.open("Alpha")
    wait_until(alpha.is_active, message="Alpha active")
    open_with_mouse(krema)
    invoke_shortcut("toggle-app-menu")
    wait_until(alpha.is_active, message="Alpha active after the first close")
    # Reopened around the moment its surface goes away, the menu once took the
    # late leave event for a click elsewhere and closed, or froze the dock.
    for step in range(24):
        invoke_shortcut("toggle-app-menu")
        wait_open(krema)
        time.sleep(0.2)
        invoke_shortcut("toggle-app-menu")
        time.sleep(lead_ms / 1000)
        for _ in range((3, 5, 9)[step % 3]):
            invoke_shortcut("toggle-app-menu")
        # Open once the dock has caught up, and still open after the late leave.
        wait_open(krema)
        time.sleep(0.4)
        assert menu_window(krema) is not None, f"menu closed by itself in step {step}"
        invoke_shortcut("toggle-app-menu")
        wait_until(alpha.is_active, message=f"Alpha active after step {step}")


@pytest.mark.kremarc(MENU_ON)
def test_menu003_keyboard_only_pin(krema: Krema, apps: TestWindows) -> None:
    window = apps.open("Alpha")
    krema.wait_for_item("Alpha")
    invoke_shortcut("focus-dock")
    krema.wait_keyboard_focus()
    # The dock starts on the first task; the button is one step further.
    wait_until(lambda: krema.focused_item() == "Alpha", message="first task focused")
    inp.key("Left")
    wait_until(lambda: krema.focused_item() == BUTTON, message="app menu button focused")
    inp.key("Return")
    wait_open(krema)
    search(krema, "krema second", [env.TEST_APP2_NAME])

    before = {w.internal_id for w in krema.windows()}
    inp.key("Menu")
    wait_until(lambda: [w for w in krema.windows() if w.internal_id not in before], message="context menu of the application")
    inp.key("Up")  # last entry: Pin to Dock
    inp.key("Return")
    launcher = kcfg.launcher(env.TEST_APP2_ID)
    wait_until(
        lambda: launcher in kcfg.as_list(krema.read_config()["General"].get("PinnedLaunchers", "")),
        message="pin saved to kremarc",
    )
    krema.wait_for_item(env.TEST_APP2_NAME)
    # The menu stays for more, and takes keys again.
    wait_open(krema)
    inp.key("Escape")
    wait_until(lambda: len(shown_apps(krema)) > 1, message="search to be cleared")
    inp.key("Escape")
    wait_closed(krema)
    wait_until(window.is_active, message="focus back on Alpha")


@pytest.mark.parametrize("position", [0, 1], ids=["start", "end"])
@pytest.mark.parametrize("edge", [kcfg.EDGE_TOP, kcfg.EDGE_BOTTOM, kcfg.EDGE_LEFT, kcfg.EDGE_RIGHT], ids=["top", "bottom", "left", "right"])
@pytest.mark.no_krema_autostart
def test_menu004_opens_beside_the_dock_on_every_edge(krema: Krema, edge: int, position: int) -> None:
    krema.write_config({**MENU_ON, "Edge": edge, "AppMenuPosition": position})
    krema.start()
    krema.wait_for_item(BUTTON)
    open_with_mouse(krema)
    # The popup slides in: measure it at rest.
    popup = wait_stable(
        lambda: next((Rect.of(e) for e in krema.find_all(MENU_XPATH) if has_state(e, "showing")), None),
        duration=0.4,
        accept=lambda rect: rect is not None,
        at_rest=krema.at_rest,
    )
    window = menu_window(krema)
    assert window is not None
    rect = Rect(window.client_x + popup.x, window.client_y + popup.y, popup.width, popup.height)
    assert rect.x >= 0 and rect.y >= 0
    assert rect.x + rect.width <= env.SCREEN_WIDTH and rect.y + rect.height <= env.SCREEN_HEIGHT
    button = krema.screen_rect(krema.item(BUTTON))
    # Beside the dock, not over it.
    if edge == kcfg.EDGE_BOTTOM:
        assert rect.y + rect.height <= button.y
    elif edge == kcfg.EDGE_TOP:
        assert rect.y >= button.y + button.height
    elif edge == kcfg.EDGE_LEFT:
        assert rect.x >= button.x + button.width
    else:
        assert rect.x + rect.width <= button.x


@pytest.mark.kremarc({**MENU_ON, "VisibilityMode": kcfg.AUTO_HIDE, "HideDelay": 100})
def test_menu005_auto_hidden_dock_stays_while_open(krema: Krema) -> None:
    # Reveal from the screen edge, then open.
    inp.move_path(inp.line((60, env.SCREEN_HEIGHT // 2), (60, env.SCREEN_HEIGHT - 1), 8), 15)
    wait_until(lambda: has_state(krema.item(BUTTON), "showing"), message="dock revealed")
    menu = open_with_mouse(krema)
    x, y, width, height = menu.client_geometry
    inp.move_path(inp.line(kwin.cursor_pos(), (x + width // 2, y + height // 2), 15), 15)

    def shown() -> bool:
        item = krema.item(BUTTON)
        return item is not None and krema.screen_rect(item).y + 10 < env.SCREEN_HEIGHT

    inp.key("Down")
    with pytest.raises(AssertionError):
        wait_until(lambda: not shown(), timeout=1.5, message="dock to hide although the menu is open")
    inp.key("Escape")
    wait_closed(krema)
    wait_until(lambda: not shown(), message="dock to hide after the menu closed")
