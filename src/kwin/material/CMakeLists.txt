# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

find_package(QtWaylandScanner REQUIRED)
find_package(Wayland 1.22 REQUIRED COMPONENTS Server)

ecm_add_qtwayland_server_protocol(_protocol_sources
    PROTOCOL ${PROJECT_SOURCE_DIR}/src/protocols/krema-material-v1.xml
    BASENAME krema-material-v1
    PRIVATE_CODE
)

# KWin keeps an effect in memory after it has unloaded it, and among resources of the
# same name Qt finds the oldest. A changed shader therefore gets a new name.
set(_shaders
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/backdrop.frag
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/material.frag
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/material.vert
    ${CMAKE_CURRENT_SOURCE_DIR}/shaders/pyramid.frag
    ${PROJECT_SOURCE_DIR}/src/qml/shaders/acrylic.glsl
    ${PROJECT_SOURCE_DIR}/src/qml/shaders/corner.glsl
    ${PROJECT_SOURCE_DIR}/src/qml/shaders/liquid_glass.glsl
    ${PROJECT_SOURCE_DIR}/src/qml/shaders/mirror.glsl
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_shaders})
set(_shader_files "")
set(_shader_hash "")
foreach(_shader IN LISTS _shaders)
    get_filename_component(_name ${_shader} NAME)
    string(APPEND _shader_files "<file alias=\"${_name}\">${_shader}</file>\n")
    file(SHA256 ${_shader} _hash)
    string(SHA256 _shader_hash "${_shader_hash}${_hash}")
endforeach()
string(SUBSTRING ${_shader_hash} 0 16 _shader_hash)
set(_shader_prefix "/krema_material/${_shader_hash}")
file(CONFIGURE OUTPUT material.qrc CONTENT
    "<RCC><qresource prefix=\"@_shader_prefix@\">\n@_shader_files@</qresource></RCC>\n" @ONLY)

add_library(krema_material_objects OBJECT
    materialprotocol.cpp
    materialprotocol.h
    materialeffect.cpp
    materialeffect.h
    ${CMAKE_CURRENT_BINARY_DIR}/material.qrc
    roomy.h
    ${_protocol_sources}
)
set_target_properties(krema_material_objects PROPERTIES POSITION_INDEPENDENT_CODE ON)

# KWin 6.6 headers carry no numeric version.
math(EXPR _kwin_version "${KWin_VERSION_MAJOR} * 10000 + ${KWin_VERSION_MINOR} * 100 + ${KWin_VERSION_PATCH}")
target_compile_definitions(krema_material_objects
    PUBLIC KREMA_KWIN_VERSION=${_kwin_version}
    PRIVATE KREMA_SHADERS=":${_shader_prefix}"
)

target_link_libraries(krema_material_objects PUBLIC
    KWin::kwin
    KF6::CoreAddons
    Qt6::Core
    Qt6::Gui
    Wayland::Server
)

# KWin refuses a plugin that does not name exactly its own version, patch release
# included. The patch releases of one minor version can run the same code, so there
# is one file for each of them, also for those to come: an update of KWin within the
# minor version needs no rebuild. Krema loads the one that fits.
set(_first_patch 0)
if(KWin_VERSION VERSION_LESS 6.7)
    set(_first_patch 4)
endif()
set(_last_patch 15)
if(KWin_VERSION_PATCH GREATER _last_patch)
    set(_last_patch ${KWin_VERSION_PATCH})
endif()

list(APPEND CMAKE_AUTOMOC_MACRO_NAMES KWIN_EFFECT_FACTORY_SUPPORTED)
add_custom_target(krema_material)
foreach(_patch RANGE ${_first_patch} ${_last_patch})
    set(_release ${KWin_VERSION_MAJOR}.${KWin_VERSION_MINOR}.${_patch})
    string(REPLACE "." "_" _plugin "krema_material_${_release}")
    kcoreaddons_add_plugin(${_plugin}
        SOURCES main.cpp
        INSTALL_NAMESPACE "kwin/effects/plugins"
    )
    target_compile_definitions(${_plugin} PRIVATE KREMA_KWIN_RELEASE="${_release}")
    target_link_libraries(${_plugin} PRIVATE krema_material_objects)
    # Clients can hold protocol objects after the effect is gone; their dispatch
    # tables live in this library.
    target_link_options(${_plugin} PRIVATE "LINKER:-z,nodelete")
    add_dependencies(krema_material ${_plugin})
endforeach()
