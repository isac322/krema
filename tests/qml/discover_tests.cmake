# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Asks the Qt Quick Test runner for the test functions of each file and writes a
# CTest script that runs them in groups (see ../GroupedTests.cmake), with one
# test per function, "qml_<file>: <TestCase>::<function>". The runner still calls
# init(), cleanup() and every row of a _data() function.
#
# Run by the build of krema_qml_tests (see CMakeLists.txt), with:
#   TEST_EXECUTABLE   the runner
#   TEST_SOURCE_DIR   directory of the test files
#   TEST_FILES        <name without .qml>=<number of groups> for each
#   TEST_ALONE        "<file>: <TestCase>::<function>" of each that gets a group of
#                     its own
#   TEST_PROPERTIES   CTest properties of every group
#   TEST_ENVIRONMENT  environment of every group, also used to list the functions
#   TEST_XDG_DIR      parent of the private XDG directories of the files
#   TEST_DIR          directory for lists and results
#   CTEST_FILE        the script to write

cmake_minimum_required(VERSION 3.22)
include(${CMAKE_CURRENT_LIST_DIR}/../write-groups.cmake)

# A failure below must not leave an outdated list behind.
file(REMOVE "${CTEST_FILE}")

foreach(entry IN LISTS TEST_ENVIRONMENT)
    string(REGEX MATCH "^([^=]+)=(.*)$" entry "${entry}")
    set(ENV{${CMAKE_MATCH_1}} "${CMAKE_MATCH_2}")
endforeach()
set(ENV{XDG_CONFIG_HOME} "${TEST_XDG_DIR}/discovery/config")
set(ENV{XDG_CACHE_HOME} "${TEST_XDG_DIR}/discovery/cache")
# The runner prints the list with qDebug(), which distributions turn off by
# default or send to the journal, and which the user's pattern would decorate.
set(ENV{QT_LOGGING_RULES} "default.debug=true")
set(ENV{QT_FORCE_STDERR_LOGGING} 1)
set(ENV{QT_MESSAGE_PATTERN} "%{message}")

set(script "")
foreach(entry IN LISTS TEST_FILES)
    string(REGEX MATCH "^(.+)=([0-9]+)$" entry "${entry}")
    set(file "${CMAKE_MATCH_1}")
    set(groups "${CMAKE_MATCH_2}")
    set(path "${TEST_SOURCE_DIR}/${file}.qml")
    # Usually well below a second; the limit only ends a runner that hangs.
    execute_process(
        COMMAND "${TEST_EXECUTABLE}" -input "${path}" -functions
        OUTPUT_VARIABLE listing
        ERROR_VARIABLE listing
        RESULT_VARIABLE result
        TIMEOUT 120
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Cannot list the test functions of ${path} (${result}):\n${listing}")
    endif()

    string(REGEX MATCHALL "[^\r\n;]*::(test|benchmark)_[^\r\n;:()]*\\(\\)" functions "${listing}")
    # Listed twice when a TestCase overrides a function of its base type.
    list(REMOVE_DUPLICATES functions)
    if(NOT functions)
        message(FATAL_ERROR "${path} lists no test functions:\n${listing}")
    endif()

    set(alone "")
    foreach(entry IN LISTS TEST_ALONE)
        if(entry MATCHES "^${file}: (.+)$")
            list(APPEND alone "${CMAKE_MATCH_1}")
        endif()
    endforeach()
    list(TRANSFORM functions REPLACE "\\(\\)$" "")
    foreach(function IN LISTS functions)
        # The runner selects functions by TestCase name and would run nothing.
        if(function MATCHES "^::")
            message(FATAL_ERROR "${path}: the TestCase of ${function} has no name")
        endif()
    endforeach()
    write_groups(script
        NAME "qml_${file}"
        FORMAT qttest
        PREFIX "qml_${file}"
        GROUPS ${groups}
        DIRECTORY "${TEST_DIR}"
        PROPERTIES ${TEST_PROPERTIES}
        ENVIRONMENT ${TEST_ENVIRONMENT}
            # Private, because the files run at the same time.
            "XDG_CONFIG_HOME=${TEST_XDG_DIR}/${file}/config"
            "XDG_CACHE_HOME=${TEST_XDG_DIR}/${file}/cache"
        LABELS qml
        CASES ${functions}
        ALONE ${alone}
        # Beyond a number of warnings the runner ignores further ones.
        COMMAND "${TEST_EXECUTABLE}" -maxwarnings 0 -input "${path}" -o @RESULTS@,txt -o -,txt
    )
endforeach()

file(WRITE "${CTEST_FILE}" "${script}")
