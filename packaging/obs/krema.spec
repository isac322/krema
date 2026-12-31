# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

# Qt private/QPA APIs are pinned to the build-root minor release because
# their ABI is not stable across minors.
%global krema_qt_version %(rpm -q --whatprovides 'cmake(Qt6Gui)' --qf '%%|EPOCH?{%%{EPOCH}:}:{}|%%{VERSION} ' 2>/dev/null | xargs -n1 | grep -E '^([0-9]+:)?[0-9]+[.][0-9]+' | head -n1 | sed -E 's/[-+~].*$//' | cut -d. -f1,2)
%global krema_qt_next_minor %(v='%{krema_qt_version}'; if [ -n "$v" ]; then e=; r="$v"; if [ "${v#*:}" != "$v" ]; then e="${v%:*}:"; r="${v#*:}"; fi; printf '%%s%%s.%%s' "$e" "${r%.*}" "$((${r#*.} + 1))"; fi)
# COPR never rebuilds for a dependency, so a new Qt minor needs a rebuild of the
# same tag. The Qt suffix makes that rebuild a newer package that dnf upgrades to.
%if ! 0%{?suse_version}
%global krema_qt_release %(v='%{krema_qt_version}'; if [ -n "$v" ]; then printf '.qt%%s' "${v#*:}"; fi)
%endif

# The KWin effect for Acrylic and Liquid Glass needs KWin 6.6.4. Leap 16.0 has an
# older KWin, and so has Fedora 42 on OBS.
# The effect covers the patch releases of the KWin minor version that it was built
# for. With another one krema draws the styles itself until the rebuild. The
# package must never require a KWin version: that would block upgrades of KWin or
# of krema. The effect needs no requirements of its own, as KWin loads it and
# has all of its libraries.
%if 0%{?suse_version} >= 1610 || 0%{?fedora} >= 43
%global krema_material_effect 1
%global __requires_exclude_from ^%{_libdir}/qt6/plugins/kwin/effects/plugins/.*$
%endif
# As for Qt: makes the COPR rebuild for a new KWin minor a newer package.
%if 0%{?krema_material_effect} && ! 0%{?suse_version}
%global krema_kwin_release %(rpm -q --whatprovides 'cmake(KWin)' --qf '%%{VERSION} ' 2>/dev/null | xargs -n1 | grep -E '^[0-9]+([.][0-9]+)+$' | head -n1 | cut -d. -f1,2 | sed 's/^/.kwin/')
%endif

%global krema_base_release 1%{?dist}

Name:           krema
Version:        0.16.0
Release:        %{krema_base_release}%{?krema_qt_release}%{?krema_kwin_release}
Summary:        A lightweight dock for KDE Plasma 6

License:        GPL-3.0-or-later AND LGPL-2.1-or-later AND MIT AND MIT-CMU
URL:            https://krema.bhyoo.com/
Source0:        https://github.com/isac322/%{name}/archive/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.22
%if 0%{?suse_version}
BuildRequires:  ninja
%else
BuildRequires:  ninja-build
%endif
BuildRequires:  gcc-c++ >= 13
BuildRequires:  extra-cmake-modules >= 6.0.0

# Qt 6
BuildRequires:  cmake(Qt6Core) >= 6.8.0
BuildRequires:  cmake(Qt6Gui) >= 6.8.0
%if 0%{?suse_version}
BuildRequires:  qt6-gui-private-devel >= 6.8.0
BuildRequires:  qt6-waylandclient-private-devel >= 6.8.0
%else
BuildRequires:  qt6-qtbase-private-devel >= 6.8.0
%endif
BuildRequires:  cmake(Qt6Widgets) >= 6.8.0
BuildRequires:  cmake(Qt6DBus) >= 6.8.0
BuildRequires:  cmake(Qt6Quick) >= 6.8.0
BuildRequires:  cmake(Qt6QuickControls2) >= 6.8.0
BuildRequires:  cmake(Qt6ShaderTools) >= 6.8.0
# Wayland client + protocol codegen (kde_output_order_v1): the Qt6 wayland
# devel package provides Qt6WaylandScannerTools/qtwaylandscanner, and
# wayland-devel provides wayland-scanner (find_package WaylandScanner).
BuildRequires:  cmake(Qt6WaylandClient) >= 6.8.0
BuildRequires:  pkgconfig(wayland-scanner)

# KDE Frameworks 6
BuildRequires:  cmake(KF6WindowSystem) >= 6.0.0
BuildRequires:  cmake(KF6Config) >= 6.0.0
BuildRequires:  cmake(KF6CoreAddons) >= 6.0.0
BuildRequires:  cmake(KF6DBusAddons) >= 6.0.0
BuildRequires:  cmake(KF6I18n) >= 6.0.0
BuildRequires:  cmake(KF6GlobalAccel) >= 6.0.0
BuildRequires:  cmake(KF6ColorScheme) >= 6.0.0
BuildRequires:  cmake(KF6GuiAddons) >= 6.0.0
BuildRequires:  cmake(KF6IconThemes) >= 6.0.0
BuildRequires:  cmake(KF6Crash) >= 6.0.0
BuildRequires:  cmake(KF6XmlGui) >= 6.0.0
BuildRequires:  cmake(KF6Service) >= 6.0.0
BuildRequires:  cmake(KF6KIO) >= 6.0.0
BuildRequires:  cmake(KF6JobWidgets) >= 6.0.0
BuildRequires:  cmake(KF6Kirigami) >= 6.0.0
BuildRequires:  cmake(KF6KirigamiAddons)


