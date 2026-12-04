#!/usr/bin/env python3
"""Build the C0 native official UI package on Apple Silicon. No device access."""
import datetime
import hashlib
import os
from pathlib import Path
import platform
import shutil
import signal
import socket
import subprocess as sp
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from profile import PIN

ROOT = Path(__file__).resolve().parents[2]
BASE = 'https://cloud.debian.org/images/cloud/bookworm/latest'
IMAGE = 'debian-12-genericcloud-arm64.qcow2'


def run(*args, **kwargs):
    sp.run(args, check=True, **kwargs)


def output(*args):
    return sp.check_output(args, text=True).strip()


def digest(p, algorithm):
    h = hashlib.new(algorithm)
    with p.open('rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def prepare(tmp):
    if platform.system() != 'Darwin' or platform.machine() != 'arm64':
        raise RuntimeError('Run from an arm64 terminal on an Apple Silicon Mac.')
    for tool in ('qemu-img','qemu-system-aarch64','git','tar','ssh','ssh-keygen','curl','hdiutil'):
        if not shutil.which(tool):
            raise RuntimeError(f'Missing {tool}. Install Apple command-line tools and brew install qemu.')
    fw = Path(shutil.which('qemu-system-aarch64')).resolve().parent.parent/'share/qemu/edk2-aarch64-code.fd'
    if not fw.is_file():
        raise RuntimeError(f'Missing QEMU UEFI firmware: {fw}')
    if not (ROOT/'upstream/.git').exists():
        raise RuntimeError('Run git submodule update --init --recursive first.')
    if output('git','-C','upstream','rev-parse','HEAD') != PIN:
        raise RuntimeError('Unexpected upstream commit. The app profile is pinned to F0 1.5.1.')
    sub = sp.check_output(['git','submodule','status','--recursive'], text=True)
    if any(not line.startswith(' ') for line in sub.splitlines()):
        raise RuntimeError('Submodules are missing or differ from the pinned revisions.')
    rev = output('git','rev-parse','--short=8','HEAD')
    print('1/5  Exporting current sources and applying the C0 app profile', flush=True)
    src = tmp/'src'
    src.mkdir()
    for item in ('CMakeLists.txt','LICENSE','cmake','scripts','platform','patches','targets',
                 'tests','packaging'):
        p = ROOT/item
        if p.is_dir():
            shutil.copytree(p, src/item, symlinks=True,
                            ignore=shutil.ignore_patterns('.git','__pycache__','.DS_Store'))
        else:
            shutil.copy2(p, src/item)
    # CMake in the real checkout may have applied patches already. Always
    # export pinned Git objects, including each nested submodule separately.
    for line in sub.splitlines():
        sha, path = line.split()[:2]
        if path != 'upstream' and not path.startswith('upstream/'):
            continue
        if '..' in Path(path).parts:
            raise RuntimeError('Unexpected submodule path')
        folder = src/path
        folder.mkdir(exist_ok=True, parents=True)
        archive = tmp/'sub.tar'
        run('git','-C',path,'archive','--format=tar','-o',archive,sha)
        run('tar','-xf',archive,'-C',folder)
    run('bash','scripts/apply_patches.sh',cwd=src,stdout=sp.DEVNULL)
    (src/'.c0-source-export').write_text(PIN)
    run(sys.executable,'-B','packaging/c0_native/profile.py',cwd=src)
    p = src/'targets/cp0/inc/version.inc.h.in'
    p.write_text(p.read_text().replace('@FILPPER_GIT_COMMIT@',rev+'+c0')
                 .replace('@FILPPER_GIT_BRANCH@','c0-native-official')
                 .replace('BUILD_DIRTY     0','BUILD_DIRTY     1'))
    tar = tmp/'src.tar'
    run('tar','--no-xattrs','-cf',tar,'-C',src,'.',env=dict(os.environ,COPYFILE_DISABLE='1'))
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d%H%M%S')
    return fw, tar, f'0.1.0+linux.{stamp}.{rev}.c0'


def cloud_image(tmp):
    print('2/5  Checking Debian arm64 image and SHA-512', flush=True)
    cache = ROOT/'build-c0-cache'
    cache.mkdir(exist_ok=True)
    def fetch(name):
        run('curl','-fLsS','--retry','3','--connect-timeout','20','--max-time','900',
            '--proto','=https','--proto-redir','=https',BASE+'/'+name,'-o',tmp/name)
    fetch('SHA512SUMS')
    expected, = [s.split()[0] for s in (tmp/'SHA512SUMS').read_text().splitlines()
                 if s.split() and s.split()[-1] == IMAGE]
    image = cache/IMAGE
    if not image.exists() or digest(image,'sha512') != expected:
        fetch(IMAGE)
        if digest(tmp/IMAGE,'sha512') != expected:
            raise RuntimeError('Debian image checksum mismatch. Discarding download.')
        shutil.move(str(tmp/IMAGE), str(image))
    # Backing image stays read-only. All guest writes go into this temporary disk.
    run('qemu-img','create','-f','qcow2','-F','qcow2','-b',image,tmp/'work.img','8G')
    return expected


def boot(tmp, fw):
    seed = tmp/'seed'
    seed.mkdir()
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0))
        port = sock.getsockname()[1]
    for key in ('client','host'):
        run('ssh-keygen','-q','-t','ed25519','-C','c0-build','-N','','-f',tmp/key)
    key = (tmp/'client.pub').read_text().strip()
    hostpub = (tmp/'host.pub').read_text().strip()
    hostkey = ''.join('    '+s+'\n' for s in (tmp/'host').read_text().splitlines())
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
    run('hdiutil','makehybrid','-iso','-joliet','-default-volume-name','cidata',
        '-o',tmp/'seed.iso',seed,stdout=sp.DEVNULL)
    ssh = ['ssh','-F','/dev/null','-T','-o','BatchMode=yes','-o','IdentitiesOnly=yes',
           '-o','IdentityAgent=none','-o','ConnectTimeout=3','-o','ServerAliveInterval=15',
           '-o','StrictHostKeyChecking=yes','-o',f'UserKnownHostsFile={tmp}/known_hosts',
           '-i',str(tmp/'client'),'-p',str(port),'build@127.0.0.1']
    vm = sp.Popen(['qemu-system-aarch64','-machine','virt,highmem=on','-accel','hvf',
                   '-cpu','host','-smp','4','-m','4096','-bios',fw,
                   '-drive','if=virtio,file=work.img,format=qcow2',
                   '-drive','if=virtio,file=seed.iso,format=raw,readonly=on',
                   '-device','virtio-rng-pci','-device','virtio-net-pci,netdev=net',
                   '-netdev',f'user,id=net,hostfwd=tcp:127.0.0.1:{port}-:22',
                   '-display','none','-serial','file:console.log','-monitor','none'],
                  cwd=tmp,stdin=sp.DEVNULL)
    return vm, ssh


