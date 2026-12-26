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

# Starts its own dbus-daemon and plays KWin on it, so it needs neither a session nor a compositor.
if(DBUS_DAEMON_EXECUTABLE)
    add_test(NAME krema_panel_watcher_tests COMMAND krema_panel_watcher_tests)
    set_tests_properties(krema_panel_watcher_tests PROPERTIES TIMEOUT 120)
endif()

if(KWIN_WAYLAND_EXECUTABLE AND DBUS_DAEMON_EXECUTABLE)
    add_test(NAME krema_integration_tests
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh $<TARGET_FILE:krema_integration_tests>
    )
    add_test(NAME krema_launcher_entry_tests
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh $<TARGET_FILE:krema_launcher_entry_tests>
    )
    add_test(NAME krema_app_media_tests
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh $<TARGET_FILE:krema_app_media_tests>
    )
    add_test(NAME krema_notification_tracker_tests
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh $<TARGET_FILE:krema_notification_tracker_tests>
    )
    add_test(NAME krema_plain_text_errors_tests
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh $<TARGET_FILE:krema_plain_text_errors_tests>
    )
    add_test(NAME krema_notification_config_writer
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh ${CMAKE_SOURCE_DIR}/tests/notification/test-config-writer.sh
                $<TARGET_FILE:krema_notification_config_writer>
    )
    set_tests_properties(krema_notification_config_writer PROPERTIES TIMEOUT 120)
    add_test(NAME krema_integration_test_isolation
        COMMAND ${CMAKE_SOURCE_DIR}/tests/run-with-kwin.sh ${CMAKE_SOURCE_DIR}/tests/test-isolation.sh
                $<TARGET_FILE:krema_integration_tests> $<TARGET_FILE:krema_launcher_entry_tests> $<TARGET_FILE:krema_app_media_tests>
                $<TARGET_FILE:krema_notification_tracker_tests> $<TARGET_FILE:krema_plain_text_errors_tests>
    )
    set_tests_properties(krema_integration_test_isolation PROPERTIES TIMEOUT 300)
    set_tests_properties(krema_integration_tests krema_launcher_entry_tests krema_app_media_tests krema_notification_tracker_tests krema_plain_text_errors_tests PROPERTIES TIMEOUT 180)
    set_tests_properties(krema_integration_tests PROPERTIES ENVIRONMENT_MODIFICATION "MALLOC_PERTURB_=set:85")
else()
    message(STATUS "kwin_wayland or dbus-daemon not found: krema_integration_tests is built but not registered with CTest")
endif()

