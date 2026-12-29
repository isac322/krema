# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

# GUI integration tests: real dock shells on a private KWin virtual compositor.
# Tests use two outputs by default; selected-monitor coverage uses three.
find_program(KWIN_WAYLAND_EXECUTABLE kwin_wayland)
find_program(DBUS_DAEMON_EXECUTABLE dbus-daemon)
find_program(KREMA_TEST_PYTHON_EXECUTABLE python3)
find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(krema_kwin_tests
    test_primary_output.cpp
)

# Catch2's fatal assertions must unwind scoped fixtures.
kde_target_enable_exceptions(krema_kwin_tests PRIVATE)

add_executable(krema_selected_output_tests
    test_selected_outputs.cpp
)

kde_target_enable_exceptions(krema_selected_output_tests PRIVATE)

target_link_libraries(krema_selected_output_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

target_link_libraries(krema_kwin_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

target_include_directories(krema_kwin_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/tests
)

target_include_directories(krema_selected_output_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/tests
)

# Grouped-task click/wheel actions. A separate binary because
# krema_kwin_tests forces the layer-shell integration process-wide, while this
# test spawns itself as an ordinary two-window app.
add_executable(krema_grouped_activation_tests
    test_grouped_activation.cpp
)

kde_target_enable_exceptions(krema_grouped_activation_tests PRIVATE)

target_link_libraries(krema_grouped_activation_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)
add_executable(krema_task_icons_tests
    test_task_icons.cpp
)

kde_target_enable_exceptions(krema_task_icons_tests PRIVATE)

target_link_libraries(krema_task_icons_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_launch_in_place_tests
    test_launch_in_place.cpp
)

# Catch2 throws on REQUIRE failures; unwind fixture objects before the next case.
kde_target_enable_exceptions(krema_launch_in_place_tests PRIVATE)

target_link_libraries(krema_launch_in_place_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)


add_executable(krema_showdesktop_tests
    test_show_desktop.cpp
)

kde_target_enable_exceptions(krema_showdesktop_tests PRIVATE)

target_link_libraries(krema_showdesktop_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_minimize_reveal_tests
    test_minimize_reveal.cpp
)

kde_target_enable_exceptions(krema_minimize_reveal_tests PRIVATE)

target_link_libraries(krema_minimize_reveal_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_background_blur_tests
    test_background_blur.cpp
)

kde_target_enable_exceptions(krema_background_blur_tests PRIVATE)

target_link_libraries(krema_background_blur_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_liquid_glass_tests
    test_liquid_glass.cpp
)

kde_target_enable_exceptions(krema_liquid_glass_tests PRIVATE)

target_link_libraries(krema_liquid_glass_tests PRIVATE
    Catch2::Catch2
    Qt6::GuiPrivate
    Qt6::Test
    krema_lib
)

# The test loads the plugin into KWin instead of linking it.
if(TARGET krema_liquidglass)
    add_dependencies(krema_liquid_glass_tests krema_liquidglass)
endif()

add_executable(krema_tooltip_tests
    test_tooltip_geometry.cpp
)

kde_target_enable_exceptions(krema_tooltip_tests PRIVATE)

target_link_libraries(krema_tooltip_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_hittest_tests
    test_dock_hit_test.cpp
)

kde_target_enable_exceptions(krema_hittest_tests PRIVATE)

target_link_libraries(krema_hittest_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_preview_tests
    test_preview_setting.cpp
)

kde_target_enable_exceptions(krema_preview_tests PRIVATE)

target_link_libraries(krema_preview_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_delegate_geometry_tests
    test_delegate_geometry.cpp
)

kde_target_enable_exceptions(krema_delegate_geometry_tests PRIVATE)

target_link_libraries(krema_delegate_geometry_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

# Floating gap measured from panels (issue #90). A separate binary because it
# spawns itself as a stand-in panel process (a pid other than Krema's).
add_executable(krema_panel_margin_tests
    test_panel_margin.cpp
)

kde_target_enable_exceptions(krema_panel_margin_tests PRIVATE)

target_link_libraries(krema_panel_margin_tests PRIVATE
    Catch2::Catch2
    KF6::KirigamiPlatform
    Qt6::Test
    krema_lib
)

add_executable(krema_window_hider_tests
    test_window_hider.cpp
)

kde_target_enable_exceptions(krema_window_hider_tests PRIVATE)

target_link_libraries(krema_window_hider_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    Qt6::GuiPrivate
    krema_lib
)

add_executable(krema_app_menu_tests
    test_app_menu.cpp
)

kde_target_enable_exceptions(krema_app_menu_tests PRIVATE)

target_link_libraries(krema_app_menu_tests PRIVATE
    Catch2::Catch2
    Qt6::GuiPrivate
    Qt6::Test
    Qt6::WaylandClientPrivate
    krema_lib
)

add_executable(krema_icon_shadow_tests
    test_icon_shadow.cpp
)
kde_target_enable_exceptions(krema_icon_shadow_tests PRIVATE)
target_link_libraries(krema_icon_shadow_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

# How Krema loads its KWin scripts, next to those of other applications.
add_executable(krema_kwin_script_tests
    test_kwin_scripts.cpp
)

kde_target_enable_exceptions(krema_kwin_script_tests PRIVATE)

target_link_libraries(krema_kwin_script_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

if(KWIN_WAYLAND_EXECUTABLE AND DBUS_DAEMON_EXECUTABLE AND KREMA_TEST_PYTHON_EXECUTABLE)
    # Each executable of this directory, so that a new one cannot be forgotten.
    set(guarded_tests)
    get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
        get_target_property(type ${target} TYPE)
        if(type STREQUAL "EXECUTABLE")
            list(APPEND guarded_tests $<TARGET_FILE:${target}>)
        endif()
    endforeach()
    add_test(NAME krema_kwin_test_isolation
        COMMAND ${KREMA_RUN_WITH_KWIN} ${KREMA_TEST_ISOLATION} ${guarded_tests}
    )
    set_tests_properties(krema_kwin_test_isolation PROPERTIES TIMEOUT 300)

    # TIMEOUT only ends a hang. A group takes up to 4 minutes on a busy machine, and
    # two of its waits (kTimeoutMs in waitlimit.h) must be able to fail and be
    # reported before that.
    # The programs refuse to list their cases, too, outside the private session.
    foreach(target IN ITEMS
        krema_kwin_tests
        krema_grouped_activation_tests
        krema_tooltip_tests
        krema_preview_tests
        krema_task_icons_tests
        krema_background_blur_tests
        krema_icon_shadow_tests
        krema_kwin_script_tests
        krema_window_hider_tests
        krema_app_menu_tests
    )
        krema_discover_grouped_tests(${target}
            PREFIX ${target}
            LAUNCHER ${KREMA_RUN_WITH_KWIN}
            PROPERTIES TIMEOUT 600
        )
    endforeach()
    krema_discover_grouped_tests(krema_launch_in_place_tests
        GROUPS 2
        PREFIX krema_launch_in_place_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600
    )
    krema_discover_grouped_tests(krema_minimize_reveal_tests
        GROUPS 3
        PREFIX krema_minimize_reveal_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600
    )
    krema_discover_grouped_tests(krema_hittest_tests
        GROUPS 2
        ALONE "The app menu takes the keys typed as soon as KWin has activated it"
        PREFIX krema_hittest_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600
    )
    krema_discover_grouped_tests(krema_panel_margin_tests
        GROUPS 3
        ALONE
            "Panels mode uses same-edge panels and screen references across all dock edges"
            "Leaving the path across the panels always lets the dock hide"
            # Once a case has fitted a long dock, the panels are known at once.
            "A long dock starts at its final icon size"
            "The panels stay known while there is no dock"
            # Four slow animations each.
            "Dodge dock reveals once beside a flush window with slow animations on every edge"
            "Toggling the dock during its slide keeps it hidden under a window"
        PREFIX krema_panel_margin_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600
    )
    foreach(target IN ITEMS krema_showdesktop_tests krema_delegate_geometry_tests)
        krema_discover_grouped_tests(${target}
            PREFIX ${target}
            LAUNCHER ${KREMA_RUN_WITH_KWIN}
            PROPERTIES TIMEOUT 600 ENVIRONMENT "KREMA_TEST_KWIN_EFFECTS=${CMAKE_CURRENT_SOURCE_DIR}/effects"
        )
    endforeach()
    krema_discover_grouped_tests(krema_selected_output_tests
        PREFIX krema_selected_output_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600 ENVIRONMENT "KREMA_TEST_OUTPUT_COUNT=3"
    )
    # Skipped without the effect or without OpenGL.
    # Each case needs a KWin and a GlassManager that have not seen the effect.
    krema_discover_grouped_tests(krema_liquid_glass_tests
        GROUPS 99
        PREFIX krema_liquid_glass_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600 ENVIRONMENT "KREMA_TEST_KWIN_PLUGINS=${CMAKE_BINARY_DIR}/bin"
    )
else()
    message(STATUS "kwin_wayland, dbus-daemon or python3 not found: krema_kwin_tests, krema_selected_output_tests, krema_grouped_activation_tests, krema_task_icons_tests, krema_launch_in_place_tests, krema_showdesktop_tests, krema_minimize_reveal_tests, krema_background_blur_tests, krema_liquid_glass_tests, krema_tooltip_tests, krema_hittest_tests, krema_preview_tests, krema_delegate_geometry_tests, krema_panel_margin_tests, krema_icon_shadow_tests, krema_kwin_script_tests, krema_window_hider_tests and krema_app_menu_tests are built but not registered with CTest")
endif()
