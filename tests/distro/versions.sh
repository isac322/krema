#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Which KWin and which Qt a distro target has.
#
#   tests/distro/versions.sh show <target>      prints "<KWin> <Qt>"
#   tests/distro/versions.sh publish <target>   ... and pushes them
#
# They are read from the target's runtime image (image-ref.sh runtime), which
# has to be in docker or on ghcr.io. `publish` (.github/workflows/ci-images.yml,
# after every build of the image) pushes an image without files,
# <registry>:versions-<target>, whose annotations hold them. The reference has
# no hash of the image inputs: a pull request that changes an input finds the
# versions too. plan.py reads them to decide what a pull request runs where.

set -euo pipefail

here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=tests/distro/image-ref.sh
. "$here/image-ref.sh"

if ! [[ "${1:-}:$#" =~ ^(show|publish):2$ ]]; then
    awk 'NR > 4 && /^#/ { sub(/^# ?/, ""); print; next } NR > 4 { exit }' "$0" >&2
    exit 64
fi
target="$2"
runtime="$(ci_image_ref runtime "$target")"

versions="$(docker run --rm -i "$runtime" sh <"$here/pkg/versions.sh")"
read -r kwin qt <<<"$versions"
echo "$versions"

[[ "$1" == publish ]] || exit 0
ref="${runtime%:*}:versions-$target"
docker buildx build --quiet --provenance=false \
    --output "type=image,name=$ref,push=true,oci-mediatypes=true" \
    --annotation "com.bhyoo.krema.kwin=$kwin" --annotation "com.bhyoo.krema.qt=$qt" - >/dev/null <<'EOF'
FROM scratch
LABEL org.opencontainers.image.source=https://github.com/isac322/krema
EOF
echo "[versions] $ref" >&2
