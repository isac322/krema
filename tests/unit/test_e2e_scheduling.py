#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Headless contracts for E2E dynamic workqueue, worker pool, multi-output discovery, and KWin oracle waits."""

from __future__ import annotations

import json
import os
import signal
import subprocess
import sys
import tempfile
import textwrap
import time
import traceback
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

APPIUM_DIR = Path(__file__).resolve().parents[1] / "appium"
if str(APPIUM_DIR) not in sys.path:
    sys.path.insert(0, str(APPIUM_DIR))

import pytest  # noqa: E402
from gi.repository import GLib  # noqa: E402
from krema_e2e import kwin  # noqa: E402

POOL_SCRIPT = APPIUM_DIR.parent / "distro" / "e2e-pool.sh"


SUITE_CONFTEST = textwrap.dedent(
    """\
    import json
    import os
    from pathlib import Path
    import pytest

    pytest_plugins = ["krema_e2e.pytest_plugin"]

    def _log_event(event: str) -> None:
        log_dir = os.environ.get("SCHED_TEST_LOG_DIR")
        if not log_dir:
            return
        worker = os.environ.get("SCHED_TEST_WORKER", "single")
        with (Path(log_dir) / f"{worker}.jsonl").open("a", encoding="utf-8") as fh:
            fh.write(json.dumps({"worker": worker, "event": event}) + "\\n")

    @pytest.fixture(scope="session", autouse=True)
    def _pointer_capability():
        _log_event("session_setup")
        yield
        _log_event("session_teardown")

    @pytest.fixture(scope="module")
    def mod_resource(request):
        _log_event(f"module_setup:{request.module.__name__}")
        yield request.module.__name__
        _log_event(f"module_teardown:{request.module.__name__}")

    @pytest.fixture(scope="class")
    def cls_resource(request):
        _log_event(f"class_setup:{request.cls.__name__}")
        yield request.cls.__name__
        _log_event(f"class_teardown:{request.cls.__name__}")

    @pytest.fixture
    def fn_resource(request):
        _log_event(f"fn_setup:{request.node.name}")
        yield request.node.name
        _log_event(f"fn_teardown:{request.node.name}")
    """
)

SUITE_MOD_A = textwrap.dedent(
    """\
    import os
    import time
    import pytest

    def test_a1(mod_resource, fn_resource):
        time.sleep(0.04)
        assert mod_resource == "test_alpha"

    @pytest.mark.outputs(2)
    def test_a2_two_outputs(mod_resource, fn_resource):
        assert mod_resource == "test_alpha"

    @pytest.mark.outputs(4)
    def test_a3_four_outputs(mod_resource, fn_resource):
        assert mod_resource == "test_alpha"

    class TestGrouped:
        def test_g1(self, mod_resource, cls_resource, fn_resource):
            time.sleep(0.02)
            assert cls_resource == "TestGrouped"

        def test_g2(self, mod_resource, cls_resource, fn_resource):
            if os.environ.get("SCHED_TEST_FAIL_G2") == "1":
                pytest.fail("injected g2 failure")
            assert cls_resource == "TestGrouped"
    """
)

SUITE_MOD_B = textwrap.dedent(
    """\
    import time
    import pytest

    @pytest.mark.parametrize("idx", range(6))
    def test_b_param(idx, mod_resource, fn_resource):
        time.sleep(0.01 if idx % 2 else 0.03)
        assert mod_resource == "test_beta"

    @pytest.mark.outputs(3)
    def test_b_three_outputs(mod_resource, fn_resource):
        assert mod_resource == "test_beta"
    """
)


#: Seconds. Ends a process that hangs, before CTest ends the test without its
#: output. How long the work takes on a busy machine decides nothing.
HANG_TIMEOUT = 120

#: A stand-in for the session entrypoint.sh starts; nothing listens there.
SESSION_ENV = {
    "XDG_RUNTIME_DIR": "/nonexistent",
    "WAYLAND_DISPLAY": "wayland-e2e",
    "DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent/bus",
    "KREMA_E2E_SESSION": "/nonexistent wayland-e2e unix:path=/nonexistent/bus",
    "XDG_CONFIG_HOME": "/nonexistent/config",
    "XDG_DATA_HOME": "/nonexistent/data",
    "XDG_CACHE_HOME": "/nonexistent/cache",
    "XDG_STATE_HOME": "/nonexistent/state",
    "KREMA_E2E_HOMES": "/nonexistent/config /nonexistent/data /nonexistent/cache /nonexistent/state",
}


