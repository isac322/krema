# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Qt Quick Test component tests for src/qml. The real QML files are loaded
# from the source tree; C++ backends are replaced by mocks (see README.md).
# Run: ctest -R qml --output-on-failure

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS QuickTest)

add_executable(krema_qml_tests
    main.cpp
    qmltestmocks.cpp
    qmltestmocks.h
    ${CMAKE_SOURCE_DIR}/src/utils/pointerglide.h
    ${CMAKE_SOURCE_DIR}/src/utils/pointerglide.cpp
    ${CMAKE_SOURCE_DIR}/src/style/iconshadow.h
    ${CMAKE_SOURCE_DIR}/src/style/iconshadow.cpp
    ${CMAKE_SOURCE_DIR}/src/config/decorations.h
    ${CMAKE_SOURCE_DIR}/src/config/decorations.cpp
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
    KF6::I18nQml
    KF6::KirigamiPlatform
)

set(KREMA_QML_TEST_FILES
    tst_dockitem_zoom
    tst_dockitem_surface_geometry
    tst_dockitem_geometry
    tst_dockitem_indicators
    tst_decorations
    tst_dock_main
    tst_dock_glide
    tst_dock_glide_anchors
    tst_dock_glide_targets
    tst_media_controls
    tst_panel_background
    tst_preview_popup
    tst_shadow_geometry
    tst_settings_behavior
    tst_zoom_curve_editor
    tst_zoom_preset_tiles
)

# One CTest test per test function: the functions mostly wait for real
# animations, so they run in parallel. The runner lists them after the build,
# as catch_discover_tests() does for Catch2 programs.
set(qml_ctest_file ${CMAKE_CURRENT_BINARY_DIR}/krema_qml_tests_functions.cmake)
set(qml_ctest_include_file ${CMAKE_CURRENT_BINARY_DIR}/krema_qml_tests_include.cmake)
add_custom_command(TARGET krema_qml_tests POST_BUILD
    BYPRODUCTS ${qml_ctest_file}
    COMMAND ${CMAKE_COMMAND}
        -D "TEST_EXECUTABLE=$<TARGET_FILE:krema_qml_tests>"
        -D "TEST_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        -D "TEST_FILES=${KREMA_QML_TEST_FILES}"
        -D "TEST_PROPERTIES=LABELS;qml;TIMEOUT;300"
        -D "TEST_ENVIRONMENT=QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;LANGUAGE=en_US"
        -D "TEST_XDG_DIR=${CMAKE_CURRENT_BINARY_DIR}/xdg"
        -D "CTEST_FILE=${qml_ctest_file}"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/discover_tests.cmake
    VERBATIM
)

# The program does not contain the test files: relinking it is what lists the
# functions again after one was added, renamed or removed.
set(qml_discovery_inputs ${KREMA_QML_TEST_FILES})
list(TRANSFORM qml_discovery_inputs PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
list(TRANSFORM qml_discovery_inputs APPEND .qml)
set_property(TARGET krema_qml_tests APPEND PROPERTY LINK_DEPENDS
    ${qml_discovery_inputs}
    ${CMAKE_CURRENT_SOURCE_DIR}/DockGlideCase.qml
    ${CMAKE_CURRENT_SOURCE_DIR}/discover_tests.cmake
)

# Without a build there is no list: fail instead of finding nothing to run.
file(WRITE ${qml_ctest_include_file}
"if(EXISTS [==[${qml_ctest_file}]==])
    include([==[${qml_ctest_file}]==])
else()
    add_test(qml_tests_NOT_BUILT qml_tests_NOT_BUILT)
    set_tests_properties(qml_tests_NOT_BUILT PROPERTIES LABELS qml)
endif()
")
set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES ${qml_ctest_include_file})
