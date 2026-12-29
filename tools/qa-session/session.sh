#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Runs inside the qa-session sandbox, under dbus-run-session: prepares a
# private home, starts the accessibility bus and KWin, then serves requests.
set -euo pipefail

here=$KREMA_QA_REPO/tools/qa-session
out=$HOME/share/$QA_NAME
mkdir -p ~/.config ~/.local/share/applications ~/.local/share/icons/hicolor/scalable/apps

export XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=6 XDG_SESSION_TYPE=wayland
export XDG_MENU_PREFIX=plasma- QT_FORCE_STDERR_LOGGING=1
export QT_LINUX_ACCESSIBILITY_ALWAYS_ON=1 QT_ACCESSIBILITY=1
export KWIN_WAYLAND_NO_PERMISSION_CHECKS=1 KWIN_SCREENSHOT_NO_PERMISSION_CHECKS=1

icons=breeze
[ "$QA_SCHEME" = BreezeDark ] && icons=breeze-dark
cp "/usr/share/color-schemes/$QA_SCHEME.colors" ~/.config/kdeglobals
printf '\n[Icons]\nTheme=%s\n\n[KDE]\nwidgetStyle=Breeze\n' "$icons" >>~/.config/kdeglobals

# The wallpaper of the primary screen, which the settings previews show.
cat >~/.config/plasma-org.kde.plasma.desktop-appletsrc <<'RC'
[Containments][1]
plugin=org.kde.plasma.folder
lastScreen=0
wallpaperplugin=org.kde.image
[Containments][1][Wallpaper][org.kde.image][General]
Image=file:///usr/share/wallpapers/Next/
RC

cp "$KREMA_QA_REPO/src/icons/sc-apps-com.bhyoo.krema.svg" ~/.local/share/icons/hicolor/scalable/apps/com.bhyoo.krema.svg
sed 's|@KDE_INSTALL_FULL_BINDIR@|/usr/bin|' "$KREMA_QA_REPO/src/com.bhyoo.krema.desktop.in" \
    >~/.local/share/applications/com.bhyoo.krema.desktop
kbuildsycoca6 >/dev/null 2>&1

gdbus call --session --dest org.a11y.Bus --object-path /org/a11y/bus --method org.a11y.Bus.GetAddress >/dev/null

kwin_env=(QT_LOGGING_RULES="js.info=true;kwin_scripting.info=true")
[ -n "$QA_KWIN_PLUGINS" ] && kwin_env+=(QT_PLUGIN_PATH="$QA_KWIN_PLUGINS${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}")
# KWin streams windows and the screen through it: previews, and the Acrylic and Liquid Glass that Krema draws.
pipewire >"$out/pipewire.log" 2>&1 &
for _ in $(seq 50); do
    [ -S "$XDG_RUNTIME_DIR/pipewire-0" ] && break
    sleep 0.1
done
wireplumber >>"$out/pipewire.log" 2>&1 &
env "${kwin_env[@]}" kwin_wayland --virtual --no-lockscreen --socket wl-qa --scale "$QA_SCALE" \
    --width "$QA_WIDTH" --height "$QA_HEIGHT" --output-count "$QA_OUTPUTS" >"$out/kwin.log" 2>&1 &
for _ in $(seq 100); do
    [ -S "$XDG_RUNTIME_DIR/wl-qa" ] && break
    sleep 0.1
done
export WAYLAND_DISPLAY=wl-qa QT_QPA_PLATFORM=wayland
if [ "$QA_SCALE" != 1 ]; then
    # KWin only multiplies the resolution by --scale; its output configuration starts at scale 1.
    settings=()
    for ((i = 0; i < QA_OUTPUTS; i++)); do
        settings+=("output.Virtual-$i.scale.$QA_SCALE" "output.Virtual-$i.position.$((i * QA_WIDTH)),0")
    done
    kscreen-doctor "${settings[@]}"
fi
dbus-update-activation-environment WAYLAND_DISPLAY QT_QPA_PLATFORM XDG_CURRENT_DESKTOP KDE_FULL_SESSION KDE_SESSION_VERSION
exec python3 "$here/server.py"
