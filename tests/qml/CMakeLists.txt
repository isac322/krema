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

foreach(test_name IN LISTS KREMA_QML_TEST_FILES)
    add_test(NAME qml_${test_name}
        COMMAND krema_qml_tests -input ${CMAKE_CURRENT_SOURCE_DIR}/${test_name}.qml
    )
    # tst_dock_main takes about 110 s even on an idle machine: hundreds of
    # cases wait for real animations.
    set_tests_properties(qml_${test_name} PROPERTIES
        LABELS "qml"
        TIMEOUT 300
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;LANGUAGE=en_US;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/xdg-config;XDG_CACHE_HOME=${CMAKE_CURRENT_BINARY_DIR}/xdg-cache"
    )
endforeach()
