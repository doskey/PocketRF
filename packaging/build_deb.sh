#!/usr/bin/env bash
# Build the PocketRF .deb for CardputerZero (APPLaunch layout).
#
#   packaging/build_deb.sh                 # native build (on the device or any Linux)
#   ARCH=arm64 packaging/build_deb.sh      # cross build from x86_64
#   STORE=1 RELEASE=1 ARCH=arm64 packaging/build_deb.sh   # C0 app store build (runs as pi)
#
# Cross builds need gcc-aarch64-linux-gnu and the target libraries, either
# CARDPUTER_SYSROOT=<BSP sysroot> or POCKETRF_DEPS_ROOT=<dir> (made by
# packaging/fetch_arm64_deps.sh; fetched automatically when neither is set).
set -euo pipefail
export LC_ALL=C

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERE="$ROOT/packaging"
# Earlier names: "filpperapp", then "flipperapp"; Conflicts/Replaces below swap them out.
PACKAGE=pocketrf
BIN_NAME=PocketRF
HOST_ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
ARCH="${ARCH:-$HOST_ARCH}"
BUILD_DIR="${BUILD_DIR:-$ROOT/build-deb-$ARCH}"
STAGE="${STAGE:-$BUILD_DIR/deb-root}"
DIST="${DIST:-$ROOT/dist}"
MAINTAINER="${MAINTAINER:-PocketRF developers <noreply@localhost>}"
READELF=readelf

args=(-S "$ROOT" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DPOCKETRF_DEBUG=OFF)
[[ -z "${POCKETRF_GIT_COMMIT:-}" ]] || args+=(-DPOCKETRF_GIT_COMMIT="$POCKETRF_GIT_COMMIT")
command -v ninja >/dev/null && args+=(-G Ninja)
if [[ "$ARCH" != "$HOST_ARCH" ]]; then
    [[ "$ARCH" == arm64 ]] || { echo "only arm64 cross builds are supported" >&2; exit 1; }
    args+=(-DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/aarch64-linux-gnu.cmake")
    if [[ -n "${CARDPUTER_SYSROOT:-}" ]]; then
        args+=(-DCMAKE_SYSROOT="$CARDPUTER_SYSROOT")
    else
        if [[ -z "${POCKETRF_DEPS_ROOT:-}" ]]; then
            "$HERE/fetch_arm64_deps.sh" "$ROOT/build-deps-arm64" >/dev/null
            POCKETRF_DEPS_ROOT="$ROOT/build-deps-arm64/sysroot"
        fi
        args+=(-DPOCKETRF_DEPS_ROOT="$POCKETRF_DEPS_ROOT")
    fi
    READELF=aarch64-linux-gnu-readelf
fi

cmake "${args[@]}"
cmake --build "$BUILD_DIR" --target pocketrf pocketrf_resources -j"$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

EXE="$BUILD_DIR/pocketrf"
machine="$($READELF -h "$EXE" | awk -F: '/Machine:/ {gsub(/^[ \t]+/, "", $2); print $2; exit}')"
case "$ARCH:$machine" in
    arm64:AArch64|amd64:*X86-64*) ;;
    *) echo "executable is $machine, expected $ARCH" >&2; exit 1 ;;
esac
if $READELF -d "$EXE" | grep -q libSDL2; then
    echo "SDL must not be linked into a device package (unset DISPLAY / remove libsdl2-dev)" >&2
    exit 1
fi

VERSION="$(sed -n 's/^set(POCKETRF_VERSION "\(.*\)")/\1/p' "$ROOT/CMakeLists.txt")"
# Test builds get a later Version each time so "apt install ./x.deb" upgrades;
# RELEASE=1 keeps the plain version.
# DEB_VERSION and POCKETRF_GIT_COMMIT may be preset (packaging/mac exports the
# tree without .git).
DEB_VERSION="${DEB_VERSION:-$VERSION}"
if [ -z "${RELEASE:-}" ] && [ "$DEB_VERSION" = "$VERSION" ] && SHA="$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null)"; then
    DEB_VERSION="$VERSION+git$(git -C "$ROOT" log -1 --format=%cd --date=format-local:%Y%m%d%H%M%S).$SHA"
