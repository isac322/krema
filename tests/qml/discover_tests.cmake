# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Asks the Qt Quick Test runner for the test functions of each file and writes a
# CTest script with one test per function, "qml_<file>: <TestCase>::<function>".
# The runner still calls init(), cleanup() and every row of a _data() function.
#
# Run by the build of krema_qml_tests (see CMakeLists.txt), with:
#   TEST_EXECUTABLE   the runner
#   TEST_SOURCE_DIR   directory of the test files
#   TEST_FILES        their names, without .qml
#   TEST_PROPERTIES   CTest properties of every test
#   TEST_ENVIRONMENT  environment of every test, also used to list them
#   TEST_XDG_DIR      parent of the private XDG directories of the tests
#   CTEST_FILE        the script to write

cmake_minimum_required(VERSION 3.22)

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

list(JOIN TEST_PROPERTIES " " properties)
set(script "")
foreach(file IN LISTS TEST_FILES)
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

    foreach(function IN LISTS functions)
        string(REPLACE "()" "" function "${function}")
        # The runner selects functions by TestCase name and would run nothing.
        if(function MATCHES "^::")
            message(FATAL_ERROR "${path}: the TestCase of ${function} has no name")
        endif()
        set(name "qml_${file}: ${function}")
        # Private, because the functions of all files run at the same time.
        string(REPLACE "::" "-" directory "${TEST_XDG_DIR}/${file}/${function}")
        set(environment
            ${TEST_ENVIRONMENT}
            "XDG_CONFIG_HOME=${directory}/config"
            "XDG_CACHE_HOME=${directory}/cache"
        )
        string(APPEND script
            "add_test([==[${name}]==] [==[${TEST_EXECUTABLE}]==] -input [==[${path}]==] [==[${function}]==])\n"
            "set_tests_properties([==[${name}]==] PROPERTIES ${properties} ENVIRONMENT [==[${environment}]==])\n"
        )
    endforeach()
endforeach()

file(WRITE "${CTEST_FILE}" "${script}")
