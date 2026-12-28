# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""How krema_e2e.tree asks AT-SPI for the name of a role that it meets first."""

from __future__ import annotations

import pytest
from gi.repository import GLib

from krema_e2e import dbus, tree

WITH_ELEMENT = b'<application id="1"><role-43 id="7"/></application>'
WITHOUT_ELEMENT = b'<application id="1"/>'


class Answers(tree.Tree):
    """A tree with these answers of krema. ``owner`` is asked for the element's
    role, and has no such element."""

    def __init__(self, *answers: bytes, owner: str = "org.kde.KWin") -> None:
        self.answers = list(answers)
        self.owner = owner

    def ask(self, request: str) -> bytes:
        return self.answers.pop(0) if len(self.answers) > 1 else self.answers[0]

    def at_spi(self, node_id: str, interface: str, method: str, args: GLib.Variant | None, reply: str) -> tuple:
        return dbus.call(self.owner, f"/org/a11y/atspi/accessible/{node_id}", interface, method)


def test_tree_is_read_again_without_an_element_that_left() -> None:
    assert Answers(WITH_ELEMENT, WITHOUT_ELEMENT).xml() == WITHOUT_ELEMENT


def test_an_element_that_krema_keeps_without_at_spi_is_an_error(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(tree, "TIMEOUT", 0.1)
    with pytest.raises(GLib.Error, match="No such object path"):
        Answers(WITH_ELEMENT).xml()


def test_other_errors_are_not_an_element_that_left() -> None:
    with pytest.raises(GLib.Error, match="ServiceUnknown"):
        Answers(WITH_ELEMENT, WITHOUT_ELEMENT, owner="org.krema.nobody").xml()
