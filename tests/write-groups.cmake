# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# For the scripts that list the test cases of a program after its build. See
# GroupedTests.cmake.

# Appends the CTest tests of one program to the variable @p output.
#   NAME        of the program, for the names of the groups
#   FORMAT      of its results: catch2 or qttest (group-result.sh)
#   PREFIX      before the name of each case, "<prefix>: <case>"; may be empty
#   GROUPS      number of processes
#   DIRECTORY   for lists and results
#   PROPERTIES  CTest properties of the groups
#   ENVIRONMENT of the groups
#   LABELS      of all tests
#   CASES       names of the cases
#   ALONE       those that take so long that each gets a group of its own
#   COMMAND     runs the cases that are appended to it (qttest), or those listed
#               in the file that is (catch2). @RESULTS@ is the file to write.
function(write_groups output)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "NAME;FORMAT;PREFIX;GROUPS;DIRECTORY;LABELS" "PROPERTIES;ENVIRONMENT;CASES;ALONE;COMMAND")
    set(tests "${${output}}")
    set(scripts ${CMAKE_CURRENT_FUNCTION_LIST_DIR})

    foreach(case IN LISTS ARG_ALONE)
        if(NOT case IN_LIST ARG_CASES)
            message(FATAL_ERROR "${ARG_NAME} has no test case \"${case}\" to run alone")
        endif()
        list(REMOVE_ITEM ARG_CASES "${case}")
    endforeach()
    list(LENGTH ARG_CASES count)
    if(count LESS ARG_GROUPS)
        set(ARG_GROUPS ${count})
    endif()
    foreach(group RANGE 1 ${ARG_GROUPS})
        set(cases_${group} "")
    endforeach()
    set(next 0)
    foreach(case IN LISTS ARG_CASES)
        math(EXPR group "${next} % ${ARG_GROUPS} + 1")
        list(APPEND cases_${group} "${case}")
        math(EXPR next "${next} + 1")
    endforeach()
    # CTest starts the tests with the highest cost first.
    foreach(case IN LISTS ARG_ALONE)
        math(EXPR ARG_GROUPS "${ARG_GROUPS} + 1")
        set(cases_${ARG_GROUPS} "${case}")
        set(cost_${ARG_GROUPS} " COST 1000")
    endforeach()

    set(quoted_properties "")
    foreach(property IN LISTS ARG_PROPERTIES)
        string(APPEND quoted_properties " [==[${property}]==]")
    endforeach()
    if(ARG_ENVIRONMENT)
        string(APPEND quoted_properties " ENVIRONMENT [==[${ARG_ENVIRONMENT}]==]")
    endif()
    file(MAKE_DIRECTORY "${ARG_DIRECTORY}")
    foreach(group RANGE 1 ${ARG_GROUPS})
        set(results "${ARG_DIRECTORY}/${ARG_NAME}.${group}.results")
        set(fixture "${ARG_NAME}.${group}")
        if(ARG_FORMAT STREQUAL "catch2")
            set(names "${ARG_DIRECTORY}/${ARG_NAME}.${group}.names")
            list(JOIN cases_${group} "\n" lines)
            # Has a meaning in a test spec, even in a quoted name.
            string(REGEX REPLACE "([][,\\])" "\\\\\\1" lines "${lines}")
            file(WRITE "${names}" "${lines}\n")
            set(arguments "${names}")
        else()
            set(arguments ${cases_${group}})
        endif()
        set(command "")
        foreach(argument IN LISTS ARG_COMMAND arguments)
            string(REPLACE "@RESULTS@" "${results}" argument "${argument}")
            string(APPEND command " [==[${argument}]==]")
        endforeach()
        # No spaces: before 4.1, CTest cannot read back how long a test with a
        # space in its name took, and then does not start the long ones first.
        set(name "${ARG_NAME}:group-${group}-of-${ARG_GROUPS}")
        string(APPEND tests
            "add_test([==[${name}]==] [==[${scripts}/run-group.sh]==] [==[${results}]==]${command})\n"
            "set_tests_properties([==[${name}]==] PROPERTIES FIXTURES_SETUP [==[${fixture}]==] LABELS [==[${ARG_LABELS}]==]${cost_${group}}${quoted_properties})\n"
        )
        foreach(case IN LISTS cases_${group})
            set(name "${case}")
            if(ARG_PREFIX)
                set(name "${ARG_PREFIX}: ${case}")
            endif()
            string(APPEND tests
                "add_test([==[${name}]==] [==[${scripts}/group-result.sh]==] ${ARG_FORMAT} [==[${results}]==] [==[${case}]==])\n"
                "set_tests_properties([==[${name}]==] PROPERTIES FIXTURES_REQUIRED [==[${fixture}]==] LABELS [==[${ARG_LABELS}]==] SKIP_RETURN_CODE 4 TIMEOUT 60)\n"
            )
        endforeach()
    endforeach()
    set(${output} "${tests}" PARENT_SCOPE)
endfunction()
