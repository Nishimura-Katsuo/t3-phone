#!/bin/bash
# Build the downstream QRTR variant outside the source tree.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?Supply a destination for the mapper executable}
base=https://deb.debian.org/debian/pool/main/p/protection-domain-mapper
archive=protection-domain-mapper_1.0.orig.tar.gz
sha=1788da29a9eb257a14249fff86c1ae6a0507116480608bffa38967d1bda77650
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
if [ -n "${2:-}" ]; then
    cp -- "$2" "$work/$archive"
else
    curl -fsSL --retry 2 --max-time 90 "$base/$archive" -o "$work/$archive"
fi
(
    cd "$work"
    echo "$sha  $archive" | sha256sum -c -
    tar --no-same-owner -xzf "$archive"
    cd pd-mapper-1.0
    cmp LICENSE "$here/LICENSE"
    patch --batch --fuzz=0 -p1 < "$here/bramble.patch"
    make pd-mapper
)
install -m 755 "$work/pd-mapper-1.0/pd-mapper" "$out"
