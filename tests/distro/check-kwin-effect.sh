#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Fails unless the installed krema package has the KWin effect for the KWin of
# this distro, where Qt looks for it, and with all libraries and symbols that it
# needs. Nobody else would notice: without the effect krema draws Acrylic and
# Liquid Glass itself, and the packages leave the effect out of their automatic
# dependencies. Piped into the container by run-distro-e2e.sh.
#
#   check-kwin-effect.sh <target> <KWin version> <first supported> <first unsupported>

set -eu

target=$1 kwin=$2 first=$3 end=$4

# older <a> <b>: a < b
older() {
    [ "$1" != "$2" ] && [ "$(printf '%s\n' "$1" "$2" | sort -V | head -n 1)" = "$1" ]
}

if older "$kwin" "$first" || ! older "$kwin" "$end"; then
    echo "[distro] kwin-effect: none for KWin $kwin"
    exit 0
fi
# krema.spec builds none there: the KWin of Fedora 42 on OBS is too old.
if [ "$target" = fedora-42 ]; then
    echo "[distro] kwin-effect: none for $target"
    exit 0
fi

libkwin=$(ldconfig -p | sed -n 's/^[[:space:]]*libkwin\.so\.6 .* => //p' | head -n 1)
effect=${libkwin%/*}/qt6/plugins/kwin/effects/plugins/krema_material_$(echo "$kwin" | tr . _).so

if [ ! -f "$effect" ]; then
    echo "error: the krema package has no KWin effect for KWin $kwin: $effect is missing. Installed:" >&2
    find /usr -name 'krema_material*' >&2
    exit 1
fi
problem='not found|undefined symbol'
if ! report=$(ldd -r "$effect" 2>&1) || echo "$report" | grep -qE "$problem"; then
    echo "error: KWin $kwin cannot load $effect:" >&2
    echo "$report" | grep -E "$problem" >&2 || echo "$report" >&2
    exit 1
fi
echo "[distro] kwin-effect: $effect"
