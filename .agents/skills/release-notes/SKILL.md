---
name: release-notes
description: Write or improve Krema's release notes in the maintainer's chosen style - one plain sentence, three highlights, one picture or a grid of them, short lists, small fixes folded. Use when writing the CHANGELOG section of a release, when asked for release notes (릴리스 노트), or when the maintainer wants to change their style.
---

# Release notes

The notes are the `## [x.y.z]` section of `CHANGELOG.md`; `release.py prepare` publishes it verbatim under the release banner. Write that section with this skill in step 3 of the `release` skill.

## Shape

```markdown
<One plain sentence: what is new, and what it does for the user.>

### Highlights

- **<Feature name>:** <what the user can do now>.
- **<Feature name>:** <...>.
- **<Feature name>:** <...>.

![<What the picture shows>](https://media.githubusercontent.com/media/isac322/krema/vX.Y.Z/<path in the repository>)

### New

- <Name>: <what it does> (#issue)

### Changed

- <What is different for someone who already uses it>

<details>
<summary><b>Small fixes and details</b></summary>

- <...>

</details>

Thanks to @<login> for <what they did> (#issue).
```

`v0.14.0` in `CHANGELOG.md` is the reference example.

### Many new features: a grid of pictures

When a release has many new features that a picture explains, show each of them. `v0.16.0` is the reference example:

- The first highlight keeps the full width: its picture, then its line.
- The other highlights, and the entries of New that have a picture, are cells of a `<table>` with two columns. A cell is the picture and the line right below it:

```html
<td width="50%" valign="top"><img src="<URL>" alt="<What the picture shows>"><br><b><Feature name>:</b> <what it does> (#issue)</td>
```

- Entries of New without a picture follow the table as a list. Everything else keeps the shape above.
- Each picture shows one feature. In the grid it is 1600×1000 and must be recognizable about 430 px wide; the one at full width is 1920×1080. Commit them as WebP (`cwebp -m 6 -sharp_yuv -q 90`) in `branding/screenshots/vX.Y.Z/`: about 1 MB for eleven pictures instead of 11 MB as PNG.

## Rules

- **First sentence:** what changed, stated flatly. No slogan, no version history, no "we are excited".
- **Highlights:** at most three, the ones a user would tell a friend about. The feature's name comes first in bold, then one line of what to do with it.
- **One picture**, of the first or second highlight, or the grid when there are many new features. Always from the running app. Pin its URL to the tag. Git LFS files need `media.githubusercontent.com`; `raw.githubusercontent.com` serves a pointer.
- **Each change appears once.** What is in Highlights is not repeated under New.
- **Bullets fit on one line.** Name the thing, then the benefit. Present tense, no "Added" or "Fixed" at the start: the heading says it. Under Fixed, say what went wrong, in the past tense.
- **Fold** what only a few people notice. Never fold a removal, a breaking change, a security fix, or a fix for a crash or data loss: put those in the open, a breaking change before Highlights.
- **Thanks** go last, in one line, to people outside the project who reported or contributed. Check the login on the issue or pull request. Leave the line out if there is nobody.
- Leave out CI, refactoring and agent configuration, and any heading with nothing under it.
- Aim for under 200 words, or as few as a release with a grid allows. Every claim must be true of the tagged build.
- Refer to Latte Dock only as something Krema is the "spiritual successor" to.

A release with only fixes has no Highlights or picture: one sentence, then the fixes under `### Fixed`, in the open. The maintainer has not judged that variant yet; show it before using it.

## Steps

1. Read `[Unreleased]` and `git log <previous tag>..HEAD`. `[Unreleased]` keeps its Added / Changed / Fixed / Removed entries until the release, because the version number is derived from them.
2. Rewrite those entries in the shape above. Account for every entry: shown, folded, or left out for a reason you can name.
3. Show the rendered notes to the maintainer and get approval before the tag is pushed. The picture's URL works only once the tag exists: for the preview, point it at the local file and leave the CHANGELOG as it is.

## Changing the style

The style comes from the maintainer's choices, recorded in [references/style-choices.md](references/style-choices.md). To change it, do not argue from taste:

1. Write three to five complete versions of the same real release that differ in one or two named traits. Keep the current style among them.
2. Render them side by side as GitHub shows them (`gh api markdown -f mode=gfm`), with the banner and pictures.
3. Ask for the best one, and which traits to borrow from the others. Repeat, varying less each round, until the maintainer says it is good enough.
4. Add each round to `references/style-choices.md`, then change the rules above to match.
