# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Built into the E2E image (tests/appium/Dockerfile), not part of the krema build.

cmake_minimum_required(VERSION 3.22)
project(krema-test-window LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets DBus)
if(Qt6Gui_VERSION VERSION_GREATER_EQUAL 6.9)
    find_package(Qt6GuiPrivate ${Qt6Gui_VERSION} EXACT REQUIRED)
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(GLib REQUIRED IMPORTED_TARGET glib-2.0)

add_executable(krema-test-window main.cpp)
target_link_libraries(krema-test-window Qt6::Widgets Qt6::DBus)

# Loaded into krema by krema_e2e/tree.py, through QT_PLUGIN_PATH.
add_library(krema-accessible-tree MODULE accessibletree.cpp)
target_link_libraries(krema-accessible-tree Qt6::GuiPrivate PkgConfig::WaylandClient PkgConfig::GLib)

install(TARGETS krema-test-window DESTINATION bin)
install(TARGETS krema-accessible-tree LIBRARY DESTINATION lib/krema-e2e/generic)
install(FILES org.kde.krema.testwindow.desktop org.kde.krema.testwindow2.desktop DESTINATION share/applications)
install(FILES org.krema.icon008.desktop org.krema.icon009.drag-raw.desktop DESTINATION share/applications)
install(FILES raw-icon-quadrants.svg DESTINATION share/krema-test-window RENAME icon-raw-quadrants.svg)
