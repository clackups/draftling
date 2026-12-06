#!/bin/bash
# Build the Debian packages of Draftling for Linux in an Ubuntu 22.04
# podman container, so they need only the glibc of Ubuntu 22.04 (2.34
# or later) whatever this machine runs:
#
#   ./build-debs.sh                 amd64, arm64 and armhf
#   ./build-debs.sh arm64           only the architectures named
#   JOBS=8 ./build-debs.sh          compile jobs (default: every CPU)
#
# Output: build/dist/draftling_<version>_<arch>.deb.
#
# The container (draftling-deb-ubuntu2204, DEB_CONTAINER to change it)
# is created on the first run and reused afterwards; the packages it
# needs are installed once (again when SETUP_VERSION changes). It sees
# this checkout at /src, but its linux/build is build/deb-ubuntu2204
# here, so its objects never mix with a build on this machine, and
# build/dist at /out. Rootless podman: the files it writes belong to
# you. Remove it with `podman rm -f draftling-deb-ubuntu2204`; the
# next run makes a new one.
#
# arm64 and armhf are cross-built (arch.mk), so the machine must be
# amd64; no emulation is involved. Needs podman (install-deps.sh).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
TOP=$(cd "$HERE/.." && pwd)
NAME=${DEB_CONTAINER:-draftling-deb-ubuntu2204}
IMAGE=docker.io/library/ubuntu:22.04
WORK=$HERE/build/deb-ubuntu2204
DIST=$HERE/build/dist
JOBS=${JOBS:-$(nproc)}
# Raise it when the setup below changes: existing containers rerun it.
SETUP_VERSION=1

ARCHES=${*:-amd64 arm64 armhf}
for a in $ARCHES; do
    case $a in amd64|arm64|armhf) ;;
        *) echo "build-debs.sh: unknown architecture '$a' (amd64 arm64 armhf)" >&2; exit 1 ;;
    esac
done
command -v podman >/dev/null ||
    { echo "build-debs.sh: podman is missing (./install-deps.sh)" >&2; exit 1; }
if [ "$(uname -m)" != x86_64 ]; then
    echo "build-debs.sh: the container cross-builds from amd64; this machine is $(uname -m)" >&2
    exit 1
fi

mkdir -p "$WORK" "$DIST"

# A container made for another checkout has the wrong mounts.
if podman container exists "$NAME"; then
    src=$(podman container inspect -f '{{index .Config.Labels "draftling.src"}}' "$NAME")
    if [ "$src" != "$TOP" ]; then
        echo "== container $NAME was made for ${src:-another checkout}: making a new one"
        podman rm -f "$NAME" >/dev/null
    fi
fi
if ! podman container exists "$NAME"; then
    echo "== creating container $NAME ($IMAGE)"
    podman create --name "$NAME" --init \
        --label draftling.src="$TOP" \
        -v "$TOP:/src" -v "$WORK:/src/linux/build" -v "$DIST:/out" \
        -w /src/linux "$IMAGE" sleep infinity >/dev/null
fi
[ "$(podman container inspect -f '{{.State.Running}}' "$NAME")" = true ] ||
    podman start "$NAME" >/dev/null

# Packages: the native build's, and for arm64 / armhf the cross
# compilers and the target libraries (README.md, "Cross-building").
# Ubuntu's archive carries amd64 only and ports the Arm architectures,
# so every apt source names its architectures.
if [ "$(podman exec "$NAME" cat /etc/draftling-setup 2>/dev/null || true)" != "$SETUP_VERSION" ]; then
    echo "== setting up $NAME"
    podman exec -i -e SETUP_VERSION="$SETUP_VERSION" "$NAME" bash -s <<'EOF'
set -euxo pipefail
export DEBIAN_FRONTEND=noninteractive
sed -i -E 's/^deb (https?:)/deb [arch=amd64] \1/' /etc/apt/sources.list
cat > /etc/apt/sources.list.d/ports.list <<'LIST'
deb [arch=arm64,armhf] http://ports.ubuntu.com/ubuntu-ports jammy main restricted universe multiverse
deb [arch=arm64,armhf] http://ports.ubuntu.com/ubuntu-ports jammy-updates main restricted universe multiverse
deb [arch=arm64,armhf] http://ports.ubuntu.com/ubuntu-ports jammy-backports main restricted universe multiverse
deb [arch=arm64,armhf] http://ports.ubuntu.com/ubuntu-ports jammy-security main restricted universe multiverse
LIST
dpkg --add-architecture arm64
dpkg --add-architecture armhf
apt-get update
libs="libssl-dev libffi-dev libxcb1-dev libxcb-xkb-dev libxau-dev libxdmcp-dev"
apt-get install -y --no-install-recommends \
    build-essential git curl ca-certificates python3 pkgconf \
    meson ninja-build libexpat1-dev $libs \
    gcc-aarch64-linux-gnu g++-aarch64-linux-gnu binutils-aarch64-linux-gnu \
    gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf binutils-arm-linux-gnueabihf \
    $(for l in $libs; do echo "$l:arm64 $l:armhf"; done)
echo "$SETUP_VERSION" > /etc/draftling-setup
EOF
fi

version=$(sed -n 's/^set(PROJECT_VER "\(.*\)")/\1/p' "$TOP/firmware/CMakeLists.txt")
for a in $ARCHES; do
    echo "== Debian package $version $a"
    podman exec "$NAME" make --no-print-directory check-host ARCH="$a"
    podman exec "$NAME" make -j"$JOBS" deb ARCH="$a" DIST=/out
done

echo "== packages in $DIST:"
for a in $ARCHES; do
    ls -l "$DIST/draftling_${version}_$a.deb"
done
