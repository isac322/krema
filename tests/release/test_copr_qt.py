"""Tests for COPR rebuilds after a Fedora Qt or KWin minor update (stdlib unittest).

Run: python3 -m unittest discover -s tests/release -p 'test_copr_qt.py'
"""

from __future__ import annotations

import gzip
import sys
import tempfile
import unittest
import xmlrpc.client
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

import check_distro_releases as watch  # noqa: E402
import copr_qt  # noqa: E402
import release  # noqa: E402
import release_rpm as rpm  # noqa: E402
from copr_qt import StaleChroot  # noqa: E402
from release_common import ReleaseError  # noqa: E402

REPOMD = b"""<repomd xmlns="http://linux.duke.edu/metadata/repo">
<data type="filelists"><location href="repodata/f.xml.gz"/></data>
<data type="primary"><location href="repodata/p.xml.gz"/></data></repomd>"""


def pkg(
    ver: str,
    limit: str | None,
    name: str = "krema",
    arch: str = "x86_64",
    rel: str = "1.fc45",
) -> str:
    bound = (
        f'<rpm:entry name="qt6-qtbase(x86-64)" flags="LT" epoch="0" ver="{limit}"/>'
        if limit
        else ""
    )
    return f"""<package type="rpm"><name>{name}</name><arch>{arch}</arch>
<version epoch="0" ver="{ver}" rel="{rel}"/><format><rpm:requires>
<rpm:entry name="qt6-qtbase(x86-64)" flags="GE" epoch="0" ver="6.8"/>
<rpm:entry name="kf6-kirigami(x86-64)" flags="LT" epoch="0" ver="1"/>{bound}
</rpm:requires></format></package>"""


def primary(*packages: str) -> bytes:
    return (
        '<metadata xmlns="http://linux.duke.edu/metadata/common" '
        'xmlns:rpm="http://linux.duke.edu/metadata/rpm">'
        + "".join(packages)
        + "</metadata>"
    ).encode()


class StaleChroots(unittest.TestCase):
    def stale(
        self,
        qt: dict[str, str],
        repos: dict[str, bytes],
        kwin: dict[str, str] | None = None,
    ) -> list[StaleChroot]:
        versions = {"qt6-qtbase": qt, "kwin": kwin or {}}

        def fetch(url: str, data: bytes | None = None) -> bytes:
            if url == copr_qt.KOJI_API:
                (tag, _, package), _ = xmlrpc.client.loads(data)
                known = versions[package]
                builds = [{"version": known[tag]}] if tag in known else []
                return xmlrpc.client.dumps((builds,), methodresponse=True).encode()
            if url.endswith("repomd.xml"):
                return REPOMD
            return gzip.compress(repos[url.split("/")[2]])

        project = {"chroot_repos": {c: f"https://{c}/" for c in repos}}
        with (
            mock.patch.object(copr_qt, "http_json", return_value=project),
            mock.patch.object(copr_qt, "_fetch", side_effect=fetch),
        ):
            return copr_qt.stale_chroots("o", "p")

    def test_only_chroots_behind_fedora_are_stale(self) -> None:
        repo = primary(pkg("0.13.1", "6.13"))
        got = self.stale(
            {"f45-updates": "6.13.0", "f44-updates": "6.12.4", "rawhide": "6.14.1"},
            {
                "fedora-45-x86_64": repo,
                "fedora-44-x86_64": repo,
                "fedora-rawhide-aarch64": repo,
            },
        )
        self.assertEqual(
            got,
            [
                StaleChroot("fedora-45-x86_64", "45", "0.13.1", "6.13"),
                StaleChroot("fedora-rawhide-aarch64", "rawhide", "0.13.1", "6.14"),
            ],
        )

    def test_newest_version_decides_and_a_rebuild_clears_it(self) -> None:
        # 0.9.0 has no bound; it must not hide that the newest build is stale.
        old = [
            pkg("0.9.0", None),
            pkg("0.13.1", "6.13"),
            pkg("0.13.1", None, arch="src"),
            pkg("0.13.1", None, name="krema-debuginfo"),
        ]
        qt = {"f45-updates": "6.13.0"}
        self.assertEqual(
            len(self.stale(qt, {"fedora-45-x86_64": primary(*old)})), 1
        )
        rebuilt = primary(*old, pkg("0.13.1", "6.14"))
        self.assertEqual(self.stale(qt, {"fedora-45-x86_64": rebuilt}), [])

    def test_rebuild_targets_the_newest_release_of_any_chroot(self) -> None:
        got = self.stale(
            {"f45-updates": "6.13.0"},
            {
                "fedora-45-aarch64": primary(pkg("0.9.0", "6.13")),
                "fedora-45-x86_64": primary(pkg("0.10.0", "6.14")),
            },
        )
        self.assertEqual(got, [StaleChroot("fedora-45-aarch64", "45", "0.10.0", "6.13")])

    def test_two_digit_minors_compare_numerically(self) -> None:
        repo = {"fedora-45-x86_64": primary(pkg("0.10.0", "6.10"), pkg("0.9.0", None))}
        self.assertEqual(self.stale({"f45-updates": "6.9.3"}, repo), [])
        self.assertEqual(len(self.stale({"f45-updates": "6.10.0"}, repo)), 1)

    def test_a_new_kwin_minor_is_stale_and_a_patch_release_is_not(self) -> None:
        qt = {"f45-updates": "6.13.0"}
        old = pkg("0.16.0", "6.14", rel="1.fc45.qt6.13.kwin6.8")
        chroot = "fedora-45-x86_64"

        def kwin(version: str, *packages: str) -> list[StaleChroot]:
            repos = {chroot: primary(*packages)}
            return self.stale(qt, repos, {"f45-updates": version})

        self.assertEqual(kwin("6.8.5", old), [])
        want = StaleChroot(chroot, "45", "0.16.0", "6.10", "KWin")
        self.assertEqual(kwin("6.10.0", old), [want])
        rebuilt = pkg("0.16.0", "6.14", rel="1.fc45.qt6.13.kwin6.10")
        self.assertEqual(kwin("6.10.0", old, rebuilt), [])
        # A build without the effect loses nothing. One that Qt blocks is listed once.
        self.assertEqual(kwin("6.10.0", pkg("0.15.0", "6.14")), [])
        blocked = pkg("0.16.0", "6.13", rel="1.fc45.qt6.12.kwin6.8")
        self.assertEqual([s.dependency for s in kwin("6.10.0", blocked)], ["Qt"])

    def test_missing_koji_build_is_an_error_not_up_to_date(self) -> None:
        with self.assertRaises(ReleaseError):
            self.stale({}, {"fedora-45-x86_64": primary(pkg("0.13.1", "6.13"))})


