#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Remembers which E2E tests passed with which inputs (KREMA_E2E_PASSED).

    passed_tests.py known FILE ENVIRONMENT
        Prints the node ids that passed with exactly these inputs.
    passed_tests.py add FILE ENVIRONMENT QUEUE_DIR...
        Adds the tests that passed in the queues of the pool (e2e-pool.sh) and
        drops what passed with other inputs.

ENVIRONMENT is a file that names everything outside tests/appium that a test
can depend on: run-distro-e2e.sh writes the digest of the sources of the
package, the distro packages it is built with and the installed ones. Inside
tests/appium, a test depends on its own module, on the test modules that this
one imports, and on every file that is not a test module.
"""

from __future__ import annotations

import hashlib
import re
import sys
from functools import cache
from pathlib import Path

SUITE = Path(__file__).resolve().parent.parent / "appium"
#: Not read by a test session.
OTHER = re.compile(r"(^|/)(__pycache__|artifacts[^/]*|\.pytest_cache)/|^record_[^/]*$|\.md$")
IMPORT = re.compile(r"^\s*(?:from|import)\s+(test_\w+)", re.MULTILINE)


def _digest(*parts: bytes) -> str:
    whole = hashlib.sha256()
    for part in parts:
        whole.update(hashlib.sha256(part).digest())
    return whole.hexdigest()


class Inputs:
    def __init__(self, environment: Path, suite: Path = SUITE) -> None:
        self.suite = suite
        shared = [environment.read_bytes()]
        for path in sorted(suite.rglob("*")):
            name = path.relative_to(suite).as_posix()
            if path.is_file() and not OTHER.search(name) and not re.fullmatch(r"test_\w+\.py", name):
                shared += [name.encode(), path.read_bytes()]
        self.shared = _digest(*shared).encode()

    @cache
    def of(self, module: str) -> str:
        """The digest of what the tests of ``module`` (test_x.py) depend on."""
        found: dict[str, bytes] = {}
        todo = [module]
        while todo:
            name = todo.pop()
            if name in found:
                continue
            path = self.suite / name
            found[name] = path.read_bytes() if path.is_file() else b""
            todo += [f"{other}.py" for other in IMPORT.findall(found[name].decode())]
        return _digest(self.shared, *(part for name in sorted(found) for part in (name.encode(), found[name])))


def known(file: Path, inputs: Inputs) -> list[str]:
    """``file`` may be several of them, one after the other."""
    if not file.is_file():
        return []
    lines = (line.split("\t", 1) for line in file.read_text(encoding="utf-8").splitlines())
    return list(dict.fromkeys(test for digest, test in lines if digest == inputs.of(test.split("::", 1)[0])))


def add(file: Path, inputs: Inputs, queues: list[Path]) -> None:
    tests = set(known(file, inputs))
    for queue in queues:
        if (passed := queue / "passed").is_file():
            tests.update(passed.read_text(encoding="utf-8").splitlines())
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_text("".join(f"{inputs.of(test.split('::', 1)[0])}\t{test}\n" for test in sorted(tests)), encoding="utf-8")


def main(argv: list[str]) -> int:
    match argv:
        case ["known", file, environment]:
            print("".join(f"{test}\n" for test in known(Path(file), Inputs(Path(environment)))), end="")
        case ["add", file, environment, *queues]:
            add(Path(file), Inputs(Path(environment)), [Path(queue) for queue in queues])
        case _:
            print(__doc__, file=sys.stderr)
            return 64
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
