# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

find_package(QtWaylandScanner REQUIRED)
find_package(Wayland 1.22 REQUIRED COMPONENTS Server)

ecm_add_qtwayland_server_protocol(_glass_protocol_sources
    PROTOCOL ${PROJECT_SOURCE_DIR}/src/protocols/krema-liquid-glass-v1.xml
    BASENAME krema-liquid-glass-v1
    PRIVATE_CODE
)

add_library(krema_liquidglass_objects OBJECT
    glassprotocol.cpp
    glassprotocol.h
    liquidglass.cpp
    liquidglass.h
    liquidglass.qrc
    roomy.h
    ${_glass_protocol_sources}
)
set_target_properties(krema_liquidglass_objects PROPERTIES POSITION_INDEPENDENT_CODE ON)

# KWin 6.6 headers carry no numeric version.
math(EXPR _kwin_version "${KWin_VERSION_MAJOR} * 10000 + ${KWin_VERSION_MINOR} * 100 + ${KWin_VERSION_PATCH}")
target_compile_definitions(krema_liquidglass_objects PUBLIC KREMA_KWIN_VERSION=${_kwin_version})

target_link_libraries(krema_liquidglass_objects PUBLIC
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
add_custom_target(krema_liquidglass)
foreach(_patch RANGE ${_first_patch} ${_last_patch})
    set(_release ${KWin_VERSION_MAJOR}.${KWin_VERSION_MINOR}.${_patch})
    string(REPLACE "." "_" _plugin "krema_liquidglass_${_release}")
    kcoreaddons_add_plugin(${_plugin}
        SOURCES main.cpp
        INSTALL_NAMESPACE "kwin/effects/plugins"
    )
    target_compile_definitions(${_plugin} PRIVATE KREMA_KWIN_RELEASE="${_release}")
    target_link_libraries(${_plugin} PRIVATE krema_liquidglass_objects)
    # Clients can hold protocol objects after the effect is gone; their dispatch
    # tables live in this library.
    target_link_options(${_plugin} PRIVATE "LINKER:-z,nodelete")
    add_dependencies(krema_liquidglass ${_plugin})
endforeach()
