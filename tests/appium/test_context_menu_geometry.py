# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Pure geometry checks; live routing is covered by CTX-012."""

import pytest

from krema_e2e import config
from krema_e2e.krema import Rect, dock_menu_neutral_point, dock_padding_target


@pytest.mark.parametrize("spacing", [0, 4, 32, 64])
@pytest.mark.parametrize("edge", [config.EDGE_TOP, config.EDGE_BOTTOM, config.EDGE_LEFT, config.EDGE_RIGHT])
def test_target_is_inside_panel_but_outside_unzoomed_hit_span(edge, spacing):
    # Two rest delegates, 8px panel padding, and an 8px indicator strip.
    # Large spacing can extend the primary hit slot across leading padding;
    # the target must therefore be outside the secondary hit span as well.
    primary = ((768 if edge >= config.EDGE_LEFT else 1024) - (96 + spacing)) // 2
    if edge == config.EDGE_TOP:
        first, panel = Rect(primary, 8, 48, 56), Rect(primary - 8, 8, 112 + spacing, 64)
    elif edge == config.EDGE_BOTTOM:
        first, panel = Rect(primary, 704, 48, 56), Rect(primary - 8, 696, 112 + spacing, 64)
    elif edge == config.EDGE_LEFT:
        first, panel = Rect(8, primary, 56, 48), Rect(8, primary - 8, 64, 112 + spacing)
    else:
        first, panel = Rect(960, primary, 56, 48), Rect(952, primary - 8, 64, 112 + spacing)
    target = dock_padding_target(Rect(0, 0, 1024, 768), {"Edge": edge, "IconSpacing": spacing}, first)
    assert panel.contains(*target)
    assert not first.contains(*target)
    if edge <= config.EDGE_BOTTOM:
        assert target[1] < first.y or target[1] >= first.y + first.height
    else:
        assert target[0] < first.x or target[0] >= first.x + first.width


@pytest.mark.parametrize("output", [Rect(0, 0, 1024, 768), Rect(1024, 0, 1024, 768)], ids=["first-output", "second-output"])
@pytest.mark.parametrize("edge", [config.EDGE_TOP, config.EDGE_BOTTOM, config.EDGE_LEFT, config.EDGE_RIGHT])
def test_neutral_point_is_beyond_the_deepest_preview(edge, output):
    # PreviewController::applyEdgeLayout leaves 8 px (kScreenPadding) between
    # the deepest preview and the edge opposite the dock.
    x, y, width, height = output
    dock_and_preview = {
        config.EDGE_TOP: Rect(x, y, width, height - 8),
        config.EDGE_BOTTOM: Rect(x, y + 8, width, height - 8),
        config.EDGE_LEFT: Rect(x, y, width - 8, height),
        config.EDGE_RIGHT: Rect(x + 8, y, width - 8, height),
    }[edge]
    point = dock_menu_neutral_point(edge, output)
    assert output.contains(*point)
    assert not dock_and_preview.contains(*point)


def test_empty_dock_and_default_edge():
    assert dock_padding_target(Rect(0, 668, 1024, 100), {}) == (512, 736)


def test_second_output_uses_observed_rest_geometry():
    assert dock_padding_target(Rect(1024, 668, 1024, 100), {}, Rect(1486, 704, 48, 56)) == (1482, 700)


@pytest.mark.parametrize(
    "area, edge, hidden_first, visible_first",
    [
        (
            Rect(0, 648, 1024, 120),
            config.EDGE_BOTTOM,
            Rect(488, 784, 48, 56),
            Rect(488, 704, 48, 56),
        ),
        (
            Rect(0, 0, 350, 768),
            config.EDGE_LEFT,
            Rect(-72, 360, 56, 48),
            Rect(8, 360, 56, 48),
        ),
    ],
)
def test_padding_target_rejects_hidden_first_but_accepts_visible_control(
    area, edge, hidden_first, visible_first
):
    with pytest.raises(AssertionError, match="dock item|dock surface"):
        dock_padding_target(area, {"Edge": edge}, hidden_first)

    target = dock_padding_target(area, {"Edge": edge}, visible_first)
    assert area.contains(*target)
    assert not visible_first.contains(*target)
