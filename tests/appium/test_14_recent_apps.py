# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""TC DND-RECENT (tests/e2e/scenarios/05-drag-and-drop.md): closed apps stay in the dock."""

from __future__ import annotations

import os
import signal
from xml.etree import ElementTree

import pytest
from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindows

PINNED, APP = env.TEST_APP_NAME, env.TEST_APP2_NAME
LAUNCHER = config.launcher(env.TEST_APP2_ID)
MENU = ["Open New Window", "Pin to Dock", "Remove from Dock", "Never Keep This App", "Krema Settings..."]


@pytest.fixture(autouse=True)
def close_launched_apps(apps: TestWindows):
    """The dock opens windows that no fixture owns."""
    yield
    owned = {tw.pid for tw in apps.open_windows}
    for window in kwin.app_windows():
        if window.pid not in owned:
            os.kill(window.pid, signal.SIGTERM)


def dock(krema: Krema) -> list[tuple[str, bool]]:
    """Each item's name and whether it is a closed app."""
    root = ElementTree.fromstring(krema.page_source())
    bar = next(e for e in root.iter("tool_bar") if e.get("name") == "Krema Dock")
    return [(e.get("name", ""), "Recently closed" in e.get("description", "")) for e in bar.findall("button")]


def saved(krema: Krema, key: str) -> list[str]:
    return config.as_list(krema.read_config().get("General", {}).get(key, ""))


@pytest.mark.kremarc(
    {
        "PinnedLaunchers": [config.launcher(env.TEST_APP_ID)],
        "VisibilityMode": config.ALWAYS_VISIBLE,
        "MaxZoomFactor": 1.0,
        "PreviewEnabled": False,
        "ShowRecentApps": True,
    }
)
def test_closed_app_stays_reopens_in_place_and_leaves(krema: Krema, apps: TestWindows) -> None:
    first = apps.open("First", app_id=env.TEST_APP2_ID)
    krema.wait_for_item("First")
    apps.open("Other", app_id="org.kde.kwrite")
    krema.wait_for_item("Other")
    closed = [(PINNED, False), (APP, True), ("Other", False)]

    def wait_closed(message: str) -> None:
        wait_until(lambda: dock(krema) == closed, message=message)

    apps.close(first)
    wait_closed("the closed app in the place of its window")
    wait_until(lambda: saved(krema, "RecentApps") == [LAUNCHER], message="RecentApps saved")

    # Its next window takes the same place.
    before = {w.pid for w in kwin.app_windows()}
    krema.click_item(APP)
    window = wait_until(
        lambda: next((w for w in kwin.app_windows() if w.pid not in before), None), message="the app opened by the click"
    )
    wait_until(
        lambda: (items := dock(krema)) and len(items) == 3 and items[2] == closed[2] and not items[1][1],
        message="the new window in the same place",
    )
    os.kill(window.pid, signal.SIGTERM)
    wait_closed("the app closed again")

    # Restored behind the running apps.
    krema.move_away()
    krema.restart()
    wait_until(lambda: dock(krema) == [closed[0], closed[2], closed[1]], message="the closed app after a restart")

    # Dragged among the running apps it stays closed.
    inp.drag(krema.settled_item_center(APP), krema.settled_item_center("Other"), steps=12, step_ms=30, hold_ms=0)
    wait_closed("the closed app moved")

    krema.move_away()
    wait_stable(krema.item_names)
    krema.open_context_menu(APP)
    krema.choose_context_menu_entry("Never Keep This App", MENU)
    wait_until(lambda: dock(krema) == [closed[0], closed[2]], message="the excluded app gone")
    wait_until(lambda: saved(krema, "RecentAppsExcluded") == [LAUNCHER], message="RecentAppsExcluded saved")
    wait_until(lambda: saved(krema, "RecentApps") == [], message="the excluded app forgotten")
