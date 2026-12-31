# Krema product screenshots

Real captures of Krema running in a headless KDE Plasma 6 session. Nothing in these images is drawn or composited by hand: the wallpaper is rendered by `plasmashell`, the dock by Krema, and every frame is a single grab of the compositor output.

| File | Shows | Size |
|---|---|---|
| `dock-overview.png` | Desktop with Dolphin and Konsole open and Kate minimized. The dock holds 10 pinned launchers; the running ones have indicators. | 1920×1080 |
| `dock-zoom.png` | Parabolic zoom (default `MaxZoomFactor` 1.6) with the pointer over Okular, including the in-scene tooltip | 1920×1080 |
| `settings.png` | The Krema settings window on the Light & Shadow page, with the lamp moved to the left of the dock; other windows are minimized. | 1920×1080 |
| `media-controls.png` | The window preview of a playing app with media controls and the volume slider, and speaker badges on two dock icons, at scale 1.75. The player, its tracks and artist are made up. Used by the v0.15.0 release notes and the KDE Store and AlternativeTo listings. | 1920×1080 |
| `v0.16.0/liquid-glass.webp` | The dock in the Liquid Glass style over a picture in Gwenview, at scale 2.5: the yellow lines of the picture bend at the edges of the dock. | 1920×1080 |
| `v0.16.0/*.webp` | The ten other pictures of the v0.16.0 release notes, each of one new feature | 1600×1000 |

The PNGs are 8-bit RGB, optimized with `nix shell nixpkgs#oxipng -c oxipng -o 4 --strip safe`.

The current PNGs come from `branding/clips/local.py` (see "Local session" in
`branding/clips/NOTES.md`): Breeze Light, the Latte Contours wallpaper, Krema built from
this repository. To retake them from the repository root:

```sh
tools/qa-session/qa-session build release
tools/qa-session/qa-session up still --size 1920x1080 --bin build/release/bin/krema
(cat branding/clips/local.py; echo 'setup(scale=1); stills()') | tools/qa-session/qa-session run still
cp /tmp/krema-qa-sessions/still/stills/*.png branding/screenshots/
nix shell nixpkgs#oxipng -c oxipng -o 4 --strip safe branding/screenshots/*.png
```

The pictures in `v0.16.0/` come from `branding/clips/features.py`, which runs after `local.py`. It
needs Plasma's additional wallpapers (`plasma-workspace-wallpapers`); `language` also needs the locale
`ko_KR.UTF-8` and a Korean font. The sample pictures in them are KDE wallpapers: Altai by Alesya
Khoteeva and Scarlet Tree by axo1otl (CC-BY-SA 4.0), Colorful Cups by Dmitri Popov and Canopée by Ken
Vermette (LGPLv3). To retake all of them from the repository root, or only some with
`dock_pictures("folders")`:

```sh
tools/qa-session/qa-session build release
tools/qa-session/qa-session up dock --size 1920x1080 --bin build/release/bin/krema --kwin-plugins build/release/bin
(cat branding/clips/local.py branding/clips/features.py; echo 'dock_pictures()') | tools/qa-session/qa-session run dock
tools/qa-session/qa-session down dock
tools/qa-session/qa-session up settings --size 2880x1800 --bin build/release/bin/krema \
    --env "XDG_DATA_DIRS=$PWD/build/release:/usr/local/share:/usr/share"
(cat branding/clips/local.py branding/clips/features.py; echo 'settings_pictures()') | tools/qa-session/qa-session run settings
tools/qa-session/qa-session down settings
for f in /tmp/krema-qa-sessions/{dock,settings}/features/*.png; do
    nix shell nixpkgs#libwebp -c cwebp -m 6 -sharp_yuv -q 90 "$f" -o "branding/screenshots/v0.16.0/$(basename "$f" .png).webp"
done
```

The rest of this file describes the older Xvfb pipeline in `regen/`.

## Environment

- Container: `fedora:44` (linux/arm64, running under OrbStack on macOS)
- Krema: built from this repository's working tree, including the brand identity from PR #32. The build installs the hicolor `com.bhyoo.krema` app icon and sets it as the window icon. The `copr` target installs `krema` from COPR `isac322/krema` instead.
- KDE: KWin 6.7.5, plasma-workspace 6.7.5, Breeze (Fedora defaults: Breeze Light apps, Breeze icons, Noto Sans)
- Wallpaper: `regen/capture.sh` still sets Plasma's stock `Next`. The default Plasma panel is removed so Krema is the only dock.
- Resolution: 1920×1080 at scale 1
- Krema config (`~/.config/kremarc`): `IconSize=56`; `PinnedLaunchers` = Dolphin, Firefox, Konsole, Kate, Okular, Gwenview, Elisa, KCalc, System Monitor, System Settings. Everything else uses defaults.
- User `alex`, hostname `fedora`, so no root warnings or container IDs show up in the apps.

