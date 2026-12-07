#!/usr/bin/env python3
"""Install a PocketRF arm64 .deb from build_mac.py on a C0 over USB ADB."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys

ROOT = Path(os.environ.get('POCKETRF_ROOT', Path(__file__).resolve().parent.parent.parent)).resolve()
PATTERN = re.compile(r'pocketrf_([0-9][A-Za-z0-9.+~-]*)_arm64\.deb')
PREFIX = '/tmp/pocketrf-install.'


def run(*args, timeout=45):
    proc = subprocess.run(args, capture_output=True, text=True, timeout=timeout)
    if proc.returncode:
        raise RuntimeError((proc.stdout + proc.stderr).strip() or f'{args[0]} 退出码 {proc.returncode}')
    return proc.stdout.strip()


def package(path):
    if path is None:
        files = [p for p in (ROOT/'dist').glob('pocketrf_*_arm64.deb')
                 if p.is_file() and PATTERN.fullmatch(p.name) and p.with_suffix('.deb.sha256').is_file()]
        if not files:
            raise RuntimeError('dist 里没有带 .sha256 的 pocketrf 包，请先运行 packaging/mac/build_mac.py。')
        path = max(files, key=lambda p: p.stat().st_mtime)
    path = path.expanduser().resolve(strict=True)
    info = PATTERN.fullmatch(path.name)
    if not info:
        raise RuntimeError('请选择原文件名的 pocketrf_<版本>_arm64.deb。')
    checksum = path.with_suffix('.deb.sha256').read_text().strip()
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1 << 20), b''):
            h.update(block)
    if checksum != f'{h.hexdigest()}  {path.name}':
        raise RuntimeError('安装包与 .deb.sha256 校验文件不符，已停止。')
    return path, info[1], h.hexdigest()


def find_adb(explicit):
    if explicit:
        return os.path.expanduser(explicit)
    if shutil.which('adb'):
        return shutil.which('adb')
    for sdk in (os.getenv('ANDROID_HOME'), os.getenv('ANDROID_SDK_ROOT'), '~/Library/Android/sdk'):
        if sdk:
            path = Path(sdk).expanduser()/'platform-tools/adb'
            if path.is_file():
                return str(path)
    # A Google-signed adb may be kept in the ignored cache folder.
    path = ROOT/'build-c0-cache/adb'
    if path.is_file():
        path = path.resolve()
        run('/usr/bin/codesign', '--verify', '--strict',
            '-R=anchor apple generic and certificate leaf[subject.OU] = "EQHXZ8M8AV"', str(path))
        return str(path)
    raise RuntimeError('找不到 adb。请 brew install android-platform-tools，或用 --adb 指定路径。')


def choose_device(adb, serial):
    lines = run(adb, 'devices', '-l').splitlines()[1:]
    devices = [s.split() for s in lines if s.strip()]
    matches = [d for d in devices if (d[0] == serial if serial else d[0].startswith('CardputerZero-'))]
    if len(matches) != 1:
        found = ', '.join(d[0] for d in devices) or '无'
        raise RuntimeError(f'请通过 USB 连接一台 C0 并开启 ADB，多台设备用 -s 指定。检测到 {found}。')
    device = matches[0]
    if device[1] != 'device' or not any(s.startswith('usb:') for s in device[2:]):
        raise RuntimeError(f'C0 不是已授权的 USB 连接，状态为 {device[1]}。')
    return [adb, '-s', device[0]]


def shell(device, script, *args, timeout=45):
    # adb shell joins arguments on the remote side, so send one quoted command.
    cmd = shlex.join(['bash', '-c',
        'set -euo pipefail\nexport LC_ALL=C TMPDIR=/tmp\numask 077\n' + script +
        "\nprintf '\\nC0_COMMAND_OK\\n'\n", 'installer', *args])
    out = run(*device, 'shell', '-T', cmd, timeout=timeout)
    if out.splitlines()[-1:] != ['C0_COMMAND_OK']:
        raise RuntimeError('C0 未返回完成标记，请检查连接后重新执行 --dry-run。')
    return out[:-len('C0_COMMAND_OK')].strip()


DEVICE = r'''
[[ $(uname -m) == aarch64 && $(dpkg --print-architecture) == arm64 &&
   $(tr -d '\0' </proc/device-tree/model) == "Raspberry Pi Compute Module 0 "* &&
   -d /usr/share/APPLaunch/applications ]] || { echo "设备不是受支持的 ARM64 C0"; exit 1; }
[[ $(id -u) == 0 ]] || { echo "C0 的 ADB shell 没有 root 权限，脚本不会提权"; exit 1; }
for tool in apt-get dpkg-deb pgrep sha256sum tar; do command -v "$tool" >/dev/null; done
'''

# Run again right before installing.
CHECK = r'''
cd "$1"
version="$2"
echo "$3  new.deb" | sha256sum -c - >/dev/null
[[ $(dpkg-deb -f new.deb Package) == pocketrf &&
   $(dpkg-deb -f new.deb Architecture) == arm64 &&
   $(dpkg-deb -f new.deb Version) == "$version" ]] || { echo "包名、架构或版本不符"; exit 1; }
control=$(dpkg-deb --ctrl-tarfile new.deb | tar tf - | sort)
# Only the sudoers postinst/postrm of this source tree (packaging/deb) may run.
ctrl() { dpkg-deb --ctrl-tarfile new.deb | tar -xOf - "./$1" | sha256sum | cut -d' ' -f1; }
[[ "$control" == $'./\n./control' ||
   ( "$control" == $'./\n./control\n./postinst\n./postrm' &&
     $(ctrl postinst) == @POSTINST@ && $(ctrl postrm) == @POSTRM@ ) ]] ||
    { echo "包内有非预期的安装脚本或控制文件"; exit 1; }
member() { dpkg-deb --fsys-tarfile new.deb | tar -xOf - "./$1"; }
app=usr/share/APPLaunch/bin/PocketRF
launcher=usr/share/APPLaunch/applications/pocketrf.desktop
binary=$(member "$app" | sha256sum | cut -d' ' -f1)
pkg_status() { dpkg-query -W -f='${Status}' pocketrf 2>/dev/null || true; }
pkg_version() { dpkg-query -W -f='${Version}' pocketrf; }
current=none
case "$(pkg_status)" in
  "install ok installed") current=$(pkg_version) ;;
  ""|"unknown ok not-installed"|"deinstall ok config-files") ;;
  *) echo "pocketrf 被锁定或安装状态异常，请先检查 dpkg"; exit 1 ;;
esac
verify() {
    [[ $(pkg_status) == 'install ok installed' && $(pkg_version) == "$version" && -x "/$app" ]]
    echo "$binary  /$app" | sha256sum -c - >/dev/null
    member "$launcher" | cmp - "/$launcher"
    problems=$(dpkg --verify pocketrf)
    [[ -z "$problems" ]] || { echo "$problems"; exit 1; }
}
if [[ "$current" == "$version" ]]; then
    verify
    echo SAME
else
    if [[ "$current" != none ]] && dpkg --compare-versions "$current" gt "$version"; then
        echo "拒绝降级，设备已经安装 $current"; exit 1
    fi
    plan=$(apt-get -s --no-install-recommends install "$PWD/new.deb" 2>&1) || { echo "$plan"; exit 1; }
    # pocketrf replaces the old filpperapp/flipperapp packages; nothing else may change.
    if ! grep -q '^Inst pocketrf ' <<<"$plan" ||
       grep -E '^(Inst|Conf|Remv) ' <<<"$plan" |
       grep -Ev '^((Inst|Conf) pocketrf|Remv (filpperapp|flipperapp)) ' >/dev/null; then
        echo "安装计划会改变其他包，已停止"; echo "$plan"; exit 1
    fi
    replaces=$(grep -oE '^Remv (filpperapp|flipperapp)' <<<"$plan" | cut -d' ' -f2 | paste -sd, - || true)
    busy=no
    for name in PocketRF pocketrf FilpperApp filpper FlipperApp flipper; do
        if pgrep -x "$name" >/dev/null; then busy=yes; fi
    done
    if [[ "$4" == check ]]; then
        echo "PLAN $current $busy ${replaces:--}"
    else
        [[ "$current" == "$5" ]] || { echo "设备版本已变动，请重新检查"; exit 1; }
        [[ "$busy" == no ]] || { echo "请先在 C0 上按 Ctrl+Q 退出正在运行的应用"; exit 1; }
        # The plan above allows only this file and the old package names. An
        # absolute path: apt's --no-download breaks local .deb installs
        # ("Pathname to install is not absolute"), so it is not used.
        DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends \
            install "$PWD/new.deb" </dev/null
        verify
        echo INSTALLED
    fi
fi
'''


def script_hash(name):
    return hashlib.sha256((ROOT/'packaging/deb'/name).read_bytes()).hexdigest()


def main():
    cli = argparse.ArgumentParser(description='通过 USB ADB 把 PocketRF 安装到 C0。')
    cli.add_argument('deb', nargs='?', type=Path, help='默认选 dist 里最新的 pocketrf 包')
    cli.add_argument('--dry-run', action='store_true', help='上传、校验并模拟安装，不改动设备')
    cli.add_argument('-y', '--yes', action='store_true', help='跳过确认，所有检查照常执行')
    cli.add_argument('-s', '--serial', help='C0 的 ADB 序列号')
    cli.add_argument('--adb', default=os.getenv('ADB'), help='adb 可执行文件')
    args = cli.parse_args()
    path, version, checksum = package(args.deb)
    global CHECK
    CHECK = CHECK.replace('@POSTINST@', script_hash('postinst')).replace('@POSTRM@', script_hash('postrm'))
    device = choose_device(find_adb(args.adb), args.serial)
    print(f'C0       {device[-1]}\n安装包   {path}\nSHA-256  {checksum}', flush=True)
    remote = shell(device, DEVICE + '\nmktemp -d "' + PREFIX + 'XXXXXXXX"')
    if not re.fullmatch(re.escape(PREFIX) + r'[A-Za-z0-9]{8}', remote):
        raise RuntimeError('C0 返回了异常的临时目录。')
    try:
        run(*device, 'push', str(path), remote + '/new.deb', timeout=120)
        check_args = (remote, version, checksum)
        plan = shell(device, CHECK, *check_args, 'check', timeout=90).splitlines()[-1]
        if plan == 'SAME':
            print('已安装同一版本，程序与启动入口校验通过，无需重装。')
            return
        action, current, busy, replaces = plan.split()
        if action != 'PLAN' or busy not in ('yes', 'no'):
            raise RuntimeError('无法确认设备的安装计划。')
        print(f'pocketrf  {current} → {version}')
        if replaces != '-':
            print(f'将替换旧包 {replaces}（用户数据在首次启动时迁移到 ~/.pocketrf）。')
        print('传输校验、包信息和依赖检查通过。')
        if args.dry_run:
            print('只检查，未安装。')
            if busy == 'yes':
                print('正式安装前，请先在 C0 上按 Ctrl+Q 退出正在运行的应用。')
            return
        if busy == 'yes':
            raise RuntimeError('请先在 C0 上按 Ctrl+Q 退出正在运行的应用，再重试。')
        if not args.yes and input('继续安装吗？[y/N] ').strip().lower() not in ('y', 'yes'):
            print('已取消。')
            return
        print('正在安装和校验，请保持 USB 连接。', flush=True)
        result = shell(device, DEVICE + CHECK, *check_args, 'install', current, timeout=None)
        if result.splitlines()[-1:] not in (['SAME'], ['INSTALLED']):
            raise RuntimeError('未确认安装结果，请重新运行 --dry-run。')
        print(f'已安装并校验 {version}。在 C0 启动器里打开 PocketRF。')
    finally:
        try:
            shell(device, 'if [[ -f "$1/new.deb" ]]; then unlink "$1/new.deb"; fi; rmdir "$1"',
                  remote, timeout=10)
        except (OSError, RuntimeError, subprocess.TimeoutExpired):
            print(f'临时文件清理未确认，请在 C0 上检查 {remote}。', file=sys.stderr)


if __name__ == '__main__':
    try:
        main()
    except (KeyboardInterrupt, EOFError):
        sys.exit('操作中断。若安装已开始，请重新连接后用 --dry-run 核对版本。')
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as e:
        sys.exit(f'未能确认安装成功。{e}')
