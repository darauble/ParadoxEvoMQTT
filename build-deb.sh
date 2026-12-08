#!/bin/bash
# Build paraevo .deb packages into ./dist using docker/Dockerfile.deb.
#
#   ./build-deb.sh               # arm64 and amd64
#   ./build-deb.sh armhf         # any of: arm64 armhf amd64
set -euo pipefail
cd "$(dirname "$0")"

ARCHES=("$@")
[ ${#ARCHES[@]} -eq 0 ] && ARCHES=(arm64 amd64)

mkdir -p dist
for arch in "${ARCHES[@]}"; do
    echo "=== Building paraevo for ${arch} ==="
    tag="paraevo-deb:${arch}"
    docker build -f docker/Dockerfile.deb --build-arg HOST_ARCH="${arch}" -t "${tag}" .
    cid="$(docker create "${tag}")"
    docker cp "${cid}:/out/." dist/
    docker rm "${cid}" >/dev/null
done
ls -l dist
