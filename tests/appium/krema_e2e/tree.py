# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""krema's accessibility tree, read inside krema's own process by a Qt plugin
(tools/krema-test-window/accessibletree.cpp) and answered in one message.

The same tree as over AT-SPI, where every node costs several D-Bus calls:
test_smoke.py compares the two. AT-SPI itself stays in use where it is what a
test is about: actions (:meth:`Element.click`), events and announcements.
"""

from __future__ import annotations

import re
import socket
import struct
import time
from pathlib import Path

import gi
from lxml import etree

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, Gio, GLib  # noqa: E402

from . import dbus  # noqa: E402
from .waits import WAIT_LIMIT  # noqa: E402

#: Where the test image installs the plugin (its parent of ``generic/``).
PLUGIN_PATH = "/usr/lib/krema-e2e"

#: Seconds until krema has to answer. It does not while it creates Settings,
#: which takes several seconds on a busy machine.
TIMEOUT = WAIT_LIMIT
#: AT-SPI's tag of each QAccessible::Role met so far, e.g. "tool_bar".
_tags: dict[int, str] = {}


class Gone(Exception):
    """The element has left krema's tree."""


class Element:
    """One node of the tree. ``found`` holds its attributes from when it was
    looked up, all from the same moment as those of the other elements of that
    lookup; everything else asks krema for the current state."""

    def __init__(self, tree: "Tree", found: etree._Element) -> None:
        self._tree = tree
        self.found = found
        #: Last part of the node's AT-SPI object path.
        self.id: str = found.get("id")

    @property
    def rect(self) -> dict[str, int]:
        return _rect(self._tree.node(self.id))

    @property
    def found_rect(self) -> dict[str, int]:
        return _rect(self.found)

    def get_attribute(self, name: str) -> str | None:
        """``name``, ``description``, ``value`` or an AT-SPI state, which is
        "true" or "false". An element that has left the tree keeps its texts
        and has no state."""
        try:
            node = self._tree.node(self.id)
        except Gone:
            if name == "value":
                raise
            return self.found.get(name) if name in ("name", "description") else "false"
        if name in ("name", "description", "value"):
            return node.get(name)
        return "true" if name in node.get("states").split(", ") else "false"

    def focus(self) -> bool:
        """Invoke the element's SetFocus action, like a screen reader: a
        Settings page then scrolls to it. False if it has none."""
        return self._tree.ask(f"focus {self.id}") == b"1"

    def click(self) -> None:
        """Invoke the element's Press or Toggle action over AT-SPI, like a
        screen reader (no pointer input)."""
        (actions,) = self._tree.at_spi(self.id, "org.a11y.atspi.Action", "GetActions", None, "(a(sss))")
        press = next(i for i, (name, _, _) in enumerate(actions) if name in ("Press", "Toggle"))
        assert self._tree.at_spi(self.id, "org.a11y.atspi.Action", "DoAction", GLib.Variant("(i)", (press,)), "(b)") == (True,)


def _rect(node: etree._Element) -> dict[str, int]:
    return {side: int(node.get(side)) for side in ("x", "y", "width", "height")}


class Tree:
    """Connection to the plugin in one krema process."""

    def __init__(self, pid: int, path: Path) -> None:
        self._pid = pid
        self._bus_name: str | None = None
        self._socket = socket.socket(socket.AF_UNIX)
        self._socket.settimeout(TIMEOUT)
        try:
            self._socket.connect(str(path))
        except OSError:
            self._socket.close()
            raise
        for role, tag in _tags.items():
            self.ask(f"role {role} {tag}")

    def close(self) -> None:
        self._socket.close()

    def ask(self, request: str) -> bytes:
        self._socket.sendall(request.encode() + b"\n")
        (size,) = struct.unpack("=I", self._receive(4))
        return self._receive(size)

    def _receive(self, size: int) -> bytes:
        data = bytearray()
        while len(data) < size:
            part = self._socket.recv(size - len(data))
            if not part:
                raise ConnectionError("krema closed its accessibility tree")
            data += part
        return bytes(data)

    def at_rest(self) -> bool:
        """Whether krema has handled all that the compositor had sent it, runs
        no animation and has no layout or frame to do."""
        return self.ask("rest") == b"1"

    def xml(self, levels: int = 0) -> bytes:
        """The tree down to ``levels`` below the application, 0 for all."""
        deadline = time.monotonic() + TIMEOUT
        while unknown := re.search(rb'<role-(\d+) id="(\d+)"', data := self.ask(f"tree {levels}")):
            try:
                self._learn_tag(int(unknown[1]), unknown[2].decode())
            except GLib.Error as error:
                # The element has left since that answer, e.g. with its window:
                # the next one is without it.
                if not dbus.is_unknown_object(error) or time.monotonic() >= deadline:
                    raise
        return data

    def at_spi(self, node_id: str, interface: str, method: str, args: GLib.Variant | None, reply: str) -> tuple:
        """Call the node over AT-SPI."""
        if self._bus_name is None:
            desktop = Atspi.get_desktop(0)
            apps = (desktop.get_child_at_index(i) for i in range(desktop.get_child_count()))
            self._bus_name = next(a for a in apps if a is not None and a.get_process_id() == self._pid).app.bus_name
        return _a11y_bus().call_sync(
            self._bus_name, f"/org/a11y/atspi/accessible/{node_id}", interface, method,
            args, GLib.VariantType(reply), Gio.DBusCallFlags.NONE, int(TIMEOUT * 1000), None).unpack()

    def watch(self, node_id: str) -> None:
        """Record the element at every frame krema draws from now on."""
        self.ask(f"watch {node_id}")

    def watched(self) -> tuple[int, list[tuple[int, etree._Element]]]:
        """What :meth:`watch` recorded, in ms since then: when krema first got
        a motion or leave of the pointer (-1: not yet), and (ms, element) of
        every frame that changed the element."""
        root = etree.fromstring(self.ask("watched"))
        return int(root.get("pointer")), [(int(frame.get("ms")), frame[0]) for frame in root]

    def _learn_tag(self, role: int, node_id: str) -> None:
        """Ask AT-SPI for the role of a node that has QAccessible role ``role``."""
        (atspi_role,) = self.at_spi(node_id, "org.a11y.atspi.Accessible", "GetRole", None, "(u)")
        _tags[role] = Atspi.role_get_name(Atspi.Role(atspi_role)).replace(" ", "_")
        self.ask(f"role {role} {_tags[role]}")

    def node(self, node_id: str) -> etree._Element:
        data = self.ask(f"node {node_id}")
        if not data:
            raise Gone(f"node {node_id} left krema's accessibility tree")
        return etree.fromstring(data)

    def find_all(self, xpath: str) -> list[Element]:
        found = etree.fromstring(self.xml(_levels(xpath))).xpath(xpath)
        return [Element(self, node) for node in found]


def _levels(xpath: str) -> int:
    """How far below the application ``xpath`` can look at most; 0 if it is not
    limited to child steps from the root."""
    steps = re.sub(r"'[^']*'|\"[^\"]*\"", "", xpath)
    if not steps.startswith("/*/") or any(step in steps for step in ("//", "::", "..")):
        return 0
    return steps.count("/") - 1 + steps.count("[")


_bus: Gio.DBusConnection | None = None


def _a11y_bus() -> Gio.DBusConnection:
    global _bus
    if _bus is None:
        address = dbus.call("org.a11y.Bus", "/org/a11y/bus", "org.a11y.Bus", "GetAddress")
        flags = Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION
        _bus = Gio.DBusConnection.new_for_address_sync(address, flags, None, None)
    return _bus
