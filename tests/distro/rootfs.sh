#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# The CI images as mounted root filesystems, run with podman instead of
# docker. Pulling an image unpacks every file of it, which takes most of the
# pull; here a job downloads one compressed read-only file and mounts it, and
# only what is read gets decompressed.
#
#   tests/distro/rootfs.sh pull <target>|ctest <dir>
#   tests/distro/rootfs.sh build <kind> <target> <dir>   (<kind> ctest: target "")
#   tests/distro/rootfs.sh publish <target>|ctest
#   tests/distro/rootfs.sh release <dir>
#
# The trees of a target are <dir>/builder and <dir>/runtime, the one of the
# CTest image is <dir>/ctest: the images of tests/distro/image/Dockerfile and
# tests/appium/Dockerfile, file by file.
#
#   pull      mounts them from the published file (image-ref.sh rootfs). Fails
#             when there is none, e.g. in a pull request that changes an image
#             input; the trees are then made with `build`.
#   build     builds one tree with docker, straight into <dir>/<kind>.
#   publish   builds the trees of a target and pushes them as one file
#             (.github/workflows/ci-images.yml). It stores a file that is in
#             both trees once: they share most of a distro.
#   release   unmounts and deletes <dir>.
#
# Needs Linux, sudo, and podman 5.4 or later with its artifact commands. Only
# CI uses it (KREMA_CI_ROOTFS, see run-distro-e2e.sh); everywhere else the
# docker images do the same work.
#
# Sourced (by build-package.sh and run-distro-e2e.sh), it only defines the
# rootfs_* functions.

_rf_here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
_rf_repo="$(cd -- "$_rf_here/../.." && pwd)"
# shellcheck source=tests/distro/image-ref.sh
. "$_rf_here/image-ref.sh"

# rootfs_podman <args...>: podman as root, which may mount and own the trees.
rootfs_podman() { sudo podman "$@"; }

# rootfs_artifact <pull|push> <ref>: with the credentials of `docker login`,
# which root's podman does not look for in the caller's home.
rootfs_artifact() {
    local -a auth=()
    [[ ! -f "${DOCKER_CONFIG:-$HOME/.docker}/config.json" ]] || auth=(--authfile "${DOCKER_CONFIG:-$HOME/.docker}/config.json")
    rootfs_podman artifact "$1" --quiet "${auth[@]}" "$2" >&2
}

# rootfs_args <tree>: sets ROOTFS_ARGS, what `podman run` takes in place of an
# image and its environment. Writes of the container are thrown away. Like
# docker, no limit on the number of threads.
rootfs_args() {
    ROOTFS_ARGS=(--pids-limit=-1 --env-file "$1/usr/local/lib/krema-ci.env" --rootfs "$1:O")
}

# rootfs_layer <tree> <dir>: <tree> under a writable layer at <dir>/root, which
# stays after the container; sets ROOTFS_ARGS to run in it.
rootfs_layer() {
    sudo mkdir -p "$2/root" "$2/upper" "$2/work"
    sudo mount -t overlay overlay -o "lowerdir=$1,upperdir=$2/upper,workdir=$2/work" "$2/root"
    ROOTFS_ARGS=(--pids-limit=-1 --env-file "$2/root/usr/local/lib/krema-ci.env" --rootfs "$2/root")
}

rootfs_pull() {
    local set="$1" dir="$2" ref
    ref="$(ci_image_ref rootfs "$set")" || return 64
    mkdir -p "$dir"
    rootfs_artifact pull "$ref" || return 1
    mkdir "$dir.parts"
    rootfs_podman artifact extract "$ref" "$dir.parts" || return 1
    rootfs_podman artifact rm "$ref" >/dev/null || return 1
    cat "$dir.parts"/* >"$dir.squashfs" || return 1
    sudo rm -rf "$dir.parts"
    sudo mount -t squashfs -o loop,ro "$dir.squashfs" "$dir" || return 1
    echo "[rootfs] $ref: mounted" >&2
}

rootfs_build() {
    local kind="$1" target="$2" dir="$3"
    sudo mkdir -p "$dir/$kind"
    "$_rf_here/build-ci-image.sh" --tar "$kind" ${target:+"$target"} |
        sudo tar -xp --numeric-owner --xattrs --xattrs-include='*' -C "$dir/$kind"
}

rootfs_kinds() { if [[ "$1" == ctest ]]; then echo ctest; else echo builder runtime; fi; }

rootfs_publish() {
    local set="$1" ref kind work
    ref="$(ci_image_ref rootfs "$set")"
    work="$(mktemp -d)"
    for kind in $(rootfs_kinds "$set"); do
        rootfs_build "$kind" "${set#ctest}" "$work/trees"
    done
    sudo mksquashfs "$work/trees" "$work/rootfs.squashfs" -comp zstd -Xcompression-level 9 -noappend -quiet -no-progress >&2
    # In parts, which are downloaded side by side.
    mkdir "$work/parts"
    split --number=8 --numeric-suffixes "$work/rootfs.squashfs" "$work/parts/rootfs.squashfs."
    rootfs_podman artifact add "$ref" "$work"/parts/* >/dev/null
    rootfs_artifact push "$ref"
    sudo rm -rf "$work"
    echo "$ref"
}

rootfs_release() {
    local dir="$1"
    if mountpoint -q "$dir/root"; then
        sudo umount "$dir/root"
    fi
    if mountpoint -q "$dir"; then
        sudo umount "$dir"
    fi
    sudo rm -rf "$dir" "$dir.squashfs" "$dir.parts"
}

if [[ "${BASH_SOURCE[0]}" == "$0" ]]; then
    set -euo pipefail
    case "${1:-}:$#" in
    pull:3 | build:4 | publish:2 | release:2) "rootfs_$1" "${@:2}" ;;
    *)
        awk 'NR > 4 && /^#/ { sub(/^# ?/, ""); print; next } NR > 4 { exit }' "$0" >&2
        exit 64
        ;;
    esac
fi
