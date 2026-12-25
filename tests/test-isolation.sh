#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Every GUI test program must refuse to start, in each of its helper modes,
# when anything around it leads out of the private session of run-with-kwin.sh.
# The "user's session" is a stand-in: sockets and directories that do not
# exist.
#
# Usage: run-with-kwin.sh test-isolation.sh <test-program>...

. "$(dirname "$0")/isolated-session.sh"
set -eu

host=$XDG_RUNTIME_DIR/host
failed=0

# refuses <reason> <env arguments...> <test-program> [helper mode]
refuses() {
    reason=$1
    shift
    status=0
    out=$(timeout 20 env "$@" 2>&1 </dev/null) || status=$?
    case $status:$out in
    "2:Refusing to run outside the private test session ($reason)"*"ctest --test-dir"*) ;;
    *)
        echo "FAILED: $reason: env $* (exit $status): $out" >&2
        failed=1
        ;;
    esac
}

for program in "$@"; do
    for mode in "" --child --startup-child --single --single-b --other --player --player2 \
        --geometry-window --control-window --stand-in-panel --maximized-window --panel-watcher; do
        refuses KREMA_TEST_SESSION -u KREMA_TEST_SESSION DBUS_SESSION_BUS_ADDRESS="unix:path=$host/bus" \
            WAYLAND_DISPLAY="$host/wayland-0" "$program" ${mode:+"$mode"}
    done
    for name in KREMA_TEST_SESSION DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY \
        XDG_RUNTIME_DIR XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; do
        refuses "$name" -u "$name" "$program"
    done
    refuses DBUS_SESSION_BUS_ADDRESS DBUS_SESSION_BUS_ADDRESS="unix:path=$host/bus" "$program"
    refuses WAYLAND_DISPLAY WAYLAND_DISPLAY="$host/wayland-0" "$program"
    refuses WAYLAND_SOCKET WAYLAND_SOCKET=99 "$program"
    refuses DISPLAY DISPLAY=:99 "$program"
    for name in XDG_RUNTIME_DIR XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; do
        refuses "$name" "$name=$host" "$program"
    done
done
exit "$failed"
