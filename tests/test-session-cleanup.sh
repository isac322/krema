#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# However a test ends, run-with-kwin.sh must keep its exit status, end every
# process of the session and remove the session's directory (issue #239).
#
# Usage: test-session-cleanup.sh <run-with-kwin.sh> [its options...]

set -eu

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export TMPDIR="$work" # for the directories of the sessions
failed=0

# program <what the worker does on SIGTERM> <exit status, or "run" to run on>
# Leaves a process behind that is detached and writes into the session's
# directory, like a KIO worker.
cat >"$work/program" <<'PROGRAM'
#!/bin/sh
export worker='while mkdir -p "$XDG_CONFIG_HOME/worker"; do sleep 0.01; done'
setsid sh -c "trap '$1' TERM; $worker" >/dev/null 2>&1 &
while [ ! -e "$XDG_CONFIG_HOME/worker" ]; do sleep 0.01; done
[ "$2" = run ] || exit "$2"
: >"$TMPDIR/running"
exec sleep 60
PROGRAM
chmod +x "$work/program"

# expect <exit status> <signal for the running session, or -> <launcher...> <program arguments>
expect() {
    expected=$1 signal=$2
    shift 2
    rm -f "$work/running"
    # A process group for the signal. sh makes what it starts with & ignore SIGINT.
    setsid env --default-signal=INT "$@" >"$work/log" 2>&1 &
    session=$!
    if [ "$signal" != - ]; then
        while [ ! -e "$work/running" ] && kill -0 "$session" 2>/dev/null; do sleep 0.05; done
        kill -s "$signal" -- "-$session" || true
    fi
    status=0
    wait "$session" || status=$?
    problem=
    [ "$status" -eq "$expected" ] || problem="exit status $status, not $expected"
    for pid in $(grep -lsF "$work/tmp." /proc/[0-9]*/environ | cut -d/ -f3); do
        problem="$problem; still runs: $(tr '\0' ' ' <"/proc/$pid/cmdline" || true)"
        kill -KILL "$pid" 2>/dev/null || true
    done
    for directory in "$work"/tmp.*; do
        [ ! -e "$directory" ] || problem="$problem; still there: $directory"
        rm -rf "$directory" || true
    done
    [ -n "$problem" ] || return 0
    echo "FAILED: $* (signal: $signal): $problem" >&2
    cat "$work/log" >&2
    failed=1
}

expect 0 - "$@" "$work/program" exit 0
expect 0 - "$@" "$work/program" "" 0
# Starts another process while the session ends.
expect 0 - "$@" "$work/program" 'setsid sh -c "$worker" & exit' 0
expect 7 - "$@" "$work/program" exit 7
for log in "lines of kwin_wayland log" "lines of dbus-daemon"; do
    grep -q "$log" "$work/log" || { echo "FAILED: no $log for a failed test" >&2; failed=1; }
done
expect 1 TERM "$@" "$work/program" exit run
expect 1 INT "$@" "$work/program" exit run

exit "$failed"
