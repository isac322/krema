# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

cmake_minimum_required(VERSION 3.22)

project(krema VERSION 0.15.0 LANGUAGES C CXX)

set(QT_MIN_VERSION "6.8.0")
set(KF6_MIN_VERSION "6.0.0")
set(LAYER_SHELL_QT_MIN_VERSION "6.0.0")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ECM ${KF6_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(KremaSystemDeps)

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(KDEClangFormat)
include(KDEGitCommitHooks)
include(ECMDeprecationSettings)
include(FeatureSummary)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    DBus
    Qml
    Quick
    QuickControls2
    ShaderTools
    WaylandClient
)
# Qt 6.9 moved private targets into separate CMake packages.
if(Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.9.0")
    find_package(Qt6GuiPrivate ${Qt6Gui_VERSION} EXACT REQUIRED)
    find_package(Qt6WaylandClientPrivate ${Qt6Gui_VERSION} EXACT REQUIRED)
endif()
find_package(KF6 ${KF6_MIN_VERSION} REQUIRED COMPONENTS
    GuiAddons
    WindowSystem
    Config
    CoreAddons
    DBusAddons
    I18n
    GlobalAccel
    ColorScheme
    IconThemes
    Crash
    XmlGui
    Service
    KIO
    JobWidgets
)
find_package(KF6Kirigami ${KF6_MIN_VERSION} REQUIRED)
find_package(KF6KirigamiAddons REQUIRED)
find_package(LayerShellQt ${LAYER_SHELL_QT_MIN_VERSION} REQUIRED)
find_package(KPipeWire REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PipeWire REQUIRED IMPORTED_TARGET libpipewire-0.3)
pkg_check_modules(Epoxy REQUIRED IMPORTED_TARGET epoxy)
find_package(KF6PulseAudioQt REQUIRED)
find_package(PlasmaActivitiesStats)
set_package_properties(PlasmaActivitiesStats PROPERTIES
    TYPE RECOMMENDED
    PURPOSE "Recent files of an application in its context menu"
)
find_package(Wayland 1.22 REQUIRED COMPONENTS Client Egl)
find_package(WaylandScanner REQUIRED)

ecm_set_disabled_deprecation_versions(
    QT ${QT_MIN_VERSION}
    KF ${KF6_MIN_VERSION}
)

# LayerShellQt < 6.4 lacks Window::setDesiredSize — detect and flag for fallback
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_INCLUDES ${LayerShellQt_INCLUDE_DIRS})
set(CMAKE_REQUIRED_LIBRARIES LayerShellQt::Interface)
check_cxx_source_compiles("
#include <LayerShellQt/Window>
#include <QSize>
int main() { static_cast<LayerShellQt::Window*>(nullptr)->setDesiredSize(QSize{}); }
" _HAVE_LAYERSHELLQT_DESIRED_SIZE)

# LayerShellQt < 6.6 lacks Window::setScreen — detect and flag for fallback
check_cxx_source_compiles("
#include <LayerShellQt/Window>
#include <QScreen>
int main() { static_cast<LayerShellQt::Window*>(nullptr)->setScreen(static_cast<QScreen*>(nullptr)); }
" _HAVE_LAYERSHELLQT_SET_SCREEN)

if(NOT _HAVE_LAYERSHELLQT_DESIRED_SIZE)
    add_compile_definitions(KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE)
endif()
if(NOT _HAVE_LAYERSHELLQT_SET_SCREEN)
    add_compile_definitions(KREMA_COMPAT_NO_LAYERSHELL_SCREEN)
endif()

# Before 6.6.4 KWin has no usable API for this effect, and 6.8.80 changes
# drawWindow(). Krema works without the effect, so an unsupported KWin never fails
# the build.
set(KREMA_MATERIAL_EFFECT AUTO CACHE STRING
    "Build the KWin effect that draws the Acrylic and Liquid Glass background styles. ON fails if a supported KWin lacks something that the effect needs")
set_property(CACHE KREMA_MATERIAL_EFFECT PROPERTY STRINGS AUTO ON OFF)
if(KREMA_MATERIAL_EFFECT)
    find_package(KWin 6.6.4...<6.8.80 CONFIG QUIET)
endif()

# The catalogs of i18n(), extracted by Messages.sh. main() sets their domain.
ki18n_install(po)

krema_system_deps_begin()
add_subdirectory(src)
if(KREMA_MATERIAL_EFFECT AND KWin_FOUND)
    add_subdirectory(src/kwin/material)
elseif(KREMA_MATERIAL_EFFECT)
    list(REMOVE_DUPLICATES KWin_CONSIDERED_VERSIONS)
    set(_problem STATUS)
    if(KREMA_MATERIAL_EFFECT STREQUAL "ON")
        foreach(_version IN LISTS KWin_CONSIDERED_VERSIONS)
            if(_version VERSION_GREATER_EQUAL 6.6.4 AND _version VERSION_LESS 6.8.80)
                set(_problem FATAL_ERROR)
            endif()
        endforeach()
    endif()
    message(${_problem} "KWin effect for Acrylic and Liquid Glass: not built. It needs the development files of KWin 6.6.4 to 6.8 "
                        "(found: ${KWin_CONSIDERED_VERSIONS}) and the Vulkan headers. ${KWin_NOT_FOUND_MESSAGE}")
endif()

option(KREMA_E2E_TESTS "Register the Docker-based AT-SPI E2E suite (tests/appium/run-e2e.sh) with CTest" OFF)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

krema_system_deps_end()

file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES src/*.cpp src/*.h)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})
kde_configure_git_pre_commit_hook(CHECKS CLANG_FORMAT)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
