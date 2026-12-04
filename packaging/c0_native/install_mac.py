#!/usr/bin/env python3
"""Install the ARM64 FilpperApp Linux package produced by build_mac.py over USB ADB."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
PATTERN = re.compile(r"filpperapp_(0\.1\.0\+linux\.(\d{14})\.[a-f0-9]+\.c0)_arm64\.deb")
PREFIX = "/tmp/filpper-install."


def run(*args, timeout=45):
    proc = subprocess.run(args, capture_output=True, text=True, timeout=timeout)
    if proc.returncode:
        raise RuntimeError((proc.stdout + proc.stderr).strip() or f"{args[0]} 退出码 {proc.returncode}")
    return proc.stdout.strip()


def package(path):
    if path is None:
        files = [(m[2], p) for p in (ROOT / "dist").glob("*.deb")
                 if p.is_file() and (m := PATTERN.fullmatch(p.name))]
        if not files:
            raise RuntimeError("dist 里没有匹配的原生包，请先运行 build_mac.py。")
        stamp = max(t for t, _ in files)
        latest = [p for t, p in files if t == stamp]
        if len(latest) != 1:
            raise RuntimeError("同一时间有多个包，请明确指定文件。")
        path = latest[0]
    path = path.expanduser().resolve(strict=True)
    info = PATTERN.fullmatch(path.name)
    if not info:
        raise RuntimeError("请选择 build_mac.py 生成的原名 arm64 deb，不支持旧联测包。")
    checksum = path.with_suffix(".deb.sha256").read_text().strip()
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    if checksum != f"{h.hexdigest()}  {path.name}":
        raise RuntimeError("Mac 安装包与 .deb.sha256 校验文件不符，已停止。")
    return path, info[1], h.hexdigest()


def find_adb(explicit):
    if explicit:
        return os.path.expanduser(explicit)
    if shutil.which("adb"):
        return shutil.which("adb")
    for sdk in (os.getenv("ANDROID_HOME"), os.getenv("ANDROID_SDK_ROOT"), "~/Library/Android/sdk"):
        if sdk:
            path = Path(sdk).expanduser() / "platform-tools/adb"
            if path.is_file():
                return str(path)
    # This Mac has a Google-signed adb outside PATH. Keep its location local.
    path = ROOT / "build-c0-cache/adb"
    if path.is_file():
        path = path.resolve()
        run("/usr/bin/codesign", "--verify", "--strict",
            '-R=anchor apple generic and certificate leaf[subject.OU] = "EQHXZ8M8AV"', str(path))
        return str(path)
    raise RuntimeError("找不到 adb。请安装 Android SDK Platform-Tools 或用 --adb 指定 adb 路径。")


def choose_device(adb, serial):
    lines = run(adb, "devices", "-l").splitlines()
    devices = [s.split() for s in lines if s.startswith("CardputerZero-")]
    matches = [d for d in devices if not serial or d[0] == serial]
    if len(matches) != 1:
        found = ", ".join(d[0] for d in devices) or "无"
        raise RuntimeError(f"请通过 USB 连接 C0 并开启 ADB，多台设备用 -s 指定。检测到 {found}。")
    device = matches[0]
    if device[1] != "device" or not any(s.startswith("usb:") for s in device[2:]):
        raise RuntimeError(f"C0 不是已授权的 USB 连接，状态为 {device[1]}。")
    return [adb, "-s", device[0]]


def shell(device, script, *args, timeout=45):
    # adb shell joins arguments on the remote side. Send a single quoted command.
    cmd = shlex.join(["bash", "-c",
        "set -euo pipefail\nexport LC_ALL=C TMPDIR=/tmp\numask 077\n" + script +
        "\nprintf '\\nC0_COMMAND_OK\\n'\n", "installer", *args])
    out = run(*device, "shell", "-T", cmd, timeout=timeout)
    if out.splitlines()[-1:] != ["C0_COMMAND_OK"]:
        raise RuntimeError("C0 未返回完成标记，请检查连接后重新执行 --dry-run。")
    return out[:-len("C0_COMMAND_OK")].strip()


DEVICE = r'''
[[ $(uname -m) == aarch64 && $(dpkg --print-architecture) == arm64 &&
   $(tr -d '\0' </proc/device-tree/model) == "Raspberry Pi Compute Module 0 "* &&
   -d /usr/share/APPLaunch/applications ]] || { echo "设备不是受支持的 ARM64 C0"; exit 1; }
[[ $(id -u) == 0 ]] || { echo "C0 的 ADB shell 没有安装权限，脚本不会提权"; exit 1; }
for tool in apt-get dpkg-deb pgrep sha256sum tar; do command -v "$tool" >/dev/null; done
'''

# Re-run the same checks immediately before installation.
CHECK = r'''
cd "$1"
version="$2"
echo "$3  new.deb" | sha256sum -c - >/dev/null
[[ $(dpkg-deb -f new.deb Package) == filpperapp &&
   $(dpkg-deb -f new.deb Architecture) == arm64 &&
   $(dpkg-deb -f new.deb Version) == "$version" ]] || { echo "包名、架构或版本不符"; exit 1; }
control=$(dpkg-deb --ctrl-tarfile new.deb | tar tf - | sort)
[[ "$control" == $'./\n./control' ]] || { echo "包内有非预期的安装脚本或控制文件"; exit 1; }
member() { dpkg-deb --fsys-tarfile new.deb | tar -xOf - "./$1"; }
app=usr/share/APPLaunch/bin/FilpperApp
launcher=usr/share/APPLaunch/applications/filpperapp.desktop
manifest=$(member usr/share/doc/filpperapp/c0-build.txt)
grep -Fxq "Package filpperapp $version" <<<"$manifest"
grep -Fxq "Runtime: Linux native Furi" <<<"$manifest"
grep -Eq '^gen_apps: 43 apps, 28 plugins, ' <<<"$manifest"
grep -Fxq '100% tests passed, 0 tests failed out of 10' <<<"$manifest"
member "$launcher" | grep -Fx 'Name=FilpperApp Linux' >/dev/null
binary=$(member "$app" | sha256sum | cut -d' ' -f1)
pkg_status() { dpkg-query -W -f='${Status}' filpperapp 2>/dev/null || true; }
pkg_version() { dpkg-query -W -f='${Version}' filpperapp; }
current=none
case "$(pkg_status)" in
  "install ok installed") current=$(pkg_version) ;;
  ""|"deinstall ok config-files") ;;
  *) echo "filpperapp 被锁定或安装状态异常，请先检查 dpkg"; exit 1 ;;
esac
verify() {
    [[ $(pkg_status) == 'install ok installed' && $(pkg_version) == "$version" && -x "/$app" ]]
    echo "$binary  /$app" | sha256sum -c - >/dev/null
    member "$launcher" | cmp - "/$launcher"
    problems=$(dpkg --verify filpperapp)
    [[ -z "$problems" ]] || { echo "$problems"; exit 1; }
}
if [[ "$current" == "$version" ]]; then
    verify
    echo SAME
else
    if [[ "$current" != none ]] && dpkg --compare-versions "$current" gt "$version"; then
        echo "拒绝降级，设备已经安装 $current"; exit 1
    fi
    plan=$(apt-get -s --no-remove --no-install-recommends install ./new.deb)
    if ! grep -q '^Inst filpperapp ' <<<"$plan" ||
       grep -E '^(Inst|Conf|Remv) ' <<<"$plan" | grep -Ev '^(Inst|Conf) filpperapp ' >/dev/null; then
        echo "安装计划可能改变其他包，已停止"; echo "$plan"; exit 1
    fi
    busy=no
    if pgrep -x filpper >/dev/null || pgrep -x FilpperApp >/dev/null; then busy=yes; fi
    if [[ "$4" == check ]]; then
        echo "PLAN $current $busy"
    else
        [[ "$current" == "$5" ]] || { echo "设备版本已变动，请重新检查"; exit 1; }
        [[ "$busy" == no ]] || { echo "请按 Ctrl+Q 退出 FilpperApp 或 C0 Linux"; exit 1; }
        # Offline install of this single file, no downloads or removal of other packages.
        DEBIAN_FRONTEND=noninteractive dpkg --install ./new.deb </dev/null
        verify
        echo INSTALLED
    fi
fi
'''


def main():
    cli = argparse.ArgumentParser(description="通过 USB ADB 安装 FilpperApp Linux 到 C0。")
    cli.add_argument("deb", nargs="?", type=Path, help="默认按文件名里的构建时间选最新原生包")
    cli.add_argument("--dry-run", action="store_true", help="临时上传、校验并模拟安装，不替换程序")
    cli.add_argument("-y", "--yes", action="store_true", help="跳过交互确认，仍执行所有检查")
    cli.add_argument("-s", "--serial", help="指定 C0 的 ADB 序列号")
    cli.add_argument("--adb", default=os.getenv("ADB"), help="指定 adb 可执行文件")
    args = cli.parse_args()
    path, version, checksum = package(args.deb)
    device = choose_device(find_adb(args.adb), args.serial)
    print(f"C0  {device[-1]}\n安装包  {path}\nSHA-256  {checksum}", flush=True)
    remote = shell(device, DEVICE + '\nmktemp -d "' + PREFIX + 'XXXXXXXX"')
    if not re.fullmatch(re.escape(PREFIX) + r"[A-Za-z0-9]{8}", remote):
        raise RuntimeError("C0 返回了异常的临时目录。")
    try:
        run(*device, "push", str(path), remote + "/new.deb")
        check_args = (remote, version, checksum)
        plan = shell(device, CHECK, *check_args, "check", timeout=90).splitlines()[-1]
        if plan == "SAME":
            print("已安装同一版本，程序与启动入口校验通过，无需重装。")
            return
        action, current, busy = plan.split()
        if action != "PLAN" or busy not in ("yes", "no"):
            raise RuntimeError("无法确认设备的安装计划。")
        print(f"filpperapp  {current} → {version}\n传输校验、包信息和依赖检查通过。")
        if args.dry_run:
            print("只检查，未安装。")
            if busy == "yes":
                print("正式安装前，请先在 C0 按 Ctrl+Q 退出正在运行的应用。")
            return
        if busy == "yes":
            raise RuntimeError("请先在 C0 按 Ctrl+Q 退出 FilpperApp 或 C0 Linux，再重试。")
        print("将安装 FilpperApp Linux，替换同名旧包，保留原有用户数据和独立联测包。")
        if not args.yes and input("继续安装吗？[y/N] ").strip().lower() not in ("y", "yes"):
            print("已取消。")
            return
        print("正在安装和校验，请保持 USB 连接。", flush=True)
        result = shell(device, DEVICE + CHECK, *check_args, "install", current, timeout=None)
        if result.splitlines()[-1:] not in (["SAME"], ["INSTALLED"]):
            raise RuntimeError("未确认安装结果，请重新运行 --dry-run。")
        print(f"已安装并校验 {version}。在 C0 启动器打开 FilpperApp Linux。")
    finally:
        try:
            shell(device, 'if [[ -f "$1/new.deb" ]]; then unlink "$1/new.deb"; fi; rmdir "$1"',
                  remote, timeout=10)
        except (OSError, RuntimeError, subprocess.TimeoutExpired):
            print(f"临时文件清理未确认。请在 C0 检查 {remote}。", file=sys.stderr)


if __name__ == "__main__":
    try:
        main()
    except (KeyboardInterrupt, EOFError):
        sys.exit("操作中断。若安装已开始，请重新连接后用 --dry-run 核对版本。")
    except (OSError, RuntimeError, ValueError, subprocess.TimeoutExpired) as e:
        sys.exit(f"未能确认安装成功。{e}")
