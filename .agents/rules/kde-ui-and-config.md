---
description: "Apply when building settings or other Kirigami UI, choosing colors or spacing, adding configuration options (KConfigXT), exposing config to QML, or adding user-facing strings."
---

# KDE UI and Configuration

## Settings UI
- Pages use `SettingsPage` with `SettingsGroup` cards and the contract components in `src/qml/settings/` (`StageHandle`, `ChoiceRow`/`ChoiceCard`, `SwitchRow`, `Timeline`, `VisualTrack`, `SwatchRow`). Extend a contract component instead of forking it.
- Every setting has a physical handle on the page's stage or a pictured choice. No text-only pickers and no bare numeric sliders.
- Numbers appear only in the page's `exactValues` (the Exact Values inspector, Ctrl+E).
- A new kcfg key must be listed in its page's `settingKeys`; if it is numeric, also add it to `exactValues`.
- **Version constraints.** An option that needs a certain KWin is always shown. If the running KWin is older:
  - It cannot be chosen, and hovering it says "Needs KWin 6.6 or newer. This is KWin 6.3.6." The text comes from `SettingsWindow.unmetKWin("6.6")`; bind to `SettingsWindow.kwinVersion` next to it. In a `ChoiceCard` it feeds `available` and `unavailableReason` (see `StyleCard` in `PanelStylePage.qml`), elsewhere `enabled` and a tooltip on something that is not disabled itself, because a disabled item gets no hover.
  - A value that is stored already stays in `kremarc`. The dock uses the closest thing that works, and the feature comes back with the newer KWin.
  - C++ asks `KWinVersion` (`src/platform/kwinversion.h`). For a version other than KWin's, add the same pair of functions with the same wording.
  - Prefer asking for the capability (protocol version, D-Bus method) when code decides whether it can use something; the version is for telling the user.
- Design and component contract: `docs/settings-redesign-prd.md`.

## Color and theming
- No hardcoded colors; use `Kirigami.Theme`.
- Spacing and sizes come from `Kirigami.Units` (`gridUnit`, `smallSpacing`, `largeSpacing`).

## Configuration
- Persist settings with KConfigXT (`.kcfg` schema, generated `KremaSettings` class).
- `KConfigSkeleton` with `Singleton=false` does not call `load()` in its constructor; call `load()` manually.
- `qmlRegisterSingletonInstance` is reachable from one QML engine only (a second engine gets `null`). With multiple engines (dock + settings window) use `qmlRegisterSingletonType` with a factory callback and `CppOwnership`.

## Translation
- Wrap every user-facing string in `i18n()`. Short texts (a word or two) take `i18nc()` with a context that says what they are, for example `i18nc("@option:radio screen edge", "Top")`: translators see only the text and the context.
- A number of things uses `i18np()`/`i18ncp()`. Never build a sentence from separately translated parts.
- The settings search in `SettingsDialog.qml` repeats texts of the pages: use the same context there.
- After changing texts, run `./Messages.sh` and translate the new messages in `po/*/krema.po`. Levels, checks and new languages: `po/README.md`.
