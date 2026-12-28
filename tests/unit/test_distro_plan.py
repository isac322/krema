#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""tests/distro/plan.py: what a pull request leaves out of the E2E suite, and
that every KWin and Qt minor version is still tested."""

from __future__ import annotations

import http.server
import json
import random
import sys
import threading
import unittest
from collections import Counter
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "distro"))

import plan  # noqa: E402

#: KWin and Qt minors of December 2026, in the order of targets.tsv.
VERSIONS = {
    "opensuse-tumbleweed": (8, 12),
    "opensuse-slowroll": (8, 12),
    "opensuse-leap-16.0": (4, 9),
    "opensuse-leap-16.1": (6, 11),
    "fedora-42": (6, 10),
    "fedora-43": (7, 10),
    "fedora-44": (8, 11),
    "fedora-45": (8, 11),
    "fedora-rawhide": (8, 12),
    "debian-13": (3, 8),
    "ubuntu-25.04": (3, 8),
    "ubuntu-25.10": (4, 9),
    "ubuntu-26.04": (6, 10),
    "ubuntu-26.10": (7, 11),
    "arch": (8, 12),
}
REPRESENTATIVES = {"debian-13", "opensuse-leap-16.0", "ubuntu-26.04", "ubuntu-26.10"}


def by_scope(versions: plan.Versions, targets: list[str] | None = None) -> dict[str, set[str]]:
    scopes = plan.roles(targets or list(versions), versions)
    return {scope: {target for target in scopes if scopes[target] == scope} for scope in ("full", "one-case", "smoke")}


class Roles(unittest.TestCase):
    def test_current_distros(self) -> None:
        self.assertEqual(
            by_scope(VERSIONS),
            {"full": {"fedora-rawhide"}, "one-case": REPRESENTATIVES, "smoke": set(VERSIONS) - REPRESENTATIVES - {"fedora-rawhide"}},
        )

    def test_the_first_distro_with_a_new_version_becomes_the_main_one(self) -> None:
        for new in ((9, 12), (8, 13)):
            with self.subTest(new):
                scopes = by_scope(VERSIONS | {"arch": new})
                self.assertEqual(scopes["full"], {"arch"})
                self.assertIn("fedora-rawhide", scopes["one-case"])

    def test_every_minor_is_covered_by_as_few_as_possible(self) -> None:
        rng = random.Random(1)
        for _ in range(200):
            versions = {f"distro-{n}": (rng.randrange(5), rng.randrange(5)) for n in range(rng.randrange(1, 9))}
            scopes = by_scope(versions)
            tested = scopes["full"] | scopes["one-case"]
            for part in (0, 1):
                self.assertEqual({versions[t][part] for t in tested}, {v[part] for v in versions.values()}, versions)
            for left_out in scopes["one-case"]:
                rest = tested - {left_out}
                self.assertTrue(any({versions[t][p] for t in rest} != {v[p] for v in versions.values()} for p in (0, 1)), versions)

    def test_a_target_without_versions_runs_every_test(self) -> None:
        known = {target: versions for target, versions in VERSIONS.items() if target != "debian-13"}
        scopes = by_scope(known, list(VERSIONS))
        self.assertEqual(scopes["full"], {"fedora-rawhide", "debian-13"})
        # Another one stands for its versions.
        self.assertIn("ubuntu-25.04", scopes["one-case"])

        known = {target: versions for target, versions in VERSIONS.items() if target != "fedora-rawhide"}
        self.assertEqual(by_scope(known, list(VERSIONS))["full"], {"fedora-rawhide", "opensuse-tumbleweed"})
        self.assertEqual(by_scope({}, list(VERSIONS))["full"], set(VERSIONS))


class Jobs(unittest.TestCase):
    def test_every_target_is_in_one_job(self) -> None:
        for versions in (VERSIONS, {}, {"arch": (8, 12)}):
            with self.subTest(versions):
                jobs = plan.jobs(plan.roles(list(VERSIONS), versions), versions)
                whole = [job for job in jobs if job["part"] in ("", "1/2")]
                self.assertEqual(Counter(target for job in whole for target in job["targets"]), Counter(list(VERSIONS)))
                self.assertLessEqual(max(len(job["targets"]) for job in jobs), 3)
                self.assertTrue(all(len(job["targets"]) == 1 for job in jobs if job["scope"] != "smoke"))
                planned = {target: text for job in jobs for target, text in job["versions"].items()}
                self.assertEqual(planned, {target: f"6.{kwin} 6.{qt}" for target, (kwin, qt) in versions.items()})

    def test_only_the_main_target_runs_in_two_jobs(self) -> None:
        unknown = {target: versions for target, versions in VERSIONS.items() if target != "debian-13"}
        for versions, main in ((VERSIONS, "fedora-rawhide"), (VERSIONS | {"arch": (9, 12)}, "arch"), (unknown, "fedora-rawhide"), ({}, None)):
            with self.subTest(main):
                jobs = plan.jobs(plan.roles(list(VERSIONS), versions), versions)
                parts = [(job["name"], job["scope"], job["part"], job["targets"]) for job in jobs if job["part"]]
                expected = [(f"Distro E2E, part {n} of 2", "full", f"{n}/2", [main]) for n in (1, 2)] if main else []
                self.assertEqual(parts, expected)
                # Nothing else runs a target of theirs, and no two jobs have the same name.
                self.assertEqual(sum(main in job["targets"] for job in jobs), len(expected))
                names = [(job["name"], *job["targets"]) for job in jobs]
                self.assertEqual(len(set(names)), len(names))


class Published(unittest.TestCase):
    """Against a registry with one good, one unusable and one missing answer."""

    def setUp(self) -> None:
        class Registry(http.server.BaseHTTPRequestHandler):
            def do_GET(self) -> None:
                name = self.path.rpartition("versions-")[2]
                annotations = {"arch": {"com.bhyoo.krema.kwin": "6.8.4", "com.bhyoo.krema.qt": "6.12.1"}, "odd": {}}
                if self.path == "/token?scope=repository:owner/ci:pull":
                    answer = {"token": "anonymous"}
                elif name in annotations and self.headers["Authorization"] == "Bearer anonymous":
                    answer = {"annotations": annotations[name]}
                else:
                    self.send_error(404)
                    return
                self.send_response(200)
                self.end_headers()
                self.wfile.write(json.dumps(answer).encode())

            def log_message(self, *args: object) -> None:
                pass

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Registry)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.host = f"127.0.0.1:{self.server.server_port}"
        urlopen = plan.urllib.request.urlopen

        def plain(request, timeout):
            if isinstance(request, str):
                return urlopen(request.replace("https:", "http:"), timeout=timeout)
            request.full_url = request.full_url.replace("https:", "http:")
            return urlopen(request, timeout=timeout)

        for patch in (mock.patch.object(plan.urllib.request, "urlopen", plain), mock.patch.object(sys, "stderr")):
            patch.start()
            self.addCleanup(patch.stop)

    def test_reads_what_is_there(self) -> None:
        with mock.patch.object(plan, "REGISTRY", f"{self.host}/owner/ci"):
            self.assertEqual(plan.published_versions(["arch", "odd", "missing"]), {"arch": (8, 12)})

    def test_no_registry(self) -> None:
        with mock.patch.object(plan, "REGISTRY", f"{self.host}/other/ci"):
            self.assertEqual(plan.published_versions(["arch"]), {})


if __name__ == "__main__":
    unittest.main()
