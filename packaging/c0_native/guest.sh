#!/bin/bash
# Called only in the disposable Debian build guest by build_mac.py.
set -euo pipefail
export LC_ALL=C
[[ $(uname -m) == aarch64 && -f .c0-source-export && ! -e upstream/.git ]]
[[ $(cat /var/lib/cloud/data/instance-id) == c0-build ]]
version=$1
[[ $version =~ ^0\.1\.0\+linux\.[0-9]{14}\.[0-9a-f]+\.c0$ ]]
out=build-c0
mkdir "$out"
trap 'if [[ $? != 0 ]]; then for f in deps config compile; do
  [[ ! -f "$out/$f.log" ]] || tail -18 "$out/$f.log" | cut -c1-250
done; fi' EXIT

echo "  Installing Debian build dependencies"
sudo apt-get -o Acquire::Retries=3 update -qq >"$out/deps.log" 2>&1
sudo DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 -y --no-install-recommends install \
    build-essential binutils git cmake ninja-build pkg-config dpkg-dev protobuf-compiler \
    python3-protobuf python3-pil python3-colorlog libasound2-dev libdbus-1-dev \
    libdrm-dev libbsd-dev dbus-daemon >>"$out/deps.log" 2>&1
make -s -C upstream/lib/heatshrink heatshrink >>"$out/deps.log" 2>&1
export PATH="$PWD/upstream/lib/heatshrink:$PATH"
cmake -G Ninja -B "$out" -DFILPPER_APP_LINUX_FURI=ON -DFILPPER_DEBUG=ON \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr >"$out/config.log" 2>&1
grep '^gen_apps:' "$out/config.log"
echo "  Compiling main executable, resources, built-in plugins and tests"
cmake --build "$out" -j4 >"$out/compile.log" 2>&1
readelf -h "$out/filpper" | grep 'Machine:.*AArch64'
readelf -d "$out/filpper" >"$out/link.txt"
if grep -q libSDL2 "$out/link.txt"; then echo "Unexpected SDL dependency" >&2; exit 1; fi
{
    echo "Package filpperapp $version"
    gcc --version | head -1
    grep '^gen_apps:' "$out/config.log"
    python3 -B packaging/c0_native/verify.py audit
    grep NEEDED "$out/link.txt"
} >"$out/manifest.txt"
ctest --test-dir "$out" --output-on-failure | tee -a "$out/manifest.txt"

stage="$PWD/$out/stage"
launch="$stage/usr/share/APPLaunch"
DESTDIR="$stage" cmake --install "$out" --strip >/dev/null
mkdir -p "$launch/bin" "$launch/applications" "$launch/share/images" \
    "$stage/DEBIAN" "$stage/usr/share/doc/filpperapp" "$stage/etc/sudoers.d"
mv "$stage/usr/bin/filpper" "$launch/bin/FilpperApp"
ln -s ../share/APPLaunch/bin/FilpperApp "$stage/usr/bin/filpper"
sed 's/^Name=.*/Name=FilpperApp Linux/' packaging/deb/filpperapp.desktop \
    > "$launch/applications/filpperapp.desktop"
install -m644 packaging/deb/images/filpperapp.png "$launch/share/images/filpperapp.png"
install -m440 packaging/deb/filpperapp.sudoers "$stage/etc/sudoers.d/filpperapp"
/usr/sbin/visudo -c -f "$stage/etc/sudoers.d/filpperapp"
install -m644 LICENSE "$stage/usr/share/doc/filpperapp/copyright"
install -m644 "$out/manifest.txt" "$stage/usr/share/doc/filpperapp/c0-build.txt"
cat > "$stage/DEBIAN/control" <<EOF
Package: filpperapp
Architecture: arm64
Version: $version
Maintainer: FilpperApp developers <noreply@localhost>
Depends: libc6 (>= 2.36), libbsd0, libdbus-1-3, libasound2t64 | libasound2, sudo
Description: C0 Linux native Furi with selected official Flipper applications
 Public NFC tags, receive-only Sub-GHz, desktop and built-in plugins.
EOF
dpkg-deb --root-owner-group --build "$stage" "$out/result.deb"
# Install only inside this temporary guest. Never contact a C0.
sudo dpkg -i "$out/result.deb"
sudo dpkg --verify filpperapp >"$out/dpkg-verify.txt"
test ! -s "$out/dpkg-verify.txt"
python3 -B packaging/c0_native/verify.py installed | tee -a "$out/manifest.txt"
