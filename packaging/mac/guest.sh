#!/bin/bash
# Runs only inside the disposable Debian build VM started by build_mac.py.
#   guest.sh <deb version> <git commit>
set -euo pipefail
export LC_ALL=C
[[ $(uname -m) == aarch64 && -f .c0-source-export && ! -e .git ]]
[[ $(cat /var/lib/cloud/data/instance-id) == c0-build ]]
version=$1
commit=$2
[[ $version =~ ^[0-9.]+(\+git[0-9]{14}\.[0-9a-f]+(\.dirty[0-9]{14})?)?$ ]]
[[ $commit =~ ^[0-9a-f]+(-dirty)?$ ]]
out=$PWD/build-c0
mkdir "$out"
step=deps
trap 'if [[ $? != 0 && -f "$out/$step.log" ]]; then
  echo "--- last lines of $step.log"; tail -30 "$out/$step.log" | cut -c1-250; fi' EXIT

echo "     installing Debian build dependencies"
sudo apt-get -o Acquire::Retries=3 update -qq >"$out/deps.log" 2>&1
sudo DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 -y --no-install-recommends install \
    build-essential binutils git cmake ninja-build pkg-config dpkg-dev protobuf-compiler \
    python3-protobuf python3-pil python3-colorlog libasound2-dev libdbus-1-dev libdrm-dev libbsd-dev dbus-daemon \
    >>"$out/deps.log" 2>&1
# Debian's linux-libc-dev leaves out the kernel DRM uapi headers (Ubuntu ships
# them); libdrm-dev has the same files under /usr/include/libdrm.
[[ -e /usr/include/drm/drm.h ]] || sudo ln -sfn libdrm /usr/include/drm
make -s -C upstream/lib/heatshrink heatshrink >>"$out/deps.log" 2>&1
export PATH="$PWD/upstream/lib/heatshrink:$PATH"
# scripts/apply_patches.sh compares upstream with git trees, but this export has
# no .git: record the pinned files (and the heatshrink build) as a throwaway repo.
if [[ ! -e upstream/.git ]]; then
    git -C upstream init -q
    git -C upstream add -A
    git -C upstream -c user.name=build -c user.email=build@localhost commit -qm pinned --no-gpg-sign
fi

step=build
echo "     building the package with packaging/build_deb.sh"
BUILD_DIR="$out/build" DIST="$out/dist" DEB_VERSION="$version" POCKETRF_GIT_COMMIT="$commit" \
    packaging/build_deb.sh >"$out/build.log" 2>&1
deb=$(tail -1 "$out/build.log")
[[ -f $deb ]]
cp "$deb" "$out/result.deb"
[[ $(dpkg-deb -f "$out/result.deb" Version) == "$version" ]]

echo "     building and running the host tests"
cmake --build "$out/build" -j"$(nproc)" >>"$out/build.log" 2>&1
step=tests
ctest --test-dir "$out/build" --output-on-failure >"$out/tests.log" 2>&1
{
    echo "Package pocketrf $version"
    echo "Firmware $(cat .c0-source-export)"
    gcc --version | head -1
    grep -m1 '^gen_apps:' "$out/build.log" || true
    readelf -d "$out/build/pocketrf" | grep NEEDED
    grep -E '^[0-9]+% tests passed' "$out/tests.log"
} >"$out/manifest.txt"

step=install
echo "     installing the package in the VM and starting it headless"
# Install only in this throwaway VM. Never contacts a C0.
sudo DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends install "$out/result.deb" \
    >"$out/install.log" 2>&1
sudo dpkg --verify pocketrf >"$out/dpkg-verify.txt"
test ! -s "$out/dpkg-verify.txt"
python3 -B packaging/mac/verify.py "$out" | tee -a "$out/manifest.txt"
