# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""TC DND-001..DND-004, DND-008 (tests/e2e/scenarios/05-drag-and-drop.md): reordering
dock items with a real press-move-release pointer drag.

main.qml picks an item up once the pointer moves the system drag distance
(10 px) with the left button down. Holding still for 800 ms opens the menu.
Every drag here is ONE action chain for the session's persistent
``inputsynth --stdin`` process: a button held across separate chains lasts
only as long as that process (a crash or a timeout restarts it and drops the
button), so a mid-drag check runs the chain in the background with an
interruptible in-chain pause and inspects the screen and the AT-SPI tree
during that pause; the pause ends (and the chain goes on to the drop) as
soon as the check is done.

The gap for the dragged icon shows in the other items' AT-SPI rects. The icon
at the pointer is an ``Accessible.ignored`` QML item, so those checks are pixel
checks on KWin screenshots (needs the OpenGL compositor, i.e. a DRM render node).
"""

from __future__ import annotations

import math
import os
import signal
import time
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Iterator, Sequence

import numpy as np
from PIL import Image
import pytest

from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e.krema import Krema, Rect, painted_rect
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindow, TestWindows

ICON = 48  # krema.kcfg IconSize default
PITCH = ICON + 4  # IconSpacing default
DRAG_DISTANCE = 10  # px the pointer has to move for krema to pick an item up
STEP_MS = 40
PAUSE_MS = 8000  # upper bound of the mid-drag pause; the body's end cuts it short

KWRITE, KFIND = "KWrite", "KFind"
TW, TW2 = env.TEST_APP_NAME, env.TEST_APP2_NAME  # icons: utilities-terminal (dark), accessories-text-editor
DESKTOP_IDS = {
    KWRITE: "org.kde.kwrite",
    KFIND: "org.kde.kfind",
    TW: env.TEST_APP_ID,
    TW2: env.TEST_APP2_ID,
}


def kremarc(*pinned: str) -> dict:
    # The hover tooltip / preview (PreviewHoverDelay, 500 ms) would be drawn
    # over the pixels these tests inspect; push it out of every test's span.
    return {"PinnedLaunchers": [config.launcher(DESKTOP_IDS[n]) for n in pinned], "PreviewHoverDelay": 60000}


def pinned_launchers(krema: Krema) -> list[str]:
    return config.as_list(krema.read_config()["General"]["PinnedLaunchers"])


# --------------------------------------------------------------------- input


def _move(x: int, y: int) -> dict:
    return {"type": "pointerMove", "x": int(x), "y": int(y), "duration": 0, "origin": "viewport"}


def _pause(ms: int, interruptible: bool = False) -> dict:
    return {"type": "pause", "duration": int(ms), "interruptible": interruptible}


def held_drag_actions(start: tuple[int, int], legs: Sequence[tuple[int, int] | int], steps: int = 8) -> list[dict]:
    """Hover ``start``, press, then for each leg glide to the point in
    ``steps`` motion events or (for an int) pause up to that many ms (until
    :func:`dragging`'s body ends). The button stays down.

    The motion that picks the item up follows the press without a pause: a
    press that rests for 800 ms, also because the machine stalls, opens the
    menu instead."""
    x, y = start
    actions = [_move(x, y - 30), _pause(100), _move(x, y), _pause(150)]
    actions.append({"type": "pointerDown", "button": 0})
    pos = start
    picked_up = False
    for leg in legs:
        if isinstance(leg, int):
            actions.append(_pause(leg, interruptible=True))
            continue
        for p in inp.line(pos, leg, steps):
            actions.append(_move(*p))
            picked_up = picked_up or math.dist(start, p) > DRAG_DISTANCE
            if picked_up:
                actions.append(_pause(STEP_MS))
        pos = leg
    return actions


def drag_actions(start: tuple[int, int], legs: Sequence[tuple[int, int] | int]) -> list[dict]:
    """:func:`held_drag_actions`, then release at the last point."""
    return [*held_drag_actions(start, legs), {"type": "pointerUp", "button": 0}]


def _end(start: tuple[int, int], legs: Sequence[tuple[int, int] | int]) -> tuple[int, int]:
    return next((leg for leg in reversed(legs) if not isinstance(leg, int)), start)


def _pointer(actions: list[dict]) -> list[dict]:
    return [{"type": "pointer", "id": "mouse", "parameters": {"pointerType": "mouse"}, "actions": actions}]


def drag(start: tuple[int, int], legs: Sequence[tuple[int, int] | int]) -> None:
    """A complete drag, in the foreground."""
    inp.run_actions(_pointer(drag_actions(start, legs)), timeout=60)
    inp.move(*_end(start, legs))  # keep krema_e2e.input's pointer bookkeeping in sync


@contextmanager
def dragging(start: tuple[int, int], legs: Sequence[tuple[int, int] | int]) -> Iterator[None]:
    """Run a drag chain in the background; the body runs while it is in
    flight (sync on kwin.cursor_pos()). The chain's pause ends when the body
    does; always waits for the release."""
    try:
        with inp.background_actions(_pointer(drag_actions(start, legs)), timeout=60):
            yield
    finally:
        inp.move(*_end(start, legs))


def wait_cursor(pos: tuple[int, int]) -> None:
    wait_until(lambda: kwin.cursor_pos() == tuple(pos), timeout=15, message=f"pointer to reach {pos}")


def assert_stays(getter: Callable[[], object], expected: object, duration: float, message: str) -> None:
    """Assert that an observed state stays unchanged for ``duration`` seconds."""
    deadline = time.monotonic() + duration
    while time.monotonic() < deadline:
        actual = getter()
        assert actual == expected, f"{message}: {actual!r} != {expected!r}"
        time.sleep(0.05)


# ------------------------------------------------------------ focus return


#: Title of the window opened for TW's pinned launcher: the launcher item
#: then shows the window title.
FOCUS = "Focus"


def open_active_window(apps: TestWindows, title: str) -> TestWindow:
    """An active window in the top-left corner, clear of every drag/drop
    point, whose focus a drag must hand back (the dock takes KWin's
    activation while it holds keyboard interactivity for the drag). Its app
    is TW: with TW pinned, the launcher item turns into this window's task."""
    win = apps.open(title, app_id=env.TEST_APP_ID, width=300, height=200)
    kwin.evaluate(
        f"const w = workspace.windowList().find(w => String(w.internalId) === {win.internal_id!r});"
        "w.frameGeometry = {x: 0, y: 0, width: 300, height: 200}; report(true);"
    )
    kwin.activate(win.internal_id)
    wait_until(win.is_active, message=f"{title!r} to be active before the drag")
    return win


def wait_focus_returned(win: TestWindow) -> None:
    wait_until(win.is_active, message=lambda: f"{win.title!r} active again after the drag (active: {kwin.active_window()})")


# ------------------------------------------------------------------- pixels


def _lum(rgb: np.ndarray) -> np.ndarray:
    return rgb[..., :3] @ np.array([0.299, 0.587, 0.114])


@dataclass
class Scene:
    """The dock at rest (pointer away, nothing zoomed) before a drag."""

    krema: Krema
    names: list[str]
    rects: dict[str, Rect]
    base: np.ndarray  # RGB screenshot of the resting dock

    @classmethod
    def capture(cls, krema: Krema, names: list[str] | None = None) -> "Scene":
        """The dock once its items, their rects and its pixels are all at rest
        over one common settle window. ``names`` is the order to wait for
        first; without it, any order that is at rest."""
        if names is not None:
            for n in names:
                krema.wait_for_item(n, timeout=15)
            wait_until(lambda: krema.item_names() == names, message=lambda: f"dock order {names} (have {krema.item_names()})")
        krema.move_away(close_preview=False)

        scene = cls(krema, [], {}, np.zeros(0))

        def sample() -> tuple[list[str], dict[str, Rect], bytes]:
            scene.rects = krema.item_rects()
            scene.names = list(scene.rects)
            scene.base = scene.shot("baseline")
            return scene.names, scene.rects, scene.base[scene.band_top :].tobytes()

        wait_stable(sample, duration=0.6, interval=0.1)
        assert names is None or scene.names == names, f"dock order {names} (have {scene.names})"
        assert all(r.width == ICON for r in scene.rects.values()), f"items not at rest: {scene.rects}"
        return scene

    # -- screenshots
    @property
    def band_top(self) -> int:
        """First row the pixel checks read: 60 px above the item row."""
        return min(r.y for r in self.rects.values()) - 60

    def shot(self, name: str) -> np.ndarray:
        """RGB screenshot (flattened onto black by kwin.screenshot) of the
        rows every pixel check reads: from 60 px above the item row (the
        drag ghost sits 16 px above it) down to the screen edge."""
        top = self.band_top
        return np.asarray(self.krema.screenshot(name, Rect(0, top, env.SCREEN_WIDTH, env.SCREEN_HEIGHT - top)))

    # -- geometry
    @property
    def row_top(self) -> int:
        return self.rects[self.names[0]].y

    def center(self, name: str) -> tuple[int, int]:
        return self.rects[name].center

    def item_rects(self) -> dict[str, Rect]:
        return self.krema.item_rects(self.names)

    # -- gap for the dragged icon: the items between its slot and the pointer's
    # slide over by one slot

    def gap_open(self, source: str, target: str) -> bool:
        """The other items make room for ``source`` at ``target``'s slot."""
        i, j = self.names.index(source), self.names.index(target)
        rects = self.krema.item_rects(n for n in self.names if n != source)
        for k, name in enumerate(self.names):
            if name == source:
                continue
            shift = -PITCH if i < k <= j else PITCH if j <= k < i else 0
            if abs(rects[name].x - self.rects[name].x - shift) > 1:
                return False
        return True

    # -- the empty slot and the ghost
    def _panel_lum(self, name: str) -> float:
        r = self.rects[name]
        return float(np.median(_lum(self.base)[r.y + 4 : r.y + ICON - 4, r.x - 2]))

    def _icon(self, name: str) -> np.ndarray:
        """Unblended luminance of ``name``'s icon, recovered from the resting
        dock where the icon is drawn at opacity 0.8 over the panel
        (DockItem.qml iconImage: inactive launcher)."""
        r = self.rects[name]
        drawn = _lum(self.base[r.y : r.y + ICON, r.x : r.x + ICON])
        return (drawn - 0.2 * self._panel_lum(name)) / 0.8

    def slot_is_empty(self, shot: np.ndarray, name: str) -> bool:
        """Only the panel shows in ``name``'s resting slot."""
        r = self.rects[name]
        seen = _lum(shot)[r.y : r.y + ICON, r.x : r.x + ICON]
        return bool(np.percentile(np.abs(seen - self._panel_lum(name)), 95) < 12)

    def ghost(self, shot: np.ndarray, name: str, cursor: tuple[int, int]) -> tuple[float, float]:
        """(opacity, correlation with ``name``'s icon) of the drag ghost, over
        its rows with no dock icon underneath. The ghost hangs from the pointer
        where the zoomed icon was grabbed, so look for it a bit around and above
        ``cursor``."""
        best = (0.0, -1.0)
        whole_icon = self._icon(name)
        # Screenshots are screen-sized: convert only the searched part, once.
        left, top = cursor[0] - ICON // 2 - 10, cursor[1] - ICON // 2 - 20
        area = np.s_[top : self.row_top, left : left + ICON + 20]
        area_bg, area_seen = _lum(self.base[area]), _lum(shot[area])
        for y in range(21):
            rows = min(ICON, self.row_top - top - y)
            icon = whole_icon[:rows]
            for x in range(21):
                bg = area_bg[y : y + rows, x : x + ICON]
                seen = area_seen[y : y + rows, x : x + ICON]
                body = np.abs(bg - icon) > 100
                if seen.std() < 1 or body.sum() <= 100:
                    continue
                corr = float(np.corrcoef(seen.ravel(), icon.ravel())[0, 1])
                if corr > best[1]:
                    opacity = float(np.median((bg[body] - seen[body]) / (bg[body] - icon[body])))
                    best = (opacity, corr)
        return best


# -------------------------------------------------------------------- tests


@pytest.mark.kremarc(kremarc(KWRITE, KFIND, TW, TW2))
def test_dnd_001_drag_reorders_dock_items(krema: Krema, apps: TestWindows) -> None:
    focus = open_active_window(apps, FOCUS)
    scene = Scene.capture(krema, [KWRITE, KFIND, FOCUS, TW2])
    start = scene.center(KWRITE)
    over = (scene.center(FOCUS)[0], start[1])  # third item's slot

    with dragging(start, [over, PAUSE_MS]):
        wait_cursor(over)
        wait_until(lambda: scene.gap_open(KWRITE, FOCUS), timeout=5, message=f"a gap at {FOCUS!r}'s slot")
        krema.wait_keyboard_focus()  # the drag took KWin's activation

    order = [KFIND, FOCUS, KWRITE, TW2]
    wait_until(lambda: krema.item_names() == order, message=lambda: f"AT-SPI order {order} (have {krema.item_names()})")
    # The reordering drop activates no task: focus goes back.
    wait_focus_returned(focus)


@pytest.mark.kremarc(kremarc(KWRITE, KFIND, TW, TW2))
def test_dnd_002_reorder_persists_after_restart(krema: Krema) -> None:
    scene = Scene.capture(krema, [KWRITE, KFIND, TW, TW2])
    start = scene.center(TW2)
    drag(start, [(scene.center(KFIND)[0], start[1])])

    order = [KWRITE, TW2, KFIND, TW]
    wait_until(lambda: krema.item_names() == order, message=lambda: f"AT-SPI order {order} (have {krema.item_names()})")
    saved = [config.launcher(DESKTOP_IDS[n]) for n in order]
    wait_until(lambda: pinned_launchers(krema) == saved, message=lambda: f"kremarc PinnedLaunchers {saved} (have {pinned_launchers(krema)})")

    krema.restart()
    for n in order:
        krema.wait_for_item(n, timeout=15)
    wait_until(lambda: krema.item_names() == order, message=lambda: f"order after restart {order} (have {krema.item_names()})")
    assert pinned_launchers(krema) == saved


@pytest.mark.kremarc(kremarc(KWRITE, KFIND, TW, TW2))
def test_dnd_003_drag_shows_ghost_and_gap(krema: Krema) -> None:
    if not kwin.can_capture():
        pytest.fail("KWin cannot capture (QPainter compositing, no /dev/dri render node); DND-003 is a visual check")
    scene = Scene.capture(krema, [KWRITE, KFIND, TW, TW2])
    # Light text-editor icon, dragged backwards onto the first slot: it
    # contrasts with the black desktop.
    source, target = TW2, KWRITE
    start = scene.center(source)
    # Above the icon row but not off the dock yet, so the ghost has desktop,
    # not other icons, beneath it.
    over = (scene.center(target)[0], scene.row_top - 16)
    drop = (over[0], start[1])

    with dragging(start, [over, PAUSE_MS, drop]):
        wait_cursor(over)
        seen: dict = {}

        def feedback() -> dict | None:
            shot = scene.shot("mid-drag")
            opacity, corr = scene.ghost(shot, source, over)
            seen.update(
                gap=scene.gap_open(source, target),
                empty=scene.slot_is_empty(shot, target),
                ghost_opacity=round(opacity, 3),
                ghost_corr=round(corr, 3),
            )
            ok = (
                seen["gap"]
                and seen["empty"]
                and seen["ghost_opacity"] >= 0.85  # DragGhost.qml: opaque once lifted
                and seen["ghost_corr"] >= 0.85  # the ghost shows the source's icon
            )
            return dict(seen) if ok else None

        wait_until(feedback, timeout=5, message=lambda: f"drag feedback: {seen}")
        # Zoom is off during the drag: the pointer is in the zoom zone right
        # above an item, yet every item keeps its base size.
        others = krema.item_rects(n for n in scene.names if n != source)
        rects = {n: painted_rect(r, scene.rects[n]) for n, r in others.items()}
        assert all(r.width == ICON for r in rects.values()), f"items zoomed during drag: {rects}"

    order = [TW2, KWRITE, KFIND, TW]
    wait_until(lambda: krema.item_names() == order, message=lambda: f"AT-SPI order {order} (have {krema.item_names()})")



# ICON-009: an absolute-path window icon keeps its raw artwork in the drag ghost.
# DND-003 covers the gap and ghost opacity; this oracle independently
# identifies the four raw-artwork colors after normalization and alpha blending.
@pytest.mark.kremarc(kremarc(KWRITE))
def test_icon009_drag_ghost_uses_raw_client_artwork(
    tmp_path: Path, krema: Krema, apps: TestWindows
) -> None:
    if not kwin.can_capture():
        pytest.fail("KWin cannot capture (QPainter compositing, no /dev/dri render node); ICON-009 is a visual check")

    icon_path = Path("/usr/share/krema-test-window/icon-raw-quadrants.svg")
    assert icon_path.is_file(), (
        f"ICON-009 static icon fixture is missing: {icon_path}; "
        "install the test-window fixture before starting the session"
    )

    source = "ICON-009 Raw Icon"
    target = KWRITE
    app_id = "org.krema.icon009.drag-raw"
    apps.open(source, app_id=app_id)
    scene = Scene.capture(krema, [target, source])
    start = scene.center(source)
    over = (scene.center(target)[0], scene.row_top - 16)
    drop = (over[0], start[1])
    # The ghost hangs from where the zoomed icon was grabbed: up to 20 px above
    # the pointer's centre and a few to its side.
    gx, gy = over[0] - ICON // 2 - 10, over[1] - ICON // 2 - 20
    cols, rows = ICON + 20, scene.row_top - gy
    expected_colors = {
        "magenta": np.array((240, 24, 240), dtype=np.float32),
        "cyan": np.array((24, 240, 240), dtype=np.float32),
        "yellow": np.array((240, 240, 24), dtype=np.float32),
        "green": np.array((24, 240, 24), dtype=np.float32),
    }
    background = scene.base[gy : gy + rows, gx : gx + cols, :3].astype(np.float32)
    crop_path = tmp_path / "icon009-ghost-crop.png"

    with dragging(start, [over, PAUSE_MS, drop]):
        wait_cursor(over)
        seen: dict = {}

        def feedback() -> dict | None:
            shot = scene.shot("icon009-mid-drag")
            artwork = shot[gy : gy + rows, gx : gx + cols, :3]
            Image.fromarray(artwork).save(crop_path)
            pixels = artwork.astype(np.float32)
            signal = np.max(np.abs(pixels - background), axis=-1) >= 30
            signatures = {}
            for color, expected_rgb in expected_colors.items():
                high = expected_rgb > (expected_rgb.min() + expected_rgb.max()) / 2
                # Channel ordering survives normalization and alpha blending;
                # exact RGB and luminance depend on the ghost's opacity.
                bright, dark = pixels[..., high], pixels[..., ~high]
                signatures[color] = (
                    (bright.min(axis=-1) - dark.max(axis=-1) >= 30)
                    & (np.ptp(bright, axis=-1) <= 40)
                    & (np.ptp(dark, axis=-1) <= 40)
                )

            # Locate new fixture-colored artwork within the bounded ghost crop.
            # The provider and drag image both scale it, so the 48px canvas's
            # outer quadrants may mostly contain transparent padding.
            ys, xs = np.nonzero(np.logical_or.reduce(list(signatures.values())) & signal)
            bounds = None
            samples = {}
            quadrants = {}
            if xs.size:
                x, y = int(xs.min()), int(ys.min())
                width, height = int(xs.max()) - x + 1, int(ys.max()) - y + 1
                bounds = (x, y, width, height)
                # Sample the middle half of each rendered quadrant, avoiding
                # antialiased edges and the seams between the fixture colors.
                left = (x + width // 8, x + 3 * width // 8)
                right = (x + 5 * width // 8, x + 7 * width // 8)
                top = (y + height // 8, y + 3 * height // 8)
                bottom = (y + 5 * height // 8, y + 7 * height // 8)
                samples = {
                    "magenta": (left[0], top[0], left[1], top[1]),
                    "cyan": (right[0], top[0], right[1], top[1]),
                    "yellow": (left[0], bottom[0], left[1], bottom[1]),
                    "green": (right[0], bottom[0], right[1], bottom[1]),
                }
                for color, (x0, y0, x1, y1) in samples.items():
                    if x1 <= x0 or y1 <= y0:
                        continue
                    signature = signatures[color][y0:y1, x0:x1]
                    new_signal = signal[y0:y1, x0:x1]
                    quadrants[color] = {
                        "bounds": (x0, y0, x1, y1),
                        "expected_rgb": expected_colors[color].tolist(),
                        "rgb": np.median(pixels[y0:y1, x0:x1], axis=(0, 1)).round(1).tolist(),
                        "background_rgb": np.median(background[y0:y1, x0:x1], axis=(0, 1)).round(1).tolist(),
                        "signature_fraction": float(np.mean(signature)),
                        "signal_fraction": float(np.mean(new_signal)),
                        "matching_fraction": float(np.mean(signature & new_signal)),
                    }
            seen.update(
                crop=(gx, gy, cols, rows),
                crop_path=str(crop_path),
                crop_rgb=np.median(pixels, axis=(0, 1)).round(1).tolist(),
                matching_pixels={
                    color: int(np.count_nonzero(signature & signal))
                    for color, signature in signatures.items()
                },
                artwork_bounds=bounds,
                samples=samples,
                quadrants=quadrants,
            )
            # An absent/stale ghost has no new signal; a fallback must not pass
            # merely because it shares one color with the raw fixture.
            matches = len(quadrants) == 4 and all(q["matching_fraction"] >= 0.75 for q in quadrants.values())
            return dict(seen) if matches else None

        wait_until(
            feedback,
            timeout=5,
            message=lambda: (
                "raw drag ghost feedback "
                "(quadrant colors/new signal; opacity covered by DND-003): "
                f"{seen}"
            ),
        )


@pytest.mark.kremarc(kremarc(KWRITE, KFIND))
def test_dnd_004_drag_released_outside_dock_keeps_order(krema: Krema, apps: TestWindows) -> None:
    alpha = open_active_window(apps, "Alpha")  # unpinned window task
    scene = Scene.capture(krema, [KWRITE, KFIND, "Alpha"])
    rc_before = krema.config_path.read_text()
    start = scene.center("Alpha")
    over = (scene.center(KWRITE)[0], start[1])
    outside = (over[0], 450)  # well above the dock surface

    with dragging(start, [over, PAUSE_MS, outside]):
        wait_cursor(over)
        wait_until(lambda: scene.gap_open("Alpha", KWRITE), timeout=5, message="a gap before the first item")
        krema.wait_keyboard_focus()  # the drag took KWin's activation

    # The drag ended: the dock looks as before the drag.
    wait_until(lambda: scene.item_rects() == scene.rects, timeout=5, message=lambda: f"dock back at rest (rects {scene.item_rects()} vs {scene.rects})")
    assert krema.item_names() == [KWRITE, KFIND, "Alpha"]
    assert krema.config_path.read_text() == rc_before
    wait_focus_returned(alpha)


@pytest.mark.kremarc(kremarc(KWRITE, KFIND))
def test_dnd_004_repeated_drags_out_of_the_dock_keep_it_responsive(krema: Krema, apps: TestWindows) -> None:
    alpha = open_active_window(apps, "Alpha")
    start = Scene.capture(krema, [KWRITE, KFIND, "Alpha"]).center("Alpha")
    # Each drag maps the drag layer once. Hiding it in the middle of a frame
    # lost one of its four buffers; without any left the dock froze.
    for i in range(30):
        drag(start, [(start[0] - 60, start[1]), (start[0], 384 + i % 7 * 10)])
        wait_focus_returned(alpha)
        time.sleep(0.4 + i % 9 / 60)
    assert krema.item_names() == [KWRITE, KFIND, "Alpha"]


@pytest.mark.kremarc(kremarc(KWRITE, KFIND, TW, TW2))
def test_dnd_004_escape_cancels_drag(krema: Krema, apps: TestWindows) -> None:
    focus = open_active_window(apps, FOCUS)
    scene = Scene.capture(krema, [KWRITE, KFIND, FOCUS, TW2])
    rc_before = krema.config_path.read_text()
    start = scene.center(KWRITE)
    over = (scene.center(FOCUS)[0], start[1])

    with dragging(start, [over, PAUSE_MS]):
        wait_cursor(over)
        wait_until(lambda: scene.gap_open(KWRITE, FOCUS), timeout=5, message=f"a gap at {FOCUS!r}'s slot")
        krema.wait_keyboard_focus()  # Escape goes to the dock, not to the focus window
        inp.key("Escape")
        wait_until(
            lambda: not scene.gap_open(KWRITE, FOCUS),
            timeout=3,
            message="Escape to cancel the drag (gap closed)",
        )

    assert krema.item_names() == [KWRITE, KFIND, FOCUS, TW2]
    assert krema.config_path.read_text() == rc_before
    wait_focus_returned(focus)


# --------------------------------------------------------------- DND-005/006
DRAG_CLICK_ACTION_CASES = [(single, grouped) for single in (0, 1) for grouped in (0, 1, 2)]


def _configure_drag_click_actions(krema: Krema, single: int, grouped: int) -> None:
    """Keep drag checks on the same six policy combinations as click tests."""
    krema.write_config(
        {
            **kremarc(KWRITE, KFIND, TW, TW2),
            "PreviewEnabled": False,
            "SingleWindowClickAction": single,
            "GroupedWindowClickAction": grouped,
        }
    )
    krema.restart()
    wait_until(
        lambda: krema.read_config().get("General", {}).get("SingleWindowClickAction") == str(single)
        and krema.read_config().get("General", {}).get("GroupedWindowClickAction") == str(grouped),
        message=f"drag policy pair persisted ({single}, {grouped})",
    )


drag_click_action_cases = pytest.mark.parametrize(
    ("single", "grouped"),
    DRAG_CLICK_ACTION_CASES,
    ids=[f"single{single}-group{grouped}" for single, grouped in DRAG_CLICK_ACTION_CASES],
)


Observation = tuple[dict[str, tuple[bool, bool]], bool, set[str]]


@dataclass
class DragWindows:
    """The DND-005 fixture windows, by title, and what a drag must not change."""

    krema: Krema
    windows: dict[str, TestWindow]

    @classmethod
    def open(cls, krema: Krema, apps: TestWindows, single: int, grouped: int) -> "DragWindows":
        _configure_drag_click_actions(krema, single, grouped)
        windows = {
            title: apps.open(title, app_id=app_id, width=300, height=200)
            for title, app_id in (
                ("Alpha", env.TEST_APP_ID),
                ("Beta", env.TEST_APP_ID),
                ("Solo", env.TEST_APP2_ID),
                (FOCUS, DESKTOP_IDS[KWRITE]),
            )
        }
        for win in windows.values():
            kwin.evaluate(
                f"const w = workspace.windowList().find(w => String(w.internalId) === {win.internal_id!r});"
                "w.frameGeometry = {x: 0, y: 0, width: 300, height: 200}; report(true);"
            )
        for name in (TW, "Solo", FOCUS):
            krema.wait_for_item(name)
        return cls(krema, windows)

    def observation(self) -> Observation:
        return (
            {w.internal_id: (w.active, w.minimized) for w in kwin.app_windows()},
            self.krema.preview_visible(),
            {w.internal_id for w in self.krema.windows() if not w.normal_window},
        )

    def wait_landed(self, before: Observation) -> None:
        # The icon flies back on a surface of its own, gone once it is in place.
        wait_until(lambda: self.observation()[2] == before[2], timeout=5, message="the dragged icon to land")


# Active sources catch accidental minimize/cycle. Background sources catch
# accidental activation by requiring the unrelated Focus window to survive.
@pytest.mark.no_krema_autostart  # it starts krema with its own config
@drag_click_action_cases
@pytest.mark.parametrize(
    ("source", "active_title"),
    [
        pytest.param(TW, "Alpha", id="grouped-active"),
        pytest.param(TW, FOCUS, id="grouped-background"),
        pytest.param("Solo", "Solo", id="solo-active"),
        pytest.param("Solo", FOCUS, id="solo-background"),
    ],
)
def test_dnd005_release_inside_outside_and_exit_reenter_preserves_window_state(
    krema: Krema, apps: TestWindows, single: int, grouped: int, source: str, active_title: str
) -> None:
    """Drag release never routes through a configured click action."""
    fixture = DragWindows.open(krema, apps, single, grouped)
    active = fixture.windows[active_title]

    for release_kind in ("inside", "outside", "exit-reenter"):
        kwin.activate(active.internal_id)
        wait_until(active.is_active, message=f"{active.title!r} active before dragging {source!r}")
        scene = Scene.capture(krema)
        krema.hover_item(source, at=scene.center(source))
        start = wait_stable(
            lambda: painted_rect(krema.screen_rect(krema.item(source)), scene.rects[source]).center,
            duration=0.3,  # hover zoom
            at_rest=krema.at_rest,
        )
        current = painted_rect(krema.screen_rect(krema.item(source)), scene.rects[source])
        assert current.contains(*start), f"zoomed hit point {start} outside current {source!r} bounds {current}"
        outside = (env.SCREEN_WIDTH // 2, 20)
        inside = (start[0] + current.width, start[1])
        dock = krema.surface_rect("dock")
        assert dock is not None and dock.contains(*start) and dock.contains(*inside), (
            f"horizontal latch path {start} -> {inside} left the actual dock surface {dock}"
        )
        if release_kind == "inside":
            legs: list[tuple[int, int] | int] = [inside, start]
        elif release_kind == "outside":
            legs = [inside, outside]
        else:
            legs = [inside, outside, start]

        before = fixture.observation()
        drag(start, legs)
        # This helper only waits for KWin's active state; it does not issue
        # activation or otherwise repair a ghost click.
        wait_focus_returned(active)
        fixture.wait_landed(before)
        assert_stays(
            fixture.observation,
            before,
            1.0,
            f"state changed after {source!r} {release_kind} drag",
        )

        if source == TW and active_title == "Alpha" and release_kind == "outside":
            # The first fresh right press after an outside drop must not
            # be swallowed by the retained drag-release click guard.
            click = krema.settled_item_center(source)
            menu = krema.open_context_menu(source)
            assert menu.pid == krema.pid and not menu.normal_window
            area = Rect(*menu.client_geometry)
            work = Rect(
                *(
                    round(v)
                    for v in kwin.evaluate(
                        "const a = workspace.clientArea(KWin.PlacementArea, workspace.activeScreen, workspace.currentDesktop);"
                        "report([a.x, a.y, a.width, a.height]);"
                    )
                )
            )
            anchor = (click[0], min(click[1], work.y + work.height - 1))
            grown = Rect(area.x - 2, area.y - 2, area.width + 4, area.height + 4)
            assert grown.contains(*anchor), f"fresh right-click menu {area} not anchored at {anchor}"
            assert area.x >= 0 and area.y >= 0
            assert area.x + area.width <= env.SCREEN_WIDTH and area.y + area.height <= env.SCREEN_HEIGHT

            inp.key("Escape")
            wait_until(
                lambda: all(w.internal_id != menu.internal_id for w in kwin.windows()),
                timeout=5,
                message="fresh right-click native menu to close on Escape",
            )
            wait_focus_returned(active)
            assert_stays(fixture.observation, before, 1.0, "fresh right-click changed state after drag")


@pytest.mark.no_krema_autostart  # it starts krema with its own config
@drag_click_action_cases
@pytest.mark.parametrize(
    ("source", "active_title"),
    [
        pytest.param(TW, "Alpha", id="grouped-active"),
        pytest.param("Solo", "Solo", id="solo-active"),
    ],
)
def test_dnd005_chord_release_order_preserves_window_state(
    krema: Krema, apps: TestWindows, single: int, grouped: int, source: str, active_title: str
) -> None:
    """A secondary press while Left is held is not a new click cycle, and
    releasing either button first must not consume the drag-release guard."""
    fixture = DragWindows.open(krema, apps, single, grouped)
    active = fixture.windows[active_title]

    # All button chains use the session's same persistent fake-input device.
    for release_order in (("right", "left"), ("left", "right")):
        kwin.activate(active.internal_id)
        wait_until(active.is_active, message=f"{active.title!r} active before the chord drag")
        scene = Scene.capture(krema)
        krema.hover_item(source, at=scene.center(source))
        start = wait_stable(
            lambda: painted_rect(krema.screen_rect(krema.item(source)), scene.rects[source]).center,
            duration=0.3,  # hover zoom
            at_rest=krema.at_rest,
        )
        current = painted_rect(krema.screen_rect(krema.item(source)), scene.rects[source])
        assert current.contains(*start), f"chord start {start} outside current {source!r} bounds {current}"
        outside = (env.SCREEN_WIDTH // 2, 20)
        inside = (start[0] + current.width, start[1])
        dock = krema.surface_rect("dock")
        assert dock is not None and dock.contains(*start) and dock.contains(*inside), (
            f"chord latch path {start} -> {inside} left the actual dock surface {dock}"
        )
        before = fixture.observation()
        held: list[str] = []
        try:
            held.append("left")
            inp.run_actions(_pointer(held_drag_actions(start, [inside])))
            wait_cursor(inside)
            krema.wait_keyboard_focus()
            inp.move_path(inp.line(inside, outside, 8), step_ms=STEP_MS)
            wait_cursor(outside)
            inp.move_path(inp.line(outside, start, 8), step_ms=STEP_MS)
            wait_cursor(start)
            inp.press("right")
            held.append("right")
            for button in release_order:
                inp.release(button)
                held.remove(button)
        finally:
            for button in reversed(held):
                inp.release(button)

        wait_focus_returned(active)
        fixture.wait_landed(before)
        assert_stays(
            fixture.observation,
            before,
            1.0,
            f"{source!r} chord release order {release_order} changed state",
        )


@pytest.mark.kremarc(kremarc(TW, TW2, KWRITE, KFIND))
def test_dnd008_drag_on_a_busy_machine_moves_the_pressed_item(krema: Krema) -> None:
    """The pointer is over a neighbor, and the time to open the menu is over,
    before krema handles any motion."""
    scene = Scene.capture(krema, [TW, TW2, KWRITE, KFIND])
    start, end = scene.rects[KFIND].center, scene.rects[TW].center
    path = inp.line(start, end, 10)
    inp.move(*start)
    inp.press("left", *start)
    try:
        time.sleep(0.1)  # krema handles the press, not yet the hold
        os.kill(krema.pid, signal.SIGSTOP)
        try:
            time.sleep(1)  # > 800 ms
            inp.move_path(path[:4], step_ms=STEP_MS)
            wait_cursor(path[3])
        finally:
            os.kill(krema.pid, signal.SIGCONT)
        krema.wait_for_item(KFIND)
        time.sleep(0.3)
        inp.move_path(path[4:], step_ms=STEP_MS)
        wait_cursor(end)
    finally:
        inp.release("left")
    wait_until(
        lambda: krema.item_names() == [KFIND, TW, TW2, KWRITE],
        message=lambda: f"{KFIND} moved to the front (have {krema.item_names()})",
    )
