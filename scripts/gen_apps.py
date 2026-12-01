#!/usr/bin/env python3
"""Generate the FilpperApp application registry and source lists.

Reads every application.fam under the given directories with Flipper's own
manifest loader (upstream/scripts/fbt/appmanifest.py), resolves the requested
app set with dependencies, and writes:

  applications.c   the registry used by loader/desktop (same format as fbt)
  apps.cmake       FILPPER_APP_SOURCES / _INCLUDES / _DEFINES / _ICON_BUNDLES

All-in-one: apps that Flipper ships as external .fap (MenuExternal/External)
are compiled in and registered as built-in apps.
"""
import argparse
import fnmatch
import os
import sys


def gather_sources(root, patterns):
    include = [p for p in patterns if not p.startswith("!")]
    exclude = [p[1:] for p in patterns if p.startswith("!")] + ["lib", "*~"]
    result = []

    def walk(d):
        try:
            names = sorted(os.listdir(d))
        except FileNotFoundError:
            return
        for name in names:
            if any(fnmatch.fnmatch(name, e) for e in exclude):
                continue
            path = os.path.join(d, name)
            if os.path.isdir(path):
                walk(path)
            elif any(fnmatch.fnmatch(name, p) for p in include):
                if name.endswith((".c", ".cpp", ".cc")):
                    result.append(path)

    for p in include:
        if not any(ch in p for ch in "*?["):
            path = os.path.join(root, p)
            if os.path.isfile(path):
                result.append(path)
    walk(root)
    return sorted(set(result))


