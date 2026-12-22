# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

"""Trash item: real file drop, state, menu, confirmation, reorder and setting."""

from __future__ import annotations

import json
import subprocess
from pathlib import Path
from xml.etree import ElementTree

import pytest

from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema
from krema_e2e.waits import wait_stable, wait_until
from test_06_settings import open_page, scroll_into_view

TRASH = "Trash"
MENU = ["Open", "Empty Trash"]
SWITCH = "//frame[@name='Settings']//check_box[@name='Show Trash in the dock']"
APPS = [env.TEST_APP_NAME, env.TEST_APP2_NAME]
CONFIG = {
    "PinnedLaunchers": [config.launcher(env.TEST_APP_ID), config.launcher(env.TEST_APP2_ID)],
    "VisibilityMode": config.ALWAYS_VISIBLE,
    "MaxZoomFactor": 1.0,
    "PreviewEnabled": False,
    "ShowTrash": True,
}


def general(krema: Krema) -> dict[str, str]:
    return krema.read_config().get("General", {})


def state(krema: Krema) -> str:
    root = ElementTree.fromstring(krema.page_source())
    bar = next(e for e in root.iter("tool_bar") if e.get("name") == "Krema Dock")
    return next((e.get("description", "") for e in bar.findall("button") if e.get("name") == TRASH), "")


def trashed(krema: Krema) -> list[str]:
    return sorted(p.name for p in (krema.home / "data/Trash/files").glob("*"))


def drop_on_trash(krema: Krema, path: Path, *, allow_move: bool = True) -> None:
    events = env.artifact_path(f"trash-{path.stem}-{path.suffix[1:]}-drag.jsonl")
    source = subprocess.Popen(
        [env.TEST_WINDOW_BINARY, "--drag-source", *(["--allow-move"] if allow_move else []), "--events", str(events), "--app-id", "org.krema.trash.source", str(path)],
        env=krema.environment(),
    )
    try:
        window = wait_until(
            lambda: next((w for w in kwin.app_windows() if w.pid == source.pid), None), message="drag source mapped"
        )
        # Its own dock item shifts Trash: aim only after it has appeared.
        wait_until(lambda: len(krema.items()) == len(APPS) + 2, message="drag source in the dock")
        start = (window.client_x + window.client_width // 2, window.client_y + window.client_height // 2)
        end = krema.settled_item_center(TRASH)
        # Rest on the target: the source learns only after a round trip that the
        # dock accepts, and a release before that cancels any Wayland drag.
        path_points = [*inp.line(start, end, 24), *[(end[0] + i % 2, end[1]) for i in range(16)]]
        inp.press("left", *start)
        inp.move_path(path_points, step_ms=30)
        inp.release()
        finished = wait_until(
            lambda: next((r for r in map(json.loads, events.read_text().splitlines()) if r["event"] == "drag-finished"), None),
            message="drag finished",
        )
        # The source must never hear "moved" (Qt::MoveAction, 2).
        assert finished["action"] == (1 if allow_move else 0)
        if allow_move:
            wait_until(lambda: not path.exists(), timeout=15, message=f"{path.name} leaves its directory")
    finally:
        source.terminate()
        source.wait(timeout=10)


def confirm_dialog():
    return wait_until(
        lambda: next((w for w in kwin.app_windows() if w.resource_class.endswith("krema")), None),
        message="KDE's Empty Trash confirmation",
    )


@pytest.mark.kremarc(CONFIG)
def test_trash_receives_a_file_and_is_emptied(krema: Krema) -> None:
    assert wait_stable(krema.item_names) == [*APPS, TRASH]
    assert state(krema) == "Empty"
    pins = general(krema)["PinnedLaunchers"]

    # A source that offers only Copy keeps its file.
    kept = Path.home() / "keep-me.txt"
    kept.write_text("keep")
    drop_on_trash(krema, kept, allow_move=False)
    assert kept.exists()
    assert trashed(krema) == []

    # A .desktop file is trashed like any other, not pinned.
    for name in ("trash-me.txt", "trash-me.desktop"):
        # KIO offers the home trash only to files on the file system of $HOME.
        path = Path.home() / name
        path.write_text("[Desktop Entry]\nType=Application\nName=Trash me\nExec=/bin/true\n")
        drop_on_trash(krema, path)
    assert trashed(krema) == ["trash-me.desktop", "trash-me.txt"]
    wait_until(lambda: state(krema) == "Contains items", message="full state")
    assert general(krema)["PinnedLaunchers"] == pins

    krema.open_context_menu(TRASH)
    krema.choose_context_menu_entry("Empty Trash", MENU)
    confirm_dialog()
    inp.key("Escape")
    wait_until(lambda: not kwin.app_windows(), message="confirmation canceled")
    assert len(trashed(krema)) == 2
    assert state(krema) == "Contains items"

    krema.open_context_menu(TRASH)
    krema.choose_context_menu_entry("Empty Trash", MENU)
    confirm_dialog()
    inp.key("Return")
    wait_until(lambda: trashed(krema) == [], timeout=15, message="trash emptied")
    wait_until(lambda: state(krema) == "Empty", message="empty state")


@pytest.mark.kremarc(CONFIG)
def test_trash_is_moved_by_drag_and_stays(krema: Krema) -> None:
    assert wait_stable(krema.item_names) == [*APPS, TRASH]
    pins = general(krema)["PinnedLaunchers"]
    inp.drag(krema.settled_item_center(TRASH), krema.settled_item_center(APPS[1]), steps=12, step_ms=30, hold_ms=450)
    moved = [APPS[0], TRASH, APPS[1]]
    wait_until(lambda: krema.item_names() == moved, message="Trash between the launchers")
    wait_until(lambda: general(krema).get("TrashSlot") == "1", message="TrashSlot saved")
    assert general(krema)["PinnedLaunchers"] == pins
    krema.restart()
    assert wait_stable(krema.item_names) == moved


@pytest.mark.kremarc({**CONFIG, "ShowTrash": False})
def test_show_trash_switch(krema: Krema) -> None:
    assert wait_stable(krema.item_names) == APPS
    krema.open_settings()
    krema.move_away()
    open_page(krema, "Behavior")
    for expected in (True, False):
        inp.click(*krema.screen_rect(scroll_into_view(krema, SWITCH), "settings").center)
        # The Settings window is a task of its own and opens in front of Trash.
        wait_until(lambda: (krema.item_names()[-1] == TRASH) == expected, message=f"Trash shown: {expected}")
        wait_until(
            lambda: config.as_bool(general(krema).get("ShowTrash", "false")) == expected,
            message=f"ShowTrash saved as {expected}",
        )
