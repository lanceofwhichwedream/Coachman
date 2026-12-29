#!/bin/bash
# Makes room on a GitHub runner for a large image: free-disk-space.sh <GB wanted>
# Deleting takes over a minute, so it is skipped when there is room already.
set -euo pipefail
free_gb() { df --output=avail -BG / | tail -1 | tr -dc 0-9; }
echo "$(free_gb) GB free, $1 GB wanted"
[ "$(free_gb)" -lt "$1" ] || exit 0
printf '%s\0' /usr/share/dotnet /opt/ghc /opt/hostedtoolcache/CodeQL /usr/local/lib/android/sdk/* |
    xargs -0 -P 8 -n 1 sudo rm -rf
echo "$(free_gb) GB free"
