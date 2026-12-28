#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Runs a group of test cases (GroupedTests.cmake). The command writes the result
# of each case to the results file; its output is kept in <results file>.log.
#
# A failed case is reported by group-result.sh, and the group passes. The group
# fails if the program does and no case has failed: it crashed, for example.
#
# Usage: run-group.sh <results file> <command> [args...]

set -eu

results=$1
shift
rm -f "$results" "$results.log"

status=0
"$@" >"$results.log" 2>&1 || status=$?
cat "$results.log"
# The program may have ended before it wrote anything.
touch "$results"

# Catch2 exits with 4 when all cases were skipped.
if [ "$status" -eq 0 ] || [ "$status" -eq 4 ] || grep -qE '^(:test-result: FAIL|FAIL!)' "$results"; then
    exit 0
fi
echo "The program ended with status $status." | tee -a "$results.log"
exit "$status"