def cmake_list(name, values):
    body = "\n".join(f'    "{v}"' for v in values)
    return f"set({name}\n{body}\n)\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--upstream", required=True)
    ap.add_argument("--appdir", action="append", default=[])
    ap.add_argument("--apps", required=True, help="comma separated app ids / packages")
    ap.add_argument("--skip", default="", help="comma separated app ids to leave out")
    ap.add_argument("--autorun", default="")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    sys.path.insert(0, os.path.join(args.upstream, "scripts"))
    from fbt.appmanifest import AppManager, FlipperAppType

    mgr = AppManager()
    for appdir in args.appdir:
        for dirpath, dirnames, filenames in os.walk(appdir):
            if "application.fam" in filenames:
                mgr.load_manifest(os.path.join(dirpath, "application.fam"), dirpath)

    skip = set(filter(None, args.skip.split(",")))
    applist = [a for a in args.apps.split(",") if a]
    buildset = mgr.filter_apps(applist=applist, ext_applist=[], hw_target="f7")

    builtin_types = {
        FlipperAppType.SERVICE,
        FlipperAppType.SYSTEM,
        FlipperAppType.APP,
        FlipperAppType.DEBUG,
        FlipperAppType.ARCHIVE,
        FlipperAppType.SETTINGS,
        FlipperAppType.STARTUP,
        FlipperAppType.MENUEXTERNAL,
        FlipperAppType.EXTERNAL,
    }
    apps = [a for a in buildset.apps if a.apptype in builtin_types and a.appid not in skip]

    def by_type(t):
        return sorted((a for a in apps if a.apptype == t), key=lambda a: (a.order, a.appid))

    # All-in-one: external menu apps become built-in apps, in their menu order.
    menu_apps = by_type(FlipperAppType.APP) + by_type(FlipperAppType.MENUEXTERNAL)
    # Plain "External" apps (games, tools) go to the Apps menu after them.
    menu_apps += by_type(FlipperAppType.EXTERNAL)

    # Menu icons for apps that Flipper ships as .fap: their fap_icon PNGs are
    # compiled into one "fap_icons" bundle as I_fap_<appid>.
    fap_icons = []
    for app in apps:
        if not app.icon and app.fap_icon and app.apptype in (
            FlipperAppType.MENUEXTERNAL,
            FlipperAppType.EXTERNAL,
        ):
            png = os.path.join(os.path.abspath(str(app._appdir)), app.fap_icon)
            if os.path.isfile(png):
                fap_icons.append((png, f"fap_{app.appid}"))
                app.icon = f"I_fap_{app.appid}"

    def descr(app):
        icon = f"&{app.icon}" if app.icon else "NULL"
        flags = "|".join(f"FlipperInternalApplicationFlag{f}" for f in app.flags)
        return (
            f'    {{.app = {app.entry_point}, .name = "{app.name}", .appid = "{app.appid}", '
            f".stack_size = {app.stack_size}, .icon = {icon}, .flags = {flags}}}"
        )

    out = ['#include "applications.h"', "#include <assets_icons.h>", '#include "fap_icons.h"']
    out.append(f'const char* FLIPPER_AUTORUN_APP_NAME = "{args.autorun}";')

    def block(entry_type, name, items, startup=False):
        for a in items:
            if startup:
                out.append(f"extern void {a.entry_point}(void);")
            else:
                out.append(f"extern int32_t {a.entry_point}(void* p);")
        if startup:
            body = ",\n".join(f"    {a.entry_point}" for a in items)
        else:
            body = ",\n".join(descr(a) for a in items)
        out.append(f"const {entry_type} {name}[] = {{\n{body}\n}};")
        out.append(f"const size_t {name}_COUNT = COUNT_OF({name});")

    block("FlipperInternalApplication", "FLIPPER_SERVICES", by_type(FlipperAppType.SERVICE))
    block("FlipperInternalApplication", "FLIPPER_SYSTEM_APPS", by_type(FlipperAppType.SYSTEM))
    block("FlipperInternalApplication", "FLIPPER_APPS", menu_apps)
    block("FlipperInternalApplication", "FLIPPER_DEBUG_APPS", by_type(FlipperAppType.DEBUG))
    block("FlipperInternalApplication", "FLIPPER_SETTINGS_APPS", by_type(FlipperAppType.SETTINGS))
    block(
        "FlipperInternalOnStartHook",
        "FLIPPER_ON_SYSTEM_START",
        by_type(FlipperAppType.STARTUP),
        startup=True,
    )
    archive = by_type(FlipperAppType.ARCHIVE)
    if archive:
        out.append(f"extern int32_t {archive[0].entry_point}(void* p);")
        out.append(f"const FlipperInternalApplication FLIPPER_ARCHIVE = \n{descr(archive[0])};")
    out.append("const FlipperExternalApplication FLIPPER_EXTERNAL_APPS[] = {};")
    out.append("const size_t FLIPPER_EXTERNAL_APPS_COUNT = 0;")

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "applications.c"), "w") as f:
        f.write("\n".join(out) + "\n")

    sources, includes, defines, icons, appids = [], [], [], [], []
    seen_dirs = set()
    for app in sorted(apps, key=lambda a: a.appid):
        appdir = os.path.abspath(str(app._appdir))
        appids.append(app.appid)
        defines.extend(app.cdefines)
        if appdir in seen_dirs:
            continue
        seen_dirs.add(appdir)
        sources.extend(gather_sources(appdir, list(app.sources)))
        includes.append(appdir)
        if app.fap_icon_assets:
            symbol = app.fap_icon_assets_symbol or app.appid
            icons.append(f"{os.path.join(appdir, app.fap_icon_assets)}|{symbol}_icons")
        for lib in app.fap_private_libs:
            libroot = os.path.join(appdir, "lib", lib.name)
            sources.extend(gather_sources(libroot, list(lib.sources)))
            includes.extend(os.path.join(libroot, p) for p in lib.fap_include_paths)
            includes.extend(os.path.join(appdir, p) for p in lib.cincludes)
            defines.extend(lib.cdefines)

    with open(os.path.join(args.out, "apps.cmake"), "w") as f:
        f.write("# generated by scripts/gen_apps.py, do not edit\n")
        f.write(cmake_list("FILPPER_APP_IDS", appids))
        f.write(cmake_list("FILPPER_APP_SOURCES", sources))
        f.write(cmake_list("FILPPER_APP_INCLUDES", sorted(set(includes))))
        f.write(cmake_list("FILPPER_APP_DEFINES", sorted(set(defines))))
        f.write(cmake_list("FILPPER_APP_ICON_BUNDLES", icons))
        f.write(cmake_list("FILPPER_FAP_ICONS", [f"{png}|{name}" for png, name in fap_icons]))
    print(f"gen_apps: {len(apps)} apps, {len(sources)} sources")


if __name__ == "__main__":
    main()
