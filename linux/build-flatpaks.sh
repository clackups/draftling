#!/bin/bash
# Build the Flatpak bundles of Draftling for Linux on this machine:
#
#   ./build-flatpaks.sh             x86_64 and aarch64
#   ./build-flatpaks.sh x86_64      only the architectures named
#
# Output: build/dist/draftling_<version>_<arch>.flatpak. The bundle's
# glibc is the Freedesktop runtime's, so unlike the Debian packages it
# needs no old system: it is built here, by `make flatpak`
# (packaging/flatpak/build-flatpak.sh; its state and repository are in
# build/ too). The architecture this machine is not runs under
# qemu-user (binfmt_misc). Needs flatpak, flatpak-builder and qemu
# (install-deps.sh).
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
ARCHES=${*:-x86_64 aarch64}
for a in $ARCHES; do
    case $a in x86_64|aarch64) ;;
        *) echo "build-flatpaks.sh: unknown architecture '$a' (x86_64 aarch64)" >&2; exit 1 ;;
    esac
done

cd "$HERE"
make --no-print-directory flatpak FLATPAK_ARCHES="$ARCHES" DIST=build/dist
