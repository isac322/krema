---
name: settings-qa
description: Functional QA of Krema's settings window in an isolated KWin session — operate every control with a real pointer, check what it saves and what the dock does, and report pass or fail with evidence. Use after changing src/qml/settings, SettingsDialog.qml, settingswindow or a kremarc key, or when asked to QA or test the settings (설정창 QA, 기능 테스트). Not for judging looks; that is design-review.
---

# Settings QA

Answers one question: **does every setting work?** The result is pass or fail per check. Whether the window is pleasant to use is a separate question with its own skill, `design-review`; run this one first, because reviewing a broken build wastes the review.

Read `.agents/rules/live-qa.md` first. Everything runs in sandboxed sessions; never start, stop or reconfigure the Krema on the user's desktop.

## 1. Automated tests first

They are cheaper and stricter than a manual pass. Run what covers the change:

| What | Command |
|---|---|
| Config logic | `build/dev/bin/krema_unit_tests "[settings]"` |
| Pages load, window lifetime | `ctest --test-dir build/dev -R krema_integration_tests` |
| Real input, saved values, dock reaction | `tests/appium/run-e2e.sh test_06_settings.py` (Docker) |

If one fails, stop and fix it before going on.

## 2. Start a session

```sh
tools/qa-session/qa-session build
tools/qa-session/qa-session up qa
tools/qa-session/qa-session run qa <<'PY'
help()                      # lists all helpers
print(fresh(), pages())     # default settings, Krema, open settings window
PY
```

`up` takes `--scheme BreezeDark`, `--outputs 2`, `--size WxH` and `--bin PATH`. Screenshots and logs land in `/tmp/krema-qa-sessions/<name>/`. Python state persists between `run` calls. Give parallel work its own session name.

Pre-flight: `fresh()` opens the window with a real right-click, so if it returns, pointer input works. If it raises, look at the harness before you blame Krema.

## 3. Sweep every page

```python
fresh(ShadowEnabled="true", VisibilityMode=1, MonitorMode=2)   # reveals dependent controls
for page in pages():
    if not page.startswith("About"):
        print("##", page)
        print("LOOK AT:", sweep(page))
print(warnings(), alive())
```

`sweep` operates each slider, option and switch, prints the keys it saved, and puts options back. What it returns is a list to **check by hand, not a list of bugs**. Harmless entries: a switch that only shows or hides something, a display that cannot be deselected because it is the last one, a preset that sets several values at once, a color that is kept while the accent color is in use, a two-part switch or a 3D handle that a click in its middle does not change (click one half, or drag it). Confirm each with `poke(name)`, `cfg()` and a screenshot.

The sweep sees only controls that are present. Repeat it with other `fresh(...)` values until each key in `src/config/krema.kcfg` has appeared or you can say why not. `PinnedLaunchers` is edited in the dock, not here.

## 4. Check by hand what the sweep cannot

- **Values are right, not just changed.** Compare the saved value with what the control shows, at both ends of its range.
- **The dock obeys.** Screenshot the real dock (`shot`) before and after; a saved key alone proves nothing.
- **Drags.** `press()`, `d.glide(...)`, `shot(...)`, `release()`: the handle stays under the pointer midway, and Escape during a drag restores the value.
- **Undo.** One drag, with a pause in it, is one `Ctrl+Z`; redo brings it back; Restore Defaults clears the page.
- **Keyboard.** Tab reaches every control in reading order, arrows change it, Escape closes the window.
- **Search.** The name of a changed or renamed setting finds its page.
- **Restart.** `krema(); settings()` shows the saved values again.
- **Version constraints.** On a KWin that is too old for an option, the option is shown but cannot be chosen, hovering it names the needed and the running version, and a value stored earlier survives. The Debian 13 and Ubuntu 25.10 targets of the Distro E2E have such a KWin.

## 5. Vary the environment

Repeat sections 3 and 4 for the changed pages with: `Edge` 0, 1, 2 and 3; dark scheme; two outputs; `IconSize=96, IconSpacing=64`. Side docks have their own layouts and break most often.

## 6. Report

For each check: what you did, what you expected, what you saw (`kremarc` key or screenshot path), pass or fail. List what you did not cover. Reproduce a failure from `fresh()` before calling it a defect.

A defect worth fixing is worth a test: add it to `tests/appium/test_06_settings.py` and `tests/e2e/scenarios/06-settings.md` with the fix.

Finish with `tools/qa-session/qa-session down qa`.
