#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Runs a GUI integration test against a private KWin virtual compositor with
# two outputs by default, a private session bus and throwaway XDG directories,
# so the test never touches the user's session, config or running dock.
#
# Usage: run-with-kwin.sh [--cache <directory>] <test-binary> [args...]
# --cache keeps what Qt and Mesa compile, QML and shaders, in a directory that
# all tests share.
# Set KREMA_TEST_OUTPUT_COUNT=3 for selected-monitor subset coverage.
#
# Test programs refuse to run without this script (tests/isolatedsession.h and
# tests/isolated-session.sh).

set -eu

if [ "$1" = --cache ]; then
    export QML_DISK_CACHE_PATH="$2/qml" MESA_SHADER_CACHE_DIR="$2/shaders"
    mkdir -p "$QML_DISK_CACHE_PATH" "$MESA_SHADER_CACHE_DIR"
    shift 2
fi

scratch=$(mktemp -d)
kwin_pid=
bus_pid=
# Prints the PIDs of what KWin and the bus leave behind: services, and KIO
# workers, which programs start detached. All they share is the environment.
# Looks at every thread: one can still write a file after the first has ended.
leftovers() {
    grep -lsFxz "KREMA_TEST_SESSION=$scratch" /proc/[0-9]*/task/*/environ | cut -d/ -f3 | sort -u
}
# The whole session has to end before its directory is removed: rm, and with it
# a passed test, fails when something still writes there.
cleanup() {
    trap '' INT TERM # a second one must not stop this half-way
    # These two have nothing to save. Must not fail: under set -e a failing
    # kill/wait (KWin already gone) would end the trap here.
    for pid in $kwin_pid $bus_pid; do
        kill -KILL "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    done
    # The others get SIGTERM and 5 s: xdg-document-portal has to unmount
    # runtime/doc, and rm fails on what a killed one leaves mounted.
    unset KREMA_TEST_SESSION # or grep finds itself
    tries=0
    while pids=$(leftovers) && [ -n "$pids" ]; do
        # shellcheck disable=SC2086 # one word per PID
        if [ "$tries" -eq 0 ]; then
            kill $pids 2>/dev/null || true
        elif [ "$tries" -ge 100 ]; then
            kill -KILL $pids 2>/dev/null || true
        fi
        tries=$((tries + 1))
        sleep 0.05
    done
    rm -rf "$scratch"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

export XDG_RUNTIME_DIR="$scratch/runtime"
export XDG_CONFIG_HOME="$scratch/config"
export XDG_DATA_HOME="$scratch/data"
export XDG_CACHE_HOME="$scratch/cache"
export XDG_STATE_HOME="$scratch/state"
# Everything in the session inherits this (see leftovers).
export KREMA_TEST_SESSION="$scratch"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_CACHE_HOME" "$XDG_STATE_HOME"
chmod 700 "$XDG_RUNTIME_DIR"
# WAYLAND_SOCKET is an open connection and wins over WAYLAND_DISPLAY.
unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY QT_QPA_PLATFORM QT_WAYLAND_SHELL_INTEGRATION
unset AT_SPI_BUS_ADDRESS DBUS_STARTER_ADDRESS DBUS_STARTER_BUS_TYPE
# Tests find controls by their English labels.
export LANGUAGE=C LC_ALL=C.UTF-8
# Keep Qt warnings in the test output instead of the journal.
export QT_FORCE_STDERR_LOGGING=1
# Let the test bind KWin-restricted protocols (plasma-window-management etc.)
# without a registered desktop file.
export KWIN_WAYLAND_NO_PERMISSION_CHECKS=1

# The address is written once the bus accepts connections. Services the bus
# starts inherit its output and can outlive it (plasma_waitforname, 60 s):
# with the output of this script, CTest would wait for them.
export DBUS_SESSION_BUS_ADDRESS="unix:path=$scratch/bus"
dbus-daemon --session --nofork --address="$DBUS_SESSION_BUS_ADDRESS" --print-address=3 3>"$scratch/bus-address" >"$scratch/bus.log" 2>&1 &
bus_pid=$!
tries=0
while [ ! -s "$scratch/bus-address" ]; do
    tries=$((tries + 1))
    if [ "$tries" -gt 200 ] || ! kill -0 "$bus_pid" 2>/dev/null; then
        echo "dbus-daemon did not start:" >&2
        cat "$scratch/bus.log" >&2
        exit 1
    fi
    sleep 0.05
done

socket=krema-test
# Optional test-only KWin effects (a directory of effect packages), installed
# into the private data directory before KWin starts. KWin only loads scripted
# effects when animations are supported, which the virtual backend's software
# compositing does not report unless forced.
if [ -n "${KREMA_TEST_KWIN_EFFECTS:-}" ]; then
    mkdir -p "$XDG_DATA_HOME/kwin/effects"
    cp -R "$KREMA_TEST_KWIN_EFFECTS"/. "$XDG_DATA_HOME/kwin/effects/"
    export KWIN_EFFECTS_FORCE_ANIMATIONS=1
fi
# Tests may read what KWin scripts and effects log (console.* -> "js").
export KREMA_TEST_KWIN_LOG="$scratch/kwin.log"
output_count=${KREMA_TEST_OUTPUT_COUNT:-2}
QT_LOGGING_RULES="js.info=true" kwin_wayland --virtual --no-lockscreen --socket "$socket" --width 1024 --height 768 --output-count "$output_count" >"$KREMA_TEST_KWIN_LOG" 2>&1 &
kwin_pid=$!

tries=0
while [ ! -S "$XDG_RUNTIME_DIR/$socket" ]; do
    tries=$((tries + 1))
    if [ "$tries" -gt 400 ] || ! kill -0 "$kwin_pid" 2>/dev/null; then
        echo "kwin_wayland did not start:" >&2
        cat "$scratch/kwin.log" >&2
        exit 1
    fi
    sleep 0.05
done

test_status=0
WAYLAND_DISPLAY="$socket" QT_QPA_PLATFORM=wayland "$@" || test_status=$?
if [ "$test_status" -ne 0 ]; then
    {
        printf 'Test failed (exit %s); last 200 lines of kwin_wayland log:\n' "$test_status"
        tail -n 200 "$KREMA_TEST_KWIN_LOG"
        printf 'Last 50 lines of dbus-daemon and the services it started:\n'
        tail -n 50 "$scratch/bus.log"
    } >&2 || true
fi
exit "$test_status"