class Fetch(unittest.TestCase):
    def attempts(self, error: Exception) -> int:
        with (
            mock.patch.object(copr_qt.time, "sleep"),
            mock.patch.object(
                copr_qt.urllib.request, "urlopen", side_effect=error
            ) as urlopen,
            self.assertRaises(ReleaseError),
        ):
            copr_qt._fetch("https://example.org/x")
        return urlopen.call_count

    def test_dropped_connections_are_retried_but_404_is_final(self) -> None:
        self.assertEqual(self.attempts(ConnectionResetError()), 3)
        gone = copr_qt.urllib.error.HTTPError("https://example.org/x", 404, "", {}, None)
        self.assertEqual(self.attempts(gone), 1)


class Rebuild(unittest.TestCase):
    STALE = [StaleChroot("fedora-45-x86_64", "45", "1.2.3", "6.13")]

    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.spec = Path(tmp.name) / "packaging/obs/krema.spec"
        self.spec.parent.mkdir(parents=True)
        self.spec.write_text((ROOT / "packaging/obs/krema.spec").read_text())
        self.ctx = SimpleNamespace(
            repository="o/p", tag="v1.2.3", version="1.2.3", source_dir=Path(tmp.name)
        )

    def rebuild(
        self,
        *,
        execute=False,
        plan="published",
        builds=(),
        stale=STALE,
        committish="v1.2.3",
    ):
        package = {"source_dict": {"committish": committish}}
        self.calls: list[list[str]] = []

        def command(argv, **_):
            self.calls.append(argv)
            return "Created builds: 77\n"

        with (
            mock.patch.object(rpm, "_check_context"),
            mock.patch.object(
                rpm, "_copr_evaluate", return_value=(package, rpm.CoprPlan(plan, "x"))
            ),
            mock.patch.object(rpm, "_copr_builds", return_value=list(builds)),
            mock.patch.object(rpm.copr_qt, "stale_chroots", return_value=stale),
            mock.patch.object(rpm.shutil, "which", return_value="/bin/copr-cli"),
            mock.patch.object(rpm, "command", side_effect=command),
        ):
            return rpm.rebuild_copr_for_qt(self.ctx, execute=execute)

    def dispatched(self) -> list[list[str]]:
        return [c for c in self.calls if c[:2] != ["copr-cli", "whoami"]]

    def test_plan_writes_nothing(self) -> None:
        self.assertEqual(self.rebuild()["status"], "planned")
        self.assertEqual(self.dispatched(), [])

    def test_execute_builds_only_stale_chroots(self) -> None:
        out = self.rebuild(execute=True)
        self.assertEqual((out["status"], out["build_ids"]), ("submitted", [77]))
        self.assertEqual(
            self.calls[-1],
            ["copr-cli", "build-package", "o/p", "--name", "krema", "--nowait"]
            + ["--chroot", "fedora-45-x86_64"],
        )

    def test_nothing_is_dispatched_when_not_needed_or_unsafe(self) -> None:
        cases = {
            "already_published": {"stale": []},
            "pending": {"builds": [{"id": 5, "state": "running"}]},
            "blocked": {"plan": "planned"},
        }
        for status, kwargs in cases.items():
            with self.subTest(status):
                self.assertEqual(self.rebuild(execute=True, **kwargs)["status"], status)
                self.assertEqual(self.dispatched(), [])
        out = self.rebuild(execute=True, committish="v1.2.4")
        self.assertEqual((out["status"], self.dispatched()), ("blocked", []))

    def test_remote_state_is_read_after_the_slow_lookups(self) -> None:
        # A release that starts during the Qt lookup must stop the rebuild.
        builds: list[dict] = []

        def lookup(*_):
            builds.append({"id": 9, "state": "pending"})
            return self.STALE

        package = {"source_dict": {"committish": "v1.2.3"}}
        plan = rpm.CoprPlan("published", "x")
        with (
            mock.patch.object(rpm, "_check_context"),
            mock.patch.object(rpm, "_copr_evaluate", return_value=(package, plan)),
            mock.patch.object(rpm, "_copr_builds", side_effect=lambda *_: builds),
            mock.patch.object(rpm.copr_qt, "stale_chroots", side_effect=lookup),
            mock.patch.object(rpm, "_require_copr_cli"),
            mock.patch.object(rpm, "_copr_build") as dispatch,
        ):
            out = rpm.rebuild_copr_for_qt(self.ctx, execute=True)
        self.assertEqual(out["status"], "pending")
        dispatch.assert_not_called()

    def test_tag_without_qt_release_suffix_is_blocked(self) -> None:
        self.spec.write_text("Release: 1%{?dist}\n")
        out = self.rebuild(execute=True)
        self.assertEqual((out["status"], self.dispatched()), ("blocked", []))

    def test_flag_is_rejected_for_other_channels(self) -> None:
        args = release._parser().parse_args(
            ["publish", "--context", "c", "--channel", "all", "--rebuild-for-qt"]
        )
        with self.assertRaisesRegex(ReleaseError, "--channel copr"):
            release.run(args)


