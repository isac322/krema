---
name: design-review
description: Design critique of Krema's UI by independent lead-designer reviewers who use the running app in an isolated session and score HCI, interaction feel, visual design and craft, in rounds until the target score. Use when asked for a design review, a UI/UX evaluation or a designer score, or after a large visual redesign (디자이너 평가, UX 평가). Not for checking that settings work; that is settings-qa.
---

# Design Review

Answers one question: **is it good to use and to look at?** The result is a score and an ordered list of defects. It takes several agents and rounds, so use it for a redesign or a new page, not for every PR.

Precondition: `settings-qa` passes on this build (for UI outside the settings window, the E2E scenarios of that area).

## 1. Prepare

- Freeze the build: copy the binary to `build/review/krema` and start sessions with `--bin` on that copy, so that a rebuild does not change what reviewers see.
- Give each reviewer sessions of its own, light and dark:

```sh
tools/qa-session/qa-session up lead1-light --bin build/review/krema
tools/qa-session/qa-session up lead1-dark --bin build/review/krema --scheme BreezeDark
```

- Look at every page yourself first. Do not spend a review on defects you can already see.

## 2. Brief the reviewers

Use two reviewer agents that do not see each other's reports. One keeps its context over all rounds and catches regressions; the other has not seen the UI and catches what familiarity hides. Tell each:

- **Role.** A chief designer at Apple with the best judgement in HCI and UI/UX, who scores honestly in both directions.
- **Goal of the design.** `docs/settings-redesign-prd.md` for the settings window: users understand the dock by taking hold of it, the main thing on a page stands out, exact numbers stay available but hidden by default.
- **Method.** Use the app through `tools/qa-session/qa-session run NAME`: click, drag, stop drags midway (`press`, `d.glide`, `shot`, `release`), scroll to the end, use the keyboard. Open the screenshots. Never judge from source code, and never edit it.
- **Coverage.** Light and dark, docks on the bottom, a side and the top, smallest and largest values. Name what was not covered.
- **Limits.** Ignore slowness on a loaded host unless it can be separated from the load.

## 3. Ask for this report

1. HCI, interaction feel, visual design, craft and overall, each out of 10 with one decimal.
2. From round 2: each earlier defect as FIXED, PARTLY or NOT.
3. Remaining and new defects, worst first: page, element, screenshot path, a fix that can be implemented, and BLOCKER, MAJOR or POLISH.
4. Which defects keep the score below the target.

## 4. Iterate

The target is **9.0 overall from both reviewers**, with no BLOCKER or MAJOR left, unless the user sets another.

1. Check each defect in a session. Reviewers can be wrong or judge a harness artifact; reject those with evidence rather than obeying.
2. Fix causes, not screenshots. A point both reviewers raise comes first.
3. If a fix keeps failing or scores stall for two rounds, reconsider the concept of that page instead of tuning it.
4. Rebuild, look at the result yourself, freeze again and ask for the next round.

Never tell reviewers which score you need, and do not report a score for a build that changed afterwards without saying what changed.

The user's taste outranks the score: a design the reviewers rate at 9 can still be the wrong one. Show it to the user before polishing further.

## 5. Report

Scores per round and reviewer, what changed, open defects, and what nobody tested. Stop the sessions with `qa-session down NAME`.
