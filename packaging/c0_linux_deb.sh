#!/bin/bash
# Package an existing ARM64 interop build separately from FilpperApp.
set -euo pipefail
cd "$(dirname "$0")/.."
build=${1:-build-c0}
version=${2:?Pass the Debian package version as the second argument}
prefix=/opt/filpper-c0-linux
launch=/usr/share/APPLaunch
grep -qx 'FILPPER_C0_INTEROP:BOOL=ON' "$build/CMakeCache.txt"
grep -qx 'FILPPER_APP_LINUX_FURI:BOOL=ON' "$build/CMakeCache.txt"
grep -qx "CMAKE_INSTALL_PREFIX:PATH=$prefix" "$build/CMakeCache.txt"
readelf -h "$build/filpper" | grep 'Machine:.*AArch64' >/dev/null
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
DESTDIR="$stage" cmake --install "$build" --strip >/dev/null
install -d "$stage/DEBIAN" "$stage$launch/applications" "$stage$launch/share/images" dist
install -m 644 packaging/deb/images/filpperapp.png "$stage$launch/share/images/c0-linux.png"
install -m 644 LICENSE "$stage$prefix/copyright"
cat > "$stage$prefix/run" <<'RUN'
#!/bin/sh
set -eu
export FILPPER_HOME="$HOME/.filpper-linux"
export FILPPER_RESOURCES=/opt/filpper-c0-linux/share/filpperapp/resources
export FILPPER_BT=0 FILPPER_USB_CLI=0
unset FILPPER_SD
exec /opt/filpper-c0-linux/bin/filpper
RUN
chmod 755 "$stage$prefix/run"
cat > "$stage$launch/applications/c0-linux.desktop" <<'DESKTOP'
[Desktop Entry]
Name=C0 Linux
Exec=/opt/filpper-c0-linux/run
Icon=share/images/c0-linux.png
Terminal=false
Type=Application
DESKTOP
cat > "$stage/DEBIAN/control" <<EOF
Package: filpper-c0-linux
Architecture: arm64
Version: $version
Maintainer: FilpperApp developers <noreply@localhost>
Depends: libc6 (>= 2.36), libbsd0, libdbus-1-3, libasound2t64 | libasound2
Description: Native Furi desktop with NFC test tag and receive-only signal meter
EOF
dpkg-deb --root-owner-group --build "$stage" "dist/filpper-c0-linux_${version}_arm64.deb"
