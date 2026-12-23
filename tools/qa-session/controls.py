# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Print the visible controls, scrolled out of view or not, of
Krema's settings window as JSON (see server.py).
"""

import json
import sys

import gi

gi.require_version("Atspi", "2.0")
from gi.repository import Atspi, GLib  # noqa: E402

roles = set(json.loads(sys.argv[1]))
found = []


def walk(node):
    # Items can vanish while the tree is read.
    try:
        role, states = node.get_role_name(), node.get_state_set()
        box = node.get_extents(Atspi.CoordType.WINDOW) if role in roles else None
        # Qt calls items scrolled out of view invisible, too; only hidden ones have no size.
        if box and box.width > 0 and box.height > 0:
            value = node.get_value_iface()
            found.append({
                "name": node.get_name(), "description": node.get_description() or "", "role": role,
                "value": value.get_current_value() if value else None,
                "checked": states.contains(Atspi.StateType.CHECKED),
                "focused": states.contains(Atspi.StateType.FOCUSED),
                "enabled": states.contains(Atspi.StateType.ENABLED),
                "x": box.x, "y": box.y, "w": box.width, "h": box.height,
            })  # fmt: skip
        children = [node.get_child_at_index(i) for i in range(node.get_child_count())]
    except GLib.Error:
        return
    for child in children:
        if child:
            walk(child)


Atspi.init()
desktop = Atspi.get_desktop(0)
for i in range(desktop.get_child_count()):
    app = desktop.get_child_at_index(i)
    if app and "krema" in (app.get_name() or "").lower():
        for j in range(app.get_child_count()):
            frame = app.get_child_at_index(j)
            if frame and (frame.get_name() or "").startswith("Settings"):
                walk(frame)
print(json.dumps(found))
