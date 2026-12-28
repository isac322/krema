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
export work
export TMPDIR="$work/sessions" # for the directories of the sessions
mkdir "$TMPDIR"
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
: >"$work/running"
exec sleep 60
PROGRAM
chmod +x "$work/program"

# expect <exit status> <signal for the running session, or -> <launcher...> <program arguments>
# The signal goes to the launcher alone, as from a program, or with "group:" in
# front to its process group, as from Ctrl+C.
expect() {
    expected=$1 signal=$2
    shift 2
    rm -f "$work/running"
    # setsid: a process group for the signal. sh makes what it starts with & ignore SIGINT.
    setsid env --default-signal=INT "$@" >"$work/log" 2>&1 &
    session=$!
    if [ "$signal" != - ]; then
        while [ ! -e "$work/running" ] && kill -0 "$session" 2>/dev/null; do sleep 0.05; done
        case $signal in
            group:*) kill -s "${signal#group:}" -- "-$session" || true ;;
            *) kill -s "$signal" "$session" || true ;;
        esac
    fi
    status=0
    wait "$session" || status=$?
    problem=
    [ "$status" -eq "$expected" ] || problem="exit status $status, not $expected"
    for pid in $(grep -lsF "$TMPDIR/" /proc/[0-9]*/environ | cut -d/ -f3); do
        problem="$problem; still runs: $(tr '\0' ' ' <"/proc/$pid/cmdline" || true)"
        kill -KILL "$pid" 2>/dev/null || true
    done
    directory=$(ls -A "$TMPDIR")
    if [ -n "$directory" ]; then
        problem="$problem; still there: $directory"
        rm -rf "${TMPDIR:?}"/* || true
    fi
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
expect 143 TERM "$@" "$work/program" exit run
expect 143 group:TERM "$@" "$work/program" exit run
expect 130 INT "$@" "$work/program" exit run
expect 130 group:INT "$@" "$work/program" exit run

exit "$failed"