class WatchIssues(unittest.TestCase):
    def test_one_issue_per_release_that_reconciles_by_marker(self) -> None:
        gaps = watch.rebuild_gaps(
            [
                StaleChroot("fedora-45-x86_64", "45", "0.13.1", "6.13"),
                StaleChroot("fedora-rawhide-x86_64", "rawhide", "0.13.1", "6.14"),
                StaleChroot("fedora-45-aarch64", "45", "0.13.1", "6.13"),
                StaleChroot("fedora-44-x86_64", "44", "0.13.1", "6.9", "KWin"),
            ]
        )
        self.assertEqual(
            [(g.release, g.krema, g.chroots) for g in gaps],
            [
                ("44", "0.13.1", ["fedora-44-x86_64"]),
                ("45", "0.13.1", ["fedora-45-aarch64", "fedora-45-x86_64"]),
                ("rawhide", "0.13.1", ["fedora-rawhide-x86_64"]),
            ],
        )
        for gap in gaps:
            match = watch.MARKER_RE.search(gap.body)
            self.assertEqual(":".join(match.groups()), gap.key)

    def test_unsupported_kwin_minor_gets_one_issue(self) -> None:
        cmake = "find_package(KWin 6.6.4...<6.8.80 CONFIG QUIET)"
        self.assertEqual(watch.kwin_gaps(cmake, (6, 8, 5)), [])
        for newest in ((6, 8, 90), (6, 9, 0), (6, 9, 2)):
            (gap,) = watch.kwin_gaps(cmake, newest)
            self.assertEqual(gap.minor, "6.9")
            match = watch.MARKER_RE.search(gap.body)
            self.assertEqual(":".join(match.groups()), gap.key)
        # The range that the build really uses.
        text = (ROOT / "CMakeLists.txt").read_text()
        self.assertEqual(watch.kwin_gaps(text, (6, 6, 4)), [])
        self.assertEqual(len(watch.kwin_gaps(text, (99, 0, 0))), 1)

    def test_closed_issue_does_not_hide_the_gap_of_a_later_release(self) -> None:
        old, new = (
            watch.RebuildGap("45", "6.13", v, ["fedora-45-x86_64"])
            for v in ("0.14.0", "0.15.0")
        )
        closed = {"number": 1, "title": old.title, "state": "CLOSED", "body": old.body}
        with (
            mock.patch.object(watch, "list_issues", return_value=[closed]),
            mock.patch.object(watch, "gh_write", return_value=True) as write,
        ):
            watch.reconcile([old], "o/p", dry_run=False)
            write.assert_not_called()
            watch.reconcile([new], "o/p", dry_run=False)
        self.assertEqual(write.call_args.args[0][:2], ["issue", "create"])

    def test_resolved_gap_closes_and_open_gap_stays(self) -> None:
        kept, gone = (
            watch.RebuildGap(r, "6.13", "0.13.1", [f"fedora-{r}-x86_64"])
            for r in ("45", "44")
        )
        issues = [
            {"number": n, "title": g.title, "state": "OPEN", "body": g.body}
            for n, g in ((1, kept), (2, gone))
        ]
        with (
            mock.patch.object(watch, "list_issues", return_value=issues),
            mock.patch.object(watch, "gh_write", return_value=True) as write,
        ):
            self.assertEqual(watch.reconcile([kept], "o/p", dry_run=False), 0)
        self.assertEqual(
            [c.args[0][:3] for c in write.call_args_list],
            [["issue", "comment", "2"], ["issue", "close", "2"]],
        )


if __name__ == "__main__":
    unittest.main()
