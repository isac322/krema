#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""tests/distro/passed_tests.py: a passed test is left out only while nothing
that it depends on has changed."""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "distro"))

from passed_tests import Inputs, add, known  # noqa: E402

A, B, C = "test_a.py::test_one", "test_b.py::test_two[x y]", "test_c.py::test_three"


class PassedTests(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.suite = self.root / "suite"
        for name, text in {
            "test_a.py": "x = 1\n",
            "test_b.py": "from test_a import x\n",
            "test_c.py": "import test_b as b\n",
            "krema_e2e/waits.py": "",
            "README.md": "",
            "artifacts-x/log": "",
        }.items():
            self.write(name, text)
        self.environment = self.root / "environment"
        self.environment.write_text("krema 1\nqt 6.8\n")
        self.file = self.root / "cache" / "passed.tsv"
        self.passed([A, B, C])

    def write(self, name: str, text: str) -> None:
        path = self.suite / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def inputs(self) -> Inputs:
        return Inputs(self.environment, self.suite)

    def passed(self, tests: list[str]) -> None:
        queue = self.root / "queue"
        queue.mkdir(exist_ok=True)
        (queue / "passed").write_text("".join(f"{test}\n" for test in tests))
        add(self.file, self.inputs(), [queue, self.root / "queue that no session served"])

    def known(self) -> list[str]:
        return known(self.file, self.inputs())

    def test_the_lists_of_two_jobs(self) -> None:
        # What .github/actions/distro-e2e does with the halves of a target.
        other = self.file.read_text()
        self.file.unlink()
        self.passed([C])
        self.write("test_a.py", "x = 2\n")
        self.passed([C])
        self.file.write_text(self.file.read_text() + other)
        self.assertEqual(self.known(), [C])
        self.write("test_a.py", "x = 1\n")
        self.assertEqual(sorted(self.known()), [A, B, C])
        self.passed([A])
        self.assertEqual(self.known(), [A, B, C])

    def test_same_inputs(self) -> None:
        self.assertEqual(self.known(), [A, B, C])
        self.write("README.md", "other")
        self.write("artifacts-x/log", "other")
        self.assertEqual(self.known(), [A, B, C])

    def test_nothing_known_without_a_file(self) -> None:
        self.assertEqual(known(self.root / "missing", self.inputs()), [])

    def test_another_environment(self) -> None:
        self.environment.write_text("krema 1\nqt 6.9\n")
        self.assertEqual(self.known(), [])

    def test_a_changed_harness_file(self) -> None:
        for name in ("krema_e2e/waits.py", "krema_e2e/new.py", "conftest.py"):
            with self.subTest(name):
                self.write(name, "changed\n")
                self.assertEqual(self.known(), [])
                self.passed([A, B, C])

    def test_a_changed_test_module_and_those_that_import_it(self) -> None:
        self.write("test_c.py", "import test_b\n")
        self.assertEqual(self.known(), [A, B])
        self.write("test_a.py", "x = 2\n")
        self.assertEqual(self.known(), [])

    def test_passes_add_up_until_the_inputs_change(self) -> None:
        self.write("test_a.py", "x = 2\n")
        self.passed([A])
        self.assertEqual(self.known(), [A])
        self.passed([C])
        self.assertEqual(self.known(), [A, C])
        self.write("test_a.py", "x = 1\n")
        self.assertEqual(self.known(), [])


if __name__ == "__main__":
    unittest.main()
