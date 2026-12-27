#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""org.freedesktop.portal.FileTransfer for containers without /dev/fuse, where
xdg-document-portal cannot start. Hands host paths back like the real one does
to unsandboxed applications, and once per key (autostop)."""

import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from e2e_session import require_session  # noqa: E402

# It replaces the document portal of the bus it runs on.
require_session()

from gi.repository import Gio, GLib  # noqa: E402

XML = """<node><interface name='org.freedesktop.portal.FileTransfer'>
<method name='StartTransfer'><arg type='a{sv}' direction='in'/><arg type='s' direction='out'/></method>
<method name='AddFiles'><arg type='s' direction='in'/><arg type='ah' direction='in'/><arg type='a{sv}' direction='in'/></method>
<method name='RetrieveFiles'><arg type='s' direction='in'/><arg type='a{sv}' direction='in'/><arg type='as' direction='out'/></method>
<method name='StopTransfer'><arg type='s' direction='in'/></method>
<signal name='TransferClosed'><arg type='s'/></signal>
</interface></node>"""

transfers: dict[str, list[str]] = {}
started = 0


def call(_connection, _sender, _path, _interface, method, params, invocation):
    global started
    if method == "StartTransfer":
        started += 1
        transfers[f"key{started}"] = []
        invocation.return_value(GLib.Variant("(s)", (f"key{started}",)))
        return
    key = params[0]
    if key not in transfers:
        invocation.return_dbus_error("org.freedesktop.DBus.Error.AccessDenied", "Invalid transfer")
    elif method == "AddFiles":
        fds = invocation.get_message().get_unix_fd_list()
        for i in range(fds.get_length()):
            fd = fds.get(i)
            transfers[key].append(os.readlink(f"/proc/self/fd/{fd}"))
            os.close(fd)
        invocation.return_value(None)
    elif method == "RetrieveFiles":
        invocation.return_value(GLib.Variant("(as)", (transfers.pop(key),)))
    else:
        del transfers[key]
        invocation.return_value(None)


def on_bus(connection, _name):
    connection.register_object(
        "/org/freedesktop/portal/documents", Gio.DBusNodeInfo.new_for_xml(XML).interfaces[0], call, None, None
    )


loop = GLib.MainLoop()
Gio.bus_own_name(
    Gio.BusType.SESSION,
    "org.freedesktop.portal.Documents",
    Gio.BusNameOwnerFlags.REPLACE,
    on_bus,
    lambda *_: print("ready", flush=True),
    lambda *_: loop.quit(),
)
loop.run()
