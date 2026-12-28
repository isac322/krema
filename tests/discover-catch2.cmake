# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Asks a Catch2 program for its test cases and writes a CTest script that runs
# them in groups. Run by the build of the program; see GroupedTests.cmake for
# the variables.

cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/write-groups.cmake)

# A failure below must not leave an outdated list behind.
file(REMOVE "${CTEST_FILE}")

file(MAKE_DIRECTORY "${TEST_DIR}")
set(listing "${TEST_DIR}/${TEST_NAME}.names")
execute_process(
    COMMAND ${TEST_COMMAND} ${TEST_SPEC} --list-tests --verbosity quiet --order decl --out "${listing}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 120
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Cannot list the test cases of ${TEST_NAME} (${result}):\n${output}")
endif()
file(STRINGS "${listing}" cases ENCODING UTF-8)
if(NOT cases)
    message(FATAL_ERROR "${TEST_NAME} lists no test cases:\n${output}")
endif()

set(script "")
write_groups(script
    NAME "${TEST_NAME}"
    FORMAT catch2
    PREFIX "${TEST_PREFIX}"
    GROUPS ${TEST_GROUPS}
    DIRECTORY "${TEST_DIR}"
    PROPERTIES ${TEST_PROPERTIES}
    CASES ${cases}
    ALONE ${TEST_ALONE}
    COMMAND ${TEST_COMMAND} --order decl --durations yes --reporter console --reporter automake::out=@RESULTS@ --input-file
)
file(WRITE "${CTEST_FILE}" "${script}")
