#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Prints "<KWin> <Qt>" of the distro it runs in, e.g. "6.8.4 6.12.1". Piped into
# a container by versions.sh and run-distro-e2e.sh. The library files are named
# after the full version: libkwin.so.6.8.4.

set -eu

version() {
    library=$(ldconfig -p | sed -n "s/^[[:space:]]*$1\.so\.6 .* => //p" | head -n 1)
    library=$(readlink -f "$library")
    case "$library" in
    *.so.6.*.*) echo "${library##*.so.}" ;;
    *) echo "error: no version of $1 in '$library'" >&2; return 1 ;;
    esac
}

kwin=$(version libkwin)
qt=$(version libQt6Core)
echo "$kwin $qt"
