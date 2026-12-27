# shellcheck shell=bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Worker pool of run-distro-e2e.sh (sourced; bash). It knows nothing about
# Docker: the caller passes the command that runs one pytest session, which
# is also how tests/unit/test_e2e_scheduling.py drives it.
#
# Every output count has its own claim queue directory, because it is fixed
# for the lifetime of a KWin session. In a queue directory, the sessions
# (tests/appium/krema_e2e/pytest_plugin.py) write
#   collected      node ids that have to be claimed, one per line
#   claim-<index>  one per claimed test; <index> is its 0-based line above
#   timings        <seconds><tab><node id> per finished test
#   passed         node ids of the passed tests, by sessions that ended well
# and read
#   durations      timings of earlier runs, to claim long tests first
#   known          node ids that they claim without running them: tests that
#                  passed before with the same inputs (passed_tests.py)

# Prints the node ids of queue directory $1 that no session claimed.
e2e_queue_unclaimed() {
    local nodeid claim index=0
    while IFS= read -r nodeid; do
        printf -v claim 'claim-%05d' "$index"
        [[ -e "$1/$claim" ]] || printf '%s\n' "$nodeid"
        index=$((index + 1))
    done <"$1/collected"
}

# Whether a new session would find nothing to claim in queue directory $1.
# Unknown (so no) until a first session has published its collection.
e2e_queue_drained() {
    [[ -f "$1/collected" && -z "$(e2e_queue_unclaimed "$1")" ]]
}

# Merges the timings of queue directories $2... into the durations file $1; a
# test that did not run keeps its line.
e2e_save_durations() {
    local file="$1" queue
    shift
    local -a sources=()
    [[ ! -f "$file" ]] || sources+=("$file")
    for queue in "$@"; do
        [[ ! -f "$queue/timings" ]] || sources+=("$queue/timings")
    done
    (( ${#sources[@]} > 0 )) || return 0
    mkdir -p "$(dirname "$file")"
    awk -F '\t' '{ seconds[$2] = $1 } END { for (test in seconds) print seconds[test] "\t" test }' \
        "${sources[@]}" >"$file.new"
    mv "$file.new" "$file"
}

# e2e_pool <workers> <state-dir> <durations-file> <session-command> <queue>:<tests>...
#
# Runs `<session-command> <queue> <worker>` (a command or shell function)
# with KREMA_E2E_WORKQUEUE and KREMA_E2E_SHARD set, in <workers> concurrent
# workers. A worker runs one session at a time and at most one per queue: a
# session returns when its queue has no unclaimed test left, then the worker
# goes on to the next queue that still has some. <tests> only steers which
# queue a worker starts with. KREMA_E2E_KNOWN names the file for `known`.
#
# Returns 1 if any session or worker failed, or if a collected test was
# never claimed; a failed session does not stop the other ones.
e2e_pool() {
    local workers="$1" state="$2" durations="$3" session="$4"
    shift 4
    local -a queues=() tests=() load=() pids=()
    local spec queue pid unclaimed worker start step q rc=0

    for spec in "$@"; do
        queues+=("${spec%%:*}")
        tests+=("${spec##*:}")
        load+=(0)
        # World-writable: the sessions may run as another user (container root).
        mkdir -m 01777 "$state/queue-${spec%%:*}"
        [[ ! -f "$durations" ]] || cp "$durations" "$state/queue-${spec%%:*}/durations"
        [[ ! -f "${KREMA_E2E_KNOWN:-}" ]] || cp "$KREMA_E2E_KNOWN" "$state/queue-${spec%%:*}/known"
    done

    for (( worker = 0; worker < workers; worker++ )); do
        # One worker per queue in the given order, so that none has to wait
        # for another to drain; each further worker goes where the most tests
        # per worker are, which saves later session switches.
        if (( worker < ${#queues[@]} )); then
            start=$worker
        else
            start=0
            for (( q = 1; q < ${#queues[@]}; q++ )); do
                if (( tests[q] * load[start] > tests[start] * load[q] )); then
                    start=$q
                fi
            done
        fi
        load[start]=$((load[start] + 1))

        (
            worker_rc=0
            for (( step = 0; step < ${#queues[@]}; step++ )); do
                queue="${queues[(start + step) % ${#queues[@]}]}"
                e2e_queue_drained "$state/queue-$queue" && continue
                KREMA_E2E_WORKQUEUE="$state/queue-$queue" \
                KREMA_E2E_SHARD="$worker/$workers" \
                    "$session" "$queue" "$worker" || worker_rc=1
            done
            exit "$worker_rc"
        ) &
        pids+=("$!")
    done

    # A killed worker has a non-zero status too.
    for pid in "${pids[@]}"; do
        wait "$pid" || rc=1
    done

    e2e_save_durations "$durations" "${queues[@]/#/$state/queue-}"

    # Exit codes cover claimed tests; this covers tests nobody ever claimed.
    for queue in "${queues[@]}"; do
        if [[ ! -f "$state/queue-$queue/collected" ]]; then
            echo "error: no session collected the tests of queue '$queue'" >&2
            rc=1
            continue
        fi
        unclaimed="$(e2e_queue_unclaimed "$state/queue-$queue")"
        if [[ -n "$unclaimed" ]]; then
            printf "error: collected tests of queue '%s' that no session ran:\n%s\n" "$queue" "$unclaimed" >&2
            rc=1
        fi
    done
    return "$rc"
}
