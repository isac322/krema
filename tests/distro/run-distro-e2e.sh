#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Tier 3: run the Tier 2 AT-SPI E2E suite (tests/appium) against Krema
# installed from its distro package, on that distro's own KWin/Qt/KF.
#
#   tests/distro/run-distro-e2e.sh <target>                    # full suite
#   tests/distro/run-distro-e2e.sh <target> test_smoke.py -x   # pytest args
#   tests/distro/run-distro-e2e.sh <target> --shell            # debug shell
#
# <target> is a row of tests/distro/targets.tsv or `arch`.
#
# 1. In the background: gets the target's runtime image (image-ref.sh
#    runtime <target>: the local tag, else ghcr.io, else a local build with
#    build-ci-image.sh), starts a container of it and, on rolling targets,
#    fully upgrades it (packages.sh upgrade).
# 2. Meanwhile builds the package with tests/distro/build-package.sh into
#    tests/distro/.cache/packages/<target>/ unless one is already there.
# 3. Installs the package into that container through the distro package
#    manager (packages.sh krema: its Requires/Depends must pull in krema's
#    runtime), checks that it has the KWin effect (check-kwin-effect.sh) and
#    commits it as krema-e2e-distro:<target>.
# 4. Runs tests/appium/run-e2e.sh with that image and KREMA_E2E_BINARY, so
#    the session setup is exactly Tier 2's.
#
# Every phase prints `[distro] <phase>: <seconds>s`.
#
# Environment:
#   KREMA_DISTRO_REBUILD_PACKAGE=1   rebuild the package even if cached
#   KREMA_DISTRO_SKIP_IMAGE_BUILD=1  reuse an existing krema-e2e-distro:<target>
#                                    (steps 1 and 3 are skipped)
#   KREMA_CCACHE_DIR, CCACHE_MAXSIZE, KREMA_CI_REGISTRY, KREMA_ARCH_IMAGE
#                         see build-package.sh and image-ref.sh
#   KREMA_CI_ROOTFS               directory for the root filesystems of the target:
#                                 podman runs in them instead of docker in images
#                                 (rootfs.sh). Emptied first, unless
#                                 KREMA_DISTRO_SKIP_IMAGE_BUILD=1.
#   KREMA_E2E_ARTIFACTS   default tests/appium/artifacts-distro-<target>
#   KREMA_E2E_PLATFORM    default linux/amd64 for arch and opensuse-slowroll
#                         (their repositories are amd64-only), else native
#   KREMA_E2E_SHARDS=N|auto  run the suite with N concurrent workers (default
#                            1; `auto`: see auto_workers below), each running
#                            one session container at a time that claims tests
#                            from a shared queue. Worker i (0-based) writes to
#                            <artifacts>/shard-<i>/ with a [shard i] log
#                            prefix; any session failing, or a collected test
#                            that no session claimed, fails the run.
#   KREMA_E2E_MULTI_OUTPUTS=1  discover every @pytest.mark.outputs(n) count
#                            (n >= 2) in the filtered collection and run the
#                            matching tests in n-output sessions too. Each n
#                            has its own queue, served by the same N workers
#                            (never more than N sessions at a time; also with
#                            N = 1), writing to <artifacts>-<n>out/shard-<i>/
#                            with an [<n>out shard i] log prefix.
#   --shell cannot be used with sharding or KREMA_E2E_MULTI_OUTPUTS=1.
#   KREMA_E2E_SCOPE         what to run (plan.py): full (default), one-case
#                           (--one-case) or smoke (test_smoke.py in one session)
#   KREMA_E2E_PLANNED       "<KWin> <Qt>", the minor versions that scope was
#                           chosen for, e.g. "6.8 6.12". A target that turns out
#                           to have others once krema is installed runs in full.
#   KREMA_E2E_PART=<i>/<N>  run only the i-th (1-based) of N parts of what the
#                           scope selects (--part). Each test is in one part.
#                           Default, and for a target that runs in full instead
#                           of its scope: everything.
#   KREMA_E2E_PASSED        file that remembers which tests passed with which
#                           inputs (passed_tests.py). Tests with the same inputs
#                           are not run again. Default: every test runs.
#   KREMA_E2E_DURATIONS     file with the measured duration of each test, read
#                           and updated by the pool to start long tests first
#                           (default tests/distro/.cache/durations/<target>.tsv)
#   Any other KREMA_E2E_* variable of tests/appium/run-e2e.sh.

