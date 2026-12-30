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
#             crash. Keeps the cores of krema as <out>/crash-<n>-krema.core.zst,
#             and once, in <out>/crash-files.tar.zst, what gdb needs to open
#             them (README.md, Crashes).
#
# The handler has to be a command. With a file name in core_pattern, KCrash
# tries to start DrKonqi and ends Krema with status 255 and no core.

set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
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
    # A core lacks what is mapped from files. The QML that Qt has compiled goes
    # away with the container.
    sed -nE 's|^[^/]* /(.*\.(qmlc\|jsc))$|\1|p' "/proc/$pid/maps" | sort -u |
        tar -C "/proc/$pid/root" -cf "$cores/$pid/qml.tar" -T -
}

# core_gdb <seconds> <root> <debug> <gdb args...>
core_gdb() {
    local seconds="$1" root="$2" debug="$3"
    shift 3
    DEBUGINFOD_URLS="${debuginfod_urls[*]}" timeout "$seconds" gdb -nx -q -batch \
        -iex 'set auto-load off' -iex 'set pagination off' -iex "set sysroot $root" \
        -iex "set debug-file-directory $debug/usr/lib/debug" "$@" 2>&1 || true
}

# fault <signal> <root> <debug> <program> <core>: the address that the crash
# accessed, whether it was mapped, the instruction and the registers.
fault() {
    local signal="$1" root="$2" debug="$3" text address code start size flags where="in no mapping"
    # shellcheck disable=SC2016 # variables of gdb
    text="$(core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' -ex 'echo fault:\n' \
        -ex 'printf "%d %#lx\n", $_siginfo.si_code, $_siginfo._sifields._sigfault.si_addr' \
        -ex 'x/i $pc' -ex 'info registers' "$4" "$5" | sed '1,/^fault:$/d')"
    read -r code address <<<"$text"
    # Another process or abort() sends a signal without an address.
    if [[ "$signal" =~ ^SIG(SEGV|BUS)$ && "$code" =~ ^[1-9] && "$address" =~ ^0x[0-9a-f]+$ ]]; then
        # Unlike `info proc mappings`, these also have the memory of no file.
        while read -r start size flags; do
            ((address - start >= 0 && address - start < size)) || continue
            where="in the mapping $start, size $size, flags $flags"
        done < <(readelf -lW "$5" | awk '$1 == "LOAD" { print $3, $6, $7 $8 $9 }' | sed 's/0x[0-9a-f]*$//')
        echo "Fault address $address, si_code $code: $where"
    fi
    sed 1d <<<"$text"
}

# pack <file> <root> <debug> <list>: the files of <root> in <list>, and the debug
# info of krema and of what gdb has downloaded.
pack() {
    local file="$1" root="$2" debug="$3" list="$4" dir id
    dir="$(mktemp -d)"
    mkdir -p "$dir"/crash-files/{root,debug}
    # LLVM is a third of all libraries. A missing file is no reason to lose the
    # others.
    grep -vE '/libLLVM[^/]*$' "$list" | sort -u | sudo tar -C "$root" -chf - -T - |
        tar -C "$dir/crash-files/root" -xf - || true
    cp -R "$debug/usr/lib/debug/." "$dir/crash-files/debug"
    while read -r id; do
        mkdir -p "$dir/crash-files/debug/.build-id/${id:0:2}"
        cp "$DEBUGINFOD_CACHE_PATH/$id/debuginfo" "$dir/crash-files/debug/.build-id/${id:0:2}/${id:2}.debug"
    done < <(find "$DEBUGINFOD_CACHE_PATH" -name debuginfo -size +0 -printf '%P\n' | xargs -r dirname)
    tar -C "$dir" -cf - crash-files | zstd -q -10 -T0 -o "$file"
    rm -rf "$dir"
}

