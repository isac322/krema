#!/usr/bin/env python3
"""Close the issues whose implementation shipped in a release.

The squash commit on master names the issue it delivers on a line of its own:

    Implements #165

GitHub does not treat "Implements" as a closing keyword, so the merge leaves the
issue open. When the release is published, this script reads every commit since
the previous release and closes the issues named there with a link to the
release. Closed issues are skipped, so a rerun is harmless.

Only commit messages count: they are fixed by whoever merges and are part of the
release, while a contributor can still edit a pull request's text after the merge.

Issues that the commits or the release notes only mention stay open. They are
listed, because a finished issue may lack its "Implements" line. Before a
release, --next lists both kinds for a branch; a line in the release commit then
closes what was missed.

Usage: close_released_issues.py --tag vX.Y.Z [--dry-run]
       close_released_issues.py --next BRANCH
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IMPLEMENTS_RE = re.compile(r"^Implements:?[ \t]+(#\d+(?:,[ \t]*#\d+)*)\.?[ \t]*\r?$", re.M | re.I)


def gh(*args: str) -> str:
    return subprocess.run(["gh", *args], check=True, capture_output=True, text=True).stdout


def api_lines(path: str, jq: str) -> list:
    """One JSON value per output line, over all pages."""
    return [json.loads(line) for line in gh("api", "--paginate", path, "--jq", jq).splitlines()]


def implemented_issues(message: str) -> list[int]:
    return [int(n) for m in IMPLEMENTS_RE.finditer(message) for n in re.findall(r"\d+", m[1])]


def previous_release(releases: list[dict], tag: str) -> str:
    """The stable release published right before `tag`."""
    published = {r["tag"]: r["at"] for r in releases}
    if tag not in published:
        raise SystemExit(f"{tag} is not a published stable release")
    older = [r for r in releases if r["at"] < published[tag]]
    if not older:
        raise SystemExit(f"no release before {tag}")
    return max(older, key=lambda r: r["at"])["tag"]


def new_notes(changelog: str, previous: str) -> str:
    """The changelog above the section of the previous release."""
    return changelog.partition(f"\n## [{previous.removeprefix('v')}]")[0]


def mentioned_numbers(text: str) -> set[int]:
    return {int(n) for n in re.findall(r"(?<![\w/&])#(\d+)\b", text)}


def shipped_issues(commits: list[dict]) -> dict[int, list[str]]:
    """Issue number -> the commits that implement it."""
    issues: dict[int, list[str]] = {}
    for commit in commits:
        for issue in implemented_issues(commit["message"]):
            issues.setdefault(issue, []).append(commit["sha"][:9])
    return issues


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    release = parser.add_mutually_exclusive_group(required=True)
    release.add_argument("--tag", help="published release")
    release.add_argument("--next", metavar="BRANCH", help="list the issues of the coming release; closes nothing")
    parser.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "isac322/krema"))
    parser.add_argument("--dry-run", action="store_true", help="print what would be closed")
    args = parser.parse_args()

    releases = api_lines(
        f"repos/{args.repo}/releases?per_page=100",
        ".[] | select((.draft or .prerelease) | not) | {tag: .tag_name, at: .published_at} | tojson",
    )
    previous = previous_release(releases, args.tag) if args.tag else max(releases, key=lambda r: r["at"])["tag"]
    dry_run = args.dry_run or not args.tag
    head = args.tag or args.next
    commits = api_lines(
        f"repos/{args.repo}/compare/{previous}...{head}?per_page=100",
        ".commits[] | {sha, message: .commit.message} | tojson",
    )
    issues = shipped_issues(commits)
    print(f"{previous}...{head}: {len(issues)} issue(s) implemented")

    url = f"https://github.com/{args.repo}/releases/tag/{args.tag}"
    failed = False
    for number, shas in sorted(issues.items()):
        what = f"#{number} (from {', '.join(shas)})"
        try:
            issue = json.loads(gh("api", f"repos/{args.repo}/issues/{number}"))
            if "pull_request" in issue or issue["state"] != "open":
                print(f"skip {what}: not an open issue")
                continue
            print(f"{'would close' if dry_run else 'close'} {what}")
            if not dry_run:
                comment = f"Released in [{args.tag}]({url})."
                gh("issue", "close", str(number), "--repo", args.repo, "--reason", "completed", "--comment", comment)
        except subprocess.CalledProcessError as e:
            print(f"::error::{what}: {e.stderr.strip()}", file=sys.stderr)
            failed = True

    notes = new_notes((ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), previous)
    mentioned = mentioned_numbers("\n".join([notes, *(c["message"] for c in commits)]))
    for number in sorted(mentioned - issues.keys()):
        try:
            issue = json.loads(gh("api", f"repos/{args.repo}/issues/{number}"))
        except subprocess.CalledProcessError as e:
            print(f"::warning::#{number}: {e.stderr.strip()}")
            continue
        if "pull_request" not in issue and issue["state"] == "open":
            print(f"::warning::#{number} stays open, no commit implements it: {issue['title']}")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
