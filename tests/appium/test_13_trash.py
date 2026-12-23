# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

"""Trash item: real file drop, state, menu, confirmation, reorder and setting."""

from __future__ import annotations

import json
import os
import signal
import subprocess
import sys
import time
from pathlib import Path
from xml.etree import ElementTree

import pytest

from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindows
from test_06_settings import mapped_dock_xs, open_page, scroll_into_view

TRASH = "Trash"
IGNORED, COPY = 0, 1  # Qt::DropAction; 2 is Move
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


@pytest.fixture(scope="module", autouse=True)
def file_transfer_portal():
    """The session's document portal, or a stand-in where it cannot mount."""
    call = ["gdbus", "call", "--session", "--dest", "org.freedesktop.portal.Documents", "--object-path",
            "/org/freedesktop/portal/documents", "--method", "org.freedesktop.portal.FileTransfer.StartTransfer", "{}"]
    if subprocess.run(call, capture_output=True).returncode == 0:
        yield
        return
    tool = Path(__file__).parent / "tools/file_transfer_portal.py"
    with subprocess.Popen([sys.executable, str(tool)], stdout=subprocess.PIPE, text=True) as portal:
        assert portal.stdout.readline() == "ready\n"
        yield
        portal.terminate()


@pytest.fixture(autouse=True)
def close_opened_apps(krema: Krema):
    """A drop on an app opens a window that no fixture owns."""
    before = {w.pid for w in kwin.app_windows()}
    yield
    for window in kwin.app_windows():
        if window.pid not in before:
            os.kill(window.pid, signal.SIGTERM)


def hold_key(action: str, name: str) -> None:
    inp.run_actions([{"type": "key", "id": "keyboard", "actions": [{"type": action, "value": inp.key_value(name)}]}])


