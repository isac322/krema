# Krema distro E2E tests (Tier 3)

Tier 2 (`tests/appium/`) runs the AT-SPI E2E suite against krema built from
source on Fedora. Tier 3 runs **the same suite** against krema **installed from
its distro package** on each supported distribution, with that distribution's
own KWin, Qt, KDE Frameworks, Kirigami and PipeWire. It catches what Tier 2
cannot:

* packaging bugs: missing or misnamed runtime dependencies (`Requires` in
  `packaging/obs/krema.spec`, `Depends` in `packaging/obs/debian.control`,
  `depends` in `packaging/arch/PKGBUILD`), wrong install paths;
* behaviour that differs with the Qt/KF/Kirigami/KWin versions a distro ships.

Everything runs in one unprivileged container per target, exactly like Tier 2:
no VM, no `--privileged`, no KVM.

## Running

```sh
tests/distro/run-distro-e2e.sh fedora-43                    # full suite
tests/distro/run-distro-e2e.sh debian-13 test_smoke.py -x   # any pytest arguments
tests/distro/run-distro-e2e.sh opensuse-tumbleweed --shell  # shell in the container
```

Host requirements are Tier 2's (Docker with buildx, optionally `/dev/dri`;
see `tests/appium/README.md`), plus GNU tar. In practice that means a Linux
Docker host: Tier 3 needs a DRM render node for capture tests, and on host
kernels >= 6.15 that node must be a platform-bus vgem (see the next
paragraph). On macOS there is no usable path: OrbStack's Linux kernel has no
DRM driver at all, so `/dev/dri` never appears in the container and the
capture tests cannot run — use a Lima VM with vgem instead (the setup in
`tests/appium/README.md`'s macOS section; it is what was used to develop
and verify this tier).

Results, JUnit XML and logs go to
`tests/appium/artifacts-distro-<target>/`. The script exits with pytest's
status.

### Selected monitor reproduction

Run the installed-package multi-output cases, here on two targets:

```sh
for TARGET in fedora-43 ubuntu-26.04; do
    KREMA_E2E_OUTPUT_COUNT=2 \
    KREMA_E2E_ARTIFACTS=tests/appium/artifacts-distro-$TARGET-2out \
        tests/distro/run-distro-e2e.sh "$TARGET" --only-matching-outputs -rs
    KREMA_E2E_OUTPUT_COUNT=3 \
    KREMA_E2E_ARTIFACTS=tests/appium/artifacts-distro-$TARGET-3out \
        tests/distro/run-distro-e2e.sh "$TARGET" --only-matching-outputs -rs
done
```

`--only-matching-outputs` selects every test marked `@pytest.mark.outputs(n)`
for the active `KREMA_E2E_OUTPUT_COUNT` and deselects tests that need a
different output count. Setting `KREMA_E2E_MULTI_OUTPUTS=1` on a full
`run-distro-e2e.sh` run discovers all `@pytest.mark.outputs(n)` counts (`n >= 2`)
automatically and lets the worker pool of the 1-output suite run them too.

These commands build/install the target package as needed. To reuse an
image already built for that target, add `KREMA_DISTRO_SKIP_IMAGE_BUILD=1`
to each invocation, as CI does. Each leg has its own directory and
`junit.xml` at
`tests/appium/artifacts-distro-<target>-2out/junit.xml` or
`tests/appium/artifacts-distro-<target>-3out/junit.xml`; later runs clear
only their chosen artifact directory.


