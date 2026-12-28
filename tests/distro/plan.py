#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Decides which E2E tests a pull request runs on which distro.

    plan.py TARGET...

Prints a JSON list of jobs, {"name", "scope", "part", "targets", "versions"},
for the matrix of .github/workflows/distro-e2e.yml. Most of the suite tests
Krema's own logic, which is the same everywhere. What differs is the Plasma and
the Qt below it:

full      The main target has the newest KWin and Qt and runs every test, half
          of them in each of two jobs (--part).
one-case  The representatives: as few targets as possible that have, together
          with the main one, every KWin and every Qt minor version of all
          targets. They run one case of each parametrized test (--one-case).
smoke     The rest. Build and install the package, and run test_smoke.py.

Patch versions do not count. KWin stands for all of Plasma, which distros
update as a whole. The versions are those that ci-images.yml found in the
images of the last day (versions.sh), so the roles move with the distros. A
target without published versions runs every test, and so does one that has
others when krema is installed there (run-distro-e2e.sh gets "versions").
"""

from __future__ import annotations

import json
import os
import re
import sys
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from itertools import combinations

Minors = tuple[int, int]
#: KWin's and Qt's minor version.
Versions = dict[str, Minors]

#: Which of several equally good targets is taken: the first one here, then the
#: first one of targets.tsv. Rawhide gets a new Plasma before the others. The
#: others are of different families, and stable: their versions stay.
PREFERRED = ("fedora-rawhide", "debian-13", "opensuse-leap-16.0", "ubuntu-26.04", "ubuntu-26.10")
#: Building and installing the package takes most of a smoke test, about three
#: minutes. Three of them take about as long as the whole suite on one target.
SMOKE_TARGETS_PER_JOB = 3

#: So many jobs share the tests of the main target, which alone would take the
#: longest. .github/actions/distro-e2e is made for two.
MAIN_PARTS = 2

REGISTRY = os.environ.get("KREMA_CI_REGISTRY", "ghcr.io/isac322/krema-ci")


def published(target: str, token: str) -> Minors:
    host, repository = REGISTRY.split("/", 1)
    request = urllib.request.Request(
        f"https://{host}/v2/{repository}/manifests/versions-{target}",
        headers={"Authorization": f"Bearer {token}", "Accept": "application/vnd.oci.image.manifest.v1+json"},
    )
    with urllib.request.urlopen(request, timeout=20) as answer:
        annotations = json.load(answer)["annotations"]
    kwin, qt = (re.match(r"6\.(\d+)\.", annotations[f"com.bhyoo.krema.{name}"]) for name in ("kwin", "qt"))
    if not kwin or not qt:
        raise ValueError(f"unexpected versions {annotations}")
    return int(kwin[1]), int(qt[1])


def published_versions(targets: list[str]) -> Versions:
    """Read without credentials: the package is public."""
    host, repository = REGISTRY.split("/", 1)
    versions: Versions = {}
    try:
        with urllib.request.urlopen(f"https://{host}/token?scope=repository:{repository}:pull", timeout=20) as answer:
            token = json.load(answer)["token"]
    except (OSError, ValueError, KeyError) as error:
        print(f"::warning::no versions, every target runs every test: {error}", file=sys.stderr)
        return versions
    with ThreadPoolExecutor() as pool:
        answers = {target: pool.submit(published, target, token) for target in targets}
    for target, answer in answers.items():
        try:
            versions[target] = answer.result()
        except (OSError, ValueError, KeyError) as error:
            print(f"::warning::no versions of {target}, it runs every test: {error}", file=sys.stderr)
    return versions


def roles(targets: list[str], versions: Versions) -> dict[str, str]:
    """The scope of every target."""
    ranked = sorted(targets, key=lambda target: PREFERRED.index(target) if target in PREFERRED else len(PREFERRED))
    known = [target for target in ranked if target in versions]
    scopes = {target: "smoke" if target in versions else "full" for target in targets}
    if not known:
        return scopes
    main = max(known, key=lambda target: versions[target])  # the first one of equals
    scopes[main] = "full"

    def minors(chosen: tuple[str, ...]) -> set[tuple[str, int]]:
        return {pair for target in chosen for pair in zip(("kwin", "qt"), versions[target])}

    everything = minors(tuple(known))
    others = [target for target in known if target != main]
    representatives = next(
        chosen for size in range(len(others) + 1) for chosen in combinations(others, size) if minors((main, *chosen)) == everything
    )
    return scopes | dict.fromkeys(representatives, "one-case")


def jobs(scopes: dict[str, str], versions: Versions) -> list[dict]:
    """One job per target that runs more than the smoke test. The names of full
    jobs are those of a full run (scripts/release.py reads them there)."""
    names = {"full": "Distro E2E", "one-case": "Distro E2E, one case per test", "smoke": "Distro smoke test"}
    #: The main target is the only one with versions that runs every test.
    main = [target for target, scope in scopes.items() if scope == "full" and target in versions]
    smoke = [target for target, scope in scopes.items() if scope == "smoke"]
    count = -(-len(smoke) // SMOKE_TARGETS_PER_JOB)
    groups = [("full", main, f"{part}/{MAIN_PARTS}") for part in range(1, MAIN_PARTS + 1) if main]
    groups += [
        (scope, [target], "")
        for wanted in ("full", "one-case")
        for target, scope in scopes.items()
        if scope == wanted and target not in main
    ]
    # Neighbours in targets.tsv take about the same time: spread them.
    groups += [("smoke", smoke[first::count], "") for first in range(count)]
    return [
        {
            "name": names[scope] + (", part {} of {}".format(*part.split("/")) if part else ""),
            "scope": scope,
            "part": part,
            "targets": targets,
            "versions": {target: "6.{} 6.{}".format(*versions[target]) for target in targets if target in versions},
        }
        for scope, targets, part in groups
    ]


def main(targets: list[str]) -> int:
    if not targets:
        print(__doc__, file=sys.stderr)
        return 64
    versions = published_versions(targets)
    scopes = roles(targets, versions)
    for target, scope in scopes.items():
        kwin, qt = versions.get(target, ("?", "?"))
        print(f"{target}: KWin 6.{kwin}, Qt 6.{qt}: {scope}", file=sys.stderr)
    print(json.dumps(jobs(scopes, versions)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
