#!/bin/bash
# Builds the RPM into RPMS/ with an SDK image: build-rpm.sh <image> <release> <arch>
# Works with the pre-baked image and with coderus/sailfishos-platform-sdk.
# The compiler cache is kept in .ccache/; scratchbox2 lets the build write only below /home.
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p RPMS .ccache
# The container's user is neither us nor whoever unpacked the cache.
find RPMS .ccache -user "$(id -u)" -exec chmod a+rwX {} +
docker run --rm --privileged \
    -v "$PWD":/workspace:ro -v "$PWD/RPMS":/out -v "$PWD/.ccache":/home/mersdk/ccache \
    -e SFOS_RELEASE="$2" -e ARCH="$3" \
    -e CCACHE_DIR=/home/mersdk/ccache -e CCACHE_MAXSIZE=200M -e CCACHE_COMPILERCHECK=content \
    -e CMAKE_C_COMPILER_LAUNCHER=ccache -e CMAKE_CXX_COMPILER_LAUNCHER=ccache \
    "$1" /bin/bash -c 'set -ex
        target="SailfishOS-${SFOS_RELEASE}-${ARCH}"
        mkdir -p ~/build && tar -C /workspace --exclude=./.ccache --exclude=./RPMS --exclude=./build -cf - . | tar -C ~/build -xf -
        cd ~/build
        [ -e /etc/coachman-sdk-provisioned ] ||
            ci/sailfish-sdk/provision.sh "$SFOS_RELEASE" "$ARCH" rpm/harbour-coachman.spec
        sb2 -t "$target" ccache --zero-stats
        mb2 -t "$target" --no-snapshot=force --no-pull-build-requires build
        sb2 -t "$target" ccache --show-stats
        # Sailfish OS 5.x phones (the Commodore Callback 8020 on 5.3) only carry OpenSSL 3.
        if rpm -qpR RPMS/*.rpm | grep -E "lib(ssl|crypto)\.so\.1"; then
            echo "RPM wants OpenSSL 1.x, which current phones do not carry"; exit 1
        fi
        cp RPMS/*.rpm /out/
        find "$CCACHE_DIR" -user "$(id -u)" -exec chmod a+rwX {} +'
ls -l RPMS
