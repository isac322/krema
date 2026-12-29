# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Find COPR chroots whose krema package is behind Fedora's Qt or KWin.

The spec pins krema to the Qt minor it was built against, and COPR never
rebuilds a package when a dependency moves. Once Fedora ships the next Qt
minor, dnf can neither install krema nor upgrade Qt next to it until that
chroot is rebuilt. The KWin effect that krema brings also belongs to one minor
version of KWin; with another one krema works, but has to draw Acrylic and Liquid Glass itself.

Both sides are read from their source of truth: the pin from the published
repository metadata, Fedora's versions from Koji's stable tags (mdapi lags behind
and does not know EOL releases). Read-only; every failure raises ReleaseError.
"""

from __future__ import annotations

import functools
import gzip
import http.client
import re
import time
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET
import xmlrpc.client
from dataclasses import dataclass

from release_common import USER_AGENT, ReleaseError, http_json

COPR_PROJECT_API = (
    "https://copr.fedorainfracloud.org/api_3/project?ownername={}&projectname={}"
)
KOJI_API = "https://koji.fedoraproject.org/kojihub"
HTTP_TIMEOUT = 30  # seconds
HTTP_ATTEMPTS = 3

CHROOT_RE = re.compile(r"fedora-(\d+|rawhide)-\w+")
QT_PACKAGE_RE = re.compile(r"qt6-qtbase(\(.+\))?")
# The spec writes the KWin minor of the build root into Release.
KWIN_RELEASE_RE = re.compile(r"\.kwin(\d+\.\d+)$")
REPO_NS = "{http://linux.duke.edu/metadata/repo}"
COMMON_NS = "{http://linux.duke.edu/metadata/common}"
RPM_NS = "{http://linux.duke.edu/metadata/rpm}"

Version = tuple[int, ...]


@dataclass(frozen=True)
class Build:
    """What one published krema package was built for."""

    qt_limit: Version | None  # exclusive upper bound of Qt
    kwin: Version | None  # KWin minor of its effect


@dataclass(frozen=True)
class StaleChroot:
    """A chroot whose newest krema was built for an older Qt or KWin than Fedora ships."""

    chroot: str  # e.g. "fedora-45-x86_64"
    release: str  # e.g. "45" or "rawhide"
    krema: str  # newest version in any chroot, the one to rebuild, e.g. "0.13.1"
    minor: str  # Fedora's current minor version, e.g. "6.13"
    dependency: str = "Qt"  # or "KWin"


def _numeric(version: str) -> Version:
    if not re.fullmatch(r"\d+(\.\d+)*", version):
        raise ReleaseError(f"unexpected version {version!r}")
    return tuple(int(part) for part in version.split("."))


def _fetch(url: str, data: bytes | None = None) -> bytes:
    request = urllib.request.Request(url, data=data)
    request.add_header("User-Agent", USER_AGENT)
    if data is not None:
        request.add_header("Content-Type", "text/xml")
    # One run makes about twenty requests, and COPR's CDN drops some connections.
    for attempt in range(1, HTTP_ATTEMPTS + 1):
        try:
            with urllib.request.urlopen(request, timeout=HTTP_TIMEOUT) as response:
                return response.read()
        except (OSError, http.client.HTTPException) as exc:
            permanent = isinstance(exc, urllib.error.HTTPError) and exc.code < 500
            if permanent or attempt == HTTP_ATTEMPTS:
                raise ReleaseError(f"fetching {url} failed: {exc}") from None
            time.sleep(attempt)
    raise AssertionError("unreachable")


def newest_builds(primary: bytes) -> tuple[str, list[Build]] | None:
    """Newest krema version and its builds.

    Rebuilds of one version are all listed, because dnf picks whichever is
    installable.
    """
    builds: dict[Version, list[Build]] = {}
    for package in ET.fromstring(primary).iter(f"{COMMON_NS}package"):
        if (
            package.findtext(f"{COMMON_NS}name") != "krema"
            or package.findtext(f"{COMMON_NS}arch") == "src"
        ):
            continue
        version = package.find(f"{COMMON_NS}version")
        if version is None:
            raise ReleaseError("krema package without a version in COPR metadata")
        limit = None
        for entry in package.iterfind(
            f"{COMMON_NS}format/{RPM_NS}requires/{RPM_NS}entry"
        ):
            if entry.get("flags") == "LT" and QT_PACKAGE_RE.fullmatch(
                entry.get("name", "")
            ):
                limit = _numeric(entry.get("ver", ""))
        kwin = KWIN_RELEASE_RE.search(version.get("rel", ""))
        builds.setdefault(_numeric(version.get("ver", "")), []).append(
            Build(limit, _numeric(kwin[1]) if kwin else None)
        )
    if not builds:
        return None
    newest = max(builds)
    return ".".join(map(str, newest)), builds[newest]


def _published_builds(repo_url: str) -> tuple[str, list[Build]] | None:
    base = repo_url.rstrip("/")
    try:
        repomd = ET.fromstring(_fetch(f"{base}/repodata/repomd.xml"))
        location = repomd.find(f"{REPO_NS}data[@type='primary']/{REPO_NS}location")
        href = location.get("href", "") if location is not None else ""
        if not href.endswith(".xml.gz"):
            raise ReleaseError(f"{base} has no gzip primary metadata: {href!r}")
        return newest_builds(gzip.decompress(_fetch(f"{base}/{href}")))
    except (ET.ParseError, OSError, EOFError) as exc:
        raise ReleaseError(f"invalid repository metadata in {base}: {exc}") from None


def fedora_version(release: str, package: str) -> Version:
    """Version of a source package in the stable repositories of a Fedora release."""
    tag = "rawhide" if release == "rawhide" else f"f{release}-updates"
    call = xmlrpc.client.dumps(
        (tag, None, package), "getLatestBuilds", allow_none=True
    )
    body = _fetch(KOJI_API, call.encode())
    try:
        (builds,), _ = xmlrpc.client.loads(body)
        version = builds[0]["version"]
    except (xmlrpc.client.Error, ValueError, LookupError, TypeError) as exc:
        raise ReleaseError(f"no {package} build in Koji tag {tag}: {exc}") from None
    return _numeric(version)


def stale_chroots(owner: str, project: str) -> list[StaleChroot]:
    """Chroots where no build of the newest krema fits Fedora's Qt and KWin."""
    data = http_json(COPR_PROJECT_API.format(owner, project))
    repos = data.get("chroot_repos") if isinstance(data, dict) else None
    if not isinstance(repos, dict):
        raise ReleaseError("unexpected COPR project response")
    # A chroot without krema is a release gap, not a stale build.
    published = {
        chroot: builds
        for chroot, repo_url in sorted(repos.items())
        if CHROOT_RE.fullmatch(chroot)
        and (builds := _published_builds(repo_url)) is not None
    }
    newest = max((krema for krema, _ in published.values()), key=_numeric, default="")
    version = functools.cache(fedora_version)
    stale = []
    for chroot, (_, builds) in published.items():
        release = chroot.split("-")[1]

        def add(minor: Version, dependency: str) -> None:
            text = ".".join(map(str, minor[:2]))
            stale.append(StaleChroot(chroot, release, newest, text, dependency))

        qt = version(release, "qt6-qtbase")
        if all(b.qt_limit is not None and qt >= b.qt_limit for b in builds):
            add(qt, "Qt")  # the rebuild takes the new KWin along
            continue
        effects = [b.kwin for b in builds if b.kwin is not None]
        if effects and (kwin := version(release, "kwin"))[:2] > max(effects):
            add(kwin, "KWin")
    return stale