def _write_suite(root: Path) -> Path:
    suite = root / "suite"
    suite.mkdir()
    (suite / "pytest.ini").write_text("[pytest]\naddopts = -p no:cacheprovider\n", encoding="utf-8")
    (suite / "conftest.py").write_text(SUITE_CONFTEST, encoding="utf-8")
    (suite / "test_alpha.py").write_text(SUITE_MOD_A, encoding="utf-8")
    (suite / "test_beta.py").write_text(SUITE_MOD_B, encoding="utf-8")
    return suite


def _pytest_env(extra_env: dict[str, str]) -> dict[str, str]:
    env = os.environ.copy()
    env.pop("KREMA_E2E_SHARD", None)
    env.pop("KREMA_E2E_WORKQUEUE", None)
    env.pop("WAYLAND_SOCKET", None)
    env.update(SESSION_ENV)
    env["KREMA_E2E_OUTPUT_COUNT"] = "1"
    env["PYTHONPATH"] = str(APPIUM_DIR) + (
        os.pathsep + env["PYTHONPATH"] if env.get("PYTHONPATH") else ""
    )
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    env.update(extra_env)
    return env


class _Pytest:
    """``python -m pytest`` in a forked child. It has pytest and the libraries of
    krema_e2e already, whose imports take far longer than these suites."""

    def __init__(self, suite: Path, args: list[str], extra_env: dict[str, str]) -> None:
        self._args = args
        self._out = tempfile.TemporaryFile("w+", encoding="utf-8")
        self._err = tempfile.TemporaryFile("w+", encoding="utf-8")
        env = _pytest_env(extra_env)
        sys.stdout.flush()
        sys.stderr.flush()
        self._pid = os.fork()
        if self._pid == 0:
            status = 99
            try:
                status = self._main(suite, env)
            except BaseException:
                traceback.print_exc()
            finally:
                sys.stdout.flush()
                sys.stderr.flush()
                os._exit(status)

    def _main(self, suite: Path, env: dict[str, str]) -> int:
        signal.alarm(HANG_TIMEOUT)
        os.dup2(os.open(os.devnull, os.O_RDONLY), 0)
        os.dup2(self._out.fileno(), 1)
        os.dup2(self._err.fileno(), 2)
        sys.stdout = open(1, "w", encoding="utf-8", closefd=False)
        sys.stderr = open(2, "w", encoding="utf-8", closefd=False)
        os.chdir(suite)
        os.environ.clear()
        os.environ.update(env)
        # These read the environment when they are imported.
        for name in list(sys.modules):
            if name.partition(".")[0] in ("krema_e2e", "e2e_session"):
                del sys.modules[name]
        sys.path.insert(0, str(suite))
        sys.dont_write_bytecode = True
        return int(pytest.main(self._args))

    def wait(self) -> subprocess.CompletedProcess[str]:
        status = os.waitstatus_to_exitcode(os.waitpid(self._pid, 0)[1])
        texts = []
        for file in (self._out, self._err):
            with file:
                file.seek(0)
                texts.append(file.read())
        return subprocess.CompletedProcess(self._args, status, *texts)


def _run_pytest(suite: Path, args: list[str], extra_env: dict[str, str]) -> subprocess.CompletedProcess[str]:
    return _Pytest(suite, args, extra_env).wait()


def _run_pool(
    root: Path, workers: int, session: str, queues: list[str], extra_env: dict[str, str] | None = None
) -> subprocess.CompletedProcess[str]:
    """Run e2e_pool with the bash function body ``session`` ($1 queue, $2
    worker) as its session command; ``$LOG`` is ``root/log``."""
    state = root / "state"
    state.mkdir()
    script = f'set -euo pipefail\n. "$0"\nsession() {{\n{session}\n}}\ne2e_pool "$@"\n'
    try:
        return subprocess.run(
            ["bash", "-c", script, str(POOL_SCRIPT), str(workers), str(state), str(root / "durations.tsv"), "session", *queues],
            cwd=root,
            env=_pytest_env({"LOG": str(root / "log"), **(extra_env or {})}),
            capture_output=True,
            text=True,
            timeout=HANG_TIMEOUT,
        )
    except subprocess.TimeoutExpired as hang:
        # Its message has only the command.
        out, err = ((part or b"").decode(errors="replace") for part in (hang.stdout, hang.stderr))
        raise AssertionError(f"the pool did not end within {HANG_TIMEOUT} s\n{err}{out}") from None


