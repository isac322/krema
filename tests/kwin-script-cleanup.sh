#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Krema's panel watcher runs a script inside KWin. However Krema ends, by a
# polite signal or by a crash, that script must not stay behind.
# Runs on the private KWin/session-bus session provided by run-with-kwin.sh.
#
# Usage: kwin-script-cleanup.sh <krema-binary>
. "$(dirname "$0")/isolated-session.sh"
set -eu

bin=$1
TMPDIR=$(mktemp -d)
export TMPDIR
pid=
cleanup() {
    [ -z "$pid" ] || kill -KILL "$pid" 2>/dev/null || true
    rm -rf "$TMPDIR"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

loaded() {
    [ "$(busctl --user call org.kde.KWin /Scripting org.kde.kwin.Scripting isScriptLoaded s "$1")" = "b $2" ]
}

# wait_for <what> <command...>: up to 30 s
wait_for() {
    what=$1
    shift
    tries=0
    while ! "$@"; do
        tries=$((tries + 1))
        if [ "$tries" -gt 300 ]; then
            echo "timed out waiting for $what" >&2
            exit 1
        fi
        sleep 0.1
    done
}

script_file() {
    script=$(find "$TMPDIR" -name 'krema-panels-*.js')
    [ -n "$script" ]
}

# Only a script that runs can unload itself.
script_started() {
    grep -q "\"$plugin\" started" "$TMPDIR/krema.log"
}

dock_shown() {
    busctl --user list 2>/dev/null | grep -q 'com\.bhyoo\.krema'
}

for signal in TERM INT KILL; do
    QT_LOGGING_RULES="krema.platform.kwinscript.debug=true" "$bin" >"$TMPDIR/krema.log" 2>&1 &
    pid=$!
    wait_for "krema on the session bus" dock_shown
    wait_for "the KWin script file" script_file
    # The plugin is named after its file.
    plugin=$(basename "$script" .js)
    wait_for "KWin to load $plugin" loaded "$plugin" true
    wait_for "$plugin to start" script_started
    sleep 1 # let the dock map

    kill -"$signal" "$pid"
    status=0
    wait "$pid" || status=$?
    pid=
    if [ "$signal" != KILL ] && [ "$status" -ne 0 ]; then
        echo "krema exited with $status on SIG$signal" >&2
        exit 1
    fi
    wait_for "KWin to drop $plugin after SIG$signal" loaded "$plugin" false
    echo "SIG$signal: $plugin unloaded"
    rm -f "$script"
done
