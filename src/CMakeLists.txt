# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

qt_add_resources(QML_RESOURCES qml/qml.qrc)

kconfig_add_kcfg_files(KREMA_KCFG_SRCS GENERATE_MOC config/krema.kcfgc)

add_library(krema_lib STATIC
    app/application.cpp
    app/application.h
    app/applanguage.h
    app/applanguage.cpp
    app/restart.h
    app/restart.cpp

    platform/dockplatform.h
    platform/dragfiles.h
    platform/dragfiles.cpp
    platform/keyboardhandoff.cpp
    platform/dockplatformfactory.h
    platform/dockplatformfactory.cpp
    platform/kwinpanelwatcher.h
    platform/kwinpanelwatcher.cpp
    platform/kwinblur.h
    platform/kwinblur.cpp
    platform/kwinversion.h
    platform/kwinversion.cpp
    platform/kwinpointermotionwatcher.h
    platform/kwinpointermotionwatcher.cpp
    platform/kwinscript.h
    platform/kwinscript.cpp
    platform/kwinshowdesktopwatcher.h
    platform/kwinshowdesktopwatcher.cpp
    platform/pointerfocustracker.h
    platform/pointerfocustracker.cpp
    platform/waylanddockplatform.h
    platform/waylanddockplatform.cpp

    shell/attentionreveal.h
    shell/attentionreveal.cpp
    shell/minimizewatcher.h
    shell/minimizewatcher.cpp
    shell/dockshell.h
    shell/dockshell.cpp
    shell/multidockmanager.h
    shell/multidockmanager.cpp
    shell/dockview.h
    shell/dockview.cpp
    shell/draglayer.h
    shell/draglayer.cpp
    shell/materialbackdrop.h
    shell/materialbackdrop.cpp
    shell/displaycolors.h
    shell/displaycolors.cpp
    shell/materialrenderer.h
    shell/materialrenderer.cpp
    shell/dockvisibilitycontroller.h
    shell/dockvisibilitycontroller.cpp
    shell/edgetrigger.h
    shell/edgetrigger.cpp
    shell/dockpopup.h
    shell/dockpopup.cpp
    shell/stackpopupcontroller.h
    shell/stackpopupcontroller.cpp
    shell/appmenucontroller.h
    shell/appmenucontroller.cpp
    shell/previewcontroller.h
    shell/previewcontroller.cpp
    shell/windowhider.h
    shell/windowhider.cpp
    shell/dockwidget.h
    shell/dockwidget.cpp
    shell/settingswindow.h
    shell/settingswindow.cpp
    shell/settingshistory.h
    shell/settingshistory.cpp
    shell/outputordermonitor.h
    shell/outputordermonitor.cpp

    config/screensettings.h
    config/screensettings.cpp
    config/decorations.h
    config/decorations.cpp
    config/decorationsettings.cpp
    config/menulayout.h
    config/menulayout.cpp

    style/backgroundstyle.h
    style/backgroundstyle.cpp
    style/systemcolors.h
    style/iconshadow.h
    style/iconshadow.cpp
    style/systemcolors.cpp

    models/attentiontracker.h
    models/attentiontracker.cpp
    models/dockmodel.h
    models/dockmodel.cpp
    models/dockitemsource.h
    models/dockitemsmodel.h
    models/dockitemsmodel.cpp
    models/backgroundapps.h
    models/backgroundapps.cpp
    models/recentapps.h
    models/recentapps.cpp
    models/folderstacks.h
    models/folderstacks.cpp
    models/foldercontents.h
    models/foldercontents.cpp
    models/filepreviewprovider.h
    models/filepreviewprovider.cpp
    models/openpath.h
    models/openpath.cpp
    models/minimizedwindows.h
    models/minimizedwindows.cpp
    models/appmedia.h
    models/appmedia.cpp
    models/mediasession.h
    models/mediasession.cpp
    models/mprisplayers.h
    models/mprisplayers.cpp
    models/taskbackend.h
    models/taskbackend.cpp
    models/trashmanager.h
    models/trashmanager.cpp
    models/trashundo.h
    models/trashundo.cpp
    models/appmenumodel.h
    models/appmenumodel.cpp
    models/dockactions.h
    models/dockactions.cpp
    models/dockcontextmenu.h
    models/dockcontextmenu.cpp
    models/desktopactions.h
    models/desktopactions.cpp
    models/recentfiles.h
    models/recentfiles.cpp
    models/windowactions.h
    models/windowactions.cpp
    models/taskiconprovider.h
    models/taskiconprovider.cpp
    models/notificationtracker.h
    models/notificationtracker.cpp
    models/launcherentrytracker.h
    models/launcherentrytracker.cpp

    utils/itemgrab.h
    utils/itemgrab.cpp
    utils/pointerglide.h
    utils/pointerglide.cpp
    utils/zoomcalculator.h
    utils/zoomcurve.h
    utils/zoomlayoutvariant.h
    utils/offthread.h
    utils/fileid.h
    utils/plaintexterrors.h
    utils/plaintextundo.h
    utils/qmlenginesingleton.h
    utils/processinfo.h
    utils/processinfo.cpp
    utils/mediaowner.h
    utils/mediaowner.cpp
    utils/surfacegeometry.h
    utils/panelinset.h
    utils/popupplacement.h
    utils/inputregion.h
    utils/inputregion.cpp

    ${KREMA_KCFG_SRCS}
    ${QML_RESOURCES}
)

# Only for the file that uses it: a new version must not recompile the rest.
set_source_files_properties(app/application.cpp PROPERTIES COMPILE_DEFINITIONS "KREMA_VERSION_STRING=\"${PROJECT_VERSION}\"")

