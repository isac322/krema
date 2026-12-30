# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

"""Trash item: real file drop, state, menu, confirmation, reorder and setting."""

from __future__ import annotations

import json
import os
import re
import signal
import subprocess
import sys
import time
from pathlib import Path
from xml.etree import ElementTree

import numpy as np
import pytest
from gi.repository import GLib

from krema_e2e import config, dbus, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema, Rect, has_state
from krema_e2e.waits import WAIT_LIMIT, wait_stable, wait_until
from krema_e2e.windows import TestWindows
from test_06_settings import SETTINGS, button_enabled, item_card, mapped_dock_xs, open_page, scroll_into_view, stage_item, stage_order

TRASH = "Trash"
IGNORED, COPY, MOVE = 0, 1, 2  # Qt::DropAction
MENU = ["Open", "Empty Trash", "Krema Settings..."]
MENU_AFTER_DROP = ["Open", "Empty Trash", "Undo", "Krema Settings..."]
SWITCH = item_card("Trash")
PLACE = stage_item(TRASH)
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

    def usable() -> bool | None:
        # Without FUSE the portal still answers for a moment before it exits,
        # so an answer alone proves nothing: its file system has to be there.
        name = "org.freedesktop.portal.Documents"
        try:
            mount = dbus.call(name, "/org/freedesktop/portal/documents", name, "GetMountPoint")
        except GLib.Error:
            return False
        return os.path.ismount(bytes(mount).rstrip(b"\0")) or None

    deadline = time.monotonic() + 10
    while (real := usable()) is None and time.monotonic() < deadline:
        time.sleep(0.1)
    if real:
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

    def close() -> None:
        for window in kwin.app_windows():
            # Settings may still be open, which is krema itself.
            if window.pid not in before and window.pid != krema.pid:
                os.kill(window.pid, signal.SIGTERM)

    yield close
    close()


def hold_key(action: str, name: str) -> None:
    inp.run_actions([{"type": "key", "id": "keyboard", "actions": [{"type": action, "value": inp.key_value(name)}]}])


def wire_log(events: Path) -> Path:
    return events.with_suffix(".wire")


def wire_end(events: Path) -> tuple[str, int]:
    """How the drag ended in the messages the compositor sent to the source:
    "finished" or "cancelled", with the last action it was told before."""
    action = IGNORED
    text = wire_log(events).read_text(errors="replace")
    for message, value in re.findall(r"\bwl_data_source[#@]\d+\.(action|dnd_finished|cancelled)\((\d*)", text):
        if message == "action":
            action = int(value)
        else:
            return ("finished" if message == "dnd_finished" else "cancelled", action)
    raise AssertionError(f"no end of the drag in {wire_log(events)}")


def drag_answered(events: Path) -> list[str] | None:
    """What the source and the compositor said about the drag, once the source's
    own window has refused the last position it heard of, or the drag has left
    it. Else None."""
    said = re.findall(
        r"\bwl_data_device[#@]\d+\.(?:enter|motion|leave)\(.*|-> wl_data_offer[#@]\d+\.accept\(.*|\bwl_data_source[#@]\d+\.(?:target|action)\(.*",
        wire_log(events).read_text(errors="replace"),
    )
    last = next((line for line in reversed(said) if line.startswith(("wl_data_device", "->"))), "")
    return None if re.search(r"\.(enter|motion)\(", last) else said


