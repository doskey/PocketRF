#!/usr/bin/env python3
"""Generate the PocketRF application registry and source lists.

Reads every application.fam under the given directories with Flipper's own
manifest loader (upstream/scripts/fbt/appmanifest.py), resolves the requested
app set with dependencies, and writes:

  applications.c   the registry used by loader/desktop (same format as fbt)
  apps.cmake       POCKETRF_APP_SOURCES / _INCLUDES / _DEFINES / _ICON_BUNDLES

All-in-one: apps that Flipper ships as external .fap (MenuExternal/External)
are compiled in and registered as built-in apps.
"""
import argparse
import glob
import re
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
            elif any(
                fnmatch.fnmatch(os.path.relpath(path, root), p)
                if "/" in p
                else fnmatch.fnmatch(name, p)
                for p in include
            ):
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
    ap.add_argument("--isolate", default="subghz_remote", help="menu apps linked like plugins")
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
        # Unleashed ships most settings apps (Bluetooth, Desktop, Passport,
        # About, ...) as .fap "ExtSettings"; here they are built in and listed
        # with the other settings apps.
        FlipperAppType.EXTSETTINGS,
        FlipperAppType.STARTUP,
        FlipperAppType.MENUEXTERNAL,
        FlipperAppType.EXTERNAL,
    }
    apps = [a for a in buildset.apps if a.apptype in builtin_types and a.appid not in skip]
    app_ids = {a.appid for a in apps}
    # Plugins living in a skipped app's directory (e.g. lfrfid_cli) go too.
    skipped_dirs = {
        os.path.abspath(str(a._appdir)) for a in mgr.known_apps.values() if a.appid in skip
    }

    # Plugins (.fal on the Flipper) of the selected apps are linked in as well;
    # targets/cp0/app_compat/flipper_application_builtin.c serves them when an
    # app asks to load apps_data/<parent>/plugins/<appid>.fal.
    plugins = sorted(
        (
            a
            for a in mgr.known_apps.values()
            if a.apptype == FlipperAppType.PLUGIN
            and a.requires
            and a.requires[0] in app_ids
            and a.appid not in skip
            and os.path.abspath(str(a._appdir)) not in skipped_dirs
            and (not a.targets or "all" in a.targets or "f7" in a.targets)
        ),
        key=lambda a: a.appid,
    )

    def by_type(t):
        return sorted((a for a in apps if a.apptype == t), key=lambda a: (a.order, a.appid))

    # All-in-one: external menu apps become built-in apps, in their menu order.
    menu_apps = by_type(FlipperAppType.APP) + by_type(FlipperAppType.MENUEXTERNAL)
    # Plain "External" apps (games, tools) are .fap files in a category folder
    # of the Apps browser on the Flipper. Here they are built in, kept out of
    # the main menu, listed with the system apps (so the loader still finds
    # them by name, e.g. JS Runner for .js files) and reached through
    # placeholder files /ext/apps/<category>/<appid>.fap (CP0_BUILTIN_APPS).
    external_apps = by_type(FlipperAppType.EXTERNAL)
    # fap_category "assets" (JS Runner) is not a folder of its own on the
    # Flipper; put it beside the example scripts.
    category_override = {"js_app": "Scripts"}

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
                app.icon = f"A_fap_{app.appid}"

    # Plain "External" apps are separate .fap files on the Flipper, so two of
    # them may share sources built with different cdefines (hid_usb/hid_ble).
    # Each one is linked like a plugin: one relocatable object with only its
    # entry point left global, renamed to cp0_plugin_<appid>_ep.
    isolated = {
        a.appid
        for a in apps
        if a.apptype in (FlipperAppType.EXTERNAL, FlipperAppType.EXTSETTINGS)
    }
    # Menu apps that are separate .fap files on the Flipper and reuse names
    # from other apps (subghz_remote has its own copy of subghz_txrx_*).
    isolated |= {a.appid for a in apps if a.appid in set(filter(None, args.isolate.split(",")))}
    for a in apps:
        if a.appid in isolated:
            a._cp0_entry = f"cp0_plugin_{a.appid}_ep"
    # They sit in category folders on the Flipper; here names must differ.
    names = [a.name for a in menu_apps + external_apps]
    for a in menu_apps + external_apps:
        if a.appid in isolated and names.count(a.name) > 1 and a.fap_category:
            a.name = f"{a.name} {a.fap_category}"

    def entry(app):
        return getattr(app, "_cp0_entry", app.entry_point)

    def descr(app):
        icon = f"&{app.icon}" if app.icon else "NULL"
        flags = "|".join(f"FlipperInternalApplicationFlag{f}" for f in app.flags)
        return (
            f'    {{.app = {entry(app)}, .name = "{app.name}", .appid = "{app.appid}", '
            f".stack_size = {app.stack_size}, .icon = {icon}, .flags = {flags}}}"
        )

    out = ['#include "applications.h"', "#include <assets_icons.h>", '#include "fap_icons.h"']
    out.append(f'const char* FLIPPER_AUTORUN_APP_NAME = "{args.autorun}";')

    def block(entry_type, name, items, startup=False):
        for a in items:
            if startup:
                out.append(f"extern void {a.entry_point}(void);")
            else:
                out.append(f"extern int32_t {entry(a)}(void* p);")
        if startup:
            body = ",\n".join(f"    {a.entry_point}" for a in items)
        else:
            body = ",\n".join(descr(a) for a in items)
        out.append(f"const {entry_type} {name}[] = {{\n{body}\n}};")
        out.append(f"const size_t {name}_COUNT = COUNT_OF({name});")

    block("FlipperInternalApplication", "FLIPPER_SERVICES", by_type(FlipperAppType.SERVICE))
    block(
        "FlipperInternalApplication",
        "FLIPPER_SYSTEM_APPS",
        by_type(FlipperAppType.SYSTEM) + external_apps,
    )
    block("FlipperInternalApplication", "FLIPPER_APPS", menu_apps)
    block("FlipperInternalApplication", "FLIPPER_DEBUG_APPS", by_type(FlipperAppType.DEBUG))
    settings_apps = sorted(
        by_type(FlipperAppType.SETTINGS) + by_type(FlipperAppType.EXTSETTINGS),
        key=lambda a: (a.order, a.appid),
    )
    block("FlipperInternalApplication", "FLIPPER_SETTINGS_APPS", settings_apps)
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
    out.append('#include <cp0_builtin_plugins.h>')
    for pl in plugins:
        out.append(f"extern const FlipperAppPluginDescriptor* cp0_plugin_{pl.appid}_ep(void);")
    body = ",\n".join(
        f'    {{.appid = "{pl.appid}", .parent = "{pl.requires[0]}", .entry_point = cp0_plugin_{pl.appid}_ep}}'
        for pl in plugins
    )
    out.append(f"const Cp0BuiltinPlugin CP0_BUILTIN_PLUGINS[] = {{\n{body}\n}};")
    out.append("const size_t CP0_BUILTIN_PLUGINS_COUNT = COUNT_OF(CP0_BUILTIN_PLUGINS);")
    body = ",\n".join(
        f'    {{.appid = "{a.appid}", .category = "{category_override.get(a.appid, a.fap_category or "Tools")}"}}'
        for a in external_apps
    )
    out.append(f"const Cp0BuiltinApp CP0_BUILTIN_APPS[] = {{\n{body}\n}};")
    out.append("const size_t CP0_BUILTIN_APPS_COUNT = COUNT_OF(CP0_BUILTIN_APPS);")
    out.append("const FlipperExternalApplication FLIPPER_EXTERNAL_APPS[] = {};")
    out.append("const size_t FLIPPER_EXTERNAL_APPS_COUNT = 0;")
    out.append("const FlipperExternalApplication FLIPPER_EXTSETTINGS_APPS[] = {};")
    out.append("const size_t FLIPPER_EXTSETTINGS_APPS_COUNT = 0;")

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "applications.c"), "w") as f:
        f.write("\n".join(out) + "\n")

    sources, includes, defines, icons, appids = [], [], [], [], []
    resources = []
    for app in apps:
        if app.resources:
            d = os.path.join(os.path.abspath(str(app._appdir)), app.resources)
            if os.path.isdir(d) and d not in resources:
                resources.append(d)
    plugin_entries = []
    plugin_sources = {}
    plugin_defines = {}
    seen_dirs = set()
    explicit_dirs = {
        os.path.abspath(str(a._appdir)) for a in apps if list(a.sources) != ["*.c*"]
    }
    for app in sorted(apps, key=lambda a: a.appid):
        appdir = os.path.abspath(str(app._appdir))
        appids.append(app.appid)
        if app.appid in isolated:
            srcs = [x for x in gather_sources(appdir, list(app.sources)) if not x.endswith("_api_table.cpp")]
            plugin_sources[app.appid] = srcs
            plugin_defines[app.appid] = [
                d if isinstance(d, str) else f"{d[0]}={d[1]}" for d in app.cdefines
            ]
            # Functions the app exports to its own plugins (js_app ->
            # js_value_parse...) stay global, as through its api table.
            keep = [f"cp0_plugin_{app.appid}_ep"]
            for hdr in glob.glob(os.path.join(appdir, "plugin_api", "*_api_table_i.h")) + glob.glob(
                os.path.join(appdir, "api", "*_api_table_i.h")
            ):
                keep.extend(re.findall(r"API_METHOD\(\s*(\w+)", open(hdr).read()))
                keep.extend(re.findall(r"API_VARIABLE\(\s*(\w+)", open(hdr).read()))
            plugin_entries.append(f"{app.appid}|{app.entry_point}|{','.join(sorted(set(keep)))}")
            if app.fap_icon_assets:
                symbol = app.fap_icon_assets_symbol or app.appid
                srcs.append(os.path.join(os.path.abspath(args.out), f"{symbol}_icons.c"))
        else:
            defines.extend(app.cdefines)
        # Several apps can share a directory (cli + cli_vcp, bt + bt_start...):
        # each contributes its own source list, duplicates are dropped below.
        # An app that keeps the default sources (["*.c*"]) next to an app
        # with its own list (subghz_load_dangerous_settings beside subghz)
        # adds nothing on the Flipper; here it would pull in plugins/ too.
        if app.appid not in isolated and not (
            list(app.sources) == ["*.c*"] and appdir in explicit_dirs
        ):
            sources.extend(gather_sources(appdir, list(app.sources)))
        includes.append(appdir)
        if appdir in seen_dirs:
            continue
        seen_dirs.add(appdir)
        if app.fap_icon_assets:
            symbol = app.fap_icon_assets_symbol or app.appid
            if app.appid in isolated:
                # own copy inside the isolated object: its icon names may
                # clash with the firmware set (hid_app reuses many)
                icons.append(f"{os.path.join(appdir, app.fap_icon_assets)}|{symbol}_icons|isolated")
            else:
                icons.append(f"{os.path.join(appdir, app.fap_icon_assets)}|{symbol}_icons")
        for lib in app.fap_private_libs:
            libroot = os.path.join(appdir, "lib", lib.name)
            sources.extend(gather_sources(libroot, list(lib.sources)))
            includes.extend(os.path.join(libroot, p) for p in lib.fap_include_paths)
            includes.extend(os.path.join(appdir, p) for p in lib.cincludes)
            defines.extend(lib.cdefines)

    # Each plugin is its own ELF on the Flipper, so plugins may define the
    # same global names as their host app or each other. CMake links every
    # plugin into one relocatable object and keeps only its entry point (and
    # the functions it exports through an *_api_table) global.
    for pl in plugins:
        appdir = os.path.abspath(str(pl._appdir))
        srcs = [x for x in gather_sources(appdir, list(pl.sources)) if not x.endswith("_api_table.cpp")]
        plugin_sources[pl.appid] = srcs
        includes.append(appdir)
        plugin_defines[pl.appid] = [
            d if isinstance(d, str) else f"{d[0]}={d[1]}" for d in pl.cdefines
        ]
        keep = [f"cp0_plugin_{pl.appid}_ep"]
        for src in srcs:
            for hdr in glob.glob(os.path.join(os.path.dirname(src), "*_api_table_i.h")):
                keep.extend(re.findall(r"API_METHOD\(\s*(\w+)", open(hdr).read()))
                keep.extend(re.findall(r"API_VARIABLE\(\s*(\w+)", open(hdr).read()))
        plugin_entries.append(f"{pl.appid}|{pl.entry_point}|{','.join(sorted(set(keep)))}")
        if pl.fap_icon_assets:
            symbol = pl.fap_icon_assets_symbol or pl.appid
            entry = f"{os.path.join(appdir, pl.fap_icon_assets)}|{symbol}_icons"
            if entry not in icons:
                icons.append(entry)
    # Plugin ELF symbol tables are not needed when everything is linked
    # statically. Plugins get their own isolated copies of shared sources.
    sources = [x for x in dict.fromkeys(sources) if not x.endswith("_api_table.cpp")]

    with open(os.path.join(args.out, "apps.cmake"), "w") as f:
        f.write("# generated by scripts/gen_apps.py, do not edit\n")
        f.write(cmake_list("POCKETRF_APP_IDS", appids))
        f.write(cmake_list("POCKETRF_APP_SOURCES", sources))
        f.write(cmake_list("POCKETRF_APP_INCLUDES", sorted(set(includes))))
        defs = [d if isinstance(d, str) else f"{d[0]}={d[1]}" for d in defines]
        f.write(cmake_list("POCKETRF_APP_DEFINES", sorted(set(defs))))
        f.write(cmake_list("POCKETRF_APP_ICON_BUNDLES", icons))
        f.write(cmake_list("POCKETRF_APP_RESOURCES", resources))
        f.write(cmake_list("POCKETRF_PLUGINS", plugin_entries))
        for appid, srcs in plugin_sources.items():
            f.write(cmake_list(f"POCKETRF_PLUGIN_{appid}_SOURCES", srcs))
            f.write(cmake_list(f"POCKETRF_PLUGIN_{appid}_DEFINES", plugin_defines[appid]))
        f.write(cmake_list("POCKETRF_FAP_ICONS", [f"{png}|{name}" for png, name in fap_icons]))
    print(f"gen_apps: {len(apps)} apps, {len(plugins)} plugins, {len(sources)} sources")


if __name__ == "__main__":
    main()
