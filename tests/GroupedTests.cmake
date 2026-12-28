# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Starting a compositor, a dock or a QML engine takes far more time than most
# test cases. So a program runs its cases in a few groups, one process each, and
# every case is a CTest test of its own that reports what the group found:
#
#   "<name>: group <n> of <groups>"  runs the program and keeps its results
#   "<case>"                         one result (a CTest fixture requires the group)
#
# "ctest -R <case>" runs the group of the case first. Cases of one program share
# a process, so each has to leave behind what the next one needs. Use
# catch_discover_tests() for cases that need a process of their own.
#
# krema_discover_grouped_tests(<target of a Catch2 program>
#     [GROUPS <n>]         processes to spread the cases over, 1 by default
#     [ALONE <case>...]    cases so long that each gets one more process
#     [PREFIX <text>]      names the cases "<text>: <case>"
#     [SPEC <test spec>]   only these cases
#     [LAUNCHER <command>...]
#     [PROPERTIES <property> <value>...]   of the groups
# )

set(KREMA_GROUPED_TESTS_DIR ${CMAKE_CURRENT_LIST_DIR})

# Includes the CTest script @p file that the build of @p target writes. Without
# a build there is no list: fail, under the label of the tests if they have one,
# instead of finding nothing to run.
function(krema_include_discovered_tests target file label)
    set(include_file ${file}.include.cmake)
    file(WRITE ${include_file}
"if(EXISTS [==[${file}]==])
    include([==[${file}]==])
else()
    add_test(${target}_NOT_BUILT ${target}_NOT_BUILT)
    set_tests_properties(${target}_NOT_BUILT PROPERTIES LABELS [==[${label}]==])
endif()
")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${include_file})
endfunction()

function(krema_discover_grouped_tests target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "GROUPS;PREFIX;SPEC" "ALONE;LAUNCHER;PROPERTIES")
    if(NOT ARG_GROUPS)
        set(ARG_GROUPS 1)
    endif()
    set(file ${CMAKE_CURRENT_BINARY_DIR}/${target}_groups.cmake)
    add_custom_command(TARGET ${target} POST_BUILD
        BYPRODUCTS ${file}
        COMMAND ${CMAKE_COMMAND}
            -D "TEST_NAME=${target}"
            -D "TEST_COMMAND=${ARG_LAUNCHER};$<TARGET_FILE:${target}>"
            -D "TEST_GROUPS=${ARG_GROUPS}"
            -D "TEST_ALONE=${ARG_ALONE}"
            -D "TEST_PREFIX=${ARG_PREFIX}"
            -D "TEST_SPEC=${ARG_SPEC}"
            -D "TEST_PROPERTIES=${ARG_PROPERTIES}"
            -D "TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/groups"
            -D "CTEST_FILE=${file}"
            -P ${KREMA_GROUPED_TESTS_DIR}/discover-catch2.cmake
        VERBATIM
    )
    set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS
        ${KREMA_GROUPED_TESTS_DIR}/discover-catch2.cmake
        ${KREMA_GROUPED_TESTS_DIR}/write-groups.cmake
    )
    krema_include_discovered_tests(${target} ${file} "")
endfunction()
