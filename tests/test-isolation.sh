#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Every GUI test program must refuse to start, in each of its helper modes,
# when anything around it leads out of the private session of run-with-kwin.sh.
# The "user's session" is a stand-in: sockets and directories that do not
# exist.
#
# Usage: run-with-kwin.sh test-isolation.sh <manystarts library> <test-program>...

. "$(dirname "$0")/isolated-session.sh"
set -eu

library=$1
shift
host=$XDG_RUNTIME_DIR/host
starts=$(mktemp -d)
trap 'rm -rf "$starts"' EXIT
tab=$(printf '\t')
failed=0

# refuses <reason> <helper mode, or -> <NAME=value to set, or NAME to unset>...
# Adds a start of every program, and what it must report as wrong.
refuses() {
    echo "$1" >>"$starts/reasons"
    shift
    start=$1${tab}KREMA_TEST_SESSION=$KREMA_TEST_SESSION
    shift
    for change in "$@"; do
        start=$start$tab$change
    done
    echo "$start" >>"$starts/list"
}

for mode in - --child --startup-child --single --single-b --other --player --player2 \
    --geometry-window --control-window --stand-in-panel --maximized-window --panel-watcher; do
    refuses KREMA_TEST_SESSION "$mode" KREMA_TEST_SESSION DBUS_SESSION_BUS_ADDRESS="unix:path=$host/bus" \
        WAYLAND_DISPLAY="$host/wayland-0"
done
for name in KREMA_TEST_SESSION DBUS_SESSION_BUS_ADDRESS WAYLAND_DISPLAY \
    XDG_RUNTIME_DIR XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; do
    refuses "$name" - "$name"
done
refuses DBUS_SESSION_BUS_ADDRESS - DBUS_SESSION_BUS_ADDRESS="unix:path=$host/bus"
refuses WAYLAND_DISPLAY - WAYLAND_DISPLAY="$host/wayland-0"
refuses WAYLAND_SOCKET - WAYLAND_SOCKET=99
refuses DISPLAY - DISPLAY=:99
for name in XDG_RUNTIME_DIR XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_STATE_HOME; do
    refuses "$name" - "$name=$host"
done

# start_script <script> <start>: one start of the list, as manystarts.c does it.
start_script() (
    script=$1
    set -f
    IFS=$tab
    # shellcheck disable=SC2086 # split into fields
    set -- $2
    unset IFS
    mode=$1
    shift
    for change in "$@"; do
        case $change in
        *=*) export "${change?}" ;;
        *) unset "$change" ;;
        esac
    done
    if [ "$mode" = - ]; then
        exec timeout 20 "$script"
    fi
    exec timeout 20 "$script" "$mode"
)

for program in "$@"; do
    rm -f "$starts"/list.*
    if [ "$(head -c 2 "$program" | tr -d '\0')" = '#!' ]; then
        n=0
        while read -r start; do
            n=$((n + 1))
            status=0
            start_script "$program" "$start" >"$starts/list.$n" 2>&1 </dev/null || status=$?
            echo "$status" >"$starts/list.$n.status"
        done <"$starts/list"
    else
        # Without the session, should the library not take effect: the program
        # then refuses once and leaves no results.
        env -u KREMA_TEST_SESSION LD_PRELOAD="$library" KREMA_TEST_STARTS="$starts/list" "$program" || true
    fi
    n=0
    while read -r reason; do
        n=$((n + 1))
        status=none
        refusal=
        hint=
        if [ -e "$starts/list.$n.status" ]; then
            read -r status <"$starts/list.$n.status"
            { read -r refusal && read -r hint; } <"$starts/list.$n" || true
        fi
        case $status:$refusal:$hint in
        "2:Refusing to run outside the private test session ($reason)"*:*"ctest --test-dir"*) ;;
        *)
            echo "FAILED: $reason: $program: $(sed -n "${n}p" "$starts/list") (exit $status):" >&2
            cat "$starts/list.$n" >&2 || true
            failed=1
            ;;
        esac
    done <"$starts/reasons"
done
exit "$failed"
