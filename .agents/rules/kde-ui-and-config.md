---
description: "Apply when building settings or other Kirigami UI, choosing colors or spacing, adding configuration options (KConfigXT), exposing config to QML, or adding user-facing strings."
---

# KDE UI and Configuration

## Settings UI
- Pages use `SettingsPage` with `SettingsGroup` cards and the contract components in `src/qml/settings/` (`StageHandle`, `ChoiceRow`/`ChoiceCard`, `SwitchRow`, `Timeline`, `VisualTrack`, `SwatchRow`). Extend a contract component instead of forking it.
- Every setting has a physical handle on the page's stage or a pictured choice. No text-only pickers and no bare numeric sliders.
- Numbers appear only in the page's `exactValues` (the Exact Values inspector, Ctrl+E).
- A new kcfg key must be listed in its page's `settingKeys`; if it is numeric, also add it to `exactValues`.
- Design and component contract: `docs/settings-redesign-prd.md`.

## Color and theming
- No hardcoded colors; use `Kirigami.Theme`.
- Spacing and sizes come from `Kirigami.Units` (`gridUnit`, `smallSpacing`, `largeSpacing`).

## Configuration
- Persist settings with KConfigXT (`.kcfg` schema, generated `KremaSettings` class).
- `KConfigSkeleton` with `Singleton=false` does not call `load()` in its constructor; call `load()` manually.
- `qmlRegisterSingletonInstance` is reachable from one QML engine only (a second engine gets `null`). With multiple engines (dock + settings window) use `qmlRegisterSingletonType` with a factory callback and `CppOwnership`.

## Translation
- Wrap every user-facing string in `i18n()`.
