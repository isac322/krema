# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""tests/e2e/scenarios/09-folders.md (FOLD-001..FOLD-005, FOLD-007): folders and files in
the dock, with real drags, clicks and keys in a KWin session."""

from __future__ import annotations

import shutil
import time
from pathlib import Path

import pytest

from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema, Rect, has_state
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindows
from test_06_settings import SETTINGS, open_page, scroll_into_view, stage_item
from test_13_trash import (  # noqa: F401 - the fixtures run by themselves
    COPY,
    IGNORED,
    close_opened_apps,
    drag_from_source,
    file_transfer_portal,
    general,
    label_pixels,
    wait_label,
)

APPS = [env.TEST_APP_NAME, env.TEST_APP2_NAME]
CONFIG = {
    "PinnedLaunchers": [config.launcher(env.TEST_APP_ID), config.launcher(env.TEST_APP2_ID)],
    "VisibilityMode": config.ALWAYS_VISIBLE,
    "MaxZoomFactor": 1.0,
    "PreviewEnabled": False,
}
FOLDER = "krema-folder"
ROOT = Path("/tmp/krema-e2e-folders")
POPUP = f"//popup_menu[@name='{FOLDER}']"


@pytest.fixture(autouse=True)
def folder():
    """The folder that the dock shows, with a subfolder and two files."""
    shutil.rmtree(ROOT, ignore_errors=True)
    path = ROOT / FOLDER
    (path / "inner").mkdir(parents=True)
    (path / "inner" / "deep.txt").write_text("deep")
    (path / "alpha.txt").write_text("alpha")
    (path / "beta.txt").write_text("beta")
    yield path
    shutil.rmtree(ROOT, ignore_errors=True)


def with_folder(**settings):
    return {**CONFIG, "DockFolders": [f"file://{ROOT / FOLDER}"], **settings}


def entries(krema: Krema) -> list[str]:
    # The popup is named after the folder it shows.
    return [e.get_attribute("name") for e in krema.find_all("//popup_menu//list_item") if has_state(e, "showing")]


def popup_window(krema: Krema) -> kwin.Window | None:
    return next((w for w in krema.windows() if w.active and not w.dock), None)


def wait_open(krema: Krema, expected: list[str]) -> None:
    wait_until(lambda: popup_window(krema), message="folder popup with keyboard focus")
    wait_until(lambda: entries(krema) == expected, message=lambda: f"{expected} shown (have {entries(krema)})")


def wait_closed(krema: Krema) -> None:
    wait_until(lambda: popup_window(krema) is None, message="folder popup to close")


def on_folder(krema: Krema) -> tuple[int, int]:
    return krema.settled_item_center(FOLDER)


def behind_apps(krema: Krema) -> tuple[int, int]:
    """The right end of the last app's icon, which is the drag source's own.
    There the files stay in the dock once they were held for a moment."""
    apps = [name for name in krema.item_names() if name != FOLDER]
    x, y = krema.settled_item_center(apps[-1])
    return x + Rect.of(krema.item(apps[-1])).width // 2 - 3, y


@pytest.mark.kremarc(CONFIG)
def test_fold001_dropped_beside_the_apps_it_stays(krema: Krema, folder: Path, close_opened_apps) -> None:
    def held() -> None:
        wait_label(krema, "Keep in Dock")

    assert krema.item_names() == APPS
    # Released at once, or with Shift held, the app opens it as elsewhere on its icon.
    drag_from_source(krema, folder, behind_apps, key="Shift", before_release=lambda: time.sleep(1), after=close_opened_apps)
    assert wait_stable(krema.item_names) == APPS
    assert "DockFolders" not in general(krema)
    assert drag_from_source(krema, folder, behind_apps, before_release=held, accepted=True) == COPY
    wait_until(lambda: krema.item_names() == [*APPS, FOLDER], message="folder in the dock")
    wait_until(lambda: general(krema).get("DockFolders") == f"file://{folder}", message="DockFolders saved")
    assert (folder / "alpha.txt").exists()

    krema.restart()
    krema.wait_for_item(FOLDER)

    # A file goes in front of or behind it, and stays a file.
    note = ROOT / "note.txt"
    note.write_text("note")
    assert drag_from_source(krema, note, behind_apps, before_release=held, accepted=True) == COPY
    wait_until(lambda: krema.item_names() == [*APPS, "note.txt", FOLDER], message="file in front of the folder")
    assert note.exists()


@pytest.mark.kremarc(with_folder())
def test_fold002_fan_grid_subfolder_and_back(krema: Krema, apps: TestWindows) -> None:
    window = apps.open("Alpha")
    wait_until(window.is_active, message="Alpha active")
    names = ["inner", "alpha.txt", "beta.txt"]

    # Few files: a fan, with the way to the file manager at its end.
    krema.click_item(FOLDER)
    wait_open(krema, [*names, "Open in File Manager"])
    krema.click_item(FOLDER)
    wait_closed(krema)
    wait_until(window.is_active, message="focus back on Alpha")

    krema.click_item(FOLDER)
    wait_open(krema, [*names, "Open in File Manager"])
    inp.key("Up")
    inp.key("Return")
    wait_until(lambda: entries(krema) == ["deep.txt"], message="inside the subfolder")
    inp.key("BackSpace")
    wait_until(lambda: entries(krema)[:3] == names, message="back in the folder")
    inp.key("Escape")
    wait_closed(krema)
    wait_until(window.is_active, message="focus back on Alpha after Escape")


@pytest.mark.every_case
@pytest.mark.parametrize("edge", [config.EDGE_TOP, config.EDGE_BOTTOM, config.EDGE_LEFT, config.EDGE_RIGHT], ids=["top", "bottom", "left", "right"])
@pytest.mark.kremarc(with_folder())
def test_fold003_opens_beside_the_dock(krema: Krema, edge: int) -> None:
    krema.write_config(with_folder(Edge=edge))
    krema.restart()
    icon = krema.screen_rect(krema.wait_for_item(FOLDER))
    krema.click_item(FOLDER)
    window = wait_until(lambda: popup_window(krema), message="folder popup with keyboard focus")
    wait_until(lambda: len(entries(krema)) >= 3, message="folder shown")
    fan = "Open in File Manager" in entries(krema)
    assert fan == (edge in (config.EDGE_TOP, config.EDGE_BOTTOM)), "a fan needs a dock at the top or the bottom"

    origin = Rect(*window.client_geometry)
    shown = wait_stable(lambda: [Rect.of(e) for e in krema.find_all(f"{POPUP}//list_item") if has_state(e, "showing")])
    for rect in shown:
        x, y = origin.x + rect.x, origin.y + rect.y
        assert 0 <= x and x + rect.width <= env.SCREEN_WIDTH and 0 <= y and y + rect.height <= env.SCREEN_HEIGHT
        beside = {
            config.EDGE_TOP: y >= icon.y + icon.height,
            config.EDGE_BOTTOM: y + rect.height <= icon.y,
            config.EDGE_LEFT: x >= icon.x + icon.width,
            config.EDGE_RIGHT: x + rect.width <= icon.x,
        }[edge]
        assert beside, f"{rect} covers the dock"
    inp.key("Escape")
    wait_closed(krema)


@pytest.mark.kremarc(with_folder())
def test_fold004_files_dropped_on_it_move_or_copy(krema: Krema, folder: Path) -> None:
    moved, copied, kept = (ROOT / name for name in ("moved.txt", "copied.txt", "kept.txt"))
    for path in (moved, copied, kept):
        path.write_text(path.stem)

    # Told "copied" either way: only Krema moves the file.
    assert drag_from_source(krema, moved, on_folder, accepted=True) == COPY
    wait_until(lambda: not moved.exists() and (folder / "moved.txt").read_text() == "moved", message="file moved")
    drag_from_source(krema, copied, on_folder, key="Control", accepted=True)
    wait_until(lambda: (folder / "copied.txt").exists(), message="file copied")
    assert copied.exists()

    # A source that would carry out the move itself.
    assert drag_from_source(krema, kept, on_folder, key="Shift") == IGNORED
    assert drag_from_source(krema, kept, on_folder, actions="move") == IGNORED
    assert kept.exists() and not (folder / "kept.txt").exists()

    # A name that is taken: ask, and change nothing meanwhile.
    clash = ROOT / "alpha.txt"
    clash.write_text("another alpha")
    drag_from_source(krema, clash, on_folder, accepted=True)
    dialog = wait_until(
        lambda: next((w for w in kwin.app_windows() if w.pid == krema.pid), None), message="KDE's question about the name"
    )
    assert dialog
    assert clash.read_text() == "another alpha"
    assert (folder / "alpha.txt").read_text() == "alpha"


@pytest.mark.kremarc({**CONFIG, "DockFolders": [f"file://{ROOT / FOLDER}", f"file://{ROOT / FOLDER / 'inner'}"]})
def test_fold005_order_view_and_removal(krema: Krema, folder: Path) -> None:
    order = [*APPS, FOLDER, "inner"]
    wait_until(lambda: krema.item_names() == order, message="both folders")
    inp.drag(krema.settled_item_center("inner"), on_folder(krema), steps=12, step_ms=30, hold_ms=0)
    wait_until(lambda: krema.item_names() == [*APPS, "inner", FOLDER], message="folders change places")
    # Never among the apps.
    inp.drag(krema.settled_item_center("inner"), krema.settled_item_center(APPS[0]), steps=12, step_ms=30, hold_ms=0)
    assert wait_stable(krema.item_names) == [*APPS, "inner", FOLDER]
    krema.move_away()

    # Its view, in the picture of the dock in Settings.
    krema.open_settings()
    krema.move_away()
    open_page(krema, "Dock Items")
    inp.click(*krema.screen_rect(krema.wait_for(stage_item(FOLDER)), "settings").center)
    inp.click(*krema.screen_rect(scroll_into_view(krema, f"{SETTINGS}//radio_button[@name='List']"), "settings").center)
    wait_until(lambda: general(krema).get("DockFolders", "").endswith(f"{FOLDER} view=list"), message="view saved")
    inp.key("ctrl", "z")
    wait_until(lambda: general(krema).get("DockFolders", "").endswith(FOLDER), message="view undone")

    # Off the dock: the entry goes, the folder stays.
    x, y = krema.settled_item_center("inner")
    before = label_pixels(krema, (x, y - 300))
    inp.press("left", x, y)
    inp.move_path(inp.line((x, y), (x, y - 300), 12), step_ms=30)
    wait_label(krema, "Remove", before)
    inp.release()
    wait_until(lambda: "inner" not in krema.item_names(), message="folder taken off the dock")
    assert (folder / "inner" / "deep.txt").exists()


@pytest.mark.kremarc(with_folder(ShowTrash=True, ShowMinimizedWindows=True, SeparateRest=True))
def test_fold007_with_minimized_windows(krema: Krema, folder: Path, apps: TestWindows) -> None:
    window = apps.open("Alpha")
    kwin.set_minimized(window.internal_id, True)
    krema.move_away()

    def end() -> list[str]:
        return krema.item_names()[-4:]

    wait_until(lambda: end()[1:] == [FOLDER, "Alpha", "Trash"], message="folder, window, Trash")

    # A window takes no files: they stay in the dock, behind the folder.
    note = ROOT / "note.txt"
    note.write_text("note")
    def on_window(krema: Krema) -> tuple[int, int]:
        # Its application's icon has the same name, so go by the item before it.
        (x, y), (trash, _) = on_folder(krema), krema.settled_item_center("Trash")
        return (x + trash) // 2, y

    assert drag_from_source(krema, note, on_window, accepted=True) == COPY
    wait_until(lambda: end() == [FOLDER, "note.txt", "Alpha", "Trash"], message="file between folder and window")
    assert note.exists()

    # The window opens and leaves the row while a file is held over the folder.
    moved = ROOT / "moved.txt"
    moved.write_text("moved")
    drag_from_source(krema, moved, on_folder, before_release=lambda: (kwin.set_minimized(window.internal_id, False), time.sleep(1)), accepted=True)
    wait_until(lambda: (folder / "moved.txt").exists(), message="file in the folder it was held over")
    wait_until(lambda: end()[1:] == [FOLDER, "note.txt", "Trash"], message="window gone from the end")
