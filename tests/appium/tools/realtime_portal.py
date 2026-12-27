#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""org.freedesktop.portal.Realtime that reports the budget in argv (µs): 0 like
the real one without rtkit, more like the real one with it."""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from e2e_session import require_session  # noqa: E402

# It replaces the desktop portal of the bus it runs on.
require_session()

from gi.repository import Gio, GLib  # noqa: E402

XML = """<node><interface name='org.freedesktop.portal.Realtime'>
<method name='MakeThreadRealtimeWithPID'><arg type='t' direction='in'/><arg type='t' direction='in'/><arg type='u' direction='in'/></method>
<method name='MakeThreadHighPriorityWithPID'><arg type='t' direction='in'/><arg type='t' direction='in'/><arg type='i' direction='in'/></method>
<property name='MaxRealtimePriority' type='i' access='read'/>
<property name='MinNiceLevel' type='i' access='read'/>
<property name='RTTimeUSecMax' type='x' access='read'/>
</interface></node>"""

budget = int(sys.argv[1])
properties = {
    "MaxRealtimePriority": GLib.Variant("i", 20 if budget else 0),
    "MinNiceLevel": GLib.Variant("i", -15 if budget else 0),
    "RTTimeUSecMax": GLib.Variant("x", budget),
}


def on_bus(connection, _name):
    connection.register_object(
        "/org/freedesktop/portal/desktop",
        Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0],
        lambda *call: call[-1].return_dbus_error("org.freedesktop.DBus.Error.AccessDenied", "Not here"),
        lambda *get: properties[get[4]],
        None,
    )


loop = GLib.MainLoop()
Gio.bus_own_name(
    Gio.BusType.SESSION,
    "org.freedesktop.portal.Desktop",
    Gio.BusNameOwnerFlags.REPLACE,
    on_bus,
    lambda *_: print("ready", flush=True),
    lambda *_: loop.quit(),
)
loop.run()
