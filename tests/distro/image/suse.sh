# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# openSUSE family of tests/distro/image/packages.sh (sourced; defines the
# family_* functions it calls). A separate file per family keeps the other
# families' image layers cached when this one changes.

# download.opensuse.org and cdn.opensuse.org send every request on to a mirror.
# If that one stalls or lacks a file, it does so in the next try as well.
# downloadcontent.opensuse.org serves the same tree itself. The repositories of
# Leap come from a service file, from which a refresh writes them again.
suse_use_origin() {
    echo "packages.sh: going on without the openSUSE mirrors"
    for file in /etc/zypp/repos.d/*.repo /usr/share/zypp/local/service/*/repo/repoindex.xml; do
        [ -f "$file" ] || continue
        sed -i --follow-symlinks -E \
            's#https?://(download|cdn)\.opensuse\.org#https://downloadcontent.opensuse.org#g' "$file"
    done
}

suse_refresh() {
    if zypper --non-interactive --gpg-auto-import-keys refresh "$@"; then
        return 0
    fi
    suse_use_origin
    zypper --non-interactive --gpg-auto-import-keys refresh --force
}

# Refresh the repositories. opensuse-slowroll's base image is
# opensuse/tumbleweed: its first call swaps the repositories to Slowroll's
# (family_upgrade then dups onto them).
suse_repos() {
    if [ "$TARGET_ID" = opensuse-slowroll ] \
        && ! zypper --non-interactive repos | grep -qw slowroll-oss; then
        zypper --non-interactive modifyrepo --all --disable || true
        zypper --non-interactive addrepo --refresh \
            https://download.opensuse.org/slowroll/repo/oss/ slowroll-oss
        zypper --non-interactive addrepo --refresh \
            https://download.opensuse.org/update/slowroll/repo/oss/ slowroll-update
    fi
    openh264_alias=$(
        zypper --non-interactive repos |
            grep -E '^[[:space:]]*[0-9]+[[:space:]]*\|[[:space:]]*(repo-openh264|openSUSE:repo-openh264)[[:space:]]*\|' |
            sed -n 's/^[^|]*|[[:space:]]*\([^|]*\)[[:space:]]*|.*/\1/p' |
            sed -n '1p' |
            sed 's/[[:space:]]*$//'
    )
    if [ -n "$openh264_alias" ]; then
        zypper --non-interactive modifyrepo --disable "$openh264_alias" || true
    fi
    suse_refresh "$@"
}

# Run a zypper command that downloads and installs packages. The second try
# is for a failed download; a dependency conflict fails it, too.
suse_transaction() {
    if zypper --non-interactive "$@"; then
        return 0
    fi
    suse_use_origin
    suse_repos --force
    zypper --non-interactive "$@"
}

suse_install() {
    suse_transaction install --no-recommends "$@"
}

family_upgrade() {
    suse_repos
    suse_transaction dup --no-recommends --allow-vendor-change
}

# python3-* names are capabilities of the primary python3XX-* flavor.
family_runtime() {
    suse_repos
    suse_install \
        kwin6 kglobalacceld6 \
        Mesa-dri Mesa-libEGL1 libgbm1 \
        dbus-1 dbus-1-tools dbus-1-daemon wayland-utils qt6-tools \
        at-spi2-core python3-atspi typelib-1_0-Atspi-2_0 \
        pipewire wireplumber pipewire-tools \
        kf6-breeze-icons hicolor-icon-theme breeze6-style kf6-qqc2-desktop-style xkeyboard-config \
        google-noto-sans-fonts dejavu-fonts \
        kwrite kfind \
        ruby \
        python3 python3-pip python3-Flask python3-lxml python3-dbus-python python3-gobject python3-numpy \
        python3-pytest python3-Pillow typelib-1_0-Gtk-3_0 \
        procps findutils gawk coreutils libcap-progs psmisc
    zypper --non-interactive clean --all
}

family_build() {
    # --force-resolution: the -devel packages need GNU diffutils, which the
    # base image's busybox-diffutils blocks unless zypper may replace it.
    suse_repos
    suse_install --force-resolution \
        extra-cmake-modules cmake ninja gcc-c++ git pkgconf \
        qt6-base-devel qt6-base-private-devel qt6-wayland-devel qt6-waylandclient-private-devel \
        kf6-kwindowsystem-devel kf6-kcoreaddons-devel \
        kwayland6-devel kpipewire6-devel pulseaudio-qt6-devel plasma6-activities-stats-devel wayland-devel \
        glib2-devel plasma-wayland-protocols libxkbcommon-devel
}

family_toolchain() {
    suse_repos
    # post-build-checks: what OBS runs on a finished package (pkg/rpm-build.sh).
    suse_install rpm-build tar gzip findutils grep sed gawk post-build-checks
    # ccache only speeds the package build up; a distro without it still
    # builds the same package.
    suse_install ccache || echo "packages.sh: ccache not installable on $TARGET_ID, building without it"
}

# zypper has no builddep: install the spec's missing BuildRequires as
# capabilities. `rpmspec` evaluates %if suse_version, so the correct
# ninja/ninja-build alternative is picked.
#
# Krema's KWin effect works in the KWin minor version it was built for. The
# builder and the runtime image of Leap therefore need the same one: cmake(KWin)
# belongs in the builder image. Installed at job time, it can be newer than the
# KWin of the runtime image.
family_builddeps() {
    missing=$(rpm_missing_buildreqs)
    if [ -z "$missing" ]; then
        echo "packages.sh: every BuildRequires of krema.spec is installed"
        return 0
    fi
    echo "packages.sh: missing BuildRequires:" $missing
    suse_repos
    # shellcheck disable=SC2086
    suse_install $missing
}

family_clean() {
    zypper --non-interactive clean --all
}

# Download the package's declared runtime deps into the zypper package cache
# (keeppackages on the repos, --download-only) while the package builds; the
# krema install then only runs the transaction. Nothing is installed here.
family_depfetch() {
    zypper --non-interactive modifyrepo -k --all
    suse_repos
    suse_install --download-only "$@"
}

family_krema() {
    set -- --allow-unsigned-rpm /pkgs/*.rpm
    if [ "$TARGET_ID" = opensuse-slowroll ]; then
        # Slowroll's Plasma dependencies can require older FFmpeg providers
        # than the runtime image retained after its distribution upgrade.
        set -- --allow-downgrade "$@"
    fi
    suse_install "$@"
    # Shrink the committed diff: no cached packages or metadata.
    zypper --non-interactive clean --all
}

# Every installed package with its version.
family_installed() {
    rpm -qa
}
