# Krema's KWin effect: Liquid Glass and Acrylic

> Verified against the sources of KWin 6.3.6 to 6.8.4 and the development packages of the distributions Krema supports,
> December 2026. File and line references are to KWin 6.8.4.

Two panel styles show what is behind the dock in a way that KWin's blur cannot. The code calls them materials, and names with
`material` stand for both:

- **Liquid Glass** looks like the Dock of macOS 27. Its optics are in `src/qml/shaders/liquid_glass.glsl`, which everything that
  draws the glass shares. Names with `glass` are only about this style.
- **Acrylic** has the tint and the blur of that of Windows 11 ([kwindow-effects.md](kwindow-effects.md#acrylic)), with
  `acrylic.glsl` in place of the optics.

Both take the same way: the same effect, the same renderer and the same blur pyramid. Everything below about who draws, the
protocol and the supported versions applies to both, also where it says glass.

## Who draws the panel

A Wayland client cannot read what is behind its surface, and KWin only offers it blur, contrast and frost
([kwindow-effects.md](kwindow-effects.md)). Glass has to bend the backdrop, and Acrylic has a blur of its own.
`MaterialManager::drawer()` picks the first that works:

| | Drawn by | Needs | Used |
|---|---|---|---|
| 1 | `krema_material`, a C++ effect inside KWin (`src/kwin/material/`) | KWin 6.6.4 to 6.8.x, the effect built for this minor version | normally |
| 2 | Krema (`src/shell/materialrenderer.cpp`), from a PipeWire stream of the screen | KWin 6.6 or newer with OpenGL, PipeWire | after an update to the next KWin minor version until the rebuild, with a newer KWin, in the Flatpak |
| 3 | KWin's blur with `glassOverlay()` above it: the colours and the rim, but no lens. Acrylic: with its tint above it | | older KWin, QPainter, no PipeWire |

Both 1 and 2 draw below the surface of the dock, and their pictures are the same to within 1/255 apart from single pixels. They
change over while the dock is shown.

## Krema's own renderer

- `zkde_screencast_unstable_v1.stream_region` streams a part of the screen. **KWin leaves out the windows of the process that
  asks** (`plugins/screencast/filteredsceneview.cpp`, since 6.6.0), so the dock does not see itself. This is not in the
  protocol's description. `org_kde_plasma_window_management` got its `exclude_from_capture` state (version 20) in the same
  release, which is how `MaterialRenderer::isSupported()` knows. Krema's own Settings do not show in the glass either.
- **The glass has a surface of its own**, a subsurface below the dock. The dock's surface is as wide as the screen: to redraw it
  for every change behind it costs as much as the glass.
- A subsurface follows its parent only on request. For a new panel size it is made synchronous, drawn, and committed before the
  dock's frame, so both show together. In between it is desynchronised and redraws on its own.
- **Empty damage must not draw.** KWin also sends a picture when only the dock changed. That picture has no damage
  (`SPA_META_VideoDamage`); drawing the glass for it would cause the next one, for ever.
- **The stream has no maximum rate.** With one, KWin waits for the next tick of its own clock, and the glass is up to a frame
  late. Without, the picture comes about a millisecond after the change.
- **Four buffers, the most KWin offers.** PipeWire returns one per picture and Krema holds the newest. With three, KWin can find
  none free for the last change; it skips that picture and does not make up for it, so the glass keeps an old backdrop. Asking for
  another picture after a pause does not help: with three buffers it uses up the one that the next change needs.
- **A gap in the sequence numbers counts as damage everywhere.** Under load PipeWire drops pictures between KWin and Krema. The
  next picture shows what the lost one changed, but its own damage can be empty.
- KWin rounds the position of a window and that of a subsurface in it to device pixels separately. `paintMaterial()` does the same.
- **The stream is sRGB on every output.** `DisplayColors` reads the primaries of the output with `wp_color_manager_v1`, so that
  `material_colors.glsl` can do what the effect does (see "Colour space"). The surface of the glass is tagged with the primaries of
  the display and a black of 0. In BT.2020, eight bits are too few for saturated colours. With the black of sRGB, KWin darkens
  translucent pixels.
- Two differences to the effect remain, because the stream does not have them: HDR and wide-gamut content behind the dock is
  mapped to sRGB, and "sRGB colour intensity" in KWin's display settings does not reach the glass.
- Where the dock is on the screen comes from `KWinPanelWatcher`: other panels can move a dock that reserves space.
- libepoxy opens `libGLESv2.so.2` when the first function is called, and ends the process without it. No tool that finds the
  dependencies of a package sees this: the packaging files name the library, and `startGl()` checks for it first.
- Do not use `pw_loop_invoke()`. It returns early when two threads call it at once, and it runs the job in the calling thread
  while the loop has not started. Every dock has a render thread, and each calls into the one material thread.

Cost on an AMD Raphael iGPU at 2200 MHz, 60 Hz, a moving window behind a dock with four icons, over a transparent dock:

| | GPU, ms per second | CPU, ms per second |
|---|---|---|
| KWin's blur | 1.7 | 1 |
| Glass by the KWin effect, Diffusion 0 / 0.5 / 1 | 3.9 / 4.7 / 4.6 | 3 / 4 / 5 |
| Glass by Krema, Diffusion 0 / 0.5 / 1 | 6.9 / 7.7 / 7.8 | 25 / 29 / 31 |

With a still backdrop, all of them cost nothing.

## Protocol

`src/protocols/krema-material-v1.xml` is private to Krema and its effect.

- `krema_material_manager_v1` is a global that exists while the effect is loaded. Its arrival and removal tell Krema
  which way to draw. There is no polling and no timer.
- `krema_material_v1` belongs to one `wl_surface`. `set_panel` gives the geometry and the corner radius. `set_liquid_glass`
  makes it Liquid Glass and gives the light or dark appearance, the diffusion and the opacity; `set_acrylic` makes it Acrylic.
  `set_corners` chooses between continuous corners and parts of a circle, whatever the material (`corner.glsl`).
- **KWin keeps the effect of an earlier Krema until the next login** after an update of the package. An unknown request would
  end Krema's connection, so `MaterialManager` does not use a global older than `MaterialExtension::s_neededVersion` and Krema draws
  itself until then. Raise it with every new or changed request.
- The state is double-buffered with `wl_surface.commit`, so the glass and the icons move in the same frame. In KWin this is
  `SurfaceExtension<Self, State>` (`wayland/surface.h`). The `committed` signal comes too late for it.
- KWin hides globals by a deny-list (`wayland_server.cpp`), so every client sees this one. The effect must not trust its input.

## Supported versions

KWin 6.6.4 to 6.8.x with OpenGL compositing, from one source. 6.6.4 is the first release with `BackgroundEffectItem`
(`scene/backgroundeffectitem.h`), which repaints the area behind a window correctly.

| Difference | Versions | Handling |
|---|---|---|
| `Effect::prePaintScreen()` has an extra `presentTime` argument | 6.6 | version check |
| `Effect::drawWindow()` returns `void`, later `bool` | before 6.8, from 6.8 | version check |
| `config-kwin.h` has no `PROJECT_VERSION_MAJOR` and `_MINOR` | 6.6 | version passed in from CMake |

KWin's master branch adds a `RenderDevice *` argument to `drawWindow()`, so 6.9 will need another case. Shaders must be valid
as GLSL 1.40 and as GLSL ES 3.00.

`find_package(KWin)` needs the Vulkan headers and loader from 6.7 on, and no distribution's KWin development package pulls
them in. If KWin is not found or not supported, CMake prints a status line and builds Krema without the effect.
`KREMA_MATERIAL_EFFECT=ON`, which the packages use, makes it an error if KWin is supported and only its dependencies are missing. `OFF`
leaves the effect out on purpose.

## Another build in a running KWin

KWin never lets go of an effect that it has loaded once: after `unloadEffect` the library and its resources stay in memory.

- **Shaders** have resource names with a hash of their content. Under a fixed name, Qt gives the effect the shaders of the
  build that came first, whose uniforms do not fit.
- **The library** is found by its path. A new file at the path of an old one is not read; KWin gets the old code again. To
  try a build without a new login, install it at a path that this KWin has not loaded yet and make
  `krema_material_<version>.so` a symbolic link to it. Qt resolves the link.

## One file per patch release

The plugin's interface ID is `"org.kde.kwin.EffectPluginFactory" KWIN_PLUGIN_VERSION_STRING`, with a version of the form
`6.8.4` (`effect/effect.h:1134`). `PluginEffectLoader::factory()` compares the whole string and refuses any other plugin with
a warning (`effect/effectloader.cpp:299`). It does not crash. KWin promises no binary compatibility, but the ID is all that ties
the plugin to a patch release: what the effect uses is the same in all of them.

So a build makes one plugin for each patch release of the KWin minor version that it finds, up to `.15`, from the same objects:
`krema_material_6_8_0.so`, `krema_material_6_8_1.so` and so on. The ID of an effect is its file name, and
`MaterialManager` asks KWin for the one that fits:

```
org.kde.KWin  /KWin     org.kde.KWin.supportInformation()                               -> "... KWin version: 6.8.4 ..."
org.kde.KWin  /Effects  org.kde.kwin.Effects.loadEffect("krema_material_6_8_4")      -> bool
```

- **A new KWin patch release needs no rebuild, a new minor version does.** Until then Krema draws the glass itself. Ubuntu,
  Debian and openSUSE Leap keep the minor version of KWin for the whole life of a release. Fedora does not, and neither do rolling
  distributions; their packages are for the newest minor version. `scripts/check_distro_releases.py` tells when COPR has to
  build again and when KWin has a minor version that the effect does not know.
- **Classes can grow in a patch release.** 6.6.7 appended a member to `GLFramebuffer`. The effect creates objects of KWin's
  classes only with `makeRoomy()` (`roomy.h`), which leaves free memory behind them. Do not derive from those classes, except from
  `Effect`, and do not put them on the stack.
- **The rest is watched.** If KWin ends within ten seconds after it has loaded the effect, Krema does not load it again until
  Krema or KWin has another version (`EffectOnTrial` in `~/.local/state/kremastaterc`).
- **Packages do not depend on a KWin version.** `libkwin.so.6` keeps its name, so package managers do not see a mismatch. An
  exact dependency would make them hold back KWin or Krema. The packaging files also drop the automatic dependencies of
  the plugins, because KWin has all of their libraries loaded. `tests/distro/check-kwin-effect.sh` checks in CI that
  every package has the effect for the KWin of its distribution, and that its libraries and symbols are there.
- **Packages must be built against the KWin that users run.** The OBS project therefore uses the update repositories of
  Fedora and Ubuntu.
- **After a KWin upgrade the old KWin runs until the next login.** Krema goes by the running one.

To check a new patch release: compile the effect against its headers and those of the previous one with `-O0`, and compare the
disassembly. From 6.6.4 to 6.8.4 only the size of `GLFramebuffer` differed within a minor version.

A running KWin does not notice a newly installed effect, and Krema's is not enabled by default. Krema loads it when a dock uses
the style and the global is absent.

## Colour space

Blur, tone curves and rim are computed on gamma-encoded values in the primaries of the display, as on a Mac.

- Linear light gives other colours. It does not reproduce the reference pixels below.
- A Mac turns the same device values into the same glass on an sRGB and on a P3 display. So the effect converts to the
  primaries of the output (`ColorDescription::masteringColorimetry()`, from its EDID or ICC profile) before and back after. On
  an sRGB output this changes nothing.
- On an HDR output the glass is the same as on an SDR one, up to the primaries. SDR white is 1; brighter content clips to it.

## Scale

A Mac reads the backdrop at half the device resolution. On a Retina display that is one texel per point; at scale 1 it is one
texel per two points, so a real Dock blurs twice as far on such a display. People know the Retina picture, so the effect has
one texel per logical pixel at every scale, and at scale 1 it averages four samples per pixel (`glassPixel()`). The result at
scale 1 is the Retina picture scaled down, which also makes the dark line half as strong.

## Constants

Lengths are points on a Mac and logical pixels here. Most values come from third parties who dumped the layers of macOS 27
(mostly 27.2.1) or measured its pixels. No code was copied from any of them. [CI] stands for our own captures of the Dock of
macOS 27.0.1 over known pictures, see [Comparing with a Mac](#comparing-with-a-mac).

| What | Dark | Light | Source |
|---|---|---|---|
| Lens height, amount | 13.28, −29.88 | same | [HK], [GGB]; displacement measured by [HK] |
| Lens profile | `1 − sqrt(t(2 − t))`, `t` = depth / height | same | [GGB], [SOL], [HK] |
| Blur radius (σ ≈ 2.7) | 1.5, half of it at the edge | same | [HK] |
| Face: black, white, saturation | 0.05, 0.92, 1.25 | 0.15, 0.90, 1.25 | [HK] dark, [GGB] light |
| Face: brightest luma, black fill | 0.75, 2% | 1, none | [HK] |
| Rim: black, white, saturation | 0.25, 0.95, 1.2 | 0.2, 1.2, 1.3333 | [HK] dark, [GGB] light |
| Rim: line, glow | 1, 8 wide, top and bottom | same | [HK] |
| Dark line outside the left and right edge | 1 device pixel, amount 0.4 | same | [HK], [GGB], [CI] |
| Corner | reaches 1.528665 radii, a polynomial in between | same | [GGB], [SOL]; the polynomial is fitted to [CI] |
| Corner radius | 12 below a thickness of 44, 15 below 60, 22 below 80, then 28 | same | [CI], thickness 30 to 140 |
| Area around the panel that the blur reads | 14; outside, each blur level repeats its edge | same | [CI] |
| Diffusion below 0.5 | blur radius × 2 × diffusion | same | [GLASMIO], [HK] |
| Diffusion above 0.5 | a second blur of radius 8, mixed in by 2 × diffusion − 1 | same | [GLASMIO], [HK] |

- The outer 7.9 px show a mirrored picture. That follows from the lens profile and is not a bug.
- The face is clamped to 0 and 1 before the rim is added. It shows over saturated colours.
- The dark line is on the left and right of a vertical Dock too, and the Diffusion slider does not change it. macOS 26 has a
  bright line there instead.
- The Dock has no colour fringes, no noise, no drop shadow and no reaction to the pointer ([HK]). It is light or dark after the
  system setting, never after the wallpaper ([BK], [HK]).
- The blur pyramid of a Mac seems to start near the corner of the panel. Krema's keeps its texels in place on the screen, so
  that the glass does not shimmer while the panel grows. With frosted glass over small high-contrast patterns this differs by
  up to 11/255 near the edges.

Reference pixels, grey levels of 255 over solid backdrops ([BK], [HK] within 1):

| Backdrop | 0 | 64 | 128 | 192 | 255 |
|---|---|---|---|---|---|
| Dark | 13 | 64 | 108 | 145 | 175 |
| Light | 38 | 86 | 134 | 182 | 229 |

## Comparing with a Mac

The GitHub-hosted runner `xcode-27` runs macOS 27 with a desktop session and a Dock.

- `screencapture` works from a workflow step. Reduce Transparency is on until
  `defaults write com.apple.universalaccess reduceTransparency -bool false`.
- The runner's display has scale 1. `CGVirtualDisplay`, a private class of CoreGraphics, adds a Retina one with chosen primaries.
- Put a window with a known picture behind the Dock, tagged with the colour space of the display so that its values arrive
  unchanged. Spacer tiles in `persistent-apps` leave glass without icons.
- The slider is `defaults write -g NSGlassTintAmount -float 0…1`, read when the Dock starts. Its position in System Settings is
  proportional to the value, so it means the same as Krema's Diffusion.

December 2026, macOS 27.0.1, a Dock 84 high over stripes, noise, text and a photo, eleven slider positions in light and five
in dark: apart from the corners and the note on frosted glass above, Krema at scale 2 is within 4/255 of the Mac, and at
scale 1 within 4/255 of the same capture scaled down.

## QA

Never test in your own session. `tools/qa-session/qa-session` starts a private KWin and loads the effect from a build tree:

```sh
tools/qa-session/qa-session build
tools/qa-session/qa-session up glass --gpu amd --scale 2 --kwin-plugins build/dev/bin
tools/qa-session/qa-session run glass <<'PY'
fresh(BackgroundStyle=4)
print(renderer(), effects())
backdrop("#808080")
shot("grey")
PY
tools/qa-session/qa-session down glass
```

1. `effects()` must list `krema_material_` with the version of KWin. If it does not, KWin refused the plugin: rebuild it for the
   installed KWin.
2. Compare the middle of the panel with the reference pixels over solid colours, in a light and a dark colour scheme.
3. Look at the edges over stripes and over a photo, at scales 1, 1.5 and 2 and on each screen edge.
4. Record the dock while it hides and comes back: the glass must stay under the icons in every frame.
5. Start a session without `--kwin-plugins` to see Krema draw the glass, and repeat 2 to 4. `unloadEffect` and `loadEffect` in a
   session with the plugin change over while the dock is shown. Without PipeWire (`pkill pipewire`) the panel is frosted, with
   the note in Settings. Also start Krema when the effect is loaded already.
6. The virtual output is sRGB. For HDR, wide gamut and the night light, a test effect has to set `blendingColor` of the output
   and draw the scene into a target with that `ColorDescription`. A screenshot does not show them: KWin takes it in sRGB.
7. Compare `gpu_time()` with another style, both idle and while the pointer moves over the dock.

Automated: `tests/kwin/test_material.cpp` (effect, Krema's renderer, change-over) and
`tests/appium/test_06_settings.py::test_set_liquid_glass_applies_live` (Settings and dock). Scenario: SET-036 in
`tests/e2e/scenarios/06-settings.md`.

[HK]: https://github.com/akhmadqasim/hyprk/blob/871e9f4ac7afbe614d552cb52a5849f241dabdef/reference/re/MAC-ANSWERS.md
[BK]: https://github.com/ES-MRT/barrierkit/blob/e10126c879fd8f274f1b51213396209af319ecb5/docs/research/macos-dock.md
[GGB]: https://github.com/trungkiengrxer/GoldenGateGlassBackport/blob/053d6dc4d435d8bfb7608a28fc5f5bae7b6b4fb7/glass-harness/shaders/glass26_replica.metal
[SOL]: https://github.com/pearOS-bsd/Solarium/tree/ae580aa7b2884f50f6b4f274d68c0a0f1656d3e7/docs
[GLASMIO]: https://github.com/NEORUAA/Glasmio/blob/d3a9976899a9c659e2c259566a5e229d32f5faa9/docs/ios-glass-tint-slider.zh-CN.md