On a host kernel >= 6.15 load vgem with `sudo tests/appium/setup-vgem.sh`,
not `modprobe vgem` (after `rmmod vgem` if it is already loaded). Since 6.15
the kernel registers vgem on the faux bus; the targets with KWin < 6.5
(`debian-13`, `ubuntu-25.04`, `ubuntu-25.10`, `opensuse-leap-16.0`) only use
a platform-bus vgem (their libdrm < 2.4.126 cannot enumerate faux devices,
and KWin < 6.5 opens a faux vgem's render node, where dumb buffers fail).
Without it they composite with QPainter: no screenshots, no PipeWire
thumbnails. `setup-vgem.sh` builds vgem out-of-tree as the platform device it
was before 6.15, as the CI job does.

What it does (each phase prints `[distro] <phase>: <seconds>s`):

1. **Runtime container** (in the background). The target's runtime image
   (see [Images](#images)) is taken from the local tag, else pulled from
   `ghcr.io/isac322/krema-ci`, else built locally with
   `tests/distro/build-ci-image.sh`. A container of it starts and, on the
   rolling targets, is fully upgraded (`packages.sh upgrade`) while the
   package builds.
2. **Package.** `tests/distro/build-package.sh <target>` packs the current
   worktree as `krema-<version>.tar.gz` and builds it in a container of the
   target's builder image (same local → ghcr → local-build order) with the
   repo's own packaging (`packaging/obs/krema.spec`, `packaging/obs/debian.*`,
   `packaging/arch/PKGBUILD`; helpers in `pkg/`): rolling targets are fully
   upgraded first, build dependencies that a newer `packaging/` adds are
   installed (the check is offline: rpm database, `dpkg-checkbuilddeps`,
   `pacman -T`), and the compilers run behind ccache
   (`KREMA_CCACHE_DIR`, default `tests/distro/.cache/ccache/<target>/`).
   The package is cached in `tests/distro/.cache/packages/<target>/`; it is
   rebuilt only when missing or with `KREMA_DISTRO_REBUILD_PACKAGE=1`, so
   **rebuild after changing `src/` or `packaging/`**.
3. **Install.** The package is copied into the runtime container and
   installed through the distro's package manager (`dnf`, `zypper`,
   `apt-get`, `pacman -U`), so dependency resolution is part of the test;
   the container is committed as `krema-e2e-distro:<target>`. Nothing of
   krema is built from source in it. While the package built, `packages.sh
   depfetch` already downloaded the deps the packaging declares (into the
   package-manager cache, installing nothing), so the install mostly runs
   the transaction.

   `check-kwin-effect.sh` then fails the run if the package lacks the KWin
   effect for this distro's KWin, or if a library or symbol that the effect
   needs is missing. The suite would not notice: krema then draws Acrylic and
   Liquid Glass itself. The supported KWin versions are read from
   `CMakeLists.txt`; `fedora-42` is exempt, as in `krema.spec`.

   On Slowroll, this install allows dependency downgrades. Its Plasma/KPipeWire
   packages can require an older FFmpeg provider than the upgraded runtime
   image has installed. `zypper install --allow-downgrade` lets the solver
   select a compatible set without ignoring dependencies or pinning versions.
   Tumbleweed and Leap keep their existing install policy.

4. **Suite.** `tests/appium/run-e2e.sh` with `KREMA_E2E_IMAGE`,
   `KREMA_E2E_SKIP_BUILD=1` and `KREMA_E2E_BINARY=/usr/bin/krema`: the
   session setup is Tier 2's `entrypoint.sh`, minus the source sync and
   krema build. `KREMA_E2E_DISTRO=<target>` is exported to the tests, and
   KWin runs with its Wayland permission checks on
   (`KWIN_WAYLAND_NO_PERMISSION_CHECKS=0`, made overridable by
   `tests/appium/tools/run-permission-checks.patch`): the installed
   `com.bhyoo.krema.desktop` must declare the privileged interfaces krema
   binds (`X-KDE-Wayland-Interfaces`), as in a real session. That
   declaration also makes krema privileged for xdg-activation; on KWin < 6.5
   without it krema cannot raise its own Settings window from the dock.
   Tier 2 keeps the checks off: a krema built from source has no installed

   With `KREMA_E2E_SHARDS=N` (or `auto`: three sessions per CPU, because a
   session mostly waits) `N` workers (`e2e-pool.sh`) each run one `run-e2e.sh`
   container at a time. Every output count has a claim queue
   (`KREMA_E2E_WORKQUEUE`) that the sessions take tests from; a worker whose
   queue is drained starts a session for the next queue that is not. Worker `i`
   (0-based) writes to `artifacts-distro-<target>/shard-<i>/`, or
   `artifacts-distro-<target>-<n>out/shard-<i>/` for `n` outputs, and is
   prefixed `[shard i]` in the log. The pool records how long each test took and
   claims the longest first in the next run, so that none starts last; without
   a record it keeps the collection order. The script fails if any session
   fails or if a collected test was never claimed.

Without access to ghcr.io (offline, no login, fork) or on an arm64 host
(only amd64 images are published) every image is built locally from the
same Dockerfile; the result is the same, only slower the first time.

Environment:

| Variable | Effect |
| --- | --- |
| `KREMA_DISTRO_REBUILD_PACKAGE=1` | rebuild the package even if one is cached |
| `KREMA_DISTRO_SKIP_IMAGE_BUILD=1` | reuse the existing `krema-e2e-distro:<target>` image: no runtime container, no package install |
| `KREMA_CCACHE_DIR` | host ccache directory of the package build (default `tests/distro/.cache/ccache/<target>`); `CCACHE_MAXSIZE` (default 500M) and `KREMA_CCACHE_TRIM` (`1`: keep only what this build used) are passed through |
| `KREMA_PACKAGE_REUSE` | directory with an earlier package of the target, taken instead of building when it was built from the same inputs (see [CI](#ci)) |
| `KREMA_CI_REGISTRY` | image repository (default `ghcr.io/isac322/krema-ci`) |
| `KREMA_E2E_ARTIFACTS` | artifacts directory (default `tests/appium/artifacts-distro-<target>`) |
| `KREMA_E2E_PLATFORM` | container platform; defaults to `linux/amd64` for `arch` and `opensuse-slowroll` |
| `KREMA_E2E_SHARDS` | number of concurrent sessions (default `1`; `auto`: three per CPU, about 250 MB each) |
| `KREMA_E2E_MULTI_OUTPUTS` | when `1`, discovers every `@pytest.mark.outputs(n)` count (`n >= 2`) in the filtered collection and runs the matching tests in `n`-output sessions of the same workers, writing to `<artifacts>-<n>out/shard-<i>/` |
| `KREMA_E2E_SCOPE` | `full` (default), `one-case` or `smoke` (see [What a pull request runs](#what-a-pull-request-runs)) |
| `KREMA_E2E_PLANNED` | the KWin and Qt minor versions that scope was chosen for, e.g. `6.8 6.12`; with others, the scope becomes `full` |
| `KREMA_E2E_PART` | `<i>/<N>`: only the `i`-th (1-based) of `N` parts of the tests that scope selects; together the parts are all of them |
| `KREMA_E2E_DURATIONS` | measured duration of each test, read and updated by the pool (default `tests/distro/.cache/durations/<target>.tsv`) |
| `KREMA_E2E_PASSED` | file that remembers which tests passed with which inputs; those are not run again (see [Tests that already passed](#tests-that-already-passed)). Unset: every test runs |
| `KREMA_CI_ROOTFS` | directory for the root filesystems of the target: podman runs in them instead of docker in images (see [Images](#images)) |
| `KREMA_E2E_PYCACHE` | compiled test files, kept between sessions (default `tests/distro/.cache/pycache/<target>/`) |
| other `KREMA_E2E_*` | as in `tests/appium/run-e2e.sh` (screen size, output count, docker args) |

## Images

One package, `ghcr.io/isac322/krema-ci`, holds every prebuilt CI image.
`tests/distro/image-ref.sh <kind> [<target>]` prints a reference;
`tests/distro/build-ci-image.sh [--pull] <kind> [<target>]` builds it
locally under that reference (with `--pull`: local tag, else pull, else
build).

| Reference | Content | Hashed inputs |
| --- | --- | --- |
| `runtime-<target>-<hash>` | `image/Dockerfile --target runtime`: base image, `kwin_wayland` (file capabilities dropped, as in Tier 2), PipeWire + WirePlumber, AT-SPI, the suite's python modules, kwrite/kfind fixtures, Breeze icons/style and fonts, `XDG_MENU_PREFIX=plasma-`; KDE's selenium-webdriver-at-spi (same pinned commit and `tests/appium/tools/*.patch`) and `krema-test-window`, both built on the same distro | `image/Dockerfile`, `image/packages.sh`, `image/<family>.sh`, every file under `tests/appium/tools/` (patches and `krema-test-window/`), target id, family and base image with its digest |
| `builder-<target>-<hash>` | `image/Dockerfile --target builder`: base image, packaging toolchain (`rpm-build`, `devscripts`/`equivs`, `base-devel`), ccache, and krema's build dependencies from `packaging/` at image build time | same as runtime (one hash per target) |
| `ctest-fedora-43-<hash>` | `tests/appium/Dockerfile --target ctest-image` (Build & tests) | `tests/appium/Dockerfile` |
| `rootfs-<target>-<hash>`, `rootfs-ctest-fedora-43-<hash>` | not an image: a squashfs of the files of the images above, in 8 parts (`rootfs.sh`) | same as the images |
| `vgem-<kernel release>-<hash>` | `FROM scratch` with `/vgem.ko` built by `tests/appium/setup-vgem.sh` for that runner kernel | `tests/appium/setup-vgem.sh` |

**CI mounts the images instead of pulling them.** Unpacking a target's two
images took a 4-vCPU runner 40 s and 55 s of CPU time; downloading the same
layers takes 10 s. `rootfs-<target>-<hash>` holds the files of both images in
one compressed read-only filesystem, where a file that is in both is stored
once. `rootfs.sh pull` downloads and mounts it, and `sudo podman run --rootfs`
runs containers in `<dir>/builder` and `<dir>/runtime` under a writable layer.
The package is installed into such a layer, which then takes the place of the
committed image. The runners have podman; the docker images do the same work
everywhere else, and `KREMA_CI_ROOTFS` chooses. When nothing is published for
the current inputs, `rootfs.sh build` builds both trees with docker first.

The size of the images is on the critical path. Installs run without weak dependencies/recommends and
without docs in every family (Fedora's `dnf builddep` included). The
publisher pushes zstd-compressed layers (`KREMA_CI_PUSH=1` in
`build-ci-image.sh`, docker-container buildx builder), which are smaller
and decompress faster than gzip. A local `--load` build is unaffected.

`<hash>` is the first 12 hex digits of a sha256 over those files' paths and
contents plus the listed build arguments, so a change to any input yields a
new tag, which is missing from the registry until the publisher pushes it:
the job then builds that image itself. Package names per family live in
`image/fedora.sh`, `image/suse.sh`, `image/debian.sh` and `image/arch.sh`,
one file per family so a change to one family leaves the others' images
(and tags) alone.

What deliberately stays out of the images:

* **krema and its runtime dependencies stay out of the runtime image.** The
  runtime list is Tier 2's minus krema's build and runtime dependencies;
  installing the package at job time through the package manager is what
  proves that `Requires`/`Depends`/`depends` pull in everything krema
  needs. Baking them in would hide a missing dependency.
* **`packaging/` is not a hash input of the builder.** The builder carries
  the build dependencies as of its build; at job time `packages.sh
  builddeps` checks them offline and installs only what a newer
  `packaging/` adds, and `rpmbuild`/`dpkg-buildpackage`/`makepkg` re-check
  them (with versions) before building. A packaging change therefore never
  waits for an image rebuild, and never builds against stale deps.
* **Runtime and builder of a target share one hash**, so they are always
  published, missing or rebuilt together: a package is never built on a
  builder whose distro snapshot differs from the runtime it is installed
  into.

Freshness: the hash does not change when a distro's repositories move on.
`.github/workflows/ci-images.yml` rebuilds and re-pushes all images daily.
Because krema links Qt private API, a day-old image plus today's repositories
would be a partial upgrade on the rolling targets (the Fedora ones,
`opensuse-tumbleweed`, `opensuse-slowroll`, `arch`), so there both the builder and
the runtime container run the full upgrade (`dnf distro-sync`,
`zypper dup`, `pacman -Syu`) at job time, the runtime one while the package
builds; the images are upgraded at build time too, which keeps that delta
small. The stable targets get no job-time upgrade: their builder and runtime
come from the same repository snapshot.

Dependency download happens off the critical path. Right after the runtime
upgrade, `packages.sh depfetch` downloads the packaging's declared runtime
deps into the package-manager cache (`dnf --downloadonly`+`keepcache`,
`zypper --download-only`+`keeppackages`, `apt-get --download-only`,
`pacman -Sw`), which the `krema` install then consumes. A metadata snapshot
at most a day old is equally valid evidence: the install still runs the
package manager's full dependency resolution and transaction; only the
downloads were warmed. If the snapshot has moved past what the cache holds,
the install retries once after refreshing its metadata. On openSUSE every
retry, also of a failed refresh, goes to `downloadcontent.opensuse.org`: the
default hosts redirect to a mirror, and one that stalls or lacks a file does so
again right away. A dependency conflict still fails the job.

On openSUSE, `pkg/rpm-build.sh` also runs the check of OBS for directories that
no package owns (`50-check-filelist` of `post-build-checks`), which fails the
build here as it does there.

Debug packages stay on. `rpmbuild` still produces debuginfo/debugsource,
`dpkg-buildpackage` the dbgsym package and `makepkg` the `-debug` package,
although CI installs only the binary package: splitting the debug info is
the step that strips the shipped binary and adds its `.gnu_debuglink`
(Fedora also its `.gnu_debugdata`), so turning it off would test a
different binary. Only the compression inside the packages is lowered
(`_binary_payload w3.zstdio` in `pkg/rpm-build.sh`,
`DPKG_DEB_COMPRESSOR_TYPE=zstd` in `pkg/deb-build.sh`): it changes neither
the installed files nor the dependency metadata.

On Fedora the ccache hits are all preprocessed, not direct: Fedora's
`optflags` pass `-Wp,-U_FORTIFY_SOURCE,-D_FORTIFY_SOURCE=3` (a single
`-Wp,` argument), and ccache disables direct mode for it. The flag form is
a deliberate upstream choice (redhat-rpm-config) so our spec does not
override it; the preprocessed hits still skip the compiler entirely, so the
build is fast.

## Targets

Every row of `tests/distro/targets.tsv` (base images pinned by digest there),
plus `arch`:

| Target | Family | Base image | Platforms |
| --- | --- | --- | --- |
| `fedora-42` | fedora | `fedora:42` | amd64, arm64 |
| `fedora-43` | fedora | `fedora:43` | amd64, arm64 |
| `fedora-44` | fedora | `fedora:44` | amd64, arm64 |
| `fedora-45` | fedora | `fedora:45` | amd64, arm64 |
| `fedora-rawhide` | fedora | `fedora:rawhide` | amd64, arm64 |
| `opensuse-tumbleweed` | suse | `opensuse/tumbleweed` | amd64, arm64 |
| `opensuse-slowroll` | suse | `opensuse/tumbleweed` switched to the Slowroll repositories | amd64 |
| `opensuse-leap-16.0` | suse | `opensuse/leap:16.0` | amd64, arm64 |
| `opensuse-leap-16.1` | suse | `opensuse/leap:16.1` | amd64, arm64 |
| `debian-13` | debian | `debian:13-slim` | amd64, arm64 |
| `ubuntu-25.04` | debian | `ubuntu:25.04` | amd64, arm64 |
| `ubuntu-25.10` | debian | `ubuntu:25.10` | amd64, arm64 |
| `ubuntu-26.04` | debian | `ubuntu:26.04` | amd64, arm64 |
| `ubuntu-26.10` | debian | `ubuntu:26.10` | amd64, arm64 |
| `arch` | arch | `archlinux:latest` | amd64 |

`arch` and `opensuse-slowroll` publish amd64 packages only; on an arm64 host
they need amd64 emulation (qemu-user binfmt) and are otherwise CI-only.

The target list is `targets.tsv`, one row per repository in
`packaging/obs/project.meta.xml` (its `obs_repository` column). The weekly
distro release watcher (`.github/workflows/distro-release-watch.yml`,
`scripts/check_distro_releases.py`) only compares the OBS/COPR/PPA channels
with upstream releases and does not read `targets.tsv`: when one of its
`distro-release` issues adds an OBS repository, add the matching row here too
(lock the base image with `tests/distro/update-digests.sh`) so Tier 3 runs on it.

The pass criterion per target is Tier 2's result for the same suite. A
difference that only one distro shows is root-caused: harness or image
problems are fixed here; a genuine krema or packaging bug on that distro is
reported and only then pinned with a `xfail(strict=True)` conditioned on
`KREMA_E2E_DISTRO`.

## CI

`.github/workflows/distro-e2e.yml` runs on GitHub-hosted `ubuntu-latest`
(amd64) runners, so `arch` and `opensuse-slowroll` run natively there. What a
pull request runs on which target is in
[What a pull request runs](#what-a-pull-request-runs); every other run is the
whole suite on every target, two targets per job. It triggers on pull requests touching
the product (`src/`, `packaging/`, `CMakeLists.txt`, `LICENSES/`), the
harness (`tests/distro/`, `tests/appium/` except its Dockerfile and
CMakeLists.txt; not Markdown) or the workflow, every night on `master` (for
what pull requests leave out, and to catch drift in the distros), and on
demand (`workflow_dispatch`,
optional `targets` input: comma/space separated ids, default `all`). The
release procedure (`.agents/skills/release/SKILL.md`) dispatches it on `master`
and waits for it to pass before tagging. A newer push to a pull request
cancels its running jobs; `fail-fast` is off and a job goes on to its next
target, so one distro's failure does not hide another's. The steps of one
target are in `.github/actions/distro-e2e/`.

Each job logs in to ghcr.io with the job's `GITHUB_TOKEN` (`packages:
read`) and loads the platform-bus vgem (see Running): the module comes from
the `vgem-<kernel release>-<hash>` image when the publisher has built one
for the runner's kernel, else `tests/appium/setup-vgem.sh` installs the
headers and builds it. The job restores the target's ccache
(`KREMA_CCACHE_DIR`, keyed on the builder reference; see below for what
refreshes it). It then runs `tests/distro/run-distro-e2e.sh <target> -rs`
with `KREMA_E2E_SHARDS=auto` (12 workers on 4-vCPU
runners; the test durations and compiled test files of the default branch are
restored from the Actions cache): concurrent `kwin_wayland --virtual` sessions compositing with OpenGL
through llvmpipe on the vgem device (all targets, including `ubuntu-25.04`; its old
preview flake was a PipeWire/KWin untyped-buffer race that
`tests/appium/krema_e2e/preview.py` now renegotiates once). The job adds a
JUnit summary of every `junit.xml` (one per shard) to the step summary (a
skip caused by QPainter compositing or a missing render node fails it) and
uploads `tests/appium/artifacts-distro-<target>/` as
`distro-e2e-<target>`.

**Crashes.** When Krema or KWin dies from a signal that dumps core, the job
log shows the stack of the thread that crashed, and
`crash-<n>-<name>.txt` in the artifact has it with all other threads
(`crashes.sh`). The runner's kernel hands the core to `crashes.sh`; after the
suite, gdb on the runner reads it against the target's root filesystem. The
symbols of Krema come from the debug package of the same build, those of the
libraries in the stack from the distros' debuginfod servers. (Ubuntu's server
cuts large files off, so the Qt frames there have no line numbers.) A job
without a crash does none of this. Only the first crashes of a target are kept: a
Krema that crashes in every test must not fill the disk. The handler is a
command on purpose: with a file name in `core_pattern`, KCrash ends Krema
with status 255 instead of the signal.

Below the stack stand the address that the crash accessed, whether it was
mapped, the instruction and the registers. The `.txt` file ends with the mapped
files, which show what was next to that address.

Under the C++ stack, `QML #<n>` lines name the QML functions that were running:
gdb cannot see past the first one that Qt compiled to machine code, so
`qml-stack.py` reads them from the memory of the core. The cores of Krema stay in
the artifact (`crash-<n>-krema.core.zst`), and `crash-files.tar.zst` has what is
needed to open them: the program, its libraries (without LLVM), the
QML that Qt had compiled, and the debug info. The packages of a
rolling distribution are soon gone from its servers. In the directory of the
artifact, on Linux:

```sh
unzstd crash-1-krema.core.zst && tar -xf crash-files.tar.zst
gdb -iex 'set sysroot crash-files/root' -iex 'set debug-file-directory crash-files/debug' \
    -x <checkout>/tests/distro/qml-stack.py crash-files/root/usr/bin/krema crash-1-krema.core
```

A core holds the memory and the environment of the process, and everyone can
download it. So no secret may go into the container: `run-e2e.sh` names every
variable that does.

`.github/workflows/ci-images.yml` is the only workflow with `packages:
write`. It builds every image with `build-ci-image.sh` and pushes it: on
pushes to `master` that change an image input (missing references only),
daily for all of them, and on demand. With the images of a target it
publishes which KWin and Qt they have (`versions.sh`).
Pull requests never push; a pull request that changes an image input builds
the new image in its own jobs.

**ccache.** `.github/workflows/distro-ccache.yml` builds the package of every
target after each merge that changes `src/`, `CMakeLists.txt` or `packaging/`,
and saves the ccache; `ci-images.yml` does so for the images it builds, because
the compiler and the headers may be new. Only runs on `master` can do this: a
cache saved by a pull request is visible only to that pull request. Both save
what that one build used and nothing older (`KREMA_CCACHE_TRIM=1`), and keep
two per target: the caches of the repository share 10 GB, and what
does not fit pushes out others, such as the lists of passed tests.

**Packages.** The same runs save the package they built, with its debug info.
A pull request takes it instead of building its own when nothing that the
package is built from differs (`KREMA_PACKAGE_REUSE`): `build-inputs.txt`
next to the package has the digest of every source file outside the tests and
the documentation, the reference of the builder image (a hash of its
definition), and the name and version of every package in the builder after
its upgrade. The builder is still upgraded and still checks the build
dependencies, and the package is still installed with the package manager.
Nightly and manual runs always build.

Except for a smoke test, `distro-e2e.yml` also sets
`KREMA_E2E_MULTI_OUTPUTS=1` so the multi-output sessions discovered from
`@pytest.mark.outputs(n)` (`n >= 2`) run in the same
worker pool, reusing each job's installed package image. Each discovered output
count writes its own report and summary section and uploads under
`distro-e2e-<target>-multi-output`:

| Target | Discovered outputs (current suite) | JUnit report | Artifact |
|---|---|---|---|
| `<target>` | 2, 3 | `tests/appium/artifacts-distro-<target>-<n>out/shard-<i>/junit.xml` | `distro-e2e-<target>-multi-output` |

The main one-output run intentionally skips SET-008's two-output cases,
SET-012's two- and three-output cases, and the SET-013 and VIS-008
two-output cases: they require a different output count. The matching
two- and three-output legs cover those cases.
All cases collected for the matching output count are expected to pass;
no Krema bug is pinned with an xfail.
Differences in distro libraries are handled in the harness rather than
in expectations: Qt's AT-SPI roles and extents (`PAGE_ROLE` and
`painted_rect()` in `tests/appium/krema_e2e/krema.py`, keyed on runtime
`env.QT_VERSION`).

Per-phase wall time of a job when the images are published and the ccache
is warm (4-vCPU runner; the runtime phases overlap the package phases):

| Phase | Stable target | Rolling target |
| --- | --- | --- |
| `rootfs-pull` (both images) | ~10–25 s | ~10–25 s |
| `builder-upgrade` | 0 s | ~10–60 s (one day of updates) |
| `build-deps` (offline check) | ~1 s | ~1 s |
| `package-build` (ccache hits + packaging) | ~20–40 s | ~20–40 s, more after a toolchain update |
| `runtime-upgrade` + `dep-fetch` (background) | ~5–25 s | ~10–80 s |
| `package-install` (deps prefetched; txn only) | ~10–25 s | ~10–25 s |

A pull request that changes an image input pays the local image build
instead of the pull (a few minutes, like before the images were published).

### What a pull request runs

Most of the suite tests Krema's own logic, which is the same on every distro.
What differs is the Plasma and the Qt below it. `plan.py` gives every target
one of three scopes:

| Scope | Targets | What runs |
| --- | --- | --- |
| `full` | the main target: the newest KWin and Qt, `fedora-rawhide` among equals | every test, with 1, 2 and 3 outputs, in two jobs |
| `one-case` | the fewest targets that have, together with the main one, every KWin and every Qt minor version | every test function with one of its parameter sets (`--one-case`) |
| `smoke` | the others, three per job | package build and installation, `test_smoke.py` |

Patch versions do not count, and KWin stands for all of Plasma. The versions
are the ones `ci-images.yml` last found in the images, so the roles change by
themselves when a distro moves on. A target without published versions, like a
new one, runs every test. So does one that has other minor versions than the
published ones once krema is installed, because the distro moved on since or
the pull request changes its image. Until the versions are published again, the
next morning, the version it had can be left with a smoke test in pull requests;
the nightly run tests it in full. `python3 tests/distro/plan.py <target>...` prints
the versions, the scopes and the jobs; so does the `Resolve targets` job.

The two jobs of the main target build and install the package on their own and
then each run every second test in the order of their names (`--part 1/2` and
`--part 2/2`). Nothing else decides, neither measured durations nor what passed
before, because both jobs have to come to the same split without knowing of
each other. The halves take about the same time, since the many cases of a slow
test follow each other. Their artifacts are `distro-e2e-<target>-1of2` and
`-2of2`. The other scopes and a full run do not split a target.

`--one-case` picks a case by target and test function. A target always runs
the same one, and the targets do not all run the same. Mark a test
`@pytest.mark.every_case` when its cases differ in what they ask of KWin or Qt
(drag actions, reserved screen edges) and not in Krema's own logic: it then
keeps all of them. Do this too when the nightly run finds a bug that `one-case`
left out.

To run everything on a branch before it is merged, for example after a change
to the platform layer:

```sh
gh workflow run distro-e2e.yml --ref <branch>                       # all targets
gh workflow run distro-e2e.yml --ref <branch> -f targets=debian-13  # some
```

### Tests that already passed

A pull request runs a test again only if one of its inputs changed since the
test last passed in this pull request:

* Krema's sources and packaging, i.e. every tracked file outside `tests/`,
  `docs/`, `website/`, `marketing/`, `.github/` and `.agents/`, and the
  scripts of this directory;
* the distro packages that Krema is built with and those in the test container,
  with their versions;
* the test's own module, the test modules it imports, and everything else in
  `tests/appium/`.

So a push that changes one test module runs the tests of that module, and a
second attempt after a failure, or a merge of `master` that only changed other
things, runs what has not passed yet. `passed_tests.py` keeps the list in an
Actions cache, which is only visible to the same pull request. The two jobs of
the main target read each other's list, because a new test changes which half
others are in. A test counts as passed only when its whole session ended well;
skipped tests do not count.
The nightly run and the run before a release never leave out a test.

## Cleanup

The script leaves the package and ccache caches (`tests/distro/.cache/`),
the image `krema-e2e-distro:<target>`, the runtime and builder images
(`ghcr.io/isac322/krema-ci:*`), their base images and BuildKit's layer
cache. Remove them with:

```sh
rm -rf tests/distro/.cache
docker image rm krema-e2e-distro:<target>
docker image rm $(docker image ls -q ghcr.io/isac322/krema-ci)
docker builder prune
```