def _junit_cases(junit_path: Path) -> dict[str, str]:
    root = ET.parse(junit_path).getroot()
    cases: dict[str, str] = {}
    for case in root.iter("testcase"):
        key = f"{case.get('classname', '')}::{case.get('name', '')}"
        if case.find("failure") is not None or case.find("error") is not None:
            cases[key] = "failed"
        elif case.find("skipped") is not None:
            cases[key] = "skipped"
        else:
            cases[key] = "passed"
    return cases


class MultiOutputDiscoveryAndFilterTests(unittest.TestCase):
    def test_list_multi_outputs_discovers_all_arities_and_respects_filters(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            suite = _write_suite(root)
            out_all = root / "all-outputs.txt"
            res = _run_pytest(suite, ["--list-multi-outputs", str(out_all)], {})
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            self.assertEqual(out_all.read_text(encoding="utf-8").splitlines(), ["1\t9", "2\t1", "3\t1", "4\t1"])

            out_filtered = root / "filtered-outputs.txt"
            res_filtered = _run_pytest(
                suite,
                ["--list-multi-outputs", str(out_filtered), "-k", "test_b_param"],
                {},
            )
            self.assertEqual(res_filtered.returncode, 0, res_filtered.stderr + res_filtered.stdout)
            self.assertEqual(out_filtered.read_text(encoding="utf-8"), "1\t6\n")

    def test_only_matching_outputs_selects_exact_output_topology_without_skips(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            suite = _write_suite(root)
            for count, expected_name in ((2, "test_a2_two_outputs"), (3, "test_b_three_outputs"), (4, "test_a3_four_outputs")):
                junit = root / f"junit-{count}out.xml"
                res = _run_pytest(
                    suite,
                    ["--only-matching-outputs", f"--junitxml={junit}"],
                    {"KREMA_E2E_OUTPUT_COUNT": str(count)},
                )
                self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
                cases = _junit_cases(junit)
                self.assertEqual(list(cases.values()), ["passed"])
                self.assertEqual(len(cases), 1)
                self.assertTrue(next(iter(cases)).endswith(f"::{expected_name}"))


class OneCaseTests(unittest.TestCase):
    SUITE = textwrap.dedent(
        """\
        import pytest

        @pytest.mark.parametrize("n", range(5))
        @pytest.mark.parametrize("edge", ["top", "left"])
        def test_param(n, edge):
            pass

        @pytest.mark.parametrize("n", [1, pytest.param(2, marks=pytest.mark.outputs(2)), pytest.param(3, marks=pytest.mark.outputs(2))])
        def test_outputs(n):
            pass

        @pytest.mark.every_case
        @pytest.mark.parametrize("n", range(3))
        def test_every(n):
            pass

        def test_plain():
            pass
        """
    )

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.suite = _write_suite(self.root)
        for module in self.suite.glob("test_*.py"):
            module.unlink()
        (self.suite / "test_cases.py").write_text(self.SUITE, encoding="utf-8")

    def collect(self, distro: str, *args: str) -> list[str]:
        res = _run_pytest(self.suite, ["--one-case", "--collect-only", "-q", *args], {"KREMA_E2E_DISTRO": distro})
        self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
        return [line.partition("::")[2] for line in res.stdout.splitlines() if "::" in line]

    def test_one_case_per_function_and_output_count(self) -> None:
        tests = self.collect("debian-13")
        self.assertEqual([test.partition("[")[0] for test in tests], ["test_param", "test_outputs", "test_outputs", *["test_every"] * 3, "test_plain"])
        self.assertIn("test_outputs[1]", tests)
        self.assertEqual(self.collect("debian-13"), tests)
        self.assertEqual(len(self.collect("debian-13", "-k", "left and test_param")), 1)
        self.assertEqual(self.collect("debian-13", "test_cases.py::test_param[left-3]"), ["test_param[left-3]"])

    def test_distros_run_different_cases(self) -> None:
        cases = {self.collect(distro, "-k", "test_param")[0] for distro in ("debian-13", "opensuse-leap-16.0", "ubuntu-26.04", "ubuntu-26.10")}
        self.assertGreater(len(cases), 1)

    def test_discovery_counts_what_is_left(self) -> None:
        out = self.root / "outputs.txt"
        self.assertEqual(_run_pytest(self.suite, ["--one-case", "--list-multi-outputs", str(out)], {}).returncode, 0)
        self.assertEqual(out.read_text(encoding="utf-8"), "1\t6\n2\t1\n")

    def test_the_sessions_of_a_queue_agree(self) -> None:
        queue = self.root / "queue"
        queue.mkdir()
        sessions = [
            _Pytest(self.suite, ["--one-case"], {"KREMA_E2E_DISTRO": "arch", "KREMA_E2E_WORKQUEUE": str(queue), "KREMA_E2E_SHARD": f"{n}/2"})
            for n in range(2)
        ]
        for session in sessions:
            res = session.wait()
            self.assertIn(res.returncode, (0, 5), res.stderr + res.stdout)
        self.assertEqual(len((queue / "collected").read_text(encoding="utf-8").splitlines()), 7)
        self.assertEqual(len((queue / "timings").read_text(encoding="utf-8").splitlines()), 7)


class PartTests(unittest.TestCase):
    """--part, whose parts run in jobs that know nothing of each other."""

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.suite = _write_suite(self.root)

    def collect(self, *args: str, **extra_env: str) -> list[str]:
        res = _run_pytest(self.suite, ["--collect-only", "-q", *args], extra_env)
        self.assertIn(res.returncode, (0, 5), res.stderr + res.stdout)  # 5: no tests
        return [line for line in res.stdout.splitlines() if "::" in line]

    def test_the_parts_are_the_whole_suite(self) -> None:
        for args in ([], ["--one-case"], ["-k", "b_param"]):
            whole = self.collect(*args)
            for count in (1, 2, 3):
                with self.subTest(args, count=count):
                    parts = [self.collect(*args, "--part", f"{n}/{count}") for n in range(1, count + 1)]
                    self.assertEqual(sorted(test for part in parts for test in part), sorted(whole))
                    self.assertLessEqual(max(map(len, parts)) - min(map(len, parts)), 1)

    def test_only_the_names_decide(self) -> None:
        part = self.collect("--part", "1/2")
        self.assertEqual(sorted(self.collect("test_beta.py", "test_alpha.py", "--part", "1/2")), sorted(part))
        # Not the tests that do not match the outputs of the session either.
        counts = [self.collect("--only-matching-outputs", "--part", "1/2", KREMA_E2E_OUTPUT_COUNT=str(n)) for n in (1, 2, 3, 4)]
        self.assertEqual(sorted(test for tests in counts for test in tests), sorted(part))

    def test_the_pool_runs_a_part(self) -> None:
        """With 1 and more outputs, and tests that passed before."""
        session = textwrap.dedent(
            """\
            local outputs=1
            local -a args=()
            if [[ "$1" != main ]]; then
                outputs="$1"
                args=(--only-matching-outputs)
            fi
            (cd suite && KREMA_E2E_OUTPUT_COUNT="$outputs" \\
                "$PYTHON" -m pytest --part "$PART" --junitxml="$REPORTS/$1-$2.xml" "${args[@]}")
            """
        )
        known = self.root / "known"
        known.write_text("test_beta.py::test_b_param[0]\ntest_beta.py::test_b_param[1]\n", encoding="utf-8")
        ran: list[str] = []
        for n in (1, 2):
            reports = self.root / f"reports-{n}"
            reports.mkdir()
            out = self.root / "outputs.txt"
            self.assertEqual(_run_pytest(self.suite, ["--part", f"{n}/2", "--list-multi-outputs", str(out)], {}).returncode, 0)
            counts = [line.split("\t") for line in out.read_text(encoding="utf-8").splitlines()]
            queues = [f"{outputs}:{tests}" for outputs, tests in counts if outputs != "1"] + ["main:1"]
            res = _run_pool(
                self.root,
                2,
                session,
                queues,
                {"PYTHON": sys.executable, "REPORTS": str(reports), "PART": f"{n}/2", "KREMA_E2E_KNOWN": str(known)},
            )
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            (self.root / "state").rename(self.root / f"state-{n}")
            for report in reports.glob("*.xml"):
                ran += [case for case, status in _junit_cases(report).items() if status == "passed"]
        # Names as in the reports: test_alpha.TestGrouped::test_g1.
        whole = {test.replace(".py", "").replace("::TestGrouped", ".TestGrouped") for test in self.collect()}
        self.assertEqual(sorted(ran), sorted(whole - {"test_beta::test_b_param[0]", "test_beta::test_b_param[1]"}))

    def test_refuses_a_part_that_does_not_exist(self) -> None:
        for spec in ("0/2", "3/2", "1", "1/0"):
            with self.subTest(spec):
                res = _run_pytest(self.suite, ["--collect-only", "--part", spec], {})
                self.assertEqual(res.returncode, 4, res.stderr + res.stdout)


class DynamicWorkqueueTests(unittest.TestCase):
    def test_workqueue_partitions_items_bijectively_and_balances_fixture_teardowns(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            suite = _write_suite(root)
            base_junit = root / "base.xml"
            base_res = _run_pytest(suite, [f"--junitxml={base_junit}"], {})
            self.assertEqual(base_res.returncode, 0, base_res.stderr + base_res.stdout)
            expected_cases = _junit_cases(base_junit)
            self.assertEqual(len(expected_cases), 12)

            queue_dir = root / "workqueue"
            log_dir = root / "logs"
            queue_dir.mkdir()
            log_dir.mkdir()

            workers = [
                _Pytest(
                    suite,
                    [f"--junitxml={root / f'shard-{idx}.xml'}"],
                    {
                        "KREMA_E2E_WORKQUEUE": str(queue_dir),
                        "KREMA_E2E_SHARD": f"{idx}/4",
                        "SCHED_TEST_LOG_DIR": str(log_dir),
                        "SCHED_TEST_WORKER": f"w{idx}",
                    },
                )
                for idx in range(3)
            ]
            for res in [worker.wait() for worker in workers]:
                self.assertEqual(res.returncode, 0, res.stderr + res.stdout)

            # Worker 3 joins after the queue is already drained (0 claimed items).
            late_junit = root / "shard-3.xml"
            late_res = _run_pytest(
                suite,
                [f"--junitxml={late_junit}"],
                {
                    "KREMA_E2E_WORKQUEUE": str(queue_dir),
                    "KREMA_E2E_SHARD": "3/4",
                    "SCHED_TEST_LOG_DIR": str(log_dir),
                    "SCHED_TEST_WORKER": "w3",
                },
            )
            self.assertEqual(late_res.returncode, 0, late_res.stderr + late_res.stdout)
            self.assertEqual(_junit_cases(late_junit), {})
            self.assertFalse((log_dir / "w3.jsonl").exists())

            combined: dict[str, str] = {}
            total_seen = 0
            for idx in range(4):
                part = _junit_cases(root / f"shard-{idx}.xml")
                total_seen += len(part)
                for key, status in part.items():
                    self.assertNotIn(key, combined, f"duplicate execution of {key}")
                    combined[key] = status
            self.assertEqual(total_seen, len(expected_cases))
            self.assertEqual(combined, expected_cases)

            for idx in range(3):
                log_file = log_dir / f"w{idx}.jsonl"
                if not log_file.exists():
                    continue
                events = [json.loads(line)["event"] for line in log_file.read_text(encoding="utf-8").splitlines()]
                self.assertEqual(events[0], "session_setup")
                self.assertEqual(events[-1], "session_teardown")
                self.assertEqual(events.count("session_setup"), 1)
                self.assertEqual(events.count("session_teardown"), 1)
                open_scopes: list[str] = []
                for ev in events[1:-1]:
                    kind, target = ev.split(":", 1)
                    if kind.endswith("_setup"):
                        open_scopes.append(f"{kind[:-6]}:{target}")
                    elif kind.endswith("_teardown"):
                        expected_scope = f"{kind[:-9]}:{target}"
                        self.assertEqual(open_scopes.pop(), expected_scope)
                self.assertEqual(open_scopes, [])

    def test_workqueue_propagates_failure_and_tears_down_session(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            suite = _write_suite(root)
            queue_dir = root / "workqueue"
            log_dir = root / "logs"
            queue_dir.mkdir()
            log_dir.mkdir()
            res = _run_pytest(
                suite,
                ["-x"],
                {
                    "KREMA_E2E_WORKQUEUE": str(queue_dir),
                    "KREMA_E2E_SHARD": "0/1",
                    "SCHED_TEST_LOG_DIR": str(log_dir),
                    "SCHED_TEST_WORKER": "w0",
                    "SCHED_TEST_FAIL_G2": "1",
                },
            )
            self.assertNotEqual(res.returncode, 0)
            events = [
                json.loads(line)["event"]
                for line in (log_dir / "w0.jsonl").read_text(encoding="utf-8").splitlines()
            ]
            self.assertEqual(events[0], "session_setup")
            self.assertEqual(events[-1], "session_teardown")


    def test_refuses_a_queue_with_another_collection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            suite = _write_suite(root)
            queue_dir = root / "workqueue"
            queue_dir.mkdir()
            (queue_dir / "collected").write_text("test_other.py::test_other\n", encoding="utf-8")
            res = _run_pytest(suite, [], {"KREMA_E2E_WORKQUEUE": str(queue_dir)})
            self.assertEqual(res.returncode, 4, res.stderr + res.stdout)
            self.assertEqual(list(queue_dir.glob("claim-*")), [])


class WorkerPoolTests(unittest.TestCase):
    def test_workers_drain_every_queue_and_run_each_test_once(self) -> None:
        session = textwrap.dedent(
            """\
            local outputs=1 rc=0
            local -a args=()
            if [[ "$1" != main ]]; then
                outputs="$1"
                args=(--only-matching-outputs)
            fi
            echo "start $1 $2" >>"$LOG"
            (cd suite && KREMA_E2E_OUTPUT_COUNT="$outputs" \\
                "$PYTHON" -m pytest --junitxml="$REPORTS/$1-$2.xml" "${args[@]}") || rc=$?
            echo "end $1 $2" >>"$LOG"
            return "$rc"
            """
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_suite(root)
            reports = root / "reports"
            reports.mkdir()
            res = _run_pool(
                root, 2, session, ["2:1", "3:1", "4:1", "main:9"], {"PYTHON": sys.executable, "REPORTS": str(reports)}
            )
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)

            seen: dict[str, list[str]] = {"passed": [], "skipped": [], "failed": []}
            for report in reports.glob("*.xml"):
                for case, status in _junit_cases(report).items():
                    seen[status].append(case)
                    if status == "skipped":
                        self.assertTrue(report.name.startswith("main-"), f"{case} skipped in {report.name}")
            self.assertEqual(len(seen["passed"]), 12)
            self.assertEqual(len(set(seen["passed"])), 12)
            self.assertEqual(
                sorted(case.rsplit("::", 1)[1] for case in seen["skipped"]),
                ["test_a2_two_outputs", "test_a3_four_outputs", "test_b_three_outputs"],
            )
            self.assertEqual(seen["failed"], [])

            running = 0
            for line in (root / "log").read_text(encoding="utf-8").splitlines():
                running += 1 if line.startswith("start ") else -1
                self.assertLessEqual(running, 2)

    def test_claims_the_longest_tests_first_and_updates_the_durations(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_suite(root)
            durations = root / "durations.tsv"
            earlier = {
                "test_alpha.py::test_a1": 1.0,
                "test_beta.py::test_b_param[3]": 9.0,
                "test_beta.py::test_b_param[1]": 5.0,
                "test_gone.py::test_old": 3.0,
            }
            durations.write_text("".join(f"{s}\t{n}\n" for n, s in earlier.items()), encoding="utf-8")
            session = f'"{sys.executable}" -m pytest suite --rootdir suite -q -k "a1 or b_param"'
            res = _run_pool(root, 1, session, ["main:7"])
            self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
            order = (root / "state/queue-main/collected").read_text(encoding="utf-8").splitlines()
            # A test without a duration may be long.
            self.assertEqual(order[:4], [f"test_beta.py::test_b_param[{i}]" for i in (0, 2, 4, 5)])
            self.assertEqual(order[4:], ["test_beta.py::test_b_param[3]", "test_beta.py::test_b_param[1]", "test_alpha.py::test_a1"])
            saved = dict(line.split("\t")[::-1] for line in durations.read_text(encoding="utf-8").splitlines())
            self.assertEqual(set(saved), {*order, "test_gone.py::test_old"})
            self.assertEqual(float(saved["test_gone.py::test_old"]), 3.0)
            self.assertLess(float(saved["test_beta.py::test_b_param[3]"]), 9.0)

    def test_known_passes_are_not_run_and_new_ones_are_recorded(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_suite(root)
            (root / "suite/test_fails.py").write_text(
                "import pytest\n\ndef test_fails():\n    assert False\n\n@pytest.mark.skip\ndef test_skipped():\n    pass\n", encoding="utf-8"
            )
            known = root / "known"
            known.write_text("test_beta.py::test_b_param[1]\ntest_gone.py::test_old\n", encoding="utf-8")
            junit = root / "junit.xml"
            session = f'"{sys.executable}" -m pytest suite --rootdir suite -q -k "b_param or fails or skipped" --junitxml "{junit}"'
            res = _run_pool(root, 1, session, ["main:8"], {"KREMA_E2E_KNOWN": str(known)})
            self.assertEqual(res.returncode, 1, res.stdout + res.stderr)
            self.assertNotIn("that no session ran", res.stderr)
            ran = _junit_cases(junit)
            self.assertIn("test_beta::test_b_param[0]", ran)
            self.assertNotIn("test_beta::test_b_param[1]", ran)
            passed = (root / "state/queue-main/passed").read_text(encoding="utf-8").splitlines()
            self.assertEqual(sorted(passed), [f"test_beta.py::test_b_param[{i}]" for i in (0, 2, 3, 4, 5)])

    def test_worker_joins_a_queue_with_unclaimed_tests(self) -> None:
        # Worker 1 only ends once worker 0, done with x, has claimed y's second test.
        session = textwrap.dedent(
            """\
            local queue="$KREMA_E2E_WORKQUEUE"
            echo "$1 $2" >>"$LOG"
            case "$1 $2" in
                "x 0") echo t0 >"$queue/collected"; : >"$queue/claim-00000" ;;
                "y 1")
                    : >"$queue/claim-00000"
                    printf 't0\\nt1\\n' >"$queue/draft"
                    mv "$queue/draft" "$queue/collected"  # never seen half-written
                    until [[ -e "$queue/claim-00001" ]]; do sleep 0.01; done ;;
                "y 0")
                    : >"$queue/claim-00001" ;;
            esac
            """
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            res = _run_pool(root, 2, session, ["x:1", "y:2"])
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            self.assertEqual(sorted((root / "log").read_text(encoding="utf-8").splitlines()), ["x 0", "y 0", "y 1"])

    def test_no_session_for_a_drained_queue(self) -> None:
        # Both sessions end only when both queues are drained.
        session = textwrap.dedent(
            """\
            echo "$1 $2" >>"$LOG"
            : >"$KREMA_E2E_WORKQUEUE/claim-00000"
            echo t0 >"$KREMA_E2E_WORKQUEUE/collected"
            until [[ -s state/queue-x/collected && -s state/queue-y/collected ]]; do sleep 0.01; done
            """
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            res = _run_pool(root, 2, session, ["x:1", "y:1"])
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            self.assertEqual(sorted((root / "log").read_text(encoding="utf-8").splitlines()), ["x 0", "y 1"])

    def test_fails_when_a_collected_test_was_never_claimed(self) -> None:
        session = 'printf "t0\\nt1\\n" >"$KREMA_E2E_WORKQUEUE/collected"; : >"$KREMA_E2E_WORKQUEUE/claim-00000"'
        with tempfile.TemporaryDirectory() as tmp:
            res = _run_pool(Path(tmp), 1, session, ["main:2"])
            self.assertEqual(res.returncode, 1, res.stderr + res.stdout)
            self.assertIn("t1", res.stderr.splitlines())
            self.assertNotIn("t0", res.stderr.splitlines())

    def test_spreads_first_sessions_and_fails_without_a_collection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            res = _run_pool(root, 5, 'echo "$1 $2" >>"$LOG"', ["2:30", "3:1", "main:300"])
            self.assertEqual(res.returncode, 1, res.stderr + res.stdout)
            self.assertEqual(res.stderr.count("no session collected"), 3)
            first: dict[str, str] = {}
            for line in (root / "log").read_text(encoding="utf-8").splitlines():
                queue, worker = line.split()
                first.setdefault(worker, queue)
            self.assertEqual(first, {"0": "2", "1": "3", "2": "main", "3": "main", "4": "main"})

    def test_failed_session_or_killed_worker_fails_a_fully_claimed_run(self) -> None:
        for what, end in {"failed session": "return 3", "killed worker": 'kill -KILL "$BASHPID"'}.items():
            with self.subTest(what), tempfile.TemporaryDirectory() as tmp:
                session = (
                    'echo t0 >"$KREMA_E2E_WORKQUEUE/collected"; : >"$KREMA_E2E_WORKQUEUE/claim-00000"\n'
                    f'[[ "$1" != x ]] || {end}'
                )
                res = _run_pool(Path(tmp), 2, session, ["x:1", "y:1"])
                self.assertEqual(res.returncode, 1, res.stderr + res.stdout)
                self.assertNotIn("error:", res.stderr)  # fails by exit status alone


class PrivateSessionTests(unittest.TestCase):
    def test_refuses_another_session_before_any_fixture(self) -> None:
        cases = {
            "no harness": {"KREMA_E2E_SESSION": ""},
            "another bus": {"DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent/host-bus"},
            "another compositor": {"WAYLAND_DISPLAY": "wayland-0"},
            "another runtime directory": {"XDG_RUNTIME_DIR": "/nonexistent/host"},
            "an inherited Wayland connection": {"WAYLAND_SOCKET": "99"},
            "no config home": {"XDG_CONFIG_HOME": ""},
            "another config home": {"XDG_CONFIG_HOME": "/nonexistent/host"},
        }

        with tempfile.TemporaryDirectory() as tmp:
            runs = []
            for workqueue in (False, True):
                for what, env in cases.items():
                    root = Path(tmp) / f"{len(runs)}"
                    root.mkdir()
                    suite = _write_suite(root)
                    if workqueue:
                        (root / "queue").mkdir()
                        env = {**env, "KREMA_E2E_WORKQUEUE": str(root / "queue")}
                    run = _Pytest(suite, [], {**env, "SCHED_TEST_LOG_DIR": str(root)})
                    runs.append((what, workqueue, root, run))
            results = [(what, workqueue, root, run.wait()) for what, workqueue, root, run in runs]
            for what, workqueue, root, res in results:
                with self.subTest(what, workqueue=workqueue):
                    self.assertEqual(res.returncode, 4, res.stderr + res.stdout)
                    self.assertIn("run-e2e.sh", res.stderr + res.stdout)
                    self.assertEqual(list(root.glob("*.jsonl")), [], "a fixture ran")

    def test_helpers_refuse_another_session(self) -> None:
        tests = APPIUM_DIR.parent
        for script in ("appium/tools/file_transfer_portal.py", "notification/notify.py"):
            for what, change in {
                "no harness": {"KREMA_E2E_SESSION": ""},
                "another bus": {"DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent/host-bus"},
            }.items():
                with self.subTest(script, what=what):
                    res = subprocess.run(
                        [sys.executable, str(tests / script), "notify"],
                        env={**os.environ, **SESSION_ENV, **change},
                        capture_output=True, text=True, timeout=HANG_TIMEOUT,
                    )
                    self.assertEqual(res.returncode, 1, res.stderr)
                    self.assertIn("Refusing to run", res.stderr)

    def test_collects_anywhere(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            res = _run_pytest(
                _write_suite(root), ["--collect-only", "-q"], {"KREMA_E2E_SESSION": "", "SCHED_TEST_LOG_DIR": tmp}
            )
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            self.assertIn("test_a1", res.stdout)
            self.assertEqual(list(root.glob("*.jsonl")), [])

    def test_collect_only_leaves_nothing_to_claim_in_a_queue(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            queue_dir = root / "workqueue"
            queue_dir.mkdir()
            res = _run_pytest(_write_suite(root), ["--collect-only", "-q"], {"KREMA_E2E_WORKQUEUE": str(queue_dir)})
            self.assertEqual(res.returncode, 0, res.stderr + res.stdout)
            self.assertEqual([(p.name, p.read_text(encoding="utf-8")) for p in queue_dir.iterdir()], [("collected", "")])


class EventDrivenOraclePumpTests(unittest.TestCase):
    @staticmethod
    def _headless_oracle() -> kwin._Oracle:
        oracle = kwin._Oracle.__new__(kwin._Oracle)
        oracle.results = {}
        return oracle

    def test_pump_until_wakes_immediately_on_glib_callback(self) -> None:
        oracle = self._headless_oracle()
        token = "t_wakeup_1"

        def _deliver() -> bool:
            oracle.results[token] = '{"ok": true}'
            return GLib.SOURCE_REMOVE

        GLib.timeout_add(15, _deliver)
        t0 = time.monotonic()
        payload = oracle._pump_until(token, timeout=5.0)
        elapsed = time.monotonic() - t0
        self.assertEqual(payload, '{"ok": true}')
        self.assertLess(elapsed, 1.0)
        self.assertNotIn(token, oracle.results)

    def test_pump_until_times_out_cleanly_when_unanswered(self) -> None:
        oracle = self._headless_oracle()
        t0 = time.monotonic()
        with self.assertRaises(TimeoutError):
            oracle._pump_until("t_missing", timeout=0.05)
        elapsed = time.monotonic() - t0
        self.assertGreaterEqual(elapsed, 0.04)
        self.assertLess(elapsed, 1.0)

if __name__ == "__main__":
    unittest.main()
