# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Scenario 03: preview popup (tests/e2e/scenarios/03-preview-popup.md).

Real pointer/keyboard input; oracles are krema's AT-SPI tree (popup, thumbnail
buttons, states, geometry), KWin (active window, window list), KWin
ScreenShot2 pixels of the live PipeWire thumbnails, and AT-SPI announcement
events for ``Accessible.announce``.
"""

from __future__ import annotations

import os
import signal
import subprocess
import sys
import time
import warnings
from pathlib import Path

import pytest
from PIL import Image
from selenium.common.exceptions import WebDriverException
from selenium.webdriver.remote.command import Command

from krema_e2e import config, env, kwin
from krema_e2e import input as inp
from krema_e2e import preview as pv
from krema_e2e.krema import PREVIEW_XPATH, Krema, Rect, has_state
from krema_e2e.shortcuts import invoke_shortcut
from krema_e2e.waits import wait_stable, wait_until
from krema_e2e.windows import TestWindow, TestWindows

APP = env.TEST_APP_NAME


def _open_group(apps: TestWindows, titles: list[str], colors: list[str | None] | None = None) -> list[TestWindow]:
    colors = colors or [None] * len(titles)
    return [apps.open(t, app_id=env.TEST_APP_ID, color=c) for t, c in zip(titles, colors)]


def _app_window_titles(app_id: str = env.TEST_APP_ID) -> set[str]:
    return {w.title for w in kwin.app_windows() if w.app_id == app_id}


def _thumb_center(krema: Krema, title: str) -> tuple[int, int]:
    return pv.screen_rect(krema, krema.wait_for(pv.thumb_xpath(title))).center


def _require_capture() -> None:
    # Hard requirement, not a skip: live thumbnails need an OpenGL KWin (DRM
    # render node); run-e2e.sh passes /dev/dri when the host has one.
    assert kwin.can_capture(), f"KWin compositing is {kwin.compositing_type()}: PipeWire thumbnails need a DRM render node"


def _assert_stays(predicate, duration: float, message: str) -> None:
    """Assert ``predicate`` holds on every poll for ``duration`` seconds."""
    deadline = time.monotonic() + duration
    while time.monotonic() < deadline:
        assert predicate(), message
        time.sleep(0.05)


def _wait_thumbnail_color(krema: Krema, title: str, matches, shot: str) -> Image.Image:
    """Wait until the thumbnail of ``title`` shows the window's solid content
    color over most of its image (the live PipeWire frame, not the icon).

    A stream whose buffers PipeWire delivered untyped never shows a frame
    (pv.UNTYPED_BUFFER_WARNING; a PipeWire/KWin negotiation race, not krema).
    Only when KPipeWire reported exactly that is the source window resized
    once, which renegotiates the stream; the live content is still required."""
    last: list[float] = []
    renegotiated = False

    def check() -> Image.Image | None:
        nonlocal renegotiated
        rect = pv.thumbnail_image_rect(pv.screen_rect(krema, krema.wait_for(pv.thumb_xpath(title))))
        image = krema.screenshot(shot)
        last[:] = [pv.dominant_fraction(image, rect, matches)]
        if last[0] > 0.6:
            return image
        if not renegotiated and pv.dropped_untyped_buffers(krema):
            warnings.warn(f"thumbnail {title!r}: KPipeWire dropped untyped buffers; renegotiating the screencast")
            pv.renegotiate_screencast(title)
            renegotiated = True
        return None

    return wait_until(
        check,
        interval=0.5,
        message=lambda: f"thumbnail {title!r} to show its live content (match fraction {last}, renegotiated: {renegotiated})",
    )


# ---------------------------------------------------------------- PREV-001


def test_prev001_hover_opens_preview_above_dock_with_live_thumbnails(krema: Krema, apps: TestWindows) -> None:
    _require_capture()
    _open_group(apps, ["Red", "Blue"], ["red", "blue"])
    krema.wait_for_item(APP)
    krema.move_away()
    assert not krema.preview_visible()

    popup = pv.open_by_hover(krema, APP)

    assert popup.get_attribute("name") == f"Preview for {APP}"
    assert has_state(popup, "showing") and has_state(popup, "visible")
    wait_until(lambda: sorted(pv.thumb_titles(krema)) == ["Blue", "Red"], message="one thumbnail per window")
    for title in ("Red", "Blue"):
        assert krema.find(pv.close_xpath(title)) is not None, f"close button of {title!r}"
        assert krema.find(f"{pv.thumb_xpath(title)}/label").get_attribute("name") == title

    # Above the (bottom) dock, horizontally over the hovered item, right where
    # the dock surface (panel bar + zoom headroom) ends: no gap in between, in
    # the default AlwaysVisible mode too, where the dock reserves its panel
    # bar as exclusive zone.
    popup_rect = pv.screen_rect(krema, popup)
    item = krema.screen_rect(krema.item(APP))
    assert popup_rect.y + popup_rect.height <= item.y, f"popup {popup_rect} not above item {item}"
    assert popup_rect.x <= item.center[0] <= popup_rect.x + popup_rect.width
    dock = krema.surface_rect("dock")
    assert abs(dock.y - (popup_rect.y + popup_rect.height)) <= 8, f"popup {popup_rect} detached from the dock surface {dock}"

    # Live PipeWire thumbnails: each shows its own window's content color.
    image = _wait_thumbnail_color(krema, "Red", pv.is_red, "prev001-red")
    blue_rect = pv.thumbnail_image_rect(pv.screen_rect(krema, krema.find(pv.thumb_xpath("Blue"))))
    image = _wait_thumbnail_color(krema, "Blue", pv.is_blue, "prev001-blue")
    red_rect = pv.thumbnail_image_rect(pv.screen_rect(krema, krema.find(pv.thumb_xpath("Red"))))
    assert pv.dominant_fraction(image, red_rect, pv.is_red) > 0.6
    assert pv.dominant_fraction(image, blue_rect, pv.is_red) < 0.05, "Blue thumbnail shows the red window"


# ---------------------------------------------------------------- PREV-002


def test_prev002_grouped_app_shows_one_thumbnail_per_window_in_a_row(krema: Krema, apps: TestWindows) -> None:
    _open_group(apps, ["Alpha", "Beta", "Gamma"])
    krema.wait_for_item(APP)
    krema.move_away()

    pv.open_by_hover(krema, APP)

    windows = _app_window_titles()
    assert windows == {"Alpha", "Beta", "Gamma"}
    wait_until(lambda: len(krema.thumbnails()) == len(windows), message="thumbnail count == window count")
    assert set(pv.thumb_titles(krema)) == windows
    # Each is a read of its own, and the popup slides in.
    rects = wait_stable(lambda: sorted((Rect.of(krema.find(pv.thumb_xpath(t))) for t in windows), key=lambda r: r.x), at_rest=krema.at_rest)
    assert len({r.y for r in rects}) == 1, f"thumbnails not in one row: {rects}"
    for left, right in zip(rects, rects[1:]):
        assert left.x + left.width <= right.x, f"thumbnails overlap: {rects}"


# ---------------------------------------------------------------- PREV-003


def test_prev003_clicking_a_thumbnail_activates_that_window(krema: Krema, apps: TestWindows) -> None:
    alpha, beta, gamma = _open_group(apps, ["Alpha", "Beta", "Gamma"])
    krema.wait_for_item(APP)
    wait_until(gamma.is_active, message="newest window to be active")
    krema.move_away()

    popup = pv.open_by_hover(krema, APP)
    wait_until(lambda: len(pv.thumb_titles(krema)) == 3, message="three thumbnails")
    second = pv.thumb_titles(krema)[1]
    target = {"Alpha": alpha, "Beta": beta, "Gamma": gamma}[second]
    assert not target.is_active()

    pv.wait_on_screen(krema, popup)
    pv.glide_into(krema, _thumb_center(krema, second))
    assert krema.preview_visible(), "preview closed while moving the pointer into it"
    inp.click()

    active = wait_until(
        lambda: (w := kwin.active_window()) is not None and w.pid == target.pid and w,
        message=lambda: f"{second!r} to become active (active: {kwin.active_window()})",
    )
    assert active.title == second
    wait_until(lambda: not krema.preview_visible(), message="preview to close after activation")
    popup = krema.preview_popup()
    assert Rect.of(popup)[2:] == (0, 0)


# ---------------------------------------------------------------- PREV-004


def test_prev004_close_button_closes_that_window(krema: Krema, apps: TestWindows) -> None:
    _open_group(apps, ["Alpha", "Beta", "Gamma"])
    krema.wait_for_item(APP)
    krema.move_away()
    popup = pv.open_by_hover(krema, APP)
    wait_until(lambda: len(krema.thumbnails()) == 3, message="three thumbnails")

    pv.wait_on_screen(krema, popup)
    pv.glide_to_close_button(krema, "Beta")
    assert krema.preview_visible(), "preview closed while moving the pointer into it"
    inp.click()

    wait_until(lambda: _app_window_titles() == {"Alpha", "Gamma"}, message=lambda: f"Beta to close (windows: {_app_window_titles()})")
    wait_until(lambda: sorted(pv.thumb_titles(krema)) == ["Alpha", "Gamma"], message=lambda: f"Beta thumbnail removed ({pv.thumb_titles(krema)})")
    assert krema.preview_visible(), "preview must stay open while windows remain"


def test_prev004_delete_key_closes_focused_thumbnail_window(krema: Krema, apps: TestWindows) -> None:
    _open_group(apps, ["Alpha", "Beta", "Gamma"])
    krema.wait_for_item(APP)
    krema.move_away()

    invoke_shortcut("focus-dock")
    wait_until(lambda: krema.focused_item() == APP, message="dock item focused")
    krema.wait_keyboard_focus()
    inp.key("Up")  # bottom dock: Up opens the preview in keyboard mode
    wait_until(krema.preview_visible, message="preview to open from the keyboard")
    wait_until(lambda: len(krema.thumbnails()) == 3, message="three thumbnails")
    inp.key("Right")

    def focused_thumb() -> str | None:
        el = krema.find(f"{pv.THUMB_XPATH}[contains(@states, 'focused')]/label")
        return el.get_attribute("name") if el is not None else None

    ordered = pv.thumb_titles(krema)
    wait_until(lambda: focused_thumb() == ordered[1], message=lambda: f"second thumbnail focused (focused: {focused_thumb()})")

    # The focus stays on its window when another one closes.
    apps.close(next(w for w in apps.open_windows if w.title == ordered[0]))
    wait_until(lambda: len(krema.thumbnails()) == 2, message="two thumbnails")
    assert focused_thumb() == ordered[1]
    inp.key("Delete")

    remaining = {ordered[2]}
    wait_until(lambda: _app_window_titles() == remaining, message=lambda: f"{ordered[1]!r} to close (windows: {_app_window_titles()})")
    wait_until(lambda: set(pv.thumb_titles(krema)) == remaining, message=lambda: f"thumbnail removed ({pv.thumb_titles(krema)})")
    assert krema.preview_visible(), "preview must stay open while windows remain"


@pytest.mark.kremarc({"PinnedLaunchers": [config.launcher(env.TEST_APP_ID)]})
def test_prev004_closing_last_window_closes_preview_and_returns_to_dock(krema: Krema, apps: TestWindows) -> None:
    apps.open("Solo", app_id=env.TEST_APP_ID)
    wait_until(lambda: len(krema.items()) == 1 and krema.item_names() != [APP], message=lambda: f"launcher to show the window ({krema.item_names()})")
    krema.move_away()

    invoke_shortcut("focus-dock")
    wait_until(krema.focused_item, message="dock item focused")
    krema.wait_keyboard_focus()
    inp.key("Up")
    wait_until(krema.preview_visible, message="preview to open from the keyboard")
    wait_until(lambda: pv.thumb_titles(krema) == ["Solo"], message="one thumbnail")
    inp.key("Delete")

    wait_until(lambda: "Solo" not in _app_window_titles(), message="Solo to close")
    wait_until(lambda: not krema.preview_visible(), message="preview to close when no windows remain")
    assert krema.focused_item() == APP, f"keyboard focus not back on the dock item ({krema.item_names()})"


# ---------------------------------------------------------------- PREV-005


def test_prev005_preview_closes_when_pointer_leaves(krema: Krema, apps: TestWindows) -> None:
    _open_group(apps, ["Alpha", "Beta"])
    krema.wait_for_item(APP)
    krema.move_away()
    popup = pv.open_by_hover(krema, APP)
    pv.wait_on_screen(krema, popup)
    pv.glide_into(krema, _thumb_center(krema, pv.thumb_titles(krema)[0]))
    assert krema.preview_visible()

    inp.move(env.SCREEN_WIDTH // 2, 300)  # outside dock and preview input area

    wait_until(lambda: not krema.preview_visible(), message="preview to close after the pointer left")
    popup = krema.preview_popup()
    assert popup is not None, "popup element must stay in the AT-SPI tree"
    assert Rect.of(popup)[2:] == (0, 0)
    assert not has_state(popup, "showing")


@pytest.mark.kremarc({"PinnedLaunchers": [], "PreviewHideDelay": 1500})
def test_prev005_close_on_leave_is_delayed(krema: Krema, apps: TestWindows) -> None:
    _open_group(apps, ["Alpha", "Beta"])
    krema.wait_for_item(APP)
    krema.move_away()
    popup = pv.open_by_hover(krema, APP)
    pv.wait_on_screen(krema, popup)
    pv.glide_into(krema, _thumb_center(krema, pv.thumb_titles(krema)[0]))

    krema.at_rest()  # answers after the glide
    krema.watch(popup)
    inp.move(env.SCREEN_WIDTH // 2, 300)
    # PreviewController's hide timer is a default (Qt::CoarseTimer) QTimer,
    # which may fire up to 5% early: 1500 ms can elapse as 1425 ms.
    elapsed = pv.closed_after(krema)
    assert elapsed >= 1.5 * 0.95, f"preview closed {elapsed:.3f}s after leaving, before the 1.5 s hide delay"


@pytest.mark.kremarc({"PinnedLaunchers": [], "PreviewHoverDelay": 2000})
def test_prev005_preview_stays_closed_when_a_task_row_appears_while_leaving(krema: Krema, apps: TestWindows) -> None:
    """The pointer leaves the dock through the open preview while a new task
    row makes the dock re-centre. The dock must not hit-test its last pointer
    position again as the icons move: that re-hovered the item and, one
    PreviewHoverDelay later, reopened its preview with the pointer far from
    the dock, where nothing closes it any more."""
    apps.open("Alpha", app_id=env.TEST_APP_ID)
    krema.wait_for_item("Alpha")
    krema.move_away()
    popup = pv.open_by_hover(krema, "Alpha")
    # Only a popup on screen takes the pointer (see pv.wait_on_screen).
    pv.wait_on_screen(krema, popup)

    # A fast flick from the item onto the preview: the first motion event
    # already lands on the preview, so the dock's last pointer position is
    # the zoomed item's centre (a glide would leave the dock from above the
    # icon, where the hit test finds nothing). The second event is motion
    # inside the preview, which its HoverHandler needs to see the pointer.
    x, y = pv.screen_rect(krema, popup).center
    inp.move_path([(x, y), (x + 4, y)], step_ms=20)
    # Past the 200 ms hide delay the dock started on leave: the preview holds
    # the pointer.
    _assert_stays(krema.preview_visible, 0.5, "preview closed with the pointer resting on it")

    # Beta's new task row re-centres the dock under the stale position; the
    # pointer then leaves the preview well within PreviewHoverDelay.
    apps.open("Beta", app_id=env.TEST_APP2_ID)
    krema.wait_for_item("Beta")
    inp.move(env.SCREEN_WIDTH // 2, 20)  # outside dock and preview input area
    wait_until(lambda: not krema.preview_visible(), message="preview to close after the pointer left")

    # Longer than PreviewHoverDelay (2 s) since Beta's row appeared.
    _assert_stays(lambda: not krema.preview_visible(), 3.0, "preview reopened with the pointer away from the dock")


# ---------------------------------------------------------------- QA-PREV-01


@pytest.mark.kremarc({"PinnedLaunchers": [], "PreviewHideDelay": 200})
def test_qa_prev01_atspi_visible_popup_accepts_fast_pointer_entry(krema: Krema, apps: TestWindows) -> None:
    """QA-PREV-01: enter at AT-SPI visibility without waiting for pixels."""
    _open_group(apps, ["Alpha", "Beta"])
    krema.wait_for_item(APP)
    krema.move_away()

    # How fast the pointer gets there depends on the machine, and so does the
    # time to the popup's first frame. tests/kwin/test_preview_setting.cpp holds
    # that frame back, so there the pointer always comes first.
    for attempt in range(3):
        rect, elapsed = pv.fast_pointer_entry(krema, APP)
        detail = f"attempt {attempt + 1}: popup {rect}, entry after {elapsed:.3f}s"
        _assert_stays(
            krema.preview_visible,
            0.5,
            f"{detail}: preview closed after fast pointer entry",
        )
        krema.move_away()


# ---------------------------------------------------------------- PREV-006


def test_prev006_single_window_preview(krema: Krema, apps: TestWindows) -> None:
    _require_capture()
    solo = apps.open("Solo", app_id=env.TEST_APP_ID, color="#00c000")
    apps.open("Other", app_id=env.TEST_APP2_ID)
    krema.wait_for_item("Solo")
    wait_until(lambda: not solo.is_active(), message="another window to be active")
    krema.move_away()

    popup = pv.open_by_hover(krema, "Solo")

    assert popup.get_attribute("name") == f"Preview for {APP}"
    wait_until(lambda: len(krema.thumbnails()) == 1, message="exactly one thumbnail")
    assert pv.thumb_titles(krema) == ["Solo"]
    assert krema.find(pv.close_xpath("Solo")) is not None
    _wait_thumbnail_color(krema, "Solo", pv.is_green, "prev006")

    pv.glide_into(krema, _thumb_center(krema, "Solo"))
    inp.click()
    wait_until(solo.is_active, message=lambda: f"Solo to become active (active: {kwin.active_window()})")
    wait_until(lambda: not krema.preview_visible(), message="preview to close after activation")


# ---------------------------------------------------------------- PREV-007


def test_prev007_opening_preview_announces_window_count(krema: Krema, apps: TestWindows) -> None:
    announcements = pv.Announcements()
    try:
        _open_group(apps, ["Alpha", "Beta"])
        krema.wait_for_item(APP)
        krema.move_away()
        announcements.clear()

        pv.open_by_hover(krema, APP)

        expected = f"Preview for {APP}, 2 windows"
        wait_until(lambda: expected in announcements.messages(), message=lambda: f"announcement {expected!r} (got {announcements.messages()})")
    finally:
        announcements.close()


# --------------------------------------------------------------- PREV-008/009
def _configure_explicit_preview(krema: Krema, hide_delay: int = 200, max_zoom: float | None = None) -> None:
    """Use GroupedWindowClickAction=1 while keeping hover previews opt-in."""
    settings = {
        "PinnedLaunchers": [],
        "PreviewEnabled": False,
        "PreviewHideDelay": hide_delay,
        "SingleWindowClickAction": 0,
        "GroupedWindowClickAction": 1,
    }
    if max_zoom is not None:
        settings["MaxZoomFactor"] = max_zoom
    krema.write_config(settings)
    krema.restart()
    wait_until(
        lambda: krema.read_config().get("General", {}).get("GroupedWindowClickAction") == "1",
        message="explicit group-preview policy persisted",
    )


@pytest.mark.no_krema_autostart  # it starts krema with its own config
def test_prev008_explicit_group_click_shows_all_thumbnails_and_selected_child_closes(
    krema: Krema, apps: TestWindows
) -> None:
    """Group action 1 is a popup action: it does not activate the group."""
    _require_capture()
    _configure_explicit_preview(krema)
    alpha, beta, gamma = _open_group(apps, ["Alpha", "Beta", "Gamma"], ["#d02020", "#2020d0", "#20a020"])
    krema.wait_for_item(APP)
    for child in (beta, gamma):
        kwin.set_minimized(child.internal_id, True)
    wait_until(
        lambda: all((w := child.refresh()) is not None and w.minimized for child in (beta, gamma)),
        message="unselected children to be minimized before explicit preview",
    )
    kwin.activate(alpha.internal_id)
    wait_until(alpha.is_active, message="first grouped child to become active")
    krema.move_away(close_preview=False)

    krema.click_item(APP)
    wait_until(krema.preview_visible, message="explicit group click to show its popup")
    popup = krema.preview_popup()
    assert popup is not None and has_state(popup, "showing")
    wait_until(lambda: set(pv.thumb_titles(krema)) == {"Alpha", "Beta", "Gamma"}, message="all grouped thumbnails")
    pv.wait_on_screen(krema, popup)
    _wait_thumbnail_color(krema, "Alpha", pv.is_red, "prev008-explicit-alpha")
    assert alpha.is_active(), "showing the popup must not activate a different child"

    # Repeated explicit clicks are idempotent: one visible popup with the same
    # thumbnail set, rather than a second popup or an activation.
    krema.click_item(APP)
    wait_until(krema.preview_visible, message="repeated explicit click to keep popup visible")
    assert set(pv.thumb_titles(krema)) == {"Alpha", "Beta", "Gamma"}
    assert alpha.is_active()

    pv.glide_into(krema, _thumb_center(krema, "Beta"))
    inp.click()
    wait_until(
        lambda: (w := beta.refresh()) is not None and w.active and not w.minimized,
        message=lambda: f"selected minimized child Beta to restore and activate (active: {kwin.active_window()})",
    )
    wait_until(lambda: not krema.preview_visible(), message="selected thumbnail to close popup")
    assert (w := gamma.refresh()) is not None and w.minimized, "unselected minimized child must remain minimized"


@pytest.mark.no_krema_autostart  # it starts krema with its own config
def test_prev009_explicit_group_pending_hide_retargets_after_reenter(
    krema: Krema, apps: TestWindows
) -> None:
    """An explicit second-group click cancels a pending first-group hide."""
    _require_capture()
    # Longer than any wait: the popup is certain to be open when the pointer
    # reaches the second group. The end of the test uses a delay that passes.
    _configure_explicit_preview(krema, hide_delay=600_000, max_zoom=1.0)
    _open_group(apps, ["Alpha", "Beta"])
    other = apps.open("Other A", app_id=env.TEST_APP2_ID)
    apps.open("Other B", app_id=env.TEST_APP2_ID)
    krema.wait_for_item(APP)
    krema.wait_for_item(env.TEST_APP2_NAME)
    krema.move_away(close_preview=False)
    krema.click_item(APP)
    wait_until(krema.preview_visible, message="explicit first-group popup to show")
    wait_until(lambda: set(pv.thumb_titles(krema)) == {"Alpha", "Beta"}, message="first-group thumbnails")
    pv.wait_on_screen(krema, krema.preview_popup())

    # Re-enter along the bottom edge, below the preview surface.
    def reenter() -> None:
        target_x, target_y = krema.item_center(env.TEST_APP2_NAME)
        edge_y = env.SCREEN_HEIGHT - 1
        inp.move_path(
            [
                *inp.line((env.SCREEN_WIDTH // 2, edge_y), (target_x, edge_y), 3),
                *inp.line((target_x, edge_y), (target_x, target_y), 3),
            ],
            step_ms=40,
        )

    reenter()
    krema.at_rest()  # answers after the last motion
    assert krema.preview_visible(), "first popup closed before the configured hide delay"
    assert set(pv.thumb_titles(krema)) == {"Alpha", "Beta"}, "hover disabled must not retarget the popup"
    inp.click()
    wait_until(
        lambda: krema.preview_visible() and set(pv.thumb_titles(krema)) == {"Other A", "Other B"},
        message="explicit click to retarget the second group",
    )

    # The same with a hide that would come. Only a click before it tells
    # something: again, if the machine stalled and the popup closed first.
    _configure_explicit_preview(krema, hide_delay=1000, max_zoom=1.0)
    krema.wait_for_item(APP)
    krema.wait_for_item(env.TEST_APP2_NAME)

    def clicked_before_hide() -> bool:
        krema.move_away()
        krema.click_item(APP)
        wait_until(lambda: set(pv.thumb_titles(krema)) == {"Alpha", "Beta"}, message="first-group thumbnails after the restart")
        popup = krema.preview_popup()
        assert popup is not None
        pv.wait_on_screen(krema, popup)
        krema.watch(popup)
        reenter()
        inp.click()
        krema.at_rest()  # answers after the click
        return all(f.showing for f in krema.frames())

    wait_until(clicked_before_hide, message="a click on the second group before the first popup hides")
    wait_until(
        lambda: krema.preview_visible() and set(pv.thumb_titles(krema)) == {"Other A", "Other B"},
        message="explicit click to retarget the second group",
    )
    _assert_stays(
        lambda: krema.preview_visible() and set(pv.thumb_titles(krema)) == {"Other A", "Other B"},
        1.2,
        "pending first-group hide dismissed or retargeted the second-group popup",
    )
    assert all(f.showing for f in krema.frames()), f"pending first-group hide closed the popup: {krema.frames()}"
    pv.wait_on_screen(krema, krema.preview_popup())
    pv.glide_into(krema, _thumb_center(krema, "Other A"))
    inp.click()
    wait_until(other.is_active, message="retargeted second-group thumbnail to activate its child")
    wait_until(lambda: not krema.preview_visible(), message="retargeted selection to close popup")


# ---------------------------------------------------------------- ICON-008


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_icon008_preview_without_frames_preserves_raw_artwork(
    krema: Krema, apps: TestWindows, monkeypatch: pytest.MonkeyPatch
) -> None:
    """ICON-008: absolute-path desktop artwork stands in while no frame arrives."""
    _require_capture()
    # Krema cannot reach PipeWire, so no preview ever gets a frame.
    monkeypatch.setenv("PIPEWIRE_REMOTE", "krema-e2e-no-pipewire")
    krema.restart()

    # The desktop entry and its absolute Icon path are installed before KWin
    # starts, so TaskManager resolves the fixture through desktop metadata.
    app_id = "org.krema.icon008"
    icon_path = Path("/usr/share/krema-test-window/icon-raw-quadrants.svg")
    assert icon_path.is_file(), (
        f"ICON-008 static icon fixture is missing: {icon_path}; "
        "install the test-window fixture before starting the session"
    )
    title = "ICON-008 raw preview fixture"
    # Generate the expected artwork independently of the installed SVG,
    # icon provider, and dock rendering.
    artwork = Image.new("RGB", (96, 96))
    artwork.paste((240, 24, 240), (0, 0, 48, 48))
    artwork.paste((24, 240, 240), (48, 0, 96, 48))
    artwork.paste((240, 240, 24), (0, 48, 48, 96))
    artwork.paste((24, 240, 24), (48, 48, 96, 96))
    artwork.save(env.artifact_path(f"{krema.name}/icon008-expected.png"))

    window = apps.open(title, app_id=app_id, color="#202020")
    krema.wait_for_item(title)
    krema.move_away()
    # Minimize before creating the preview, so no previously captured live
    # frame can masquerade as fallback artwork.
    kwin.set_minimized(window.internal_id, True)
    wait_until(
        lambda: (state := window.refresh()) is not None and state.minimized,
        message="ICON-008 fixture to be minimized in KWin before opening its preview",
    )
    pv.open_by_hover(krema, title)
    wait_until(
        lambda: (thumb := krema.find(pv.thumb_xpath(title))) is not None
        and "Minimized" in thumb.get_attribute("name"),
        message="ICON-008 preview to acknowledge the minimized window",
    )

    # Channel differences tolerate the minimized overlay's uniform tint and
    # opacity. Require all four colors in their original spatial arrangement,
    # not just nonempty pixels or a screenshot matching the dock's own icon.
    signatures = {
        "magenta": lambda r, g, b: r - g > 60 and b - g > 60 and abs(r - b) < 40,
        "cyan": lambda r, g, b: g - r > 60 and b - r > 60 and abs(g - b) < 40,
        "yellow": lambda r, g, b: r - b > 60 and g - b > 60 and abs(r - g) < 40,
        "green": lambda r, g, b: g - r > 60 and g - b > 60 and abs(r - b) < 40,
    }
    observed: dict[str, object] = {}

    def contains_fixture() -> bool:
        thumb = krema.wait_for(pv.thumb_xpath(title))
        rect = pv.thumbnail_image_rect(pv.screen_rect(krema, thumb))
        image = krema.screenshot("icon008-preview-fallback")
        crop = image.convert("RGB").crop((rect.x, rect.y, rect.x + rect.width, rect.y + rect.height))
        crop.save(env.artifact_path(f"{krema.name}/icon008-preview-fallback-crop.png"))
        pixels = list(crop.getdata())
        samples = {
            name: [(i % crop.width, i // crop.width) for i, pixel in enumerate(pixels) if matches(*pixel)]
            for name, matches in signatures.items()
        }
        counts = {name: len(points) for name, points in samples.items()}
        observed.update(crop_size=crop.size, quadrant_pixels=counts, thumbnail_name=thumb.get_attribute("name"))
        if not all(count > crop.width * crop.height * 0.02 for count in counts.values()):
            return False
        centers = {
            name: (sum(x for x, _ in points) / len(points), sum(y for _, y in points) / len(points))
            for name, points in samples.items()
        }
        observed["quadrant_centers"] = centers
        magenta, cyan, yellow, green = (centers[name] for name in ("magenta", "cyan", "yellow", "green"))
        return (
            max(counts.values()) < min(counts.values()) * 2
            and magenta[0] + 6 < cyan[0]
            and yellow[0] + 6 < green[0]
            and magenta[1] + 6 < yellow[1]
            and cyan[1] + 6 < green[1]
        )

    wait_until(
        contains_fixture,
        interval=0.5,
        message=lambda: (
            "ICON-008 blocked: the minimized preview does not show the static SVG's four-quadrant signature. "
            "The preinstalled desktop entry's absolute Icon path may not resolve through TaskManager, "
            "or preview raw fallback rendering is failing; generic placeholder pixels are not accepted. "
            f"Observed screenshot crop: {observed}; compare icon008-expected.png, "
            "icon008-preview-fallback.png and icon008-preview-fallback-crop.png"
        ),
    )


# ---------------------------------------------------------------- PREV-013


@pytest.mark.kremarc({"PinnedLaunchers": []})
def test_prev013_window_minimized_before_the_preview_shows_its_content(krema: Krema, apps: TestWindows) -> None:
    """PREV-013: KWin renders a minimized window for the preview, which leaves it minimized."""
    _require_capture()
    window = apps.open("Blue", color="blue")
    krema.wait_for_item("Blue")
    krema.move_away()
    # Minimize before the first preview, so the frame cannot be an older one.
    kwin.set_minimized(window.internal_id, True)
    wait_until(
        lambda: (state := window.refresh()) is not None and state.minimized,
        message="window minimized before its preview opens",
    )
    pv.open_by_hover(krema, "Blue")

    _wait_thumbnail_color(krema, "Blue", pv.is_blue, "prev013-minimized")
    state = window.refresh()
    assert state is not None and state.minimized, "the preview must not restore the window"


# ---------------------------------------------------------------- QA-PREV-02


#: Offset into the popup for the element-origin pointer move, from its top-left corner.
ORIGIN_OFFSET = 10
#: W3C WebDriver web element reference key.
W3C_ELEMENT_KEY = "element-6066-11e4-a52e-4f735466cecf"


@pytest.mark.parametrize("consumer", ["rect", "element-origin"])
def test_qa_prev02_popup_geometry_after_a_hidden_first_read(krema: Krema, apps: TestWindows, consumer: str) -> None:
    """QA-PREV-02: the shown popup reports geometry after an earlier read while hidden.

    Qt can omit the Component interface from the hidden 0x0 popup. A first
    geometry read in that state can leave the webdriver's libatspi object with
    an interface list that lacks Component; once shown, the same element must
    still serve GET rect and act as a W3C pointer origin
    (tools/component-interface-cache.patch)."""
    _open_group(apps, ["Alpha", "Beta"])
    krema.wait_for_item(APP)
    krema.move_away()
    popup = next(iter(krema.driver.find_elements("xpath", PREVIEW_XPATH)), None)
    assert popup is not None, "popup element must exist before its first show"
    assert not has_state(popup, "showing")
    # Setup, not an oracle: the first geometry read of the hidden popup. The
    # provider may answer with empty bounds or an error (no Component).
    try:
        Rect.of(popup)
    except WebDriverException:
        pass

    krema.hover_item(APP)
    wait_until(lambda: has_state(popup, "showing"), message="preview popup to show on hover")
    wait_until(lambda: len(krema.thumbnails()) == 2, message="two thumbnails")
    surface = wait_stable(lambda: krema.surface_rect("preview"), duration=0.3, at_rest=krema.at_rest)
    assert surface is not None, f"preview surface in KWin: {krema.windows()}"

    if consumer == "element-origin":
        # The W3C Actions call that Selenium's ActionBuilder.perform() makes.
        # On Wayland the webdriver resolves an element origin to the popup's
        # surface-local position; the offset adds the surface's screen origin.
        move = {
            "type": "pointerMove",
            "duration": 0,
            "origin": {W3C_ELEMENT_KEY: popup.id},
            "x": surface.x + ORIGIN_OFFSET,
            "y": surface.y + ORIGIN_OFFSET,
        }
        pointer = {"type": "pointer", "id": "element-origin", "parameters": {"pointerType": "mouse"}, "actions": [move]}
        krema.driver.execute(Command.W3C_ACTIONS, {"actions": [pointer]})

    local = Rect.of(popup)
    shown = Rect(surface.x + local.x, surface.y + local.y, local.width, local.height)
    assert local.width > 0 and local.height > 0, f"shown popup rect {local}"
    assert (
        local.x >= 0 and local.y >= 0
        and local.x + local.width <= surface.width and local.y + local.height <= surface.height
    ), f"popup {shown} outside the preview surface {surface}"
    if consumer == "element-origin":
        target = (shown.x + ORIGIN_OFFSET, shown.y + ORIGIN_OFFSET)
        assert shown.contains(*target), f"origin offset {ORIGIN_OFFSET} outside popup {shown}"
        wait_until(lambda: kwin.cursor_pos() == target,
                   message=lambda: f"pointer at {target} in popup {shown} (cursor {kwin.cursor_pos()})")
    krema.screenshot(f"qa-prev02-{consumer}-shown")

    krema.move_away()
    assert Rect.of(popup)[2:] == (0, 0)
    assert not has_state(popup, "showing")


# ---------------------------------------------------------------- PREV-018


@pytest.mark.no_krema_autostart
@pytest.mark.parametrize("budget", [0, 200000])
def test_prev018_preview_leaves_a_realtime_limit_to_live_with(
    krema: Krema, apps: TestWindows, monkeypatch: pytest.MonkeyPatch, budget: int
) -> None:
    """PipeWire takes the portal's budget as the limit of the whole process, and at 0 the kernel kills it."""
    _require_capture()
    monkeypatch.delenv("DISABLE_RTKIT", raising=False)
    tool = Path(__file__).parent / "tools/realtime_portal.py"
    with subprocess.Popen([sys.executable, str(tool), str(budget)], stdout=subprocess.PIPE, text=True) as portal:
        try:
            assert portal.stdout.readline() == "ready\n"
            krema.start()
            apps.open("Red", color="red")
            krema.wait_for_item("Red")
            pv.open_by_hover(krema, "Red")
            _wait_thumbnail_color(krema, "Red", pv.is_red, "prev018")

            limits = Path(f"/proc/{krema.process.pid}/limits")
            hard = wait_stable(
                lambda: next(line.split()[4] for line in limits.open() if line.startswith("Max realtime timeout"))
            )
            assert hard != "0"

            # A launched application may use realtime threads wherever there is a budget.
            before = {w.pid for w in kwin.app_windows()}
            krema.click_item("Red", button="middle")
            launched = wait_until(
                lambda: next((w for w in kwin.app_windows() if w.app_id == env.TEST_APP_ID and w.pid not in before), None), message="window of the new instance"
            )
            environment = Path(f"/proc/{launched.pid}/environ").read_bytes().split(b"\0")
            os.kill(launched.pid, signal.SIGTERM)
            assert (b"DISABLE_RTKIT=1" in environment) == (budget == 0)
        finally:
            portal.terminate()
