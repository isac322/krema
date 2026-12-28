# Krema Agent Guidelines

Rules that apply to every agent working on this repository, regardless of harness. Situational rules (Wayland surfaces, QML UI, KDE APIs, performance, docs/SEO, E2E scenarios) live in `.agents/rules/`; read the matching rule before working in its area.

## Project Scope

- Krema is a dock for KDE Plasma 6 on Wayland only. Do not design for other desktop environments.
- When both a Qt API and a KDE API exist, use the KDE API. Follow the KDE HIG; prefer Kirigami / Kirigami Addons over plain QQC2.
- Never guess KDE APIs. Verify them against `docs/kde/` and the installed headers before implementing (see `.agents/rules/kde-api-verification.md`).
- A feature that needs a newer KWin (or Plasma, Qt, ...) than the oldest supported distribution ships stays visible everywhere. Where the version is too old it cannot be chosen, and hovering it says which version it needs and which one is running. Never hide it, and never raise Krema's minimum version for it (see `.agents/rules/kde-ui-and-config.md`).
- Krema is a dock: visual smoothness and responsiveness are non-negotiable (see `.agents/rules/performance.md`).

## Code Rules

- C++23, Qt 6, KDE Frameworks 6.
- Code is formatted with clang-format (enforced by the pre-commit hook).
- Commit messages are English and follow Conventional Commits (`feat:`, `fix:`, `docs:`, `refactor:`, …).
- Documentation, manifests, and PR communication are in English.
- When adding or removing a dependency (`find_package()` / `target_link_libraries()` in CMake), update `packaging/arch/PKGBUILD` (`depends` / `makedepends`) and the OBS packaging (`packaging/obs/krema.spec`, `packaging/obs/debian.control`) in the same change.

## Pull Request Completion

- A PR is ready for review or merge only when every CI check on its head is green, the change has been QA'd in a running Krema session, and review feedback is resolved.
- QA means exercising the changed behavior in a real KWin Wayland session (for example, maximize a window to check space reservation) and observing the result. Use `kwin-mcp` when the check needs automation. Passing unit tests or reading the code is not QA; never report a feature as working without having observed it.
- Fix E2E and CI failures the PR causes or exposes in that same PR. Do not merge with known E2E breakage or defer it to a follow-up.
- Reproduce and iterate on E2E failures locally with `tests/appium/run-e2e.sh` (Docker) until they pass; do not use repeated CI pushes as the debug loop.
- For the settings window follow the `settings-qa` skill; for a judgement of its design, the `design-review` skill.
- Issues close when a release ships the change, not at merge. Put `Implements #123` on its own line in the PR body and in the squash commit message; `close-released-issues.yml` reads the commit message and closes the issue once the release is published. Do not use GitHub's closing keywords (`Closes`, `Fixes`, `Resolves`) in either, and replace them in contributors' PRs before merging. Use `Related to #123` only when the issue still needs more work after this PR: such an issue stays open after the release. Check the squash message itself; a line only in the PR body is not read.

## Visual Evidence for Pull Requests

- Every agent MUST upload media evidence to the PR body or a PR comment for every visual change before requesting or conducting PR review (including internal agent review), marking the PR ready for review, or merging it.
- Dynamic changes (animations, movement, interactive transitions, and live or real-time updates) MUST include a video of the changed behavior. Screenshots cannot replace that video. Use video whenever a change is not clearly static.
- Purely static visual changes may use screenshots instead of video.
- Capture the actual running implementation from the PR revision under review. The media MUST visibly demonstrate each changed appearance or behavior; logs, passing tests, mockups, and unrelated footage are not substitutes.
- For dynamic changes, show the trigger or setup and the resulting motion or live update, not just the final state.
- Any video that involves pointer or mouse interaction (hover, edge reveal, click, drag, menu selection, settings changes) MUST show a clearly visible cursor throughout the clip and move it along a continuous, human-like path (`move_path` / eased glide) between every action. Never teleport the pointer (`inp.move` jumps) or leave the cursor invisible during recorded scenes; if the capture backend omits the hardware cursor plane (e.g. KWin `ScreenShot2`), composite the live cursor position and click feedback onto the captured frames.
- Use any suitable capture method within existing authorization and safety rules. If one method fails, try another available route (local, containerized, or remote); capture difficulty does not waive this requirement.
- Open the uploaded media and confirm reviewers can view it and the change is clearly visible. Refresh evidence when subsequent commits alter the demonstrated appearance or behavior.
- If no authorized capture route works, report the concrete blocker and required access; keep the visual work incomplete and the PR not ready for review until evidence is attached.

