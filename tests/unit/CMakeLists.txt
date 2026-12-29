# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

find_package(Qt6 REQUIRED COMPONENTS Sql Test)

add_executable(krema_unit_tests
    smoke_test.cpp
    test_catch2_cleanup.cpp
    test_zoom_calculator.cpp
    test_pointer_glide.cpp
    test_surface_geometry.cpp
    test_input_region.cpp
    test_panel_inset.cpp
    test_output_order.cpp
    test_attention_reveal.cpp
    test_minimize_target.cpp
    test_background_opacity.cpp
    test_border_color.cpp
    test_kwin_blur.cpp
    test_liquid_glass.cpp
    test_decorations.cpp
    test_menu_layout.cpp
    test_settings_autosave.cpp
    test_settings_history.cpp
    test_settings_migration.cpp
    test_taskiconprovider.cpp
    test_desktop_actions.cpp
    test_recent_files.cpp
    test_window_actions.cpp
    test_drag_files.cpp
    test_offthread.cpp
    test_trash.cpp
    test_dock_item_sources.cpp
    test_folder_stacks.cpp
    test_popup_placement.cpp
    test_app_menu_model.cpp
    test_media_owner.cpp
    test_whole_gc.cpp
)

# Catch2's fatal assertions must unwind scoped fixtures.
kde_target_enable_exceptions(krema_unit_tests PRIVATE)

# Some distributions build with these: undefined calls such as std::clamp() with
# crossed bounds must fail here first.
target_compile_definitions(krema_unit_tests PRIVATE _GLIBCXX_ASSERTIONS)
# test_whole_gc.cpp looks for the places that create QML engines.
target_compile_definitions(krema_unit_tests PRIVATE KREMA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

target_link_libraries(krema_unit_tests PRIVATE
    Catch2::Catch2WithMain
    Qt6::Sql
    Qt6::Test
    krema_lib
)

# test_recent_files.cpp holds up the file checks of krema_lib.
target_link_options(krema_unit_tests PRIVATE -Wl,--wrap=stat)

target_include_directories(krema_unit_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

krema_discover_grouped_tests(krema_unit_tests
    GROUPS 3
    SPEC "~[catch2-cleanup]"
    PROPERTIES TIMEOUT 120
)
# The fatal-assertion regression needs both cases in the same process.
add_test(NAME krema_catch2_cleanup
    COMMAND krema_unit_tests "[catch2-cleanup]" --order lex --rng-seed 1564808301
)
set_tests_properties(krema_catch2_cleanup PROPERTIES TIMEOUT 30)

# The E2E wait contracts need neither a compositor nor the AT-SPI packages.
find_program(KREMA_TEST_PYTHON_EXECUTABLE python3)
if(KREMA_TEST_PYTHON_EXECUTABLE)
    add_test(NAME krema_e2e_waits
        COMMAND ${KREMA_TEST_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_e2e_waits.py
    )
    set_tests_properties(krema_e2e_waits PROPERTIES TIMEOUT 30)
    add_test(NAME krema_e2e_passed_tests
        COMMAND ${KREMA_TEST_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_passed_tests.py
    )
    set_tests_properties(krema_e2e_passed_tests PROPERTIES TIMEOUT 30)
    add_test(NAME krema_e2e_distro_plan
        COMMAND ${KREMA_TEST_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_distro_plan.py
    )
    set_tests_properties(krema_e2e_distro_plan PROPERTIES TIMEOUT 30)
    foreach(case MultiOutputDiscoveryAndFilterTests OneCaseTests PartTests DynamicWorkqueueTests WorkerPoolTests PrivateSessionTests EventDrivenOraclePumpTests)
        add_test(NAME krema_e2e_scheduling:${case}
            COMMAND ${KREMA_TEST_PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_e2e_scheduling.py ${case}
        )
        # Only against a hang: some start pytest dozens of times.
        set_tests_properties(krema_e2e_scheduling:${case} PROPERTIES TIMEOUT 300)
    endforeach()
endif()