set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd -- "$here/../.." && pwd)"
# shellcheck source=tests/distro/rootfs.sh
. "$here/rootfs.sh"
# shellcheck source=tests/distro/e2e-pool.sh
. "$here/e2e-pool.sh"

usage() {
    awk 'NR > 4 && /^#/ { sub(/^# ?/, ""); print; next } NR > 4 { exit }' "${BASH_SOURCE[0]}" >&2
    exit 64
}

[[ $# -ge 1 ]] || usage
target="$1"
shift

distro_target "$target" || {
    echo "error: unknown target '$target' (not in tests/distro/targets.tsv, and not 'arch')" >&2
    exit 64
}

if [[ -z "${KREMA_E2E_PLATFORM:-}" ]]; then
    platform="$(distro_platform "$target")"
    [[ -z "$platform" ]] || export KREMA_E2E_PLATFORM="$platform"
fi
platform_args=()
[[ -n "${KREMA_E2E_PLATFORM:-}" ]] && platform_args=(--platform "$KREMA_E2E_PLATFORM")

now() { date +%s; }
run_start=$(now)

scope="${KREMA_E2E_SCOPE:-full}"
[[ "$scope" =~ ^(full|one-case|smoke)$ ]] || {
    echo "error: KREMA_E2E_SCOPE must be full, one-case or smoke (got '$scope')" >&2
    exit 64
}

part="${KREMA_E2E_PART:-}"
[[ -z "$part" || "$part" =~ ^[1-9][0-9]*/[1-9][0-9]*$ ]] || {
    echo "error: KREMA_E2E_PART must be <part>/<parts>, e.g. 1/2 (got '$part')" >&2
    exit 64
}

packages=/usr/local/lib/krema-distro/packages.sh
image="krema-e2e-distro:$target"
skip_image="${KREMA_DISTRO_SKIP_IMAGE_BUILD:-0}"

# ---------------------------------------------------------------------------
# Runtime container (background) overlapped with the package build
# ---------------------------------------------------------------------------

# With KREMA_CI_ROOTFS the container's root is the runtime tree under a
# writable layer, and what the install leaves there is the image of the suite.
rootfs="${KREMA_CI_ROOTFS:-}"
docker=(docker)
if [[ -n "$rootfs" ]]; then
    docker=(rootfs_podman)
    platform_args=()
    if [[ "$skip_image" != 1 ]]; then
        t0=$(now)
        rootfs_release "$rootfs"
        rootfs_release "$rootfs.installed"
        rootfs_pull "$target" "$rootfs" || echo "[distro] no published root filesystems, building them"
        echo "[distro] rootfs-pull: $(($(now) - t0))s"
    fi
fi

# The runtime image pull (or local build) and a rolling target's upgrade do
# not need the package: they run in the background while it builds, in the
# container the package is later installed into.
prep_ctr="krema-e2e-prep-$target-$$"
prep_pid=
prep_log=
shard_state=

start_prep() {
    local ref
    ref="$(ci_image_ref runtime "$target")"
    prep_log="$(mktemp -t krema-distro-prep.XXXXXX)"
    (
        t0=$(now)
        if [[ -n "$rootfs" ]]; then
            [[ -d "$rootfs/runtime" ]] || rootfs_build runtime "$target" "$rootfs"
            rootfs_layer "$rootfs/runtime" "$rootfs.installed"
            tree=(--rm "${ROOTFS_ARGS[@]}")
        else
            KREMA_DOCKER_PLATFORM="${KREMA_E2E_PLATFORM:-}" \
                "$here/build-ci-image.sh" --pull runtime "$target" >/dev/null
            tree=("$ref")
        fi
        echo "[distro] runtime-image: $(($(now) - t0))s"
        t0=$(now)
        "${docker[@]}" run -d --init --name "$prep_ctr" "${platform_args[@]}" "${tree[@]}" sleep infinity >/dev/null
        "${docker[@]}" exec "$prep_ctr" sh "$packages" upgrade
        echo "[distro] runtime-upgrade: $(($(now) - t0))s"
        # While the package builds, prefetch the deps the packaging declares
        # (metadata refresh + downloads, no install) so `packages.sh krema`
        # finds them in the package-manager cache.
        t0=$(now)
        "${docker[@]}" exec "$prep_ctr" mkdir -p /tmp/krema-pkgdefs
        "${docker[@]}" cp "$repo/packaging/." "$prep_ctr:/tmp/krema-pkgdefs"
        "${docker[@]}" exec -e PKGDEFS=/tmp/krema-pkgdefs "$prep_ctr" sh "$packages" depfetch
        echo "[distro] dep-fetch: $(($(now) - t0))s"
    ) >"$prep_log" 2>&1 &
    prep_pid=$!
    runtime_ref="$ref"
}

cleanup() {
    if [[ -n "$prep_pid" ]]; then
        kill "$prep_pid" 2>/dev/null || true
        wait "$prep_pid" 2>/dev/null || true
        prep_pid=
    fi
    "${docker[@]}" rm -f "$prep_ctr" >/dev/null 2>&1 || true
    rm -f "${prep_log:-}"
    rm -rf "${shard_state:-}"
}
trap cleanup EXIT

# Blocks until the background preparation finishes; on failure shows its
# whole output and exits with its status.
await_prep() {
    local rc=0
    wait "$prep_pid" || rc=$?
    prep_pid=
    if (( rc != 0 )); then
        cat "$prep_log" >&2 || true
        exit "$rc"
    fi
    grep -E '^\[(distro|ci-image)\]' "$prep_log" || true
}

pkg_dir="$here/.cache/packages/$target"
[[ "$skip_image" == 1 ]] || start_prep

shopt -s nullglob
pkgs=("$pkg_dir"/*.rpm "$pkg_dir"/*.deb "$pkg_dir"/*.pkg.tar.zst)
shopt -u nullglob
if [[ "${KREMA_DISTRO_REBUILD_PACKAGE:-0}" == 1 || ${#pkgs[@]} -eq 0 || ! -f "$pkg_dir/build-inputs.txt" ]]; then
    t0=$(now)
    rm -rf "$pkg_dir"
    KREMA_DOCKER_PLATFORM="${KREMA_E2E_PLATFORM:-}" \
        "$here/build-package.sh" "$target" "$here/.cache/packages"
    echo "[distro] package: $(($(now) - t0))s"
fi

# ---------------------------------------------------------------------------
# Package install into the runtime container -> krema-e2e-distro:<target>
# ---------------------------------------------------------------------------

if [[ "$skip_image" != 1 ]]; then
    t0=$(now)
    await_prep
    echo "[distro] runtime-wait: $(($(now) - t0))s"

    t0=$(now)
    install_log="$(mktemp -t krema-distro-install.XXXXXX)"
    if ! {
        "${docker[@]}" cp "$pkg_dir/." "$prep_ctr:/pkgs" &&
            "${docker[@]}" exec "$prep_ctr" sh -c "sh $packages krema && rm -rf /pkgs"
    } >"$install_log" 2>&1; then
        cat "$install_log" >&2
        rm -f "$install_log"
        exit 1
    fi
    rm -f "$install_log"
    echo "[distro] package-install: $(($(now) - t0))s"

    # Rolling targets were upgraded above.
    versions="$("${docker[@]}" exec -i "$prep_ctr" sh <"$here/pkg/versions.sh")"
    read -r first_kwin end_kwin < <(
        sed -n 's/^ *find_package(KWin \([0-9.]*\)\.\.\.<\([0-9.]*\) .*/\1 \2/p' "$repo/CMakeLists.txt") ||
        { echo "error: no find_package(KWin <first>...<<end>) in CMakeLists.txt" >&2; exit 1; }
    "${docker[@]}" exec -i "$prep_ctr" sh -s "$target" "${versions% *}" "$first_kwin" "$end_kwin" \
        <"$here/check-kwin-effect.sh"

    if [[ -n "${KREMA_E2E_PASSED:-}" ]]; then
        # What a test can depend on besides tests/appium: what the package is
        # built from, these scripts, and the packages of the system.
        inputs="$(mktemp -t krema-distro-inputs.XXXXXX)"
        cat "$pkg_dir/build-inputs.txt" >"$inputs"
        (cd "$repo" && git ls-files -z -- tests/distro ':!*.md' | LC_ALL=C sort -z | xargs -0 sha256sum) >>"$inputs"
        "${docker[@]}" exec "$prep_ctr" sh "$packages" installed | grep -v '^krema' | LC_ALL=C sort >>"$inputs"
    fi

    if [[ "$scope" != full && -n "${KREMA_E2E_PLANNED:-}" ]]; then
        # The distro may have moved on since its versions were published.
        if [[ "$(sed -E 's/([0-9]+\.[0-9]+)[^ ]*/\1/g' <<<"$versions")" != "$KREMA_E2E_PLANNED" ]]; then
            echo "::warning::$target has KWin and Qt $versions, not $KREMA_E2E_PLANNED: running every test"
            scope=full
            part=
        fi
    fi

    # The container runs `sleep infinity`; give the image back the runtime
    # image's CMD (run-e2e.sh passes its own command anyway).
    t0=$(now)
    if [[ -z "$rootfs" ]]; then
        changes=(--change 'WORKDIR /work')
        cmd="$(docker image inspect --format '{{json .Config.Cmd}}' "$runtime_ref")"
        [[ "$cmd" == null ]] || changes+=(--change "CMD $cmd")
        docker commit "${changes[@]}" "$prep_ctr" "$image" >/dev/null
    fi
    "${docker[@]}" rm -f "$prep_ctr" >/dev/null
    echo "[distro] image-commit: $(($(now) - t0))s"
elif [[ -z "$rootfs" ]] && ! docker image inspect "$image" >/dev/null 2>&1; then
    echo "error: KREMA_DISTRO_SKIP_IMAGE_BUILD=1 but there is no image $image" >&2
    exit 1
fi

if [[ -n "$rootfs" ]]; then
    export KREMA_E2E_ROOTFS="$rootfs.installed/root"
fi
export KREMA_E2E_IMAGE="$image"
export KREMA_E2E_SKIP_BUILD=1
export KREMA_E2E_BINARY=/usr/bin/krema
export KREMA_E2E_DISTRO="$target"
# Every session would compile the whole suite again before its first test.
export KREMA_E2E_PYCACHE="${KREMA_E2E_PYCACHE:-$here/.cache/pycache/$target}"
export KREMA_E2E_ARTIFACTS="${KREMA_E2E_ARTIFACTS:-$repo/tests/appium/artifacts-distro-$target}"

# ---------------------------------------------------------------------------
# Suite run: a single container, or a worker pool over one claim queue per
# output count (e2e-pool.sh)
# ---------------------------------------------------------------------------

# The meaning of KREMA_E2E_SHARDS=auto: how many concurrent sessions this
# host gets, computed from its online CPUs. Tune it here and nowhere else.
#
# A session mostly waits (hover and hide delays, paced input, animations) and
# needs about 0.3 CPU and 250 MB, so there are 3 sessions per CPU. Measured on
# 4-vCPU runners with openSUSE Leap 16.0 and Debian 13, whose KWin draws the
# whole screen for every frame: 12 sessions take 10% less time than 8 and leave
# no CPU idle; with 16 nothing gets faster and calls start to time out.
auto_workers() {
    local cpus
    cpus="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)"
    if ! [[ "$cpus" =~ ^[0-9]+$ ]] || (( cpus < 1 )); then
        cpus=1
    fi
    echo $(( cpus * 3 ))
}

[[ -z "$part" ]] || set -- --part "$part" "$@"
case "$scope" in
one-case) set -- --one-case "$@" ;;
smoke)
    set -- test_smoke.py "$@"
    KREMA_E2E_SHARDS=1
    KREMA_E2E_MULTI_OUTPUTS=0
    ;;
esac

shards="${KREMA_E2E_SHARDS:-1}"
if [[ "$shards" == auto ]]; then
    shards="$(auto_workers)"
fi
if ! [[ "$shards" =~ ^[0-9]+$ ]] || (( shards < 1 )); then
    echo "error: KREMA_E2E_SHARDS must be a positive integer or 'auto' (got '$shards')" >&2
    exit 64
fi

multi_outputs="${KREMA_E2E_MULTI_OUTPUTS:-0}"
[[ "$multi_outputs" == 0 || "$multi_outputs" == 1 ]] || {
    echo "error: KREMA_E2E_MULTI_OUTPUTS must be 0 or 1 (got '$multi_outputs')" >&2
    exit 64
}
if [[ "$multi_outputs" == 1 && "${KREMA_E2E_OUTPUT_COUNT:-1}" != 1 ]]; then
    echo "error: KREMA_E2E_MULTI_OUTPUTS=1 cannot be combined with KREMA_E2E_OUTPUT_COUNT=${KREMA_E2E_OUTPUT_COUNT}" >&2
    exit 64
fi

suite_start=$(now)
finish() {
    echo "[distro] suite: $(($(now) - suite_start))s"
    if [[ -n "$rootfs" ]]; then
        "$here/crashes.sh" report "$KREMA_E2E_ARTIFACTS" "$rootfs.installed/root" "$pkg_dir/debug" ||
            echo "::warning::no stacks of the crashes on $target"
    fi
    echo "[distro] total: $(($(now) - run_start))s"
    exit "$1"
}

if (( shards == 1 )) && [[ "$multi_outputs" == 0 ]]; then
    rc=0
    "$repo/tests/appium/run-e2e.sh" "$@" || rc=$?
    finish "$rc"
fi

# An interactive debug shell cannot run across concurrent workers.
for arg in "$@"; do
    [[ "$arg" != --shell ]] || {
        echo "error: --shell cannot be used with KREMA_E2E_SHARDS=$shards or KREMA_E2E_MULTI_OUTPUTS=$multi_outputs" >&2
        exit 64
    }
done

base_artifacts="$KREMA_E2E_ARTIFACTS"
base_volume="${KREMA_E2E_VOLUME:-}"
rm -rf "$base_artifacts"
mkdir -p "$base_artifacts"
if [[ "$multi_outputs" == 1 ]]; then
    (
        shopt -s nullglob
        stale=("$base_artifacts"-*out)
        (( ${#stale[@]} == 0 )) || rm -rf "${stale[@]}"
    )
fi

shard_dir="$(mktemp -d -t krema-e2e-shards.XXXXXX)"
shard_state="$shard_dir"

# <n>:<tests> per multi-output count; the pool begins queues in this order,
# so these come before the main queue.
queues=()
main_tests=0
if [[ "$multi_outputs" == 1 ]]; then
    discover_dir="$shard_dir/discover"
    mkdir -m 01777 "$discover_dir"
    discover_rc=0
    KREMA_E2E_LIST_MULTI_OUTPUTS=1 \
    KREMA_E2E_ARTIFACTS="$discover_dir" \
        "$repo/tests/appium/run-e2e.sh" "$@" >/dev/null || discover_rc=$?
    if (( discover_rc != 0 )); then
        rm -rf "$shard_dir"
        finish "$discover_rc"
    fi
    while IFS=$'\t' read -r out_n tests; do
        if (( out_n == 1 )); then
            main_tests="$tests"
        else
            queues+=("$out_n:$tests")
        fi
    done <"$discover_dir/multi-outputs.txt"
fi
# The main queue runs with the caller's KREMA_E2E_OUTPUT_COUNT (default 1)
# and reports the tests of the other output counts as skipped.
queues+=("main:$main_tests")

durations="${KREMA_E2E_DURATIONS:-$here/.cache/durations/$target.tsv}"

suite_args=("$@")
# run_session <queue> <worker>: one session container of the pool, which sets
# KREMA_E2E_WORKQUEUE and KREMA_E2E_SHARD.
run_session() {
    local queue="$1" worker="$2"
    local label="shard $worker" artifacts="$base_artifacts"
    local -a session_env=() session_args=()
    if [[ "$queue" != main ]]; then
        label="${queue}out shard $worker"
        artifacts="${base_artifacts}-${queue}out"
        session_env+=("KREMA_E2E_OUTPUT_COUNT=$queue")
        session_args+=(--only-matching-outputs)
    fi
    session_env+=("KREMA_E2E_ARTIFACTS=$artifacts/shard-$worker")
    # Per worker is enough: a worker never runs two sessions at once.
    [[ -z "$base_volume" ]] || session_env+=("KREMA_E2E_VOLUME=${base_volume}-shard-$worker")
    # pipefail: the status is run-e2e.sh's.
    env "${session_env[@]}" "$repo/tests/appium/run-e2e.sh" "${session_args[@]}" "${suite_args[@]}" 2>&1 |
        awk -v label="$label" '{ print "[" label "] " $0; fflush() }'
}

if [[ -n "${inputs:-}" ]]; then
    export KREMA_E2E_KNOWN="$shard_dir/known"
    "$here/passed_tests.py" known "$KREMA_E2E_PASSED" "$inputs" >"$KREMA_E2E_KNOWN"
    echo "[distro] not run again, passed before with the same inputs: $(wc -l <"$KREMA_E2E_KNOWN") tests"
fi

rc=0
e2e_pool "$shards" "$shard_dir" "$durations" run_session "${queues[@]}" || rc=$?
if [[ -n "${inputs:-}" ]]; then
    "$here/passed_tests.py" add "$KREMA_E2E_PASSED" "$inputs" "$shard_dir"/queue-*
    rm -f "$inputs"
fi
rm -rf "$shard_dir"
finish "$rc"
