# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Minimized windows with a place of their own in the dock."""

from __future__ import annotations

import pytest

from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema, Rect
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindow, TestWindows
from test_06_settings import click_el, config_value, item_card, open_page, scroll_into_view

CONFIG = {
    "PinnedLaunchers": [config.launcher(env.TEST_APP_ID)],
    "VisibilityMode": config.ALWAYS_VISIBLE,
    "PreviewEnabled": False,
    "ShowTrash": True,
    "ShowMinimizedWindows": True,
}


def minimized(window: TestWindow) -> bool:
    now = window.refresh()
    return now is not None and now.minimized


def minimize(krema: Krema, window: TestWindow) -> None:
    """Not under the pointer: there the empty places of others stay."""
    kwin.set_minimized(window.internal_id, True)
    wait_until(lambda: minimized(window), message=f"{window.title} minimized")


def items(krema: Krema) -> list[str]:
    """The items behind the application."""
    return wait_stable(krema.item_names)[1:]


@pytest.mark.kremarc(CONFIG)
def test_mouse021_minimized_windows_come_and_go(krema: Krema, apps: TestWindows) -> None:
    first, second, third = (apps.open(title) for title in ("First", "Second", "Third"))
    krema.move_away()
    assert items(krema) == ["Trash"]
    minimize(krema, second)
    minimize(krema, first)
    wait_until(lambda: krema.item_names()[1:] == ["Second", "First", "Trash"], message="places of the windows")

    # The application's icon keeps to the window that is open.
    krema.click_item(krema.item_names()[0])
    wait_until(third.is_active, message="Third stays active")
    assert minimized(first) and minimized(second)

    def others() -> dict[str, Rect]:
        return wait_stable(lambda: krema.item_rects(["First", "Trash"]), at_rest=krema.at_rest)

    krema.hover_item("Second")
    before = others()
    inp.click()
    wait_until(lambda: second.is_active() and not minimized(second), message="Second restored")
    # KWin knows first. Krema then empties the place, and closes it once the pointer is gone.
    wait_until(lambda: "Second" not in krema.item_names()[1:], message="place of Second empty")
    assert others() == before, "items moved under the pointer"
    krema.move_away()
    wait_until(lambda: krema.item_names()[1:] == ["First", "Trash"], message="place of Second gone")

    krema.open_context_menu("First")
    krema.choose_context_menu_entry("Close", ["Restore", "Close", "Krema Settings..."])
    wait_until(lambda: first.refresh() is None, message="First closed")
    krema.move_away()
    wait_until(lambda: krema.item_names()[1:] == ["Trash"], message="place of First gone")


@pytest.mark.kremarc({**CONFIG, "ShowMinimizedWindows": False})
def test_set043_minimized_windows_card(krema: Krema, apps: TestWindows) -> None:
    window = apps.open("Notes")
    minimize(krema, window)
    wait_until(lambda: "Minimized" in krema.items()[0].get_attribute("description"), message="Krema knows it is minimized")
    assert "Notes" not in items(krema)
    krema.open_settings()
    krema.move_away()
    open_page(krema, "Dock Items")
    for expected in (True, False, True):
        click_el(krema, scroll_into_view(krema, item_card("Minimized windows")))
        wait_until(lambda: ("Notes" in krema.item_names()[1:]) == expected, message=f"window shown: {expected}")
        wait_until(
            lambda: (config_value(krema, "ShowMinimizedWindows") == "true") == expected,
            message=f"ShowMinimizedWindows saved as {expected}",
        )
    krema.restart()
    wait_until(lambda: "Notes" in krema.item_names()[1:], message="window shown after a restart")
