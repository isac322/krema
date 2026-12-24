---
description: "Apply when running manual or scripted GUI QA, reproducing visual/input bugs, or recording videos in a virtual KWin Wayland session (VM or container)."
---

# Live QA in Virtual KWin Sessions

- **Use `tools/qa-session/qa-session` for a session.** It runs Krema in a sandbox with its own home, D-Bus, AT-SPI bus and `kwin_wayland --virtual`, and handles the persistent input client, screenshots, video and window list described below. Never run QA against the user's own session. The `settings-qa` and `design-review` skills build on it.
- **Never write one-shot `org_kde_kwin_fake_input` CLIs.** On `kwin_wayland --virtual` (no physical mouse), `WL_SEAT_CAPABILITY_POINTER` is present only while a `fake_input` client stays connected. Disconnecting after each command drops `wl_pointer` in Qt/Krema and causes false-positive click and hover-leave failures (see `tests/appium/krema_e2e/input.py` and `tests/kwin/fakepointer.h`). Reuse `tools/qa-wayland-driver.py` (persistent daemon / `hold`) or `tests/appium/krema_e2e/input.py` (`inputsynth --stdin` + `hold_pointer_capability`).
- **Run a pre-flight gate before filing any product defect.** Confirm `tools/qa-wayland-driver.py probe` reports `pointer=1` and `keyboard=1` continuously (including after a command finishes), and pass a basic left-click and right-click smoke check. Restart `krema` if it started before `pointer=1` was active.
- **Stop and audit the harness on same-channel failure streaks.** If 2+ unrelated controls or windows fail on the same input channel (for example, all pointer clicks fail while keyboard shortcuts succeed), treat the input harness as suspect and verify seat/pointer delivery before continuing QA.
- **Cross-check structural state — never judge from screenshots alone.** A minimized window can reveal an identical window underneath. Always pair visual checks with at least one structural oracle: KWin `windowList` (`active`, `minimized`, `frameGeometry`), `~/.config/kremarc`, or `pgrep`.
- **Keep recorded pointer motion smooth and visible.** Per `AGENTS.md` (Visual Evidence), move the pointer along an eased continuous path (`glide` / smoothstep, never teleporting) and composite the live cursor arrow and click feedback onto frames captured via KWin `ScreenShot2` (`tools/qa-wayland-driver.py` provides both).