## How it works

`regen/` holds everything needed to reproduce the images:

- `Dockerfile`: Fedora 44 with KWin, Plasma, the demo apps, Xvfb, scrot, and xdotool. Two targets:
  - `local` (default) runs `dnf builddep packaging/obs/krema.spec`, builds from the named build context `krema-src` (`cmake -G Ninja -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF`), and copies the `cmake --install` output into the image.
  - `copr` installs the released package from COPR `isac322/krema`.
- `session.sh`: container entrypoint. It starts Xvfb on `:99` and runs `kwin_wayland --x11-display :99` as a nested X11-windowed compositor at 1920×1080.
- `capture.sh`: starts kactivitymanagerd, plasmashell, Krema, and the apps, then arranges windows and grabs the three frames into `/out`
- `kwinscript.sh`, `place.js`, `settings.js`: KWin scripts, run over D-Bus, that set window geometry and minimize windows

Pointer and keyboard input goes through `xdotool` on the Xvfb display, so KWin receives it as ordinary host-window input. Frames are grabbed from the Xvfb root window with `scrot`; `-p` includes the pointer in the zoom shot. Qt Quick uses `QT_QUICK_BACKEND=software`.

### Regenerate

```sh
# From the repository root. Local source (default):
docker build --build-context krema-src=. -t krema-shots:regen branding/screenshots/regen
# ...or the released COPR package:
# docker build --target copr -t krema-shots:regen branding/screenshots/regen
mkdir -p /tmp/krema-shots-out
docker run -d --name krema-shots --hostname fedora --shm-size 1g \
  -v "$PWD/branding/screenshots/regen:/regen:ro" -v "$PWD:/repo:ro" -v /tmp/krema-shots-out:/out \
  krema-shots:regen dbus-run-session -- bash /regen/session.sh
sleep 10   # wait for READY in `docker logs krema-shots`
docker exec krema-shots bash /regen/capture.sh
docker rm -f krema-shots
cp /tmp/krema-shots-out/*.png branding/screenshots/
nix shell nixpkgs#oxipng -c oxipng -o 4 --strip safe branding/screenshots/*.png
```

`/out` must be writable by uid 1000 (`chmod 777 /tmp/krema-shots-out` if needed). Capturing takes about 70 s once the image is built. `/repo` supplies only the demo files that Konsole lists (`README.md`, `src/`, …). The hover and click coordinates in `capture.sh` assume the resolution, icon size, and launcher list above. If any of those change, recompute them: icon *i* is centered at `x = 690 + 60*i`, `y ≈ 1035`.

## Why Xvfb instead of `kwin_wayland --virtual` + ScreenShot2

The E2E harness (`tests/appium/run-e2e.sh`) runs `kwin_wayland --virtual` and calls `org.kde.KWin.ScreenShot2.CaptureWorkspace`. That only works on a host with a DRM render node. Docker on macOS has no `/dev/dri`, so KWin falls back to QPainter compositing (`supportInformation`: `Compositing Type: QPainter`), and every ScreenShot2 call then fails with:

```
Call failed: Screenshot got cancelled
(org.kde.KWin.ScreenShot2.Error.Cancelled)
```

KWin's EIS remote-input interface also failed in this setup with `RuntimeError: No pointer device available from EIS`, so it cannot drive input here either. Running KWin as an X11-windowed compositor on Xvfb avoids both problems: the composited output is an ordinary X window that scrot can grab, and xdotool drives input.

## Limitations

- **No window-preview shot**: with QPainter compositing, KWin refuses to create screencasts. Krema logs `error creating screencast "Unsupported compositing type"` even with PipeWire and WirePlumber running, so the preview popup shows only the app-icon placeholder. That shot is not shipped because a placeholder thumbnail would be misleading. To produce one, run the pipeline on a host with a GPU or render node (OpenGL compositing), start `pipewire` and `wireplumber` before Krema, and hover a running launcher (for example Dolphin at `x=690`) for more than `PreviewHoverDelay`.
- **No blur or GPU effects**: QPainter compositing has no Blur or Background Contrast, so the dock's translucent background shows the wallpaper without blur.
