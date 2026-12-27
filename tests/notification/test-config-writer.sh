#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# The writer changes the Do Not Disturb deadline in plasmanotifyrc. It must do
# so only for its recorder: on the E2E session's bus and in the config
# directory of the recorded Krema.
#
# Usage: run-with-kwin.sh test-config-writer.sh <krema_notification_config_writer>

. "$(dirname "$0")/../isolated-session.sh"
set -eu

writer=$1
rc=$XDG_CONFIG_HOME/plasmanotifyrc
# What entrypoint.sh and record_notifications.py set.
export KREMA_E2E_SESSION="$XDG_RUNTIME_DIR $WAYLAND_DISPLAY $DBUS_SESSION_BUS_ADDRESS"
export KREMA_E2E_CONFIG_HOME="$XDG_CONFIG_HOME"

fail() {
    echo "FAILED: $*" >&2
    exit 1
}

"$writer" --until 2100-01-01T00:00:00.000Z || fail "refused its recorder"
grep -q '^Until=2100,' "$rc" || fail "deadline not written"
before=$(cat "$rc")

# refuses <env arguments...>: also with the runner's own mark still set.
refuses() {
    status=0
    out=$(timeout 20 env "$@" "$writer" --clear 2>&1) || status=$?
    [ "$status" = 2 ] || fail "env $* (exit $status): $out"
    case $out in
    "Refusing to run outside the private E2E session"*) ;;
    *) fail "env $*: $out" ;;
    esac
    [ "$(cat "$rc")" = "$before" ] || fail "env $*: plasmanotifyrc changed"
}
for name in KREMA_E2E_SESSION KREMA_E2E_CONFIG_HOME DBUS_SESSION_BUS_ADDRESS XDG_CONFIG_HOME XDG_RUNTIME_DIR WAYLAND_DISPLAY; do
    refuses -u "$name"
    refuses "$name=$XDG_RUNTIME_DIR/host"
done
refuses WAYLAND_SOCKET=99
refuses -u KREMA_E2E_SESSION -u KREMA_E2E_CONFIG_HOME

"$writer" --clear || fail "refused its recorder"
! grep -q '^Until' "$rc" || fail "deadline not cleared"
