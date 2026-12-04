#!/usr/bin/env python3
"""Assemble the SD card resource tree (what Flipper ships in resources.tar):
every selected app's resources/ directory merged at the root, plus the
external dolphin animations under dolphin/."""
import argparse
import os
import shutil
import subprocess
import sys
import time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--upstream", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--stamp", required=True)
    ap.add_argument("dirs", nargs="*")
    args = ap.parse_args()

    if os.path.isdir(args.out):
        shutil.rmtree(args.out)
    os.makedirs(args.out)
    for d in args.dirs:
        shutil.copytree(d, args.out, dirs_exist_ok=True)

    scripts = os.path.join(args.upstream, "scripts")
    subprocess.check_call(
        [
            sys.executable,
            "assets.py",
            "dolphin",
            os.path.join(args.upstream, "assets", "dolphin", "external"),
            os.path.join(os.path.abspath(args.out), "dolphin"),
        ],
        cwd=scripts,
        stdout=subprocess.DEVNULL,
    )
    # "Manifest" lists every resource file; the desktop uses its presence to
    # tell that the SD card databases are installed.
    subprocess.check_call(
        [
            sys.executable,
            "assets.py",
            "manifest",
            os.path.abspath(args.out),
            f"--timestamp={int(time.time())}",
        ],
        cwd=scripts,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    with open(args.stamp, "w") as f:
        f.write("ok\n")


if __name__ == "__main__":
    main()
