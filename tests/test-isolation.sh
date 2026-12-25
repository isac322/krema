#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Every GUI test binary must refuse to start, in each of its helper modes,
# when anything around it leads out of the private session of run-with-kwin.sh.
# The "user's session" is a stand-in: sockets that do not exist.
#
# Usage: run-with-kwin.sh test-isolation.sh <test-binary>...

set -eu

host=$XDG_RUNTIME_DIR/host
failed=0

# refuses <what> <env arguments...> <test-binary> [helper mode]
refuses() {
    what=$1
    shift
    status=0
    out=$(timeout 20 env "$@" 2>&1 </dev/null) || status=$?
    case $status:$out in
    "2:Refusing to run outside the private test session"*"ctest --test-dir"*) ;;
    *)
        echo "FAILED: $what: env $* (exit $status): $out" >&2
        failed=1
        ;;
    esac
}

for bin in "$@"; do
    for mode in "" --child --startup-child --single --single-b --other --player --player2 \
        --geometry-window --control-window --stand-in-panel --maximized-window --panel-watcher; do
        refuses "started directly" -u KREMA_TEST_SESSION DBUS_SESSION_BUS_ADDRESS="unix:path=$host/bus" \
            WAYLAND_DISPLAY="$host/wayland-0" "$bin" ${mode:+"$mode"}
    done
    refuses "without the runner's mark" -u KREMA_TEST_SESSION "$bin"
    refuses "another bus" DBUS_SESSION_BUS_ADDRESS="unix:path=$host/bus" "$bin"
    refuses "no bus address" -u DBUS_SESSION_BUS_ADDRESS "$bin"
    refuses "another compositor" WAYLAND_DISPLAY="$host/wayland-0" "$bin"
    refuses "another runtime directory" XDG_RUNTIME_DIR="$host" "$bin"
    refuses "an inherited Wayland connection" WAYLAND_SOCKET=99 "$bin"
    refuses "an X server" DISPLAY=:99 "$bin"
done
exit "$failed"