def build(tmp):
    fw, sources, version = prepare(tmp)
    sha = cloud_image(tmp)
    print('3/5  Starting disposable Linux VM (4 cores, 4 GiB)', flush=True)
    vm, ssh = boot(tmp,fw)
    try:
        deadline = time.monotonic()+150
        while time.monotonic()<deadline and vm.poll() is None:
            if sp.run([*ssh,'true'],stderr=sp.DEVNULL).returncode == 0:
                break
            time.sleep(1)
        else:
            raise RuntimeError('VM did not start or SSH host key verification failed.')
        print('4/5  Building and testing the native application', flush=True)
        with sources.open('rb') as f:
            run(*ssh,'mkdir src && tar -xf - -C src',stdin=f)
        run(*ssh,f'cd src && bash packaging/c0_native/guest.sh {version}')
        print('5/5  Verifying and copying package to dist/', flush=True)
        name = f'filpperapp_{version}_arm64.deb'
        report = output(*ssh,'cat src/build-c0/manifest.txt')
        expected = output(*ssh,'sha256sum src/build-c0/result.deb').split()[0]
        with (tmp/name).open('wb') as f:
            run(*ssh,'cat src/build-c0/result.deb',stdout=f)
        if digest(tmp/name,'sha256') != expected:
            raise RuntimeError('Package transfer checksum mismatch.')
        with (tmp/'menu.png').open('wb') as f:
            run(*ssh,'cat src/build-c0/menu.png',stdout=f)
        dest = ROOT/'dist'
        dest.mkdir(exist_ok=True)
        shutil.move(str(tmp/name), str(dest/name))
        shutil.move(str(tmp/'menu.png'), str(dest/(name+'.menu.png')))
        (dest/(name+'.sha256')).write_text(f'{expected}  {name}\n')
        (dest/(name+'.txt')).write_text(f'Debian image SHA512 {sha}\n'
            f'Staged source tar SHA256 {digest(sources,"sha256")}\n{report}\n')
        print(f'Built {dest/name}\nSHA256 {expected}',flush=True)
    finally:
        if vm.poll() is None:
            vm.terminate()
            try:
                vm.wait(timeout=12)
            except sp.TimeoutExpired:
                vm.kill()
                vm.wait()


if __name__ == '__main__':
    os.chdir(ROOT)
    def interrupt(signum, frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, interrupt)
    try:
        with tempfile.TemporaryDirectory(dir='/private/tmp', prefix='c0-build.') as d:
            build(Path(d))
    except (RuntimeError, OSError, sp.CalledProcessError) as e:
        sys.exit('Build failed: '+str(e))
