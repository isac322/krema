# shellcheck shell=sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Sourced by the launchers that run their second half (--inner) in a session
# made by selenium-webdriver-at-spi-run: entrypoint.sh and
# tests/notification/container-session.sh. The inner half starts services and
# drives the desktop, so it must never see the session it was started from.

# Outer half, before it starts the session: drop the inherited one, which
# selenium-webdriver-at-spi-run would reuse, and make an empty runtime
# directory, so that any Wayland socket in it belongs to the new session.
private_session_prepare() {
    unset DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY WAYLAND_SOCKET AT_SPI_BUS_ADDRESS
    unset CUSTOM_BUS KWIN_PID
    XDG_RUNTIME_DIR=$(mktemp -d /tmp/krema-session.XXXXXX)
    export XDG_RUNTIME_DIR
    export KREMA_PRIVATE_SESSION_DIR="$XDG_RUNTIME_DIR"
    export KREMA_PRIVATE_SESSION_PID=$$
}

_private_session_refuse() {
    echo "Refusing to run outside the private session ($1): this would act on your desktop." >&2
    echo "Run $0 without --inner in its container." >&2
    exit 2
}

# Inner half, before it starts anything.
private_session_require() {
    [ -n "${KREMA_PRIVATE_SESSION_DIR:-}" ] && [ -n "${KREMA_PRIVATE_SESSION_PID:-}" ] || _private_session_refuse "no outer half"
    [ -z "${WAYLAND_SOCKET:-}" ] || _private_session_refuse "WAYLAND_SOCKET is set"
    [ "${XDG_RUNTIME_DIR:-}" = "$KREMA_PRIVATE_SESSION_DIR" ] || _private_session_refuse "another runtime directory"
    case ${WAYLAND_DISPLAY:-} in
    "" | */*) _private_session_refuse "another compositor" ;;
    esac
    [ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ] || _private_session_refuse "another compositor"

    # The address of the bus is random; its daemon descends from the outer half.
    [ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ] || _private_session_refuse "no bus"
    _pid=$(dbus-send --session --print-reply=literal --reply-timeout=10000 --dest=org.freedesktop.DBus / \
        org.freedesktop.DBus.GetConnectionUnixProcessID string:org.freedesktop.DBus 2>/dev/null | awk '{ print $2 }')
    while [ "${_pid:-0}" -gt 1 ] && [ "$_pid" != "$KREMA_PRIVATE_SESSION_PID" ]; do
        _pid=$(awk '$1 == "PPid:" { print $2 }' "/proc/$_pid/status" 2>/dev/null) || _pid=0
    done
    [ "${_pid:-0}" = "$KREMA_PRIVATE_SESSION_PID" ] || _private_session_refuse "another bus"
}
