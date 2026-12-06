#!/bin/bash
# Install what the Linux builds need on this Debian / Ubuntu machine:
#
#   ./install-deps.sh
#
# - the packages of a native build (make, make deb; README.md, "Build
#   requirements"),
# - podman, for build-debs.sh (the Debian packages are built in an
#   Ubuntu 22.04 container, for its older glibc), and the Ubuntu 22.04
#   image,
# - flatpak, flatpak-builder and qemu-user with binfmt_misc entries
#   (the aarch64 Flatpak is built under emulation), for
#   build-flatpaks.sh,
# - the Freedesktop SDK and runtime of the Flatpak manifest, for
#   x86_64 and aarch64, per user from Flathub.
#
# Run it as your own user: apt goes through sudo, the flatpaks are
# installed per user (as build-flatpak.sh installs them).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
MANIFEST=$HERE/packaging/flatpak/art.draftling.Draftling.yml
IMAGE=docker.io/library/ubuntu:22.04

if [ "$(id -u)" -eq 0 ]; then
    echo "install-deps.sh: run it as your own user (it uses sudo for apt)" >&2
    exit 1
fi
command -v apt-get >/dev/null ||
    { echo "install-deps.sh: needs a Debian / Ubuntu system (apt-get)" >&2; exit 1; }

avail() { apt-cache show "$1" >/dev/null 2>&1; }

echo "== apt packages"
sudo apt-get update
PKGS=(build-essential git curl python3 pkgconf ca-certificates
      libssl-dev zlib1g-dev libzstd-dev meson ninja-build libexpat1-dev
      libffi-dev libxcb1-dev libxcb-xkb-dev libxau-dev libxdmcp-dev
      podman uidmap
      flatpak flatpak-builder)
# OpenSSL's static link needs it where it is packaged (README.md).
avail libjitterentropy3-dev && PKGS+=(libjitterentropy3-dev)
# qemu-user with binfmt_misc entries that have the F flag:
# qemu-user-binfmt on Debian 13 / Ubuntu 25.04 and later, before
# that qemu-user-static.
if avail qemu-user-binfmt; then
    PKGS+=(qemu-user-binfmt)
elif avail qemu-user-static; then
    PKGS+=(qemu-user-static)
else
    echo "install-deps.sh: no qemu-user-binfmt or qemu-user-static package" >&2
    exit 1
fi
sudo apt-get install -y "${PKGS[@]}"

# Rootless podman maps the container's users onto subordinate ids.
user=$(id -un)
if ! grep -q "^$user:" /etc/subuid || ! grep -q "^$user:" /etc/subgid; then
    echo "== subordinate uids / gids for $user (rootless podman)"
    sudo usermod --add-subuids 100000-165535 --add-subgids 100000-165535 "$user"
    podman system migrate
fi

echo "== podman image $IMAGE"
podman pull "$IMAGE"

echo "== flatpaks"
rv=$(sed -n "s/^runtime-version: *'\{0,1\}\([^']*\)'\{0,1\} *$/\1/p" "$MANIFEST")
[ -n "$rv" ] || { echo "install-deps.sh: no runtime-version in $MANIFEST" >&2; exit 1; }
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo
for arch in x86_64 aarch64; do
    flatpak install --user -y --noninteractive --arch="$arch" flathub \
        "org.freedesktop.Sdk//$rv" "org.freedesktop.Platform//$rv"
done

# The aarch64 Flatpak build runs the SDK's programs under qemu.
entry=/proc/sys/fs/binfmt_misc/qemu-aarch64
if [ "$(uname -m)" != aarch64 ]; then
    if grep -q '^enabled' "$entry" 2>/dev/null && grep -q '^flags:.*F' "$entry"; then
        echo "== qemu-aarch64 binfmt_misc entry: enabled, F flag set"
    else
        echo "warning: $entry is missing, disabled or lacks the F flag;" >&2
        echo "  the aarch64 Flatpak will not build (try: sudo systemctl restart systemd-binfmt)" >&2
    fi
fi

echo "Done. Debian packages: ./build-debs.sh; Flatpaks: ./build-flatpaks.sh"
