#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# The inner halves of the session launchers must refuse, before they start any
# service, unless the bus and the compositor were made by their outer half.
# The session of run-with-kwin.sh plays the user's: its bus and compositor
# work, but this script did not start them.
#
# Usage: run-with-kwin.sh test-private-session.sh

. "$(dirname "$0")/../isolated-session.sh"
set -eu

here=$(cd "$(dirname "$0")" && pwd)
host_bus=$DBUS_SESSION_BUS_ADDRESS
host_runtime=$XDG_RUNTIME_DIR
host_display=$WAYLAND_DISPLAY
failed=0

. "$here/private-session.sh"
export WAYLAND_SOCKET=99 CUSTOM_BUS=1 KWIN_PID=1
private_session_prepare
trap 'rm -rf "$KREMA_PRIVATE_SESSION_DIR"' EXIT
for name in DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY WAYLAND_SOCKET CUSTOM_BUS KWIN_PID; do
    eval "[ -z \"\${$name:-}\" ]" || { echo "FAILED: $name is still inherited" >&2; failed=1; }
done
ln -s "$host_runtime/$host_display" "$XDG_RUNTIME_DIR/wayland-0"

# What the launchers would need to get further.
state=$KREMA_PRIVATE_SESSION_DIR/state
mkdir "$state"
export KREMA_E2E_STATE="$state" KREMA_E2E_TESTS_DIR=/nonexistent KREMA_NOTIFICATION_BINARY=/bin/true
export WAYLAND_DISPLAY=wayland-0

# refuses <reason> <env arguments...>: with a bus of this script's own.
refuses() {
    reason=$1
    shift
    for launcher in "$here/entrypoint.sh" "$here/../notification/container-session.sh"; do
        status=0
        out=$(timeout 20 dbus-run-session -- env "$@" sh "$launcher" --inner 2>&1) || status=$?
        case $status:$out in
        "2:"*"Refusing to run outside the private session ($reason)"*) ;;
        *)
            echo "FAILED: $reason: $launcher (exit $status): $out" >&2
            failed=1
            ;;
        esac
        [ ! -e "$state/inner-started" ] || { echo "FAILED: $reason: $launcher went on" >&2; failed=1; }
    done
}

dbus-run-session -- sh -c '. "$1"; private_session_require' sh "$here/private-session.sh" ||
    { echo "FAILED: refused its own session" >&2; failed=1; }
refuses "no outer half" -u KREMA_PRIVATE_SESSION_DIR
refuses "no outer half" -u KREMA_PRIVATE_SESSION_PID
refuses "another bus" DBUS_SESSION_BUS_ADDRESS="$host_bus"
refuses "another bus" DBUS_SESSION_BUS_ADDRESS="unix:path=/nonexistent/bus"
refuses "no bus" -u DBUS_SESSION_BUS_ADDRESS
refuses "another runtime directory" XDG_RUNTIME_DIR="$host_runtime" WAYLAND_DISPLAY="$host_display"
refuses "another compositor" WAYLAND_DISPLAY="$host_runtime/$host_display"
refuses "another compositor" WAYLAND_DISPLAY="$host_display"
refuses "another compositor" -u WAYLAND_DISPLAY
refuses "WAYLAND_SOCKET is set" WAYLAND_SOCKET=99
exit "$failed"