## Branding and Media Assets

- `branding/README.md` is the brand kit and the single home of promotional assets. Read it before creating or editing logos, social cards, screenshots, clips, or any promotional or website media, and follow its palette, wallpaper, and regeneration rules. Never reuse the old brand palette.

## Roadmap

- `ROADMAP.md` tracks milestones; the current one is marked ⬅️. Work from the current milestone.
- After finishing a feature, check its ROADMAP items. When a milestone is complete, mark it ✅ and move ⬅️ to the next one.
- Keep the tech stack table current when dependencies change.

## CHANGELOG

- Every user-visible change (feature, bug fix, behavior change) adds an entry under `## [Unreleased]` in `CHANGELOG.md`.
- Categories: `### Added`, `### Changed`, `### Fixed`, `### Removed`.
- Write in English, past tense, from the user's point of view (user benefit, not the commit message).
- Do not record changes invisible to users (internal refactors, CI, agent configuration).
- These rules are for `[Unreleased]`. At release time the entries are rewritten as release notes with the `release-notes` skill (`.agents/skills/release-notes/SKILL.md`).

## Releases

- Releases follow the `release` skill (`.agents/skills/release/SKILL.md`) end to end (version choice, document sync, tag, GitHub release, AUR, OBS, COPR, PPA).
- On release, rewrite the `[Unreleased]` entries into a `## [x.y.z] - YYYY-MM-DD` section with the `release-notes` skill and leave `[Unreleased]` empty.

## Distribution Support Policy

- A distro release reaching end of life (EOL) is **never** a reason to remove a packaging target. Keep building and uploading it.
- A target is retired only when:
  1. its build breaks and cannot reasonably be fixed, or
  2. the product needs a newer dependency (Qt, KDE Frameworks, LayerShellQt, etc.) that the release cannot provide and this blocks product work.
- Platform-forced removal is per channel: when a build service stops offering a release (COPR deletes EOL Fedora chroots, Launchpad rejects uploads to Obsolete Ubuntu series, OBS removes a distro project), that channel simply stops serving the release. Other channels that still offer it keep building it — record the platform action, do not remove the release elsewhere.
- Add new distro releases promptly to every channel that offers them (OBS `packaging/obs/project.meta.xml`, COPR chroots, Launchpad PPA series, README Installation table).
- The scheduled workflow `.github/workflows/distro-release-watch.yml` opens one tracking issue per channel, labeled `distro-release`, once that channel offers a distro release (including pre-releases) that Krema does not build there yet; those issues drive the additions. Releases a channel does not offer yet are only logged, never filed. The same workflow opens an issue when a Fedora release moves to a Qt or KWin minor that the krema build on COPR was not built for; resolve it with the release skill's *Rebuild on COPR for a new Qt*. It also opens one when Fedora Rawhide has a KWin minor that the Liquid Glass effect does not support yet.

### Agent Rules

- Never propose or perform removal of a target, OBS repository, COPR chroot, or PPA series because it is EOL.
- When retiring a target, cite the concrete build log or the blocking dependency requirement in the PR/issue, and update `packaging/obs/project.meta.xml`, the README Installation table, and CHANGELOG (`### Removed`) accordingly.
- When reporting distro status, report EOL as information only, not as a recommendation to drop support.
