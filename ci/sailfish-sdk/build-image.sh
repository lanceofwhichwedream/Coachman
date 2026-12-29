#!/bin/bash
# Builds the pre-baked SDK image: build-image.sh <release> <arch> [docker buildx options]
set -euo pipefail
cd "$(dirname "$0")/../.."
release=$1 arch=$2
shift 2
docker buildx build -f ci/sailfish-sdk/Dockerfile \
    --build-arg SFOS_RELEASE="$release" --build-arg ARCH="$arch" "$@" .
