#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Checks po/*/krema.po: syntax and placeholders (msgfmt), and the level, which
must be the one in the languages table of README.md. See po/README.md.

Untranslated messages are counted but no error: they are shown in English.
"""

from __future__ import annotations

import gettext
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LEVELS = {"maintained": "Maintained", "reviewed": "Reviewed", "machine": "AI-translated"}
LEVEL_CONTEXT = "NOT SHOWN, level of this translation: maintained, reviewed or machine, see po/README.md"
README_ROW = re.compile(r"^\| .+ \(`([\w@]+)`\) \| ([\w-]+) \|$", re.M)


def main() -> int:
    errors = []
    listed = dict(README_ROW.findall((ROOT / "README.md").read_text(encoding="utf-8")))
    listed.pop("en", None)
    for po in sorted(ROOT.glob("po/*/krema.po")):
        language = po.parent.name
        with tempfile.TemporaryDirectory() as directory:
            compiled = Path(directory, "krema.mo")
            result = subprocess.run(
                ["msgfmt", "--check", "--statistics", f"--output-file={compiled}", str(po)],
                capture_output=True, text=True, check=False,
            )
            print(f"{language}: {result.stderr.strip()}")
            if result.returncode != 0:
                errors.append(f"{language}: msgfmt rejects the file")
                listed.pop(language, None)
                continue
            with compiled.open("rb") as file:
                level = gettext.GNUTranslations(file).pgettext(LEVEL_CONTEXT, "source")
        if level not in LEVELS:
            errors.append(f"{language}: the level is {level!r}, not one of {', '.join(LEVELS)}")
        elif listed.get(language) != LEVELS[level]:
            errors.append(f"{language}: README.md says {listed.get(language)!r}, the catalog {LEVELS[level]!r}")
        listed.pop(language, None)
    errors += [f"{language}: in README.md, but there is no po/{language}/krema.po" for language in listed]
    for error in errors:
        print(f"error: {error}", file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
