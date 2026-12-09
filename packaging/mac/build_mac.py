#!/usr/bin/env python3
"""Build the arm64 PocketRF .deb on an Apple Silicon Mac. No device access.

Exports the current working tree (tracked and untracked, not ignored) plus the
pinned upstream submodules, builds and tests it with packaging/build_deb.sh in
a disposable Debian 12 arm64 VM, installs the package in that VM, runs it
headless, and copies the .deb into dist/.
"""
import datetime
import hashlib
import os
from pathlib import Path
import platform
import re
import shutil
import signal
import socket
import subprocess as sp
import sys
import tempfile
import time

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = Path(os.environ.get('POCKETRF_ROOT', HERE.parent.parent)).resolve()
BASE = 'https://cloud.debian.org/images/cloud/bookworm/latest'
IMAGE = 'debian-12-genericcloud-arm64.qcow2'
CACHE = ROOT/'build-c0-cache'


def run(*args, **kwargs):
    sp.run(args, check=True, **kwargs)


def output(*args, **kwargs):
    return sp.check_output(args, text=True, **kwargs).strip()


def digest(p, algorithm):
    h = hashlib.new(algorithm)
    with p.open('rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def check_host():
    if platform.system() != 'Darwin' or platform.machine() != 'arm64':
        raise RuntimeError('Run from an arm64 terminal on an Apple Silicon Mac.')
    for tool in ('qemu-img', 'qemu-system-aarch64', 'git', 'tar', 'ssh', 'ssh-keygen', 'curl', 'hdiutil'):
        if not shutil.which(tool):
            raise RuntimeError(f'Missing {tool}. Install the Xcode command line tools and brew install qemu.')
    fw = Path(shutil.which('qemu-system-aarch64')).resolve().parent.parent/'share/qemu/edk2-aarch64-code.fd'
    if not fw.is_file():
        raise RuntimeError(f'Missing QEMU UEFI firmware: {fw}')
    return fw


def version():
    """Same scheme as build_deb.sh, plus a build stamp when the tree is dirty."""
    base = re.search(r'set\(POCKETRF_VERSION "([^"]+)"\)', (ROOT/'CMakeLists.txt').read_text())[1]
    sha = output('git', 'rev-parse', '--short=8', 'HEAD')
    date = output('git', 'log', '-1', '--format=%cd', '--date=format-local:%Y%m%d%H%M%S',
                  env=dict(os.environ, TZ='UTC'))
    ver = f'{base}+git{date}.{sha}'
    dirty = output('git', 'status', '--porcelain', '--ignore-submodules=dirty')
    if os.environ.get('RELEASE'):
        # RELEASE=1: plain version for a published release, committed tree only.
        if dirty:
            raise RuntimeError('RELEASE=1 needs a clean tree (commit first).')
        print('Release build, version', base, flush=True)
        return base, sha
    if dirty:
        stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d%H%M%S')
        ver += f'.dirty{stamp}'
        print('Note: building uncommitted changes, version', ver, flush=True)
    return ver, sha + ('-dirty' if dirty else '')


def export(tmp):
    if not (ROOT/'upstream/furi/furi.h').is_file():
        raise RuntimeError('Run git submodule update --init --recursive first.')
    pin = output('git', 'rev-parse', 'HEAD:upstream')
    head = output('git', '-C', 'upstream', 'rev-parse', 'HEAD')
    if head != pin:
        print(f'Warning: upstream is at {head}, the repo pins {pin}; exporting the pinned commit.', flush=True)
    sub = output('git', 'submodule', 'status', '--recursive')
    if any(line.startswith('-') for line in sub.splitlines()):
        raise RuntimeError('Submodules are missing. Run git submodule update --init --recursive.')
    print('1/5  Exporting the working tree and pinned submodules', flush=True)
    src = tmp/'src'
    src.mkdir()
    # Working tree files (tracked and new, not ignored). Submodules are not listed here.
    files = output('git', 'ls-files', '-z', '-co', '--exclude-standard').split('\0')
    for name in filter(None, files):
        p = ROOT/name
        if p.is_dir() and not p.is_symlink():
            continue  # gitlink of a submodule
        if not p.exists() and not p.is_symlink():
            continue  # deleted in the working tree
        (src/name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, src/name, follow_symlinks=False)
    # Upstream: pinned Git objects, not the checkout (CMake patches it in place).
    archive = tmp/'sub.tar'
    # Each line is '<state><sha> <path> ...'; keep the leading state column.
    status = sp.check_output(['git', 'submodule', 'status', '--cached', '--recursive'], text=True)
    for line in status.splitlines():
        sha, path = line[1:].split()[:2]
        if '..' in Path(path).parts:
            raise RuntimeError('Unexpected submodule path')
        folder = src/path
        folder.mkdir(exist_ok=True, parents=True)
        run('git', '-C', path, 'archive', '--format=tar', '-o', archive, sha)
        run('tar', '-xf', archive, '-C', folder)
    (src/'.c0-source-export').write_text(pin + '\n')
    tar = tmp/'src.tar'
    run('tar', '--no-xattrs', '-cf', tar, '-C', src, '.', env=dict(os.environ, COPYFILE_DISABLE='1'))
    return tar


def cloud_image(tmp):
    print('2/5  Checking the Debian arm64 image (SHA-512)', flush=True)
    CACHE.mkdir(exist_ok=True)

    def fetch(name):
        run('curl', '-fLsS', '--retry', '3', '--connect-timeout', '20', '--max-time', '900',
            '--proto', '=https', '--proto-redir', '=https', BASE + '/' + name, '-o', tmp/name)
    fetch('SHA512SUMS')
    expected, = [s.split()[0] for s in (tmp/'SHA512SUMS').read_text().splitlines()
                 if s.split() and s.split()[-1] == IMAGE]
    image = CACHE/IMAGE
    if not image.exists() or digest(image, 'sha512') != expected:
        print('     downloading', IMAGE, flush=True)
        fetch(IMAGE)
        if digest(tmp/IMAGE, 'sha512') != expected:
            raise RuntimeError('Debian image checksum mismatch. Discarding download.')
        shutil.move(str(tmp/IMAGE), str(image))
    # The cached image stays read-only; the guest writes to this throwaway overlay.
    run('qemu-img', 'create', '-q', '-f', 'qcow2', '-F', 'qcow2', '-b', image, tmp/'work.img', '12G')
    return expected


def boot(tmp, fw):
    seed = tmp/'seed'
    seed.mkdir()
    with socket.socket() as sock:
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
    for key in ('client', 'host'):
        run('ssh-keygen', '-q', '-t', 'ed25519', '-C', 'c0-build', '-N', '', '-f', tmp/key)
    key = (tmp/'client.pub').read_text().strip()
    hostpub = (tmp/'host.pub').read_text().strip()
    hostkey = ''.join('    ' + s + '\n' for s in (tmp/'host').read_text().splitlines())
    (tmp/'known_hosts').write_text(f'[127.0.0.1]:{port} {hostpub}\n')
    (seed/'meta-data').write_text('instance-id: c0-build\n')
    (seed/'user-data').write_text(f"""#cloud-config
users:
  - name: build
    shell: /bin/bash
    sudo: ALL=(ALL) NOPASSWD:ALL
    ssh_authorized_keys:
      - {key}
ssh_pwauth: false
ssh_keys:
  ed25519_public: {hostpub}
  ed25519_private: |
{hostkey}""")
    run('hdiutil', 'makehybrid', '-iso', '-joliet', '-default-volume-name', 'cidata',
        '-o', tmp/'seed.iso', seed, stdout=sp.DEVNULL)
    ssh = ['ssh', '-F', '/dev/null', '-T', '-o', 'BatchMode=yes', '-o', 'IdentitiesOnly=yes',
           '-o', 'IdentityAgent=none', '-o', 'ConnectTimeout=3', '-o', 'ServerAliveInterval=15',
           '-o', 'StrictHostKeyChecking=yes', '-o', f'UserKnownHostsFile={tmp}/known_hosts',
           '-i', str(tmp/'client'), '-p', str(port), 'build@127.0.0.1']
    cpus = str(max(2, min(8, os.cpu_count() or 4)))
    vm = sp.Popen(['qemu-system-aarch64', '-machine', 'virt,highmem=on', '-accel', 'hvf',
                   '-cpu', 'host', '-smp', cpus, '-m', '4096', '-bios', fw,
                   '-drive', 'if=virtio,file=work.img,format=qcow2',
                   '-drive', 'if=virtio,file=seed.iso,format=raw,readonly=on',
                   '-device', 'virtio-rng-pci', '-device', 'virtio-net-pci,netdev=net',
                   '-netdev', f'user,id=net,hostfwd=tcp:127.0.0.1:{port}-:22',
                   '-display', 'none', '-serial', 'file:console.log', '-monitor', 'none'],
                  cwd=tmp, stdin=sp.DEVNULL)
    return vm, ssh, cpus


def build(tmp):
    fw = check_host()
    ver, commit = version()
    sources = export(tmp)
    sha = cloud_image(tmp)
    vm, ssh, cpus = boot(tmp, fw)
    print(f'3/5  Starting a disposable Debian VM ({cpus} cores, 4 GiB)', flush=True)
    try:
        deadline = time.monotonic() + 180
        while time.monotonic() < deadline and vm.poll() is None:
            if sp.run([*ssh, 'true'], stderr=sp.DEVNULL).returncode == 0:
                break
            time.sleep(1)
        else:
            raise RuntimeError('VM did not start or SSH host key verification failed. See console.log.')
        print('4/5  Building, testing and installing the package in the VM', flush=True)
        with sources.open('rb') as f:
            run(*ssh, 'mkdir src && tar -xf - -C src', stdin=f)
        run(*ssh, f'cd src && bash packaging/mac/guest.sh {ver} {commit}')
        print('5/5  Copying the package to dist/', flush=True)
        name = f'pocketrf_{ver}_arm64.deb'
        report = output(*ssh, 'cat src/build-c0/manifest.txt')
        expected = output(*ssh, 'sha256sum src/build-c0/result.deb').split()[0]
        with (tmp/name).open('wb') as f:
            run(*ssh, 'cat src/build-c0/result.deb', stdout=f)
        if digest(tmp/name, 'sha256') != expected:
            raise RuntimeError('Package transfer checksum mismatch.')
        with (tmp/'menu.png').open('wb') as f:
            run(*ssh, 'cat src/build-c0/menu.png', stdout=f)
        dest = ROOT/'dist'
        dest.mkdir(exist_ok=True)
        shutil.move(str(tmp/name), str(dest/name))
        shutil.move(str(tmp/'menu.png'), str(dest/(name + '.menu.png')))
        (dest/(name + '.sha256')).write_text(f'{expected}  {name}\n')
        (dest/(name + '.txt')).write_text(f'Debian image SHA512 {sha}\n'
                                          f'Source tar SHA256 {digest(sources, "sha256")}\n{report}\n')
        print(f'Built {dest/name}\nSHA256 {expected}', flush=True)
    finally:
        if vm.poll() is None:
            vm.terminate()
            try:
                vm.wait(timeout=12)
            except sp.TimeoutExpired:
                vm.kill()
                vm.wait()


def main():
    if not (ROOT/'CMakeLists.txt').is_file() or not (ROOT/'packaging/build_deb.sh').is_file():
        sys.exit(f'{ROOT} is not a PocketRF checkout. Set POCKETRF_ROOT.')
    os.chdir(ROOT)

    def interrupt(signum, frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, interrupt)
    try:
        with tempfile.TemporaryDirectory(dir='/private/tmp', prefix='c0-build.') as d:
            build(Path(d))
    except (RuntimeError, OSError, sp.CalledProcessError) as e:
        sys.exit('Build failed: ' + str(e))


if __name__ == '__main__':
    main()
