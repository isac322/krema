# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Qt Quick Test component tests for src/qml. The real QML files are loaded
# from the source tree; C++ backends are replaced by mocks (see README.md).
# Run: ctest -R qml --output-on-failure

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS QuickTest)

kconfig_add_kcfg_files(KREMA_QML_TEST_KCFG_SRCS GENERATE_MOC ${CMAKE_SOURCE_DIR}/src/config/krema.kcfgc)

add_executable(krema_qml_tests
    ${KREMA_QML_TEST_KCFG_SRCS}
    main.cpp
    qmltestmocks.cpp
    qmltestmocks.h
    ${CMAKE_SOURCE_DIR}/src/utils/pointerglide.h
    ${CMAKE_SOURCE_DIR}/src/utils/pointerglide.cpp
    ${CMAKE_SOURCE_DIR}/src/style/iconshadow.h
    ${CMAKE_SOURCE_DIR}/src/style/iconshadow.cpp
    ${CMAKE_SOURCE_DIR}/src/config/decorations.h
    ${CMAKE_SOURCE_DIR}/src/config/decorations.cpp
    ${CMAKE_SOURCE_DIR}/src/config/menulayout.h
    ${CMAKE_SOURCE_DIR}/src/config/menulayout.cpp
    ${CMAKE_SOURCE_DIR}/src/models/desktopactions.h
    ${CMAKE_SOURCE_DIR}/src/models/desktopactions.cpp
    ${CMAKE_SOURCE_DIR}/src/models/taskbackend.h
    ${CMAKE_SOURCE_DIR}/src/models/taskbackend.cpp
)

target_compile_definitions(krema_qml_tests PRIVATE
    KREMA_QML_MOCKS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/mocks"
)

# utils/zoomcalculator.h (header-only) backs the DockView.zoomLayout() mock.
target_include_directories(krema_qml_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(krema_qml_tests PRIVATE
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickTest
    KF6::I18n
    KF6::I18nQml
    KF6::KirigamiPlatform
    KF6::ConfigGui
    KF6::IconThemes
    KF6::IconWidgets
    KF6::JobWidgets
    KF6::KIOGui
    KF6::Service
)

# Each file with the number of processes its functions are spread over, more for
# those that wait long for real animations. Every function is a CTest test of its
# own; see ../GroupedTests.cmake.
set(KREMA_QML_TEST_FILES
    tst_dockitem_zoom=1
    tst_dockitem_surface_geometry=1
    tst_dockitem_geometry=1
    tst_dockitem_indicators=1
    tst_decorations=1
    tst_dock_main=5
    tst_dock_glide=2
    tst_dock_glide_anchors=1
    tst_dock_glide_targets=4
    tst_liquid_glass=1
    tst_media_controls=1
    tst_panel_background=1
    tst_preview_popup=1
    tst_shadow_geometry=1
    tst_settings_behavior=1
    tst_settings_items=1
    tst_settings_menu=1
    tst_zoom_curve_editor=1
    tst_zoom_preset_tiles=1
)
# Long enough for a process of their own.
set(KREMA_QML_TESTS_ALONE
    "tst_dock_main: DockMain::test_zoomOnlyMovesDecorations"
    "tst_decorations: Decorations::test_anyCombinationStaysReadableAndApart"
)

# The runner lists the functions after the build.
set(qml_ctest_file ${CMAKE_CURRENT_BINARY_DIR}/krema_qml_tests_functions.cmake)
add_custom_command(TARGET krema_qml_tests POST_BUILD
    BYPRODUCTS ${qml_ctest_file}
    COMMAND ${CMAKE_COMMAND}
        -D "TEST_EXECUTABLE=$<TARGET_FILE:krema_qml_tests>"
        -D "TEST_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        -D "TEST_FILES=${KREMA_QML_TEST_FILES}"
        -D "TEST_ALONE=${KREMA_QML_TESTS_ALONE}"
        -D "TEST_PROPERTIES=TIMEOUT;300"
        -D "TEST_ENVIRONMENT=QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;LANGUAGE=en_US;QML_DISK_CACHE_PATH=${KREMA_TEST_CACHE}/qml"
        -D "TEST_XDG_DIR=${CMAKE_CURRENT_BINARY_DIR}/xdg"
        -D "TEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/groups"
        -D "CTEST_FILE=${qml_ctest_file}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/discover_tests.cmake
    VERBATIM
)
krema_include_discovered_tests(krema_qml_tests ${qml_ctest_file} qml)

# The program does not contain the test files: relinking it is what lists the
# functions again after one was added, renamed or removed.
set(qml_discovery_inputs ${KREMA_QML_TEST_FILES})
list(TRANSFORM qml_discovery_inputs REPLACE "=[0-9]+$" ".qml")
list(TRANSFORM qml_discovery_inputs PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
set_property(TARGET krema_qml_tests APPEND PROPERTY LINK_DEPENDS
    ${qml_discovery_inputs}
    ${CMAKE_CURRENT_SOURCE_DIR}/DockGlideCase.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/discover_tests.cmake
    ${CMAKE_CURRENT_SOURCE_DIR}/../write-groups.cmake
)