def drag_from_source(krema, path, aim, *, actions="both", key=None, payload="portal", jump=False, before_release=None, after=lambda: None, accepted=False) -> int:
    """Drag ``path`` (one or a list) out of a real Qt window onto ``aim(krema)`` and return the
    Qt::DropAction the source ends with (0 ignored, 1 copy, 2 move). With
    ``accepted`` the button is held until the target accepts: KWin cancels an
    earlier release, and then nothing is dropped at all."""
    paths = path if isinstance(path, list) else [path]
    path = paths[0]
    events = env.artifact_path(f"trash-{path.stem}-{path.suffix[1:]}-{actions}-{key}-{payload}.jsonl")
    events.unlink(missing_ok=True)
    count = len(krema.items())
    wire = open(wire_log(events), "wb")
    source = subprocess.Popen(
        [env.TEST_WINDOW_BINARY, "--drag-source", "--actions", actions, "--events", str(events),
         "--payload", payload,
         "--app-id", "org.krema.trash.source", *map(str, paths)],
        env={**krema.environment(), "WAYLAND_DEBUG": "client"},
        stderr=wire,
    )
    wire.close()
    try:
        window = wait_until(
            lambda: next((w for w in kwin.app_windows() if w.pid == source.pid), None), message="drag source mapped"
        )
        # Its own dock item shifts the others: aim only after it has appeared.
        wait_until(lambda: len(krema.items()) > count, message="drag source in the dock")
        end = aim(krema)
        start = (window.client_x + window.client_width // 2, window.client_y + window.client_height // 2)
        held = False
        inp.press("left", *start)
        try:
            way = inp.line(start, end, 24)
            inp.move_path(way[:8], step_ms=30)
            # Until KWin has the drag, the source window gets the pointer events, and
            # one that belongs to the dock would be lost.
            wait_until(
                lambda: re.search(r"\bwl_data_source[#@]\d+\.(target|action)\(", wire_log(events).read_text(errors="replace")),
                message="the drag started",
            )
            if key:
                # Only now: KWin refuses a drag that starts after a key press.
                hold_key("keyDown", key)
                held = True
            # Rest on the target: the source learns only after a round trip that the
            # dock accepts, and a release before that cancels any Wayland drag.
            if jump:
                # One event on the dock, then none. No app window may lie under the
                # first point: KWin before 6.4 applies the late refusal of a window
                # just left to the dock too, which gets no event about it. It took
                # 45 ms, and newer ones do not confirm it: rest there until the
                # source's own window has answered and nothing more comes.
                inp.move_path([(end[0], end[1] - 200)])
                wait_stable(lambda: drag_answered(events), duration=0.3, accept=lambda said: said is not None)
                inp.move_path([end])
                time.sleep(0.5)
            else:
                inp.move_path([*way[8:], *[(end[0] + i % 2, end[1]) for i in range(16)]], step_ms=30)
            if accepted:
                wait_until(
                    lambda: next((r["action"] for r in map(json.loads, reversed(events.read_text().splitlines())) if r["event"] == "drag-action"), IGNORED),
                    message="the target accepts the drag",
                )
            if before_release:
                before_release()
        finally:
            # inp.release() moves first, which would update the target.
            inp.run_actions([inp._pointer_set([{"type": "pointerUp", "button": 0}])])
            if held:
                hold_key("keyUp", key)
        finished = wait_until(
            lambda: next((r for r in map(json.loads, events.read_text().splitlines()) if r["event"] == "drag-finished"), None),
            message="the source's drag ends",
        )
        end = wire_end(events)
        # Such a source may delete the files, whatever the dock did with them.
        assert end != ("finished", MOVE), f"{path.name}: {actions}, {key}"
        krema.drag_end = end
        return finished["action"]
    finally:
        source.terminate()
        source.wait(timeout=WAIT_LIMIT)
        after()
        # A drop on an app may have opened a window: wait for the source alone.
        wait_until(lambda: not any(w.pid == source.pid for w in kwin.windows()), message="drag source gone")
        wait_stable(krema.item_names, at_rest=krema.at_rest)
        krema.move_away()


def label_pixels(krema: Krema, pointer: tuple[int, int]) -> int:
    """Pixels as light as the label with which the dock says what letting go
    does, above ``pointer``. The accessibility tree leaves that label out."""
    x, y = pointer
    shot = np.asarray(krema.screenshot("label", Rect(x - 20, y - 110, 40, 80)))  # black around it
    return int((shot.min(axis=2) >= 243).sum())


def wait_label(krema: Krema, says: str, before: int = 0) -> None:
    """With the button still down, wait until the dock says ``says``: its own
    clock decides when, and that can be late. ``before`` are the light pixels
    that were there without the label."""
    pointer = kwin.cursor_pos()
    wait_until(lambda: label_pixels(krema, pointer) > before + 300, message=f"the dock to say {says!r}")


def wait_app_closed(krema: Krema, close_opened_apps, items: list[str]) -> None:
    """Close the app that a drop opened; its window would disturb the next drag."""

    def closed() -> bool:
        close_opened_apps()
        return krema.item_names() == items and not kwin.app_windows()

    time.sleep(1)
    wait_until(closed, message="the opened app closed")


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
    assert wait_stable(krema.item_names, at_rest=krema.at_rest) == [*APPS, TRASH]
    assert state(krema) == "Empty"
    pins = general(krema)["PinnedLaunchers"]

    # A .desktop file is trashed like any other, not pinned.
    several = [home_file("보고서 100%#1.txt"), home_file("trash-me.txt"), Path.home() / "trash-dir"]
    several[-1].mkdir()
    for paths in (several, [home_file("trash-me.desktop")]):
        assert drag_from_source(krema, paths, on_trash, accepted=True) == COPY
        wait_until(lambda: not any(p.exists() for p in paths), message=f"{paths} leave their directory")
    assert trashed(krema) == sorted(["trash-me.desktop", "보고서 100%#1.txt", "trash-me.txt", "trash-dir"])
    wait_until(lambda: state(krema) == "Contains items", message="full state")
    assert general(krema)["PinnedLaunchers"] == pins

    krema.open_context_menu(TRASH)
    krema.choose_context_menu_entry("Empty Trash", MENU)
    confirm_dialog()
    inp.key("Escape")
    wait_until(lambda: not kwin.app_windows(), message="confirmation canceled")
    assert len(trashed(krema)) == 4
    assert state(krema) == "Contains items"

    krema.open_context_menu(TRASH)
    krema.choose_context_menu_entry("Empty Trash", MENU)
    confirm_dialog()
    inp.key("Return")
    wait_until(lambda: trashed(krema) == [], message="trash emptied")
    wait_until(lambda: state(krema) == "Empty", message="empty state")


@pytest.mark.kremarc(CONFIG)
def test_trash_menu_undoes_the_last_drop(krema: Krema) -> None:
    """The menu's texts are not in the AT-SPI tree; its height tells whether Undo is there."""

    def menu_height() -> int:
        menu = krema.open_context_menu(TRASH)
        krema.screenshot(f"trash-menu-{len(trashed(krema))}")
        inp.key("Escape")
        wait_until(lambda: all(w.internal_id != menu.internal_id for w in krema.windows()), message="menu closed")
        return menu.height

    def undo() -> None:
        krema.open_context_menu(TRASH)
        krema.choose_context_menu_entry("Undo", MENU_AFTER_DROP)

    without_undo = menu_height()

    paths = [home_file("undo-a.txt"), home_file("undo-b.txt")]
    assert drag_from_source(krema, paths, on_trash, accepted=True) == COPY
    wait_until(lambda: len(trashed(krema)) == 2, message="files trashed")
    wait_until(lambda: menu_height() > without_undo, message="Undo in the menu")
    undo()
    wait_until(lambda: trashed(krema) == [] and all(p.exists() for p in paths), message="both files restored")
    wait_until(lambda: menu_height() == without_undo, message="nothing left to undo")

    path = paths[0]
    path.write_text("old")
    assert drag_from_source(krema, path, on_trash, accepted=True) == COPY
    wait_until(lambda: trashed(krema) == [path.name], message="file trashed")
    wait_until(lambda: menu_height() > without_undo, message="Undo in the menu")
    path.write_text("new")
    undo()
    time.sleep(1)
    assert path.read_text() == "new"
    assert trashed(krema) == [path.name]
    path.unlink()
    undo()
    wait_until(lambda: path.exists() and path.read_text() == "old", message="old file restored")


@pytest.mark.every_case
@pytest.mark.kremarc(CONFIG)
@pytest.mark.parametrize("actions,key", [("copy", None), ("move", None), ("both", "Ctrl"), ("both", "Shift")])
def test_trash_refuses_drags_that_do_not_give_the_file_away(krema: Krema, actions: str, key: str | None) -> None:
    """Copy only and Ctrl: the file is to stay. Move only and Shift: the source
    would hear Move and could delete the file on its own."""
    path = home_file(f"keep-{actions}-{key}.txt")
    assert drag_from_source(krema, path, on_trash, actions=actions, key=key) == IGNORED
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.kremarc(CONFIG)
def test_trash_judges_the_drop_when_it_happens(krema: Krema) -> None:
    """Trash is highlighted, then something changes under a resting pointer."""
    path = home_file("keep-ctrl.txt")
    held = lambda: (hold_key("keyDown", "Ctrl"), time.sleep(0.3))  # noqa: E731
    try:
        assert drag_from_source(krema, path, on_trash, before_release=held, accepted=True) != MOVE
    finally:
        hold_key("keyUp", "Ctrl")
    assert path.exists()

    other = home_file("keep-other.txt")
    for kind in ("link", "file"):
        replaced = home_file(f"keep-replaced-{kind}.txt")

        def replace() -> None:
            replaced.rename(replaced.with_suffix(".moved"))
            if kind == "link":
                replaced.symlink_to(other)
            else:
                replaced.write_text("another file")

        assert drag_from_source(krema, replaced, on_trash, before_release=replace, accepted=True) != MOVE
        time.sleep(1)
        assert replaced.is_symlink() == (kind == "link")
        assert replaced.exists() and other.exists()
    assert trashed(krema) == []


KEYS = [(), ("Shift",), ("Ctrl",), ("Alt",), ("Ctrl", "Shift"), ("Shift", "Alt"), ("Ctrl", "Alt"), ("Ctrl", "Shift", "Alt")]


@pytest.mark.kremarc(CONFIG)
@pytest.mark.parametrize(
    "trash,target", [(True, "trash"), (True, "app"), (False, "app")], ids=["trash", "app", "app-without-trash"]
)
@pytest.mark.parametrize("when", ["held", "just-before", "tapped"])
def test_no_key_over_a_resting_pointer_ends_a_drag_as_move(
    krema: Krema, close_opened_apps, trash: bool, target: str, when: str
) -> None:
    """The pointer rests on an accepted target, which gets no event for a key."""
    if not trash:
        krema.stop()
        krema.write_config({**CONFIG, "ShowTrash": False})
        krema.start()

    def press(action: str, keys) -> None:
        for key in keys:
            hold_key(action, key)

    for keys in KEYS:
        path = home_file(f"rest-{target}-{when}-{'-'.join(keys) or 'none'}.txt")

        def change() -> None:
            press("keyDown", keys)
            if when != "just-before":
                time.sleep(0.3)
            if when == "tapped":
                press("keyUp", reversed(keys))

        try:
            drag_from_source(krema, path, on_trash if target == "trash" else on_app, jump=True, accepted=True, before_release=change)
        finally:
            if when != "tapped":
                press("keyUp", reversed(keys))
        # Time for a wrong move to show: the app gets longer than that to open.
        if target == "app":
            wait_app_closed(krema, close_opened_apps, [*APPS, TRASH] if trash else APPS)
        else:
            time.sleep(0.5)
        taken = not path.exists()
        with open(env.artifact_path("trash-actions.tsv"), "a") as table:
            print(trash, target, when, "+".join(keys) or "none", *krema.drag_end, "trashed" if taken else "kept", sep="\t", file=table)
        # Copy, or no drop at all.
        assert krema.drag_end in (("finished", COPY), ("cancelled", COPY), ("cancelled", IGNORED)), keys
        if target == "app":
            assert not taken
        elif not keys or when == "tapped":
            wait_until(lambda: not path.exists(), message="file trashed")
        elif when == "held":
            assert not taken, keys


@pytest.mark.kremarc({**CONFIG, "ShowTrash": False})
@pytest.mark.parametrize("key", [None, "Shift"])
def test_dock_without_trash_refuses_move_only_drags(krema: Krema, key: str | None) -> None:
    path = home_file(f"move-only-{key}.txt")
    assert drag_from_source(krema, path, on_app, actions="move", key=key) == IGNORED
    assert krema.drag_end == ("cancelled", IGNORED)


@pytest.mark.no_krema_autostart
def test_flatpak_does_not_offer_the_trash(krema: Krema) -> None:
    """KSandbox recognizes a Flatpak by this file."""
    info = Path("/.flatpak-info")
    try:
        info.touch(exist_ok=False)
    except OSError:
        pytest.skip("cannot create /.flatpak-info here")
    try:
        krema.write_config(CONFIG)
        krema.start()
        assert wait_stable(krema.item_names, at_rest=krema.at_rest) == APPS
        assert config.as_bool(general(krema)["ShowTrash"])
        krema.open_settings()
        krema.move_away()
        open_page(krema, "Dock Items")
        switch = scroll_into_view(krema, SWITCH)
        assert "Flatpak" in switch.get_attribute("description")
        krema.screenshot("flatpak-trash-switch")
        assert not has_state(switch, "checked")
        assert not krema.find_all(PLACE)
        inp.click(*krema.screen_rect(switch, "settings").center)
        assert not has_state(krema.wait_for(SWITCH), "checked")
    finally:
        krema.stop()
        info.unlink()


@pytest.mark.kremarc(CONFIG)
def test_trash_takes_a_file_after_a_key_was_pressed_and_released(krema: Krema) -> None:
    path = home_file("trash-tapped.txt")

    def tap() -> None:
        for action in ("keyDown", "keyUp"):
            hold_key(action, "Ctrl")
            time.sleep(0.3)

    assert drag_from_source(krema, path, on_trash, before_release=tap, accepted=True) == COPY
    wait_until(lambda: trashed(krema) == ["trash-tapped.txt"], message="file trashed")


@pytest.mark.kremarc(CONFIG)
@pytest.mark.parametrize("key", [None, "Shift"])
def test_dock_refuses_dragged_text(krema: Krema, key: str | None) -> None:
    """An editor deletes the selected text when it hears Move."""
    path = home_file("text.txt")
    for aim in (on_app, on_trash, on_background):
        for jump in (False, True):
            assert drag_from_source(krema, path, aim, key=key, payload="text", jump=jump) == IGNORED, aim.__name__


@pytest.mark.kremarc({**CONFIG, "VisibilityMode": config.AUTO_HIDE, "FloatingMargin": 0})
@pytest.mark.parametrize("key", [None, "Shift"])
def test_dragged_text_does_not_bring_up_the_dock(krema: Krema, key: str | None) -> None:
    def edge(krema: Krema) -> tuple[int, int]:
        return krema.settled_item_center(TRASH)[0], env.SCREEN_HEIGHT - 1

    def hidden() -> None:
        time.sleep(1)
        assert not has_state(krema.item(TRASH), "showing")

    path = home_file("text.txt")
    assert drag_from_source(krema, path, edge, key=key, payload="text", jump=True, before_release=hidden) == IGNORED


@pytest.mark.kremarc(CONFIG)
def test_trash_needs_the_portal_to_know_the_files(krema: Krema, close_opened_apps) -> None:
    """The source still lists the file; that is enough to open it, not to delete
    it. Qt 6.12.1 names the useless transfer key instead of the file."""
    path = home_file("keep-stale.txt")
    assert drag_from_source(krema, path, on_trash, payload="stale-key", accepted=True) != MOVE
    for show_trash in (True, False):
        if not show_trash:
            krema.stop()
            krema.write_config({**CONFIG, "ShowTrash": False})
            krema.start()
        assert drag_from_source(krema, path, on_app, payload="stale-key", accepted=True) == COPY
        opened = wait_until(lambda: kwin.app_windows(), message="the app opens")
        arguments = Path(f"/proc/{opened[0].pid}/cmdline").read_text().split("\0")
        assert Path(arguments[0]).name == "krema-test-window" and str(path) in arguments, arguments
        wait_app_closed(krema, close_opened_apps, [*APPS, TRASH] if show_trash else APPS)
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.kremarc(CONFIG)
def test_trash_leaves_dragged_links_and_their_targets_alone(krema: Krema) -> None:
    target = home_file("keep-target.txt")
    links = Path.home() / "keep-links"
    links.mkdir()
    refusals = 0

    def drop_is_refused(paths) -> None:
        # Accepted while it hovers and refused after a look at the files. Wait
        # for that answer: until then "nothing happened" proves nothing.
        nonlocal refusals
        refusals += 1
        assert drag_from_source(krema, paths, on_trash, accepted=True) == COPY
        refused = "krema.trash: Drop refused: not everything in it can go to the trash"
        wait_until(lambda: krema.log_path.read_text(errors="replace").count(refused) == refusals, message=f"refusal of {paths}")

    for name in ("another-name.txt", target.name):
        (links / name).symlink_to(target)
        drop_is_refused(links / name)
    # One link refuses the whole drop.
    plain = home_file("keep-plain.txt")
    drop_is_refused([plain, links / target.name])
    time.sleep(1)
    assert target.exists() and plain.exists()
    assert all(link.is_symlink() for link in links.iterdir())
    assert trashed(krema) == []


@pytest.mark.kremarc({**CONFIG, "VisibilityMode": config.AUTO_HIDE, "FloatingMargin": 0})
def test_trash_takes_a_file_from_a_resting_pointer(krema: Krema) -> None:
    """The dock slides in under a pointer that sends one event and no more."""
    path = home_file("trash-resting.txt")

    def edge(krema: Krema) -> tuple[int, int]:
        return krema.settled_item_center(TRASH)[0], env.SCREEN_HEIGHT - 1

    # Accepted before the dock is there, which then aims at what slid in.
    aimed = lambda: wait_label(krema, "Move to Trash")  # noqa: E731
    assert drag_from_source(krema, path, edge, jump=True, before_release=aimed, accepted=True) == COPY
    wait_until(lambda: trashed(krema) == ["trash-resting.txt"], message="file trashed")


@pytest.mark.kremarc(CONFIG)
def test_app_and_trash_take_a_file_after_one_jump(krema: Krema, close_opened_apps) -> None:
    path = home_file("trash-jump.txt")
    assert drag_from_source(krema, path, on_app, jump=True, accepted=True) == COPY
    wait_app_closed(krema, close_opened_apps, [*APPS, TRASH])
    assert drag_from_source(krema, path, on_trash, jump=True, accepted=True) == COPY
    wait_until(lambda: trashed(krema) == ["trash-jump.txt"], message="file trashed")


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

    assert drag_from_source(krema, path, on_trash, before_release=shift_items, after=apps.close_all, accepted=True) != MOVE
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.every_case
@pytest.mark.kremarc(CONFIG)
@pytest.mark.parametrize("target", [on_app, on_background])
@pytest.mark.parametrize("actions,key", [("both", None), ("both", "Shift"), ("move", None)])
def test_drops_beside_trash_never_report_move(krema: Krema, target, actions: str, key: str | None) -> None:
    path = home_file(f"plain-{target.__name__}-{actions}-{key}.txt")
    opens = target is on_app and actions == "both" and key is None
    action = drag_from_source(krema, path, target, actions=actions, key=key, accepted=opens)
    if actions == "both" and key is None:
        assert action == COPY if target is on_app else action != MOVE
    else:
        assert action == IGNORED
    assert path.exists()
    assert trashed(krema) == []


@pytest.mark.outputs(2)
@pytest.mark.kremarc({**CONFIG, "MonitorMode": 2, "FollowActiveTrigger": 0, "VisibilityMode": config.AUTO_HIDE})
def test_file_drag_brings_the_dock_to_the_other_output(krema: Krema) -> None:
    width, height = env.SCREEN_WIDTH, env.SCREEN_HEIGHT
    wait_until(lambda: mapped_dock_xs(krema) == [0], message="dock on the primary output")

    def shown() -> None:
        wait_until(lambda: mapped_dock_xs(krema) == [width], message="dock follows the drag")

    path = home_file("follow.txt")
    drag_from_source(krema, path, lambda _: (width + width // 2, height - 1), before_release=shown)
    assert path.exists()


@pytest.mark.kremarc(CONFIG)
def test_trash_is_moved_by_drag_and_stays(krema: Krema) -> None:
    assert wait_stable(krema.item_names, at_rest=krema.at_rest) == [*APPS, TRASH]
    pins = general(krema)["PinnedLaunchers"]
    inp.drag(krema.settled_item_center(TRASH), krema.settled_item_center(APPS[1]), steps=12, step_ms=30)
    moved = [APPS[0], TRASH, APPS[1]]
    wait_until(lambda: krema.item_names() == moved, message="Trash between the launchers")
    wait_until(lambda: general(krema).get("TrashSlot") == "1", message="TrashSlot saved")
    assert general(krema)["PinnedLaunchers"] == pins
    krema.restart()
    assert wait_stable(krema.item_names, at_rest=krema.at_rest) == moved


@pytest.mark.kremarc(CONFIG)
def test_trash_pressed_on_a_busy_machine_is_what_moves(krema: Krema) -> None:
    """The pointer is over a neighbor before krema handles the hold timer (DND-008)."""
    assert wait_stable(krema.item_names, at_rest=krema.at_rest) == [*APPS, TRASH]
    start, end = krema.settled_item_center(TRASH), krema.settled_item_center(APPS[0])
    path = inp.line(start, end, 10)
    krema.set_press_and_hold(4000)
    inp.move(*start)
    inp.press("left", *start)
    try:
        krema.at_rest()  # answers after the press, long before the hold
        os.kill(krema.pid, signal.SIGSTOP)
        try:
            time.sleep(4.2)
            inp.move_path(path[:7], step_ms=30)
        finally:
            os.kill(krema.pid, signal.SIGCONT)
        krema.wait_for_item(TRASH)
        time.sleep(0.3)
        inp.move_path(path[7:], step_ms=30)
    finally:
        inp.release("left")
    wait_until(lambda: krema.item_names() == [TRASH, *APPS], message="Trash at the start")


@pytest.mark.kremarc({**CONFIG, "ShowTrash": False})
def test_show_trash_switch(krema: Krema) -> None:
    assert wait_stable(krema.item_names, at_rest=krema.at_rest) == APPS
    krema.open_settings()
    krema.move_away()
    open_page(krema, "Dock Items")
    for expected in (True, False):
        inp.click(*krema.screen_rect(scroll_into_view(krema, SWITCH), "settings").center)
        # The Settings window is a task of its own and opens in front of Trash.
        wait_until(lambda: (krema.item_names()[-1] == TRASH) == expected, message=f"Trash shown: {expected}")
        wait_until(
            lambda: config.as_bool(general(krema).get("ShowTrash", "false")) == expected,
            message=f"ShowTrash saved as {expected}",
        )


@pytest.mark.kremarc(CONFIG)
def test_trash_menu_opens_settings(krema: Krema) -> None:
    # An empty Trash disables "Empty Trash", which the keyboard then skips.
    krema.open_context_menu(TRASH)
    krema.choose_context_menu_entry("Krema Settings...", [entry for entry in MENU if entry != "Empty Trash"])
    wait_until(lambda: any(w.title.startswith("Settings") and w.active for w in krema.windows()), message="Settings opened and focused")


@pytest.mark.kremarc(CONFIG)
def test_trash_is_placed_in_settings(krema: Krema) -> None:
    """The Trash in the page's picture of the dock is the one in the dock."""

    def placed(order: list[str], slot: str | None) -> None:
        # The Settings window is a task of its own; only its order to Trash may differ.
        wait_until(lambda: [n for n in krema.item_names() if n in order] == order, message=f"dock order {order}")
        wait_until(lambda: general(krema).get("TrashSlot") == slot, message=f"TrashSlot {slot}")

    def handle() -> tuple[int, int]:
        return krema.screen_rect(scroll_into_view(krema, PLACE), "settings").center

    end, front, between = [*APPS, TRASH], [TRASH, *APPS], [APPS[0], TRASH, APPS[1]]
    krema.open_settings()
    krema.move_away()
    open_page(krema, "Dock Items")
    x, y = handle()
    inp.drag((x, y), (x - 400, y))
    placed(front, "0")

    # The whole drag is one step.
    inp.key("ctrl", "z")
    placed(end, None)
    wait_until(lambda: not button_enabled(krema, "Undo"), message="one undo step for the drag")
    inp.key("ctrl", "shift", "z")
    placed(front, "0")

    inp.key("ctrl", "Right")
    placed(between, "1")
    wait_until(lambda: stage_order(krema, (*APPS, TRASH)) == between, message="the picture to show the place")

    # Moving it on the dock moves the picture and is no step to undo in Settings.
    inp.drag(krema.settled_item_center(TRASH), krema.settled_item_center(APPS[0]), steps=12, step_ms=30, hold_ms=0)
    placed(front, "0")
    wait_until(lambda: stage_order(krema, (*APPS, TRASH)) == front, message="picture follows the dock")
    krema.move_away()
    inp.click(*krema.screen_rect(scroll_into_view(krema, f"{SETTINGS}//button[@name='Restore Defaults']"), "settings").center)
    wait_until(lambda: TRASH not in krema.item_names(), message="Trash is off by default")
    assert general(krema).get("TrashSlot") is None
