#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Reports the result of one test case that run-group.sh ran, on failure with the
# output of its whole group. Exits with 4 if the case was skipped.
#
# Usage: group-result.sh catch2|qttest <results file> <case>

set -eu

format=$1
results=$2
name=$3

passed=
failed=
skipped=
while IFS= read -r line; do
    case $format:$line in
    "catch2::test-result: PASS $name" | "catch2::test-result: XFAIL $name") passed=1 ;;
    "catch2::test-result: SKIP $name") skipped=1 ;;
    "catch2::test-result: FAIL $name") failed=1 ;;
    # A test function reports each row of its data, "<TestCase>::<function>(<row>)".
    "qttest:PASS   : "*"::$name("*) passed=1 ;;
    "qttest:SKIP   : "*"::$name("*) passed=1 ;;
    "qttest:FAIL!  : "*"::$name("* | "qttest:XPASS  : "*"::$name("*) failed=1 ;;
    esac
done <"$results"

if [ -z "$failed" ]; then
    if [ -n "$passed" ]; then
        exit 0
    fi
    if [ -n "$skipped" ]; then
        exit 4
    fi
    echo "$name did not come to its end."
fi
cat "$results.log"
exit 1
