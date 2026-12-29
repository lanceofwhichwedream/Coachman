# The Sailfish SDK cut down to one build target, with what Coachman's RPM build needs
# already installed. .github/workflows/sdk-image.yml publishes it; build.yml uses it.
# Build it from the repository root:
#   docker build -f ci/sailfish-sdk/Dockerfile --build-arg SFOS_RELEASE=5.2.0.15 --build-arg ARCH=aarch64 .
ARG SFOS_RELEASE=5.2.0.15
FROM coderus/sailfishos-platform-sdk:${SFOS_RELEASE} AS sdk
ARG SFOS_RELEASE
ARG ARCH
# mb2 --no-snapshot builds in the target itself, so its ".default" copy can go too.
# USER rather than sudo, which cannot read the shadow file on GitHub's runners.
USER root
RUN set -eux; \
    keep="SailfishOS-${SFOS_RELEASE}-${ARCH}"; \
    test -d "/srv/mer/targets/$keep"; \
    for target in /srv/mer/targets/*; do \
        name=$(basename "$target"); \
        [ "$name" = "$keep" ] || rm -rf "$target" "/home/mersdk/.scratchbox2/$name"; \
    done; \
    echo "DEFAULT_TARGET=$keep" > /home/mersdk/.scratchbox2/config
USER mersdk
# Not in /tmp: scratchbox2 shows the target its own.
COPY ci/sailfish-sdk/provision.sh rpm/harbour-coachman.spec /home/mersdk/coachman/
RUN set -eux; \
    /home/mersdk/coachman/provision.sh "$SFOS_RELEASE" "$ARCH" /home/mersdk/coachman/harbour-coachman.spec
USER root
RUN rm -rf /home/mersdk/coachman /var/cache/zypp/* /srv/mer/targets/*/var/cache/zypp/* /home/.zypp-cache/*; \
    touch /etc/coachman-sdk-provisioned

# Deleting files in a layer does not shrink the ones below it; copying the result does.
FROM scratch
COPY --from=sdk / /
USER mersdk
WORKDIR /home/mersdk
