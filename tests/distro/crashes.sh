#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# The stacks of Krema and KWin when they crash in a CI job.
#
#   sudo tests/distro/crashes.sh install
#   tests/distro/crashes.sh keep <pid> <signal>
#   tests/distro/crashes.sh report <out> <root> <debug>
#
#   install   makes the kernel hand every core dump of this machine to `keep`,
#             whichever container the process ran in. For CI runners: it
#             replaces the core handler of the system.
#   keep      what the kernel runs, as root, with the core on stdin. Keeps the
#             first cores of krema and kwin_wayland and drops all others.
#   report    writes the stacks of the kept cores to <out>/crash-<n>-<name>.txt,
#             prints that of the thread that crashed, and deletes the cores.
#             <root> is the root filesystem they ran in, <debug> the debug info
#             of the krema package (build-package.sh). Does nothing without a
#             crash.
#
# The handler has to be a command. With a file name in core_pattern, KCrash
# tries to start DrKonqi and ends Krema with status 255 and no core.

set -euo pipefail

cores=/var/tmp/krema-cores
# A Krema that crashes in every test must not fill the disk.
max_cores=3

# No server has the packages of all targets.
debuginfod_urls=(https://debuginfod.{elfutils.org,fedoraproject.org,opensuse.org,debian.net,ubuntu.com,archlinux.org}/)

install() {
    mkdir -p "$cores"
    sysctl -q "kernel.core_pattern=|$(realpath "${BASH_SOURCE[0]}") keep %P %s"
    # The kernel then waits for `keep`, so a container ends after its core is
    # complete.
    sysctl -q kernel.core_pipe_limit=16
}

keep() {
    local pid="$1" signal="$2" exe name
    local -a kept
    exe="$(readlink "/proc/$pid/exe")"
    name="${exe##*/}"
    [[ "$name" == krema || "$name" == kwin_wayland ]] || return 0
    shopt -s nullglob
    exec 9>"$cores.lock"
    flock 9
    kept=("$cores"/*)
    ((${#kept[@]} < max_cores)) || return 0
    mkdir "$cores/$pid"
    exec 9>&-
    # stdout of krema is the log in the artifacts of its test.
    printf '%s\n' "$name" "SIG$(kill -l "$signal")" "$(readlink "/proc/$pid/fd/1")" >"$cores/$pid/info"
    cat >"$cores/$pid/core"
}

# core_gdb <seconds> <root> <debug> <gdb args...>
core_gdb() {
    local seconds="$1" root="$2" debug="$3"
    shift 3
    DEBUGINFOD_URLS="${debuginfod_urls[*]}" timeout "$seconds" gdb -nx -q -batch \
        -iex 'set auto-load off' -iex 'set pagination off' -iex "set sysroot $root" \
        -iex "set debug-file-directory $debug/usr/lib/debug" "$@" 2>&1 || true
}

report() {
    local out="$1" root="$2" debug="$3" dir name signal log file stack detailed n=0
    local -a kept libs
    shopt -s nullglob
    kept=("$cores"/*/core)
    ((${#kept[@]} > 0)) || return 0
    command -v gdb >/dev/null || {
        sudo apt-get update -qq
        sudo NEEDRESTART_SUSPEND=1 apt-get install -y -qq gdb >/dev/null
    }
    mkdir -p "$out"
    for dir in "${kept[@]%/core}"; do
        { read -r name && read -r signal && read -r log; } <"$dir/info"
        file="$out/crash-$((++n))-$name.txt"
        stack="$(core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' \
            -ex 'bt 100' "$root/usr/bin/$name" "$dir/core")"
        # Debug info only of the libraries in that stack: a server can take
        # minutes for one, and Krema has hundreds loaded.
        mapfile -t libs < <(sed -nE 's/^#.* from .*(\/[^/ ]+)$/sharedlibrary \1$/p' <<<"$stack" | sed 's/[.]/\\&/g' | sort -u)
        detailed="$(core_gdb 600 "$root" "$debug" -iex 'set debuginfod enabled on' -iex 'set auto-solib-add off' \
            "${libs[@]/#/-ex=}" -ex 'bt 100' -ex 'echo complete' "$root/usr/bin/$name" "$dir/core")"
        [[ "$detailed" != *complete ]] || stack="${detailed%complete}"
        # The last frame that gdb prints on its own comes before the stack.
        stack="$(awk '/^#0 / { text = "" } { text = text $0 "\n" } END { printf "%s", text }' <<<"$stack")"
        {
            echo "$name crashed with $signal, log: $log"
            echo
            echo "$stack"
            echo
            echo "All threads, without the debug info of the distro:"
            core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' \
                -ex 'thread apply all bt 40' "$root/usr/bin/$name" "$dir/core" |
                sed '/file-backed mapping note processing$/d' | cat -s
        } >"$file"
        echo "[distro] $name crashed with $signal, log: $log, all threads: $file"
        echo "$stack"
        sudo rm -rf "$dir"
    done
}

case "${1:-}:$#" in
install:1 | keep:3 | report:4) "$1" "${@:2}" ;;
*)
    awk 'NR > 4 && /^#/ { sub(/^# ?/, ""); print; next } NR > 4 { exit }' "$0" >&2
    exit 64
    ;;
esac
