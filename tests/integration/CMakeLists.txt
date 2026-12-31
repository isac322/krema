# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

# GUI integration tests: real dock shells and settings QML on a private
# KWin virtual compositor (see tests/run-with-kwin.sh).
find_program(KWIN_WAYLAND_EXECUTABLE kwin_wayland)
find_program(DBUS_DAEMON_EXECUTABLE dbus-daemon)
find_program(KREMA_TEST_PYTHON_EXECUTABLE python3)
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
    KF6::KirigamiPlatform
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

add_executable(krema_minimized_windows_tests
    test_minimized_windows.cpp
)
kde_target_enable_exceptions(krema_minimized_windows_tests PRIVATE)
target_link_libraries(krema_minimized_windows_tests PRIVATE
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

add_executable(krema_item_grab_tests
    test_item_grab.cpp
)
kde_target_enable_exceptions(krema_item_grab_tests PRIVATE)
target_link_libraries(krema_item_grab_tests PRIVATE
    Catch2::Catch2
    Qt6::Test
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

# TIMEOUT only ends a hang, as in ../kwin/CMakeLists.txt.
# Needs no compositor. Freed memory is overwritten, or a use of it can go unseen.
krema_discover_grouped_tests(krema_item_grab_tests
    PREFIX krema_item_grab_tests
    PROPERTIES TIMEOUT 600 ENVIRONMENT_MODIFICATION "MALLOC_PERTURB_=set:85"
)

# Starts its own dbus-daemon and plays KWin on it, so it needs neither a session nor a compositor.
if(DBUS_DAEMON_EXECUTABLE)
    krema_discover_grouped_tests(krema_panel_watcher_tests
        PREFIX krema_panel_watcher_tests
        PROPERTIES TIMEOUT 600
    )
endif()

if(KWIN_WAYLAND_EXECUTABLE AND DBUS_DAEMON_EXECUTABLE AND KREMA_TEST_PYTHON_EXECUTABLE)
    # The programs refuse to list their cases, too, outside the private session.
    krema_discover_grouped_tests(krema_integration_tests
        GROUPS 4
        ALONE
            "Size & Zoom pictures stay whole and their handles apart at the extremes"
            "Shadow 3D stage survives page switches, shadow toggles, and window reopens"
        PREFIX krema_integration_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600 ENVIRONMENT_MODIFICATION "MALLOC_PERTURB_=set:85"
    )
    krema_discover_grouped_tests(krema_app_media_tests
        ALONE "Metadata updates leave no memory behind"
        PREFIX krema_app_media_tests
        LAUNCHER ${KREMA_RUN_WITH_KWIN}
        PROPERTIES TIMEOUT 600
    )
    foreach(target IN ITEMS
        krema_launcher_entry_tests
        krema_recent_apps_tests
        krema_minimized_windows_tests
        krema_notification_tracker_tests
        krema_plain_text_errors_tests
    )
        krema_discover_grouped_tests(${target}
            PREFIX ${target}
            LAUNCHER ${KREMA_RUN_WITH_KWIN}
            PROPERTIES TIMEOUT 600
        )
    endforeach()
    # Every case needs an empty Trash, and the Trash belongs to the session.
    # catch_discover_tests() has no launcher option: it uses this property.
    set_target_properties(krema_trash_undo_tests PROPERTIES CROSSCOMPILING_EMULATOR "${KREMA_RUN_WITH_KWIN}")
    catch_discover_tests(krema_trash_undo_tests
        TEST_PREFIX "krema_trash_undo_tests: "
        DISCOVERY_MODE POST_BUILD
        PROPERTIES TIMEOUT 600
    )
    add_test(NAME krema_notification_config_writer
        COMMAND ${KREMA_RUN_WITH_KWIN} ${CMAKE_SOURCE_DIR}/tests/notification/test-config-writer.sh
                $<TARGET_FILE:krema_notification_config_writer>
    )
    set_tests_properties(krema_notification_config_writer PROPERTIES TIMEOUT 120)
    add_test(NAME krema_integration_test_isolation
        COMMAND ${KREMA_RUN_WITH_KWIN} ${KREMA_TEST_ISOLATION}
                $<TARGET_FILE:krema_integration_tests> $<TARGET_FILE:krema_launcher_entry_tests> $<TARGET_FILE:krema_app_media_tests> $<TARGET_FILE:krema_recent_apps_tests> $<TARGET_FILE:krema_minimized_windows_tests>
                $<TARGET_FILE:krema_notification_tracker_tests> $<TARGET_FILE:krema_plain_text_errors_tests>
                $<TARGET_FILE:krema_trash_undo_tests>
    )
    set_tests_properties(krema_integration_test_isolation PROPERTIES TIMEOUT 300)
else()
    message(STATUS "kwin_wayland, dbus-daemon or python3 not found: krema_integration_tests is built but not registered with CTest")
endif()