def drag_from_source(krema, path, aim, *, actions="both", key=None, stale_key=False, jump=False, before_release=None, after=lambda: None) -> int:
    """Drag ``path`` out of a real Qt window onto ``aim(krema)`` and return the
    Qt::DropAction the source ends with (0 ignored, 1 copy, 2 move)."""
    events = env.artifact_path(f"trash-{path.stem}-{path.suffix[1:]}-{actions}-{key}.jsonl")
    events.unlink(missing_ok=True)
    count = len(krema.items())
    source = subprocess.Popen(
        [env.TEST_WINDOW_BINARY, "--drag-source", "--actions", actions, "--events", str(events),
         *(["--stale-key"] if stale_key else []),
         "--app-id", "org.krema.trash.source", str(path)],
        env=krema.environment(),
    )
    try:
        window = wait_until(
            lambda: next((w for w in kwin.app_windows() if w.pid == source.pid), None), message="drag source mapped"
        )
        # Its own dock item shifts the others: aim only after it has appeared.
        wait_until(lambda: len(krema.items()) > count, message="drag source in the dock")
        end = aim(krema)
        start = (window.client_x + window.client_width // 2, window.client_y + window.client_height // 2)
        inp.press("left", *start)
        way = inp.line(start, end, 24)
        inp.move_path(way[:8], step_ms=30)
        if key:
            # Only now: KWin refuses a drag that starts after a key press.
            hold_key("keyDown", key)
        # Rest on the target: the source learns only after a round trip that the
        # dock accepts, and a release before that cancels any Wayland drag.
        if jump:
            # One event on the dock, then none.
            inp.move_path([(end[0], end[1] - 200), end], step_ms=30)
            time.sleep(0.5)
        else:
            inp.move_path([*way[8:], *[(end[0] + i % 2, end[1]) for i in range(16)]], step_ms=30)
        try:
            if before_release:
                before_release()
        finally:
            inp.release()
            if key:
                hold_key("keyUp", key)
        finished = wait_until(
            lambda: next((r for r in map(json.loads, events.read_text().splitlines()) if r["event"] == "drag-finished"), None),
            message="the source's drag ends",
        )
        return finished["action"]
    finally:
        source.terminate()
        source.wait(timeout=10)
        after()
        wait_until(lambda: len(krema.items()) == count, message="drag source gone")
        krema.move_away()


def on_trash(krema: Krema) -> tuple[int, int]:
    return krema.settled_item_center(TRASH)


def on_app(krema: Krema) -> tuple[int, int]:
    return krema.settled_item_center(APPS[0])


def on_background(krema: Krema) -> tuple[int, int]:
    """The panel's padding in front of the first icon."""
    x, y = krema.settled_item_center(APPS[0])
    return krema.screen_rect(krema.item(APPS[0])).x - 4, y


def home_file(name: str) -> Path:
    # KIO offers the home trash only to files on the file system of $HOME.
    path = Path.home() / name
    path.write_text("[Desktop Entry]\nType=Application\nName=Trash me\nExec=/bin/true\n")
    return path


def confirm_dialog():
    return wait_until(
        lambda: next((w for w in kwin.app_windows() if w.resource_class.endswith("krema")), None),
        message="KDE's Empty Trash confirmation",
    )


@pytest.mark.kremarc(CONFIG)
def test_trash_receives_a_file_and_is_emptied(krema: Krema) -> None:
    # "Do not ask again" chosen in another KDE application.
    (krema.home / "config/kiorc").write_text("[Confirmations]\nConfirmEmptyTrash=false\n")
    assert wait_stable(krema.item_names) == [*APPS, TRASH]
    assert state(krema) == "Empty"
    pins = general(krema)["PinnedLaunchers"]

    # A .desktop file is trashed like any other, not pinned. Shift asks KWin for
    # Move; the source must hear Copy all the same, or it may delete the file.
    for name, key in (("trash-me.txt", "Shift"), ("trash-me.desktop", None)):
        path = home_file(name)
        assert drag_from_source(krema, path, on_trash, key=key) == COPY
        wait_until(lambda: not path.exists(), timeout=15, message=f"{name} leaves its directory")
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
@pytest.mark.parametrize("actions", ["copy", "move"])
def test_trash_refuses_sources_that_keep_or_delete_themselves(krema: Krema, actions: str) -> None:
    """Copy only: not the source's to give away. Move only: it could not be told
    anything but Move, and would delete the file on its own."""
    path = home_file(f"keep-{actions}.txt")
    assert drag_from_source(krema, path, on_trash, actions=actions) == IGNORED
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.kremarc(CONFIG)
def test_trash_does_not_take_a_copy(krema: Krema) -> None:
    path = home_file("keep-ctrl.txt")
    assert drag_from_source(krema, path, on_trash, key="Ctrl") == IGNORED
    # Pressed only once Trash is highlighted; the resting pointer sends no event.
    held = lambda: (hold_key("keyDown", "Ctrl"), time.sleep(0.3))  # noqa: E731
    try:
        assert drag_from_source(krema, path, on_trash, before_release=held) == IGNORED
    finally:
        hold_key("keyUp", "Ctrl")
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.kremarc(CONFIG)
def test_trash_takes_only_files_the_portal_vouches_for(krema: Krema) -> None:
    """The source still lists the file as text/uri-list and text/plain; that is
    enough to open it, not to delete it."""
    path = home_file("keep-stale.txt")
    assert drag_from_source(krema, path, on_trash, stale_key=True) == IGNORED
    assert drag_from_source(krema, path, on_app, stale_key=True) == COPY
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.kremarc(CONFIG)
def test_trash_leaves_the_target_of_a_dragged_link_alone(krema: Krema) -> None:
    target = home_file("keep-target.txt")
    link = Path.home() / "keep-link.txt"
    link.symlink_to(target)
    assert drag_from_source(krema, link, on_trash) == IGNORED
    assert target.exists()
    assert link.is_symlink()
    assert trashed(krema) == []


@pytest.mark.kremarc({**CONFIG, "VisibilityMode": config.AUTO_HIDE, "FloatingMargin": 0})
def test_trash_takes_a_file_from_a_resting_pointer(krema: Krema) -> None:
    """The dock slides in under a pointer that sends one event and no more."""
    path = home_file("trash-resting.txt")

    def edge(krema: Krema) -> tuple[int, int]:
        return krema.settled_item_center(TRASH)[0], env.SCREEN_HEIGHT - 1

    settle = lambda: time.sleep(1)  # noqa: E731 - show delay and slide
    assert drag_from_source(krema, path, edge, jump=True, before_release=settle) == COPY
    wait_until(lambda: trashed(krema) == ["trash-resting.txt"], timeout=15, message="file trashed")


@pytest.mark.kremarc(CONFIG)
def test_app_and_trash_take_a_file_after_one_jump(krema: Krema) -> None:
    path = home_file("trash-jump.txt")
    assert drag_from_source(krema, path, on_app, jump=True) == COPY
    assert drag_from_source(krema, path, on_trash, jump=True) == COPY
    wait_until(lambda: trashed(krema) == ["trash-jump.txt"], timeout=15, message="file trashed")


@pytest.mark.kremarc(CONFIG)
def test_trash_slipping_away_before_the_release_takes_nothing(krema: Krema, apps: TestWindows) -> None:
    path = home_file("keep-slipped.txt")

    def shift_items() -> None:
        # Two apps open in front of Trash: the resting pointer is over one now.
        # Real app ids, or they would group with the drag source.
        before = krema.item_center(TRASH)
        apps.open("Slip one", app_id="org.kde.kwrite")
        apps.open("Slip two", app_id="org.kde.kfind")
        wait_until(lambda: krema.settled_item_center(TRASH)[0] > before[0] + 40, message="Trash moved aside")

    assert drag_from_source(krema, path, on_trash, before_release=shift_items, after=apps.close_all) == IGNORED
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.kremarc({**CONFIG, "ShowTrash": False})
@pytest.mark.parametrize("target", [on_app, on_background])
@pytest.mark.parametrize("actions", ["both", "move"])
def test_drops_never_report_move_without_trash_either(krema: Krema, target, actions: str) -> None:
    path = home_file(f"plain-{target.__name__}-{actions}.txt")
    expected = COPY if target is on_app and actions == "both" else IGNORED
    assert drag_from_source(krema, path, target, actions=actions, key="Shift") == expected
    assert path.exists()


@pytest.mark.outputs(2)
@pytest.mark.kremarc({**CONFIG, "MonitorMode": 2, "FollowActiveTrigger": 0, "VisibilityMode": config.AUTO_HIDE})
def test_file_drag_brings_the_dock_to_the_other_output(krema: Krema) -> None:
    width, height = env.SCREEN_WIDTH, env.SCREEN_HEIGHT
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="dock on the primary output")

    def shown() -> None:
        wait_until(lambda: mapped_dock_xs(krema) == [width], timeout=5, message="dock follows the drag")

    path = home_file("follow.txt")
    drag_from_source(krema, path, lambda _: (width + width // 2, height - 1), before_release=shown)
    assert path.exists()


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