# Plasma and system
BuildRequires:  cmake(LayerShellQt) >= 6.0.0
BuildRequires:  cmake(KPipeWire)
BuildRequires:  pkgconfig(libpipewire-0.3)
BuildRequires:  pkgconfig(epoxy)
BuildRequires:  pkgconfig(wayland-egl)
BuildRequires:  cmake(KF6PulseAudioQt)
BuildRequires:  cmake(PlasmaActivitiesStats)
BuildRequires:  pkgconfig(wayland-client) >= 1.22
%if 0%{?krema_material_effect}
# KWin effect for Acrylic and Liquid Glass. KWin's headers and CMake files use these libraries, but
# its development package does not require all of them.
BuildRequires:  cmake(KWin) >= 6.6.4
BuildRequires:  pkgconfig(libdrm)
BuildRequires:  pkgconfig(vulkan)
BuildRequires:  pkgconfig(wayland-server)
BuildRequires:  pkgconfig(xcb)
BuildRequires:  vulkan-headers
%endif
# Owns the hicolor icon theme directories used by the installed app icons
BuildRequires:  hicolor-icon-theme
Requires:       hicolor-icon-theme
# libepoxy opens it for what krema draws itself.
Requires:       libGLESv2.so.2()(64bit)
# KIO's previews of the files in a folder of the dock.
Recommends:     kio-extras

%if 0%{?suse_version}
Requires:       kf6-kirigami%{?_isa}
Requires:       kirigami-addons6%{?_isa}
Requires:       kpipewire6-imports%{?_isa}
Requires:       qt6-quick3d-imports%{?_isa}
Requires:       plasma6-workspace%{?_isa}
%if "%{krema_qt_version}" != ""
Requires:       libQt6Gui6%{?_isa} >= %{krema_qt_version}
Requires:       libQt6Gui6%{?_isa} < %{krema_qt_next_minor}
%endif
Requires:       layer-shell-qt6%{?_isa}
%else
Requires:       kf6-kirigami%{?_isa}
Requires:       kf6-kirigami-addons%{?_isa}
Requires:       kpipewire%{?_isa}
Requires:       qt6-qtquick3d%{?_isa}
Requires:       plasma-workspace%{?_isa}
%if "%{krema_qt_version}" != ""
Requires:       qt6-qtbase%{?_isa} >= %{krema_qt_version}
Requires:       qt6-qtbase%{?_isa} < %{krema_qt_next_minor}
%endif
Requires:       layer-shell-qt%{?_isa}
%endif

%description
Krema is a lightweight dock for KDE Plasma 6, designed as a spiritual
successor to Latte Dock. It features parabolic zoom animations, window
previews via PipeWire, and deep integration with KDE Plasma desktop.

%prep
%if "%{?krema_qt_release}%{?krema_kwin_release}" != ""
# mock writes a source package before it installs Qt and KWin, so without their
# suffixes, and another one after the build. It fails if it finds both. The path
# is mock's own build directory, so other builds keep their source packages.
rm -f /builddir/build/SRPMS/%{name}-%{version}-%{krema_base_release}.src.rpm
%endif
%if "%{?krema_kwin_release}" != ""
# The COPR chroots have Qt from the start, but not KWin.
rm -f /builddir/build/SRPMS/%{name}-%{version}-%{krema_base_release}%{?krema_qt_release}.src.rpm
%endif
%autosetup -p1

%build
%if 0%{?suse_version}
%cmake -DBUILD_TESTING=OFF -DKREMA_MATERIAL_EFFECT=%{?krema_material_effect:ON}%{!?krema_material_effect:OFF}
%else
%cmake -G Ninja -DBUILD_TESTING=OFF -DKREMA_MATERIAL_EFFECT=%{?krema_material_effect:ON}%{!?krema_material_effect:OFF}
%endif
%cmake_build

%install
%cmake_install
%find_lang krema
%if 0%{?krema_material_effect}
# Stays empty when KWin is too new for the effect of this krema.
mkdir -p %{buildroot}%{_libdir}/qt6/plugins/kwin/effects/plugins
%endif

%files -f krema.lang
%license LICENSES/GPL-3.0-or-later.txt
%license LICENSES/LGPL-2.1-or-later.txt
%license LICENSES/MIT.txt
%license LICENSES/MIT-CMU.txt
%{_bindir}/krema
%{_datadir}/applications/com.bhyoo.krema.desktop
%if 0%{?suse_version}
%{_prefix}/etc/xdg/autostart/com.bhyoo.krema.autostart.desktop
%else
%{_sysconfdir}/xdg/autostart/com.bhyoo.krema.autostart.desktop
%endif
%dir %{_prefix}/lib/systemd/user/app-com.bhyoo.krema.autostart@.service.d
%{_prefix}/lib/systemd/user/app-com.bhyoo.krema.autostart@.service.d/10-restart.conf
%dir %{_prefix}/lib/systemd/user/app-com.bhyoo.krema@.service.d
%{_prefix}/lib/systemd/user/app-com.bhyoo.krema@.service.d/10-restart.conf
%{_datadir}/metainfo/com.bhyoo.krema.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/com.bhyoo.krema.*
%if 0%{?krema_material_effect}
# KWin links its own effects in, so no package owns this directory.
%{_libdir}/qt6/plugins/kwin/effects/plugins
%endif
