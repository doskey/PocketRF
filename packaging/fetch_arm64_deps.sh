#!/usr/bin/env bash
# Unpack the arm64 libraries FlipperApp links against (dbus-1, alsa) from
# the Ubuntu 24.04 ports archive into a directory usable as FLIPPER_DEPS_ROOT
# for cmake/aarch64-linux-gnu.cmake. Nothing is installed on the host.
# usage: packaging/fetch_arm64_deps.sh <dir>
set -euo pipefail
DEST="$(mkdir -p "${1:?usage: $0 <dir>}" && cd "$1" && pwd)"
MIRROR="${MIRROR:-http://ports.ubuntu.com/ubuntu-ports}"
SUITES="${SUITES:-noble-updates noble}"
PACKAGES="libdbus-1-dev libdbus-1-3 libasound2-dev libasound2t64 libsystemd0"
cd "$DEST"
for suite in $SUITES; do
    [[ -f "Packages-$suite" ]] || curl -fsSL "$MIRROR/dists/$suite/main/binary-arm64/Packages.gz" | gunzip > "Packages-$suite"
done
mkdir -p debs sysroot
for pkg in $PACKAGES; do
    file=""
    for suite in $SUITES; do
        file="$(awk -v p="$pkg" '$1=="Package:"{x=($2==p)} x&&$1=="Filename:"{print $2}' "Packages-$suite" | tail -1)"
        [[ -n "$file" ]] && break
    done
    [[ -n "$file" ]] || { echo "package not found: $pkg" >&2; exit 1; }
    [[ -f "debs/$(basename "$file")" ]] || curl -fsSL -o "debs/$(basename "$file")" "$MIRROR/$file"
    dpkg-deb -x "debs/$(basename "$file")" sysroot
done
echo "FLIPPER_DEPS_ROOT=$DEST/sysroot"
