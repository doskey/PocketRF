#!/usr/bin/env python3
"""Check the built app-pack plugins and copy the usable ones to a tree.

Reads packs_map.txt written by cmake/packs.cmake ("target|built file|dest|
assets dir|parent app file" per line). A plugin is staged only if it was built, exports its
entry point, and every symbol it needs is either versioned (libc, libm,
libstdc++) or exported by the pocketrf executable (or, for a plugin, by its app). Anything else would fail
at dlopen on the device, so it is left out and listed in the report.

usage: stage_packs.py --map packs_map.txt --exe pocketrf --out DIR [--report FILE]
NM may name the target's nm (aarch64-linux-gnu-nm).
"""
import argparse
import os
import shutil
import subprocess


def nm(path, *flags):
    res = subprocess.run(
        [os.environ.get("NM", "nm"), "-D", *flags, path], capture_output=True, text=True, check=True
    )
    out = []
    for line in res.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 2:
            out.append((parts[-2], parts[-1]))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--map", required=True)
    ap.add_argument("--exe", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--report")
    args = ap.parse_args()

    exported = {name for _, name in nm(args.exe, "--defined-only")}
    if os.path.isdir(args.out):
        shutil.rmtree(args.out)
    os.makedirs(args.out)
    ok, bad = [], []
    for line in open(args.map):
        line = line.strip()
        if not line:
            continue
        target, built, dest, assets, parent = line.split("|")
        appid = os.path.splitext(os.path.basename(dest))[0]
        if not os.path.exists(built):
            bad.append((dest, "does not compile"))
            continue
        syms = nm(built)
        defined = {n for t, n in syms if t not in ("U", "w", "v")}
        entry = "pocketrf_fal_entry" if dest.endswith(".fal") else "pocketrf_fap_entry"
        if entry not in defined or "pocketrf_fap_abi" not in defined:
            bad.append((dest, f"no {entry}"))
            continue
        provided = exported
        if parent and os.path.exists(parent):
            provided = exported | {n for t, n in nm(parent, "--defined-only")}
        missing = sorted(n for t, n in syms if t == "U" and "@" not in n and n not in provided)
        if missing:
            bad.append((dest, "needs " + " ".join(missing)))
            continue
        path = os.path.join(args.out, dest)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        shutil.copy2(built, path)
        if assets and os.path.isdir(assets):
            shutil.copytree(assets, os.path.join(args.out, "apps_assets", appid), dirs_exist_ok=True)
        ok.append(dest)

    # A plugin whose parent app was left out is of no use.
    apps = {os.path.splitext(os.path.basename(d))[0] for d in ok if d.endswith(".fap")}
    for d in list(ok):
        if d.endswith(".fal") and d.split("/")[1] not in apps:
            os.remove(os.path.join(args.out, d))
            ok.remove(d)
            bad.append((d, "its app was left out"))

    lines = [f"staged {len(ok)}, left out {len(bad)}"]
    lines += [f"OK   {d}" for d in sorted(ok)]
    lines += [f"FAIL {d}: {why}" for d, why in sorted(bad)]
    if args.report:
        with open(args.report, "w") as f:
            f.write("\n".join(lines) + "\n")
    print(lines[0])


if __name__ == "__main__":
    main()
