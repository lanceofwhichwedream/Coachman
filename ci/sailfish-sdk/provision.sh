#!/bin/bash
# Installs ccache and the spec's BuildRequires into a Sailfish SDK build target.
# Runs inside the SDK container: provision.sh <release> <arch> <spec>
set -euxo pipefail
target="SailfishOS-$1-$2"
spec=$3

in_target() { sb2 -t "$target" -m sdk-install -R "$@"; }

requires=$(sb2 -t "$target" rpmspec --query --srpm --requires "$spec" | sed 's/[[:space:]]*$//')
readarray -t requires <<< "$requires"
in_target zypper --non-interactive refresh
in_target zypper --non-interactive install --no-recommends ccache "${requires[@]}"
sudo touch /etc/coachman-sdk-provisioned
