#!/usr/bin/env python3
"""Close the issues whose pull requests shipped in a release.

A pull request names the issue it delivers on a line of its own:

    Implements #165

GitHub does not treat "Implements" as a closing keyword, so the merge leaves the
issue open. When the release is published, this script takes every commit since
the previous release, finds its pull request, and closes the issues named there
with a link to the release. Closed issues are skipped, so a rerun is harmless.

Usage: close_released_issues.py --tag vX.Y.Z [--dry-run]
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys

IMPLEMENTS_RE = re.compile(r"^Implements:?[ \t]+(#\d+(?:,[ \t]*#\d+)*)\.?[ \t]*\r?$", re.M | re.I)


def gh(*args: str) -> str:
    return subprocess.run(["gh", *args], check=True, capture_output=True, text=True).stdout


def api_lines(path: str, jq: str) -> list:
    """One JSON value per output line, over all pages."""
    return [json.loads(line) for line in gh("api", "--paginate", path, "--jq", jq).splitlines()]


def implemented_issues(body: str | None) -> list[int]:
    return [int(n) for m in IMPLEMENTS_RE.finditer(body or "") for n in re.findall(r"\d+", m[1])]


def previous_release(releases: list[dict], tag: str) -> str:
    """The stable release published right before `tag`."""
    published = {r["tag"]: r["at"] for r in releases}
    if tag not in published:
        raise SystemExit(f"{tag} is not a published stable release")
    older = [r for r in releases if r["at"] < published[tag]]
    if not older:
        raise SystemExit(f"no release before {tag}")
    return max(older, key=lambda r: r["at"])["tag"]


def shipped_issues(repo: str, previous: str, tag: str) -> dict[int, list[int]]:
    """Issue number -> the merged pull requests that implement it."""
    issues: dict[int, list[int]] = {}
    seen = set()
    for sha in api_lines(f"repos/{repo}/compare/{previous}...{tag}?per_page=100", ".commits[].sha | tojson"):
        pulls = api_lines(
            f"repos/{repo}/commits/{sha}/pulls",
            ".[] | select(.merged_at) | {number, body} | tojson",
        )
        for pull in pulls:
            if pull["number"] in seen:
                continue
            seen.add(pull["number"])
            for issue in implemented_issues(pull["body"]):
                issues.setdefault(issue, []).append(pull["number"])
    return issues


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "isac322/krema"))
    parser.add_argument("--dry-run", action="store_true", help="print what would be closed")
    args = parser.parse_args()

    releases = api_lines(
        f"repos/{args.repo}/releases?per_page=100",
        ".[] | select((.draft or .prerelease) | not) | {tag: .tag_name, at: .published_at} | tojson",
    )
    previous = previous_release(releases, args.tag)
    issues = shipped_issues(args.repo, previous, args.tag)
    print(f"{previous}...{args.tag}: {len(issues)} issue(s) implemented")

    url = f"https://github.com/{args.repo}/releases/tag/{args.tag}"
    failed = False
    for number, pulls in sorted(issues.items()):
        what = f"#{number} (from {', '.join(f'#{p}' for p in pulls)})"
        try:
            issue = json.loads(gh("api", f"repos/{args.repo}/issues/{number}"))
            if "pull_request" in issue or issue["state"] != "open":
                print(f"skip {what}: not an open issue")
                continue
            print(f"{'would close' if args.dry_run else 'close'} {what}")
            if not args.dry_run:
                comment = f"Released in [{args.tag}]({url})."
                gh("issue", "close", str(number), "--repo", args.repo, "--reason", "completed", "--comment", comment)
        except subprocess.CalledProcessError as e:
            print(f"::error::{what}: {e.stderr.strip()}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
