# shellcheck shell=sh disable=SC2154 # _value is set by eval
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Sourced first by test scripts that run-with-kwin.sh starts. Ends the script
# unless it runs in that private session: outside it, the script would act on
# the running desktop. The same check as isolatedsession.h.

_wrong=
# _expect <variable> <value>
_expect() {
    eval "_value=\${$1:-}"
    [ "$_value" = "$2" ] || _wrong=${_wrong:-$1}
}
[ -n "${KREMA_TEST_SESSION:-}" ] || _wrong=KREMA_TEST_SESSION
_expect DBUS_SESSION_BUS_ADDRESS "unix:path=${KREMA_TEST_SESSION:-}/bus"
_expect WAYLAND_DISPLAY krema-test
_expect WAYLAND_SOCKET ""
_expect DISPLAY ""
_expect XDG_RUNTIME_DIR "${KREMA_TEST_SESSION:-}/runtime"
_expect XDG_CONFIG_HOME "${KREMA_TEST_SESSION:-}/config"
_expect XDG_DATA_HOME "${KREMA_TEST_SESSION:-}/data"
_expect XDG_CACHE_HOME "${KREMA_TEST_SESSION:-}/cache"
_expect XDG_STATE_HOME "${KREMA_TEST_SESSION:-}/state"
if [ -n "$_wrong" ]; then
    echo "Refusing to run outside the private test session ($_wrong): this test could act on your desktop." >&2
    echo "Run it with: ctest --test-dir <build directory> --output-on-failure -R krema_" >&2
    exit 2
fi
