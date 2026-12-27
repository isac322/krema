# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

# GUI integration tests: real dock shells and settings QML on a private
# KWin virtual compositor (see tests/run-with-kwin.sh).
find_program(KWIN_WAYLAND_EXECUTABLE kwin_wayland)
find_program(DBUS_DAEMON_EXECUTABLE dbus-daemon)
find_package(Qt6 REQUIRED COMPONENTS Test DBus)

set(CMAKE_AUTOMOC ON)

set(CMAKE_AUTOMOC ON)

add_executable(krema_integration_tests
    test_settings_lifecycle.cpp
)

# Catch2's fatal assertions must unwind scoped fixtures.
kde_target_enable_exceptions(krema_integration_tests PRIVATE)

target_link_libraries(krema_integration_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_launcher_entry_tests
    test_launcher_entry.cpp
    test_attention_tracker.cpp
    ../notification/fixtures/dbuspeers.cpp
    ../notification/fixtures/dbuspeers.h
)

kde_target_enable_exceptions(krema_launcher_entry_tests PRIVATE)

target_link_libraries(krema_launcher_entry_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_trash_undo_tests
    test_trash_undo.cpp
)
kde_target_enable_exceptions(krema_trash_undo_tests PRIVATE)
target_link_libraries(krema_trash_undo_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    Qt6::DBus
    krema_lib
)

add_executable(krema_plain_text_errors_tests
    test_plain_text_errors.cpp
)
kde_target_enable_exceptions(krema_plain_text_errors_tests PRIVATE)
target_link_libraries(krema_plain_text_errors_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    Qt6::DBus
    krema_lib
)

add_executable(krema_app_media_tests
    test_app_media.cpp
)
kde_target_enable_exceptions(krema_app_media_tests PRIVATE)
target_link_libraries(krema_app_media_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    Qt6::DBus
    krema_lib
)

add_executable(krema_recent_apps_tests
    test_recent_apps.cpp
)
kde_target_enable_exceptions(krema_recent_apps_tests PRIVATE)
target_link_libraries(krema_recent_apps_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    krema_lib
)

add_executable(krema_notification_tracker_tests
    test_notification_tracker.cpp
    ../notification/fixtures/dbuspeers.cpp
    ../notification/fixtures/dbuspeers.h
)

kde_target_enable_exceptions(krema_notification_tracker_tests PRIVATE)

target_link_libraries(krema_notification_tracker_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    Qt6::DBus
    krema_lib
    PW::LibNotificationManager
)

add_executable(krema_panel_watcher_tests
    test_panel_watcher.cpp
    test_show_desktop_watcher.cpp
)

kde_target_enable_exceptions(krema_panel_watcher_tests PRIVATE)

target_link_libraries(krema_panel_watcher_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
    Qt6::DBus
    krema_lib
)

add_executable(krema_notification_config_writer
    ../notification/config-writer.cpp
)

target_link_libraries(krema_notification_config_writer PRIVATE
    Qt6::Core
    Qt6::DBus
    KF6::ConfigCore
)

# Every test case is a CTest test of its own, so that they run in parallel. The
# prefix keeps "ctest -R <program>" working.

# Starts its own dbus-daemon and plays KWin on it, so it needs neither a session nor a compositor.
if(DBUS_DAEMON_EXECUTABLE)
    catch_discover_tests(krema_panel_watcher_tests
        TEST_PREFIX "krema_panel_watcher_tests: "
        DISCOVERY_MODE POST_BUILD
        PROPERTIES TIMEOUT 120
    )
endif()

if(KWIN_WAYLAND_EXECUTABLE AND DBUS_DAEMON_EXECUTABLE)
    # catch_discover_tests() has no launcher option of its own: this property is
    # what it puts in front of the program, both to list the test cases after the
    # build and to run each of them. The programs refuse to do either outside the
    # private session.
    set_target_properties(
        krema_integration_tests
        krema_launcher_entry_tests
        krema_app_media_tests
        krema_recent_apps_tests
        krema_notification_tracker_tests
        krema_plain_text_errors_tests
        krema_trash_undo_tests
        PROPERTIES CROSSCOMPILING_EMULATOR ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh
    )
    catch_discover_tests(krema_integration_tests
        TEST_PREFIX "krema_integration_tests: "
        DISCOVERY_MODE POST_BUILD
        PROPERTIES
            TIMEOUT 180
            ENVIRONMENT_MODIFICATION "MALLOC_PERTURB_=set:85"
    )
    foreach(target IN ITEMS
        krema_launcher_entry_tests
        krema_app_media_tests
        krema_recent_apps_tests
        krema_notification_tracker_tests
        krema_plain_text_errors_tests
        krema_trash_undo_tests
    )
        catch_discover_tests(${target}
            TEST_PREFIX "${target}: "
            DISCOVERY_MODE POST_BUILD
            PROPERTIES TIMEOUT 180
        )
    endforeach()
    add_test(NAME krema_notification_config_writer
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh ${CMAKE_SOURCE_DIR}/tests/notification/test-config-writer.sh
                $<TARGET_FILE:krema_notification_config_writer>
    )
    set_tests_properties(krema_notification_config_writer PROPERTIES TIMEOUT 120)
    add_test(NAME krema_integration_test_isolation
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh ${CMAKE_SOURCE_DIR}/tests/test-isolation.sh
                $<TARGET_FILE:krema_integration_tests> $<TARGET_FILE:krema_launcher_entry_tests> $<TARGET_FILE:krema_app_media_tests> $<TARGET_FILE:krema_recent_apps_tests>
                $<TARGET_FILE:krema_notification_tracker_tests> $<TARGET_FILE:krema_plain_text_errors_tests>
                $<TARGET_FILE:krema_trash_undo_tests>
    )
    set_tests_properties(krema_integration_test_isolation PROPERTIES TIMEOUT 300)
else()
    message(STATUS "kwin_wayland or dbus-daemon not found: krema_integration_tests is built but not registered with CTest")
endif()

