# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Find COPR chroots whose krema package rejects Fedora's current Qt.

The spec pins krema to the Qt minor it was built against, and COPR never
rebuilds a package when a dependency moves. Once Fedora ships the next Qt
minor, dnf can neither install krema nor upgrade Qt next to it until that
chroot is rebuilt.

Both sides are read from their source of truth: the pin from the published
repository metadata, the Qt version from Koji's stable tags (mdapi lags behind
and does not know EOL releases). Read-only; every failure raises ReleaseError.
"""

from __future__ import annotations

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
REPO_NS = "{http://linux.duke.edu/metadata/repo}"
COMMON_NS = "{http://linux.duke.edu/metadata/common}"
RPM_NS = "{http://linux.duke.edu/metadata/rpm}"

Version = tuple[int, ...]


@dataclass(frozen=True)
class StaleChroot:
    """A chroot whose newest krema needs an older Qt than Fedora ships."""

    chroot: str  # e.g. "fedora-45-x86_64"
    release: str  # e.g. "45" or "rawhide"
    krema: str  # newest version in any chroot, the one to rebuild, e.g. "0.13.1"
    qt: str  # Fedora's current Qt minor, e.g. "6.13"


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


def newest_qt_limits(primary: bytes) -> tuple[str, list[Version | None]] | None:
    """Newest krema version and the exclusive Qt upper bound of each build.

    None stands for a build without an upper bound. Rebuilds of one version
    are all listed, because dnf picks whichever is installable.
    """
    builds: dict[Version, list[Version | None]] = {}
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
        builds.setdefault(_numeric(version.get("ver", "")), []).append(limit)
    if not builds:
        return None
    newest = max(builds)
    return ".".join(map(str, newest)), builds[newest]


def _published_limits(repo_url: str) -> tuple[str, list[Version | None]] | None:
    base = repo_url.rstrip("/")
    try:
        repomd = ET.fromstring(_fetch(f"{base}/repodata/repomd.xml"))
        location = repomd.find(f"{REPO_NS}data[@type='primary']/{REPO_NS}location")
        href = location.get("href", "") if location is not None else ""
        if not href.endswith(".xml.gz"):
            raise ReleaseError(f"{base} has no gzip primary metadata: {href!r}")
        return newest_qt_limits(gzip.decompress(_fetch(f"{base}/{href}")))
    except (ET.ParseError, OSError, EOFError) as exc:
        raise ReleaseError(f"invalid repository metadata in {base}: {exc}") from None


def fedora_qt(release: str) -> Version:
    """Qt version in the stable repositories of a Fedora release."""
    tag = "rawhide" if release == "rawhide" else f"f{release}-updates"
    call = xmlrpc.client.dumps(
        (tag, None, "qt6-qtbase"), "getLatestBuilds", allow_none=True
    )
    body = _fetch(KOJI_API, call.encode())
    try:
        (builds,), _ = xmlrpc.client.loads(body)
        version = builds[0]["version"]
    except (xmlrpc.client.Error, ValueError, LookupError, TypeError) as exc:
        raise ReleaseError(f"no qt6-qtbase build in Koji tag {tag}: {exc}") from None
    return _numeric(version)


def stale_chroots(owner: str, project: str) -> list[StaleChroot]:
    """Chroots where no build of the newest krema accepts Fedora's Qt."""
    data = http_json(COPR_PROJECT_API.format(owner, project))
    repos = data.get("chroot_repos") if isinstance(data, dict) else None
    if not isinstance(repos, dict):
        raise ReleaseError("unexpected COPR project response")
    # A chroot without krema is a release gap, not a Qt one.
    published = {
        chroot: limits
        for chroot, repo_url in sorted(repos.items())
        if CHROOT_RE.fullmatch(chroot)
        and (limits := _published_limits(repo_url)) is not None
    }
    newest = max((krema for krema, _ in published.values()), key=_numeric, default="")
    qt_versions: dict[str, Version] = {}
    stale = []
    for chroot, (_, limits) in published.items():
        release = chroot.split("-")[1]
        if release not in qt_versions:
            qt_versions[release] = fedora_qt(release)
        qt = qt_versions[release]
        if all(limit is not None and qt >= limit for limit in limits):
            stale.append(
                StaleChroot(chroot, release, newest, ".".join(map(str, qt[:2])))
            )
    return stale