report() {
    local out="$1" root="$2" debug="$3" dir name signal log file stack detailed access files n=0
    local -a kept libs qml
    shopt -s nullglob
    kept=("$cores"/*/core)
    ((${#kept[@]} > 0)) || return 0
    command -v gdb >/dev/null || {
        sudo apt-get update -qq
        sudo NEEDRESTART_SUSPEND=1 apt-get install -y -qq gdb >/dev/null
    }
    mkdir -p "$out"
    DEBUGINFOD_CACHE_PATH="$(mktemp -d)"
    export DEBUGINFOD_CACHE_PATH
    files="$(mktemp)"
    for dir in "${kept[@]%/core}"; do
        { read -r name && read -r signal && read -r log; } <"$dir/info"
        file="$out/crash-$((++n))-$name.txt"
        # Where the core says it was mapped from.
        sudo tar -C "$root" -xf "$dir/qml.tar" || true
        stack="$(core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' \
            -ex 'bt 100' "$root/usr/bin/$name" "$dir/core")"
        # Debug info only of the libraries in that stack: a server can take
        # minutes for one, and Krema has hundreds loaded.
        mapfile -t libs < <(sed -nE 's/^#.* from .*(\/[^/ ]+)$/sharedlibrary \1$/p' <<<"$stack" | sed 's/[.]/\\&/g' | sort -u)
        qml=()
        [[ "$name" != krema ]] || qml=(-x "$here/qml-stack.py" -ex qml-stack)
        detailed="$(core_gdb 600 "$root" "$debug" -iex 'set debuginfod enabled on' -iex 'set auto-solib-add off' \
            "${libs[@]/#/-ex=}" -ex 'bt 100' "${qml[@]}" -ex 'echo complete' \
            "$root/usr/bin/$name" "$dir/core")"
        [[ "$detailed" != *complete ]] || stack="${detailed%complete}"
        # The last frame that gdb prints on its own comes before the stack.
        stack="$(awk '/^#0 / { text = "" } { text = text $0 "\n" } END { printf "%s", text }' <<<"$stack")"
        access="$(fault "$signal" "$root" "$debug" "$root/usr/bin/$name" "$dir/core")"
        {
            echo "$name crashed with $signal, log: $log"
            echo
            echo "$stack"
            echo
            echo "$access"
            echo
            echo "All threads, without the debug info of the distro:"
            core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' \
                -ex 'thread apply all bt 40' "$root/usr/bin/$name" "$dir/core" |
                sed '/file-backed mapping note processing$/d' | cat -s
            echo
            echo "Mappings of files:"
            core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' \
                -ex 'info proc mappings' "$root/usr/bin/$name" "$dir/core" | sed '1,/^Mapped address spaces/d'
        } >"$file"
        echo "[distro] $name crashed with $signal, log: $log, all threads: $file"
        echo "$stack"
        echo "$access"
        if [[ "$name" == krema ]]; then
            # A core holds the memory and the environment of the process, and
            # anyone can download the artifacts. Krema gets no secret:
            # run-e2e.sh names every variable that goes into the container.
            zstd -q -10 -T0 "$dir/core" -o "${file%.txt}.core.zst"
            {
                echo usr/bin/krema
                core_gdb 120 "$root" "$debug" -iex 'set debuginfod enabled off' \
                    -ex 'info sharedlibrary' "$root/usr/bin/krema" "$dir/core" | sed -nE "s|^0x.* $root/||p"
                tar -tf "$dir/qml.tar" || true
            } >>"$files"
        fi
        sudo rm -rf "$dir"
    done
    if [[ -s "$files" ]]; then
        pack "$out/crash-files.tar.zst" "$root" "$debug" "$files"
        echo "[distro] to open the cores of krema with gdb (tests/distro/README.md, Crashes):"
        du -m "$out"/crash-*.zst
    fi
    rm -rf "$DEBUGINFOD_CACHE_PATH" "$files"
}

case "${1:-}:$#" in
install:1 | keep:3 | report:4) "$1" "${@:2}" ;;
*)
    awk 'NR > 4 && /^#/ { sub(/^# ?/, ""); print; next } NR > 4 { exit }' "$0" >&2
    exit 64
    ;;
esac