fi
rm -rf "$STAGE"
DESTDIR="$STAGE" cmake --install "$BUILD_DIR" >/dev/null
# APPLaunch layout: binary, .desktop entry and icon under /usr/share/APPLaunch
mkdir -p "$STAGE/DEBIAN" "$STAGE/usr/share/APPLaunch/bin" "$STAGE/usr/share/APPLaunch/applications" \
    "$STAGE/usr/share/APPLaunch/share/images" "$STAGE/usr/share/$PACKAGE" "$STAGE/usr/share/doc/$PACKAGE"
mv "$STAGE/usr/bin/pocketrf" "$STAGE/usr/share/APPLaunch/bin/$BIN_NAME"
ln -s "../share/APPLaunch/bin/$BIN_NAME" "$STAGE/usr/bin/pocketrf"
${STRIP:-$( [[ "$ARCH" == arm64 && "$HOST_ARCH" != arm64 ]] && echo aarch64-linux-gnu-strip || echo strip)} \
    "$STAGE/usr/share/APPLaunch/bin/$BIN_NAME"
install -m 644 "$HERE/deb/pocketrf.desktop" "$STAGE/usr/share/APPLaunch/applications/pocketrf.desktop"
if [ -n "${STORE:-}" ]; then
    # App store build: no sudoers rule and no maintainer scripts (the store
    # refuses both); APPLaunch starts PocketRF as its own user (pi), whose
    # groups cover SPI, GPIO, I2C, IR, display, input, audio and Bluetooth.
    sed -i 's|^Exec=.*|Exec=/usr/share/APPLaunch/bin/'"$BIN_NAME"'|' \
        "$STAGE/usr/share/APPLaunch/applications/pocketrf.desktop"
fi
install -m 644 "$HERE/deb/images/pocketrf.png" "$STAGE/usr/share/APPLaunch/share/images/pocketrf.png"
# The sudoers rule ships outside /etc (app stores accept only package-named
# files there); postinst copies it to /etc/sudoers.d/pocketrf, postrm removes it.
if [ -z "${STORE:-}" ]; then
    install -m 644 "$HERE/deb/pocketrf.sudoers" "$STAGE/usr/share/$PACKAGE/pocketrf.sudoers"
    install -m 755 "$HERE/deb/postinst" "$STAGE/DEBIAN/postinst"
    install -m 755 "$HERE/deb/postrm" "$STAGE/DEBIAN/postrm"
fi
install -m 644 "$ROOT/LICENSE" "$STAGE/usr/share/doc/$PACKAGE/copyright"
install -m 644 "$ROOT/README.md" "$STAGE/usr/share/doc/$PACKAGE/README.md"
install -m 644 "$ROOT/README.zh-CN.md" "$STAGE/usr/share/doc/$PACKAGE/README.zh-CN.md"
install -m 644 "$ROOT/NOTICE" "$STAGE/usr/share/doc/$PACKAGE/NOTICE"

asound="libasound2t64 | libasound2"
depends="libc6, libdbus-1-3, $asound"
[ -n "${STORE:-}" ] || depends="$depends, sudo"
# Built against glibc < 2.38, strlcpy comes from libbsd.
if $READELF -d "$EXE" | grep -q 'NEEDED.*libbsd\.so'; then depends="$depends, libbsd0"; fi
cat > "$STAGE/DEBIAN/control" <<CONTROL
Package: $PACKAGE
Version: $DEB_VERSION
Section: utils
Priority: optional
Architecture: $ARCH
Maintainer: $MAINTAINER
Depends: $depends
Recommends: bluez, raspi-utils-dt
Conflicts: filpperapp, flipperapp
Replaces: filpperapp, flipperapp
Provides: filpperapp, flipperapp
Installed-Size: $(du -sk "$STAGE/usr" | awk '{print $1}')
Description: Flipper Zero firmware apps for M5Stack CardputerZero
 Sub-GHz (Cap CC1101), NFC (Cap ST25R3916), infrared, iButton, BadUSB, U2F,
 GPIO, Bluetooth remote and the mobile app link, JavaScript and the rest of
 the official Flipper Zero firmware apps, in one APPLaunch app.
 Unofficial port, not affiliated with Flipper Devices Inc.
CONTROL

mkdir -p "$DIST"
DEB="$DIST/${PACKAGE}_${VERSION}_${ARCH}.deb"
dpkg-deb --build --root-owner-group "$STAGE" "$DEB" >/dev/null
echo "$DEB"
