# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Whether this process runs in the private session that entrypoint.sh started.

The suite and its helpers press keys, drive KWin and take over well-known bus
names, which would act on the user's desktop. No dependencies: helpers import
this before anything that can connect.
"""

from __future__ import annotations

import os

_SESSION = ("XDG_RUNTIME_DIR", "WAYLAND_DISPLAY", "DBUS_SESSION_BUS_ADDRESS")
_HOMES = ("XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME")

REFUSAL = (
    "Refusing to run outside the private E2E session: this would act on your desktop. "
    "Run the suite with tests/appium/run-e2e.sh or tests/distro/run-distro-e2e.sh."
)


def _matches(mark: str, names: tuple[str, ...]) -> bool:
    values = [os.environ.get(name, "") for name in names]
    return all(values) and os.environ.get(mark) == " ".join(values)


def in_session() -> bool:
    """The bus and compositor are exactly those entrypoint.sh recorded."""
    return _matches("KREMA_E2E_SESSION", _SESSION) and "WAYLAND_SOCKET" not in os.environ


def has_private_homes() -> bool:
    """The XDG directories are exactly those entrypoint.sh recorded."""
    return _matches("KREMA_E2E_HOMES", _HOMES)


def require_session() -> None:
    """End a helper script that was started any other way."""
    if not in_session():
        raise SystemExit(REFUSAL)
