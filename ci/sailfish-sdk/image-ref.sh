#!/bin/bash
# Prints the name of the pre-baked SDK image: image-ref.sh <owner> <release> <arch>
# The tag covers everything the image is made from, so a changed BuildRequires or
# Dockerfile never meets a stale image.
set -euo pipefail
cd "$(dirname "$0")/../.."
inputs=$({ cat ci/sailfish-sdk/Dockerfile ci/sailfish-sdk/provision.sh
           grep '^BuildRequires:' rpm/harbour-coachman.spec; } | sha256sum | cut -c1-12)
echo "ghcr.io/${1,,}/coachman-sfos-sdk:$2-$3-$inputs"