# kde_output_order_v1: KWin's published primary-output order. The XML is
# vendored because upstream treats the protocol as a DE implementation
# detail and does not install it. qt6_generate_* emits both the C
# marshalling layer (wayland-*-protocol.c) and the C++ wrapper.
# krema_material_v1: Krema's own, between the dock and its KWin effect.
# The others are for MaterialRenderer, vendored so that a few files do not take more
# build dependencies.
qt6_generate_wayland_protocol_client_sources(krema_lib
    FILES ${CMAKE_CURRENT_SOURCE_DIR}/protocols/kde-output-order-v1.xml
          ${CMAKE_CURRENT_SOURCE_DIR}/protocols/krema-material-v1.xml
          ${CMAKE_CURRENT_SOURCE_DIR}/protocols/color-management-v1.xml
          ${CMAKE_CURRENT_SOURCE_DIR}/protocols/viewporter.xml
          ${CMAKE_CURRENT_SOURCE_DIR}/protocols/zkde-screencast-unstable-v1.xml
)

qt6_add_shaders(krema_lib "acrylic_shaders"
    BATCHABLE PRECOMPILE OPTIMIZED
    PREFIX "/"
    FILES qml/shaders/panel_fill.frag
          qml/shaders/glass_overlay.frag
          qml/shaders/glass_preview.frag
          qml/shaders/blur_preview.frag
          qml/shaders/acrylic_preview.frag
          qml/shaders/outer_shadow.frag
          qml/shaders/rounded_picture.frag
          qml/shaders/icon_shadow.vert
          qml/shaders/icon_shadow.frag
)

target_link_libraries(krema_lib PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::DBus
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::WaylandClient
    KF6::WindowSystem
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::DBusAddons
    KF6::I18n
    KF6::I18nQml
    KF6::GlobalAccel
    KF6::ColorScheme
    KF6::IconThemes
    KF6::IconWidgets
    KF6::Crash
    KF6::XmlGui
    KF6::Service
    KF6::KIOGui
    KF6::KIOWidgets
    KF6::GuiAddons
    KF6::JobWidgets
    KF6::PulseAudioQt
    LayerShellQt::Interface
    Wayland::Client
)
if(PlasmaActivitiesStats_FOUND)
    target_link_libraries(krema_lib PRIVATE Plasma::ActivitiesStats)
    target_compile_definitions(krema_lib PRIVATE KREMA_HAVE_ACTIVITIES_STATS)
endif()
target_link_libraries(krema_lib PRIVATE Qt6::GuiPrivate Qt6::WaylandClientPrivate
    PkgConfig::PipeWire
    PkgConfig::Epoxy
    Wayland::Egl
)

# qwaylanddatadevice_p.h, among others, includes a sibling header as <qtwaylandclientglobal_p.h>.
get_target_property(_wayland_client_includes Qt6::WaylandClient INTERFACE_INCLUDE_DIRECTORIES)
foreach(_dir IN LISTS _wayland_client_includes)
    set(_private_dir "${_dir}/${Qt6WaylandClient_VERSION}/QtWaylandClient/private")
    if(EXISTS "${_private_dir}/qtwaylandclientglobal_p.h")
        set_property(SOURCE platform/dragfiles.cpp platform/keyboardhandoff.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${_private_dir}")
    endif()
endforeach()

target_include_directories(krema_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

add_executable(krema main.cpp)
target_link_libraries(krema PRIVATE krema_lib)

install(TARGETS krema ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

# Generate .desktop file with resolved install paths for KWin Wayland protocol access
configure_file(
    com.bhyoo.krema.desktop.in
    ${CMAKE_CURRENT_BINARY_DIR}/com.bhyoo.krema.desktop
    @ONLY
)
install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/com.bhyoo.krema.desktop
    DESTINATION ${KDE_INSTALL_APPDIR}
)

configure_file(
    com.bhyoo.krema.autostart.desktop.in
    ${CMAKE_CURRENT_BINARY_DIR}/com.bhyoo.krema.autostart.desktop
    @ONLY
)
install(
    FILES ${CMAKE_CURRENT_BINARY_DIR}/com.bhyoo.krema.autostart.desktop
    DESTINATION ${KDE_INSTALL_AUTOSTARTDIR}
)

# Restart Krema after a crash or a lost compositor connection. The generated
# autostart unit and the app's launcher units are instances, so one drop-in
# directory per desktop-file id covers them (see systemd/10-restart.conf).
foreach(_krema_unit app-com.bhyoo.krema.autostart@.service app-com.bhyoo.krema@.service)
    install(
        FILES systemd/10-restart.conf
        DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR}/${_krema_unit}.d
    )
endforeach()

install(
    FILES com.bhyoo.krema.metainfo.xml
    DESTINATION ${KDE_INSTALL_METAINFODIR}
)

include(ECMInstallIcons)
ecm_install_icons(
    ICONS
        icons/16-apps-com.bhyoo.krema.png
        icons/22-apps-com.bhyoo.krema.png
        icons/24-apps-com.bhyoo.krema.png
        icons/32-apps-com.bhyoo.krema.png
        icons/48-apps-com.bhyoo.krema.png
        icons/64-apps-com.bhyoo.krema.png
        icons/128-apps-com.bhyoo.krema.png
        icons/256-apps-com.bhyoo.krema.png
        icons/sc-apps-com.bhyoo.krema.svg
    DESTINATION ${KDE_INSTALL_ICONDIR}
    THEME hicolor
)
