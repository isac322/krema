"""Tests for closing issues when their release ships (stdlib unittest).

Run: python3 -m unittest discover -s tests/release -p 'test_close_released_issues.py'
"""

from __future__ import annotations

import contextlib
import io
import json
import subprocess
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import close_released_issues as closer  # noqa: E402

RELEASES = [
    {"tag": "v1.1.0", "at": "2026-12-20T00:00:00Z"},
    {"tag": "v1.0.1", "at": "2026-12-10T00:00:00Z"},
    {"tag": "v1.0.0", "at": "2026-12-01T00:00:00Z"},
]


class FakeGitHub:
    """Answers the script's gh calls."""

    def __init__(self, broken: int | None = None) -> None:
        self.broken = broken
        self.closed: list[tuple[str, str]] = []

    def __call__(self, *args: str) -> str:
        if args[:2] == ("issue", "close"):
            if int(args[2]) == self.broken:
                raise subprocess.CalledProcessError(1, "gh", stderr="boom")
            self.closed.append((args[2], args[-1]))
            return ""
        path = next(a for a in args if a.startswith("repos/"))
        if "/releases" in path:
            return "\n".join(map(json.dumps, RELEASES))
        if "/compare/v1.0.1...v1.1.0" in path:
            messages = ["feat: a (#4)\n\n* feat: a\n\nImplements #1, #2", "fix: b (#4)\n\nImplements #3\nImplements #4\nRelated to #5"]
            return "\n".join(json.dumps({"sha": "0" * 40, "message": m}) for m in messages)
        number = int(path.rsplit("/", 1)[1])
        issue = {"state": "closed" if number == 2 else "open", "title": f"title {number}"}
        if number == 4:
            issue["pull_request"] = {}
        return json.dumps(issue)


CHANGELOG = "# Changelog\n\n## [1.1.0]\n\n- New: b (#1)\n- New: c (#6)\n\n## [1.0.1]\n\n- Old (#7)\n"


def run(github: FakeGitHub, *args: str) -> int:
    argv = ["close_released_issues.py", "--repo", "o/r", *(args or ("--tag", "v1.1.0"))]
    with (
        mock.patch.object(closer, "gh", github),
        mock.patch.object(sys, "argv", argv),
        mock.patch.object(Path, "read_text", return_value=CHANGELOG),
    ):
        return closer.main()


class ImplementedIssues(unittest.TestCase):
    def test_only_a_line_of_its_own_counts(self) -> None:
        body = "## Summary\nImplements #5\nimplements: #6, #7.\nThis implements #8 partly.\nRelated to #9\n> Implements #10"
        self.assertEqual(closer.implemented_issues(body), [5, 6, 7])


class CloseReleasedIssues(unittest.TestCase):
    def test_closes_only_open_issues_and_links_the_release(self) -> None:
        github = FakeGitHub()
        self.assertEqual(run(github), 0)
        comment = "Released in [v1.1.0](https://github.com/o/r/releases/tag/v1.1.0)."
        self.assertEqual(github.closed, [("1", comment), ("3", comment)])

    def test_dry_run_closes_nothing(self) -> None:
        github = FakeGitHub()
        self.assertEqual(run(github, "--tag", "v1.1.0", "--dry-run"), 0)
        self.assertEqual(github.closed, [])

    def test_one_failure_does_not_stop_the_others_but_fails_the_run(self) -> None:
        github = FakeGitHub(broken=1)
        self.assertEqual(run(github), 1)
        self.assertEqual([number for number, _ in github.closed], ["3"])

    def test_lists_issues_that_are_only_mentioned(self) -> None:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(run(FakeGitHub()), 0)
        warnings = [line for line in out.getvalue().splitlines() if line.startswith("::warning::")]
        self.assertEqual([w.split()[0] for w in warnings], ["::warning::#5", "::warning::#6"])

    def test_next_release_closes_nothing(self) -> None:
        github = FakeGitHub()
        out = io.StringIO()
        releases = [r for r in RELEASES if r["tag"] != "v1.1.0"]
        with mock.patch.object(sys.modules[__name__], "RELEASES", releases), contextlib.redirect_stdout(out):
            self.assertEqual(run(github, "--next", "v1.1.0"), 0)
        self.assertEqual(github.closed, [])
        self.assertIn("would close #1 ", out.getvalue())
        self.assertIn("#5 stays open", out.getvalue())

    def test_unknown_or_first_release_is_refused(self) -> None:
        for tag in ("v9.9.9", "v1.0.0"):
            with self.assertRaises(SystemExit):
                closer.previous_release(RELEASES, tag)


if __name__ == "__main__":
    unittest.main()
