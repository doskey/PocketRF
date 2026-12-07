#!/usr/bin/env python3
"""Collect the UI strings of the built-in apps into a gettext template.

    scripts/i18n_extract.py build/generated/apps.cmake i18n/pocketrf.pot

Every string literal of the app sources that could be drawn is listed, with
the file/line and the function it is passed to (a comment for translators),
grouped by app. Literals that are clearly not UI text (log messages, paths,
file format keys, CLI output, comparisons) are left out. A listed string that
is never drawn is harmless: translations only apply to drawn text.

With --po <file>, the .po file is rewritten in the template's order with its
translations kept; its entries that are not in the template (msgctxt entries
for one app, strings from data files) stay at the end.
"""
import argparse
import os
import re
import sys

SKIP_CALLS = re.compile(
    r"^(FURI_LOG_\w+|furi_assert|furi_check|furi_crash|furi_record_\w+|flipper_format_\w+|"
    r"str(n)?(case)?cmp|strstr|strchr|strrchr|memcmp|furi_string_(cmp|equal|start_with|end_with|search)\w*|"
    r"printf|fprintf|puts|cli_\w+|args_\w+|furi_thread_alloc_ex|furi_thread_set_name|furi_hal_\w+|"
    r"storage_\w+|mjs_\w+|furi_event_loop\w*|furi_pubsub\w*|subghz_environment\w*|"
    r"flipper_application\w*|composite_api_resolver\w*|plugin_manager\w*|"
    r"rpc_\w+|DOLPHIN_\w+|dolphin_deed|app_\w*_load|saved_struct_\w+|furi_hal_rtc\w*|"
    r"ble_\w+|bt_\w+_path|nfc_device_\w*load\w*|nfc_device_\w*save\w*|"
    r"infrared_\w*(load|save)\w*|lfrfid_\w+|ibutton_\w*(load|save)\w*|"
    r"subghz_protocol_\w*(load|serialize|deserialize)\w*|furi_get_\w+|"
    r"strtol|strtoul|sscanf|atoi|_Static_assert|static_assert|"
    r"expansion_\w+|js_\w+_api|JS_\w+|path_\w+|file_browser_options_init_\w*)$"
)
SKIP_FILES = re.compile(r"(_cli\.c$|/cli/|/rpc/|/js_app/modules/|/js_app/plugin_api|/unit_tests/|/tests/)")
WORD = re.compile(r"[A-Za-z]{2}")
SPEC = re.compile(r"%(?:\d+\$)?[-+ 0#]*\d*(?:\.\d*)?(?:hh|h|ll|l|z|j|t|L|q)*[diuxXofFeEgGcsp]")


def tokenize(src):
    """Yield (kind, text, line) for identifiers, punctuation and string literals."""
    i, line, n = 0, 1, len(src)
    while i < n:
        c = src[i]
        if c == "\n":
            line += 1
            i += 1
        elif c in " \t\r\f\v\\":
            i += 1
        elif src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j
        elif src.startswith("/*", i):
            j = src.find("*/", i + 2)
            j = n if j < 0 else j + 2
            line += src.count("\n", i, j)
            i = j
        elif c == "#" and (i == 0 or src[src.rfind("\n", 0, i) + 1 : i].strip() == ""):
            # preprocessor line (with continuations); #define bodies are code
            j = i
            while True:
                k = src.find("\n", j)
                if k < 0:
                    k = n
                    break
                if src[k - 1] == "\\":
                    j = k + 1
                    continue
                break
            text = src[i:k]
            m = re.match(r"#\s*define\s+\w+(\([^)]*\))?", text)
            if m:
                for kind, t, l in tokenize(text[m.end() :]):
                    yield kind, t, line + l - 1
            line += src.count("\n", i, k)
            i = k
        elif c == '"' or (c in "uUL" and src[i + 1 : i + 2] == '"') or src.startswith('u8"', i):
            j = src.index('"', i) + 1
            buf = []
            while src[j] != '"':
                if src[j] == "\\":
                    buf.append(src[j : j + 2])
                    j += 2
                else:
                    buf.append(src[j])
                    j += 1
            yield "str", "".join(buf), line
            i = j + 1
        elif c == "'":
            j = i + 1
            while src[j] != "'":
                j += 2 if src[j] == "\\" else 1
            yield "chr", src[i : j + 1], line
            i = j + 1
        elif c.isalpha() or c == "_":
            j = i
            while j < n and (src[j].isalnum() or src[j] == "_"):
                j += 1
            yield "id", src[i:j], line
            i = j
        else:
            yield "punct", c, line
            i += 1


def literals(path):
    """(text, line, call) for each string literal, adjacent literals joined."""
    with open(path, encoding="utf-8", errors="replace") as f:
        src = f.read()
    toks = list(tokenize(src))
    stack = []  # enclosing call names
    out = []
    i = 0
    while i < len(toks):
        kind, text, line = toks[i]
        if kind == "punct" and text in "([{":
            name = toks[i - 1][1] if text == "(" and i and toks[i - 1][0] == "id" else ""
            stack.append(name)
        elif kind == "punct" and text in ")]}":
            if stack:
                stack.pop()
        elif kind == "str":
            parts = [text]
            j = i + 1
            while j < len(toks) and toks[j][0] in ("str", "id") and (
                toks[j][0] == "str" or re.match(r"^(PRI\w+|SCN\w+)$", toks[j][1])
            ):
                if toks[j][0] == "id":
                    parts.append("%" + {"PRIu32": "lu", "PRIi32": "li", "PRId32": "ld", "PRIx32": "lx", "PRIX32": "lX", "PRIu64": "llu", "PRIu16": "u", "PRIu8": "u", "PRIX8": "X", "PRIx8": "x", "PRIX16": "X"}.get(toks[j][1], "d"))
                else:
                    parts.append(toks[j][1])
                j += 1
            call = next((s for s in reversed(stack) if s), "")
            out.append(("".join(parts), line, call))
            i = j
            continue
        i += 1
    return out


def wanted(text, call):
    if not WORD.search(text):
        return False
    if call and SKIP_CALLS.match(call):
        return False
    plain = SPEC.sub("", text)
    if text.startswith("/") or "/ext/" in text or "/int/" in text or re.match(r"^\.\w+$", text):
        return False
    if re.match(r"^[a-z0-9_.\-]+$", plain) and " " not in plain:
        return False  # keys, ids, file names
    if re.match(r"^[A-Z0-9_]+$", plain) and "_" in plain:
        return False  # constants
    if re.match(r"^\w+\.\w{2,4}$", plain):
        return False  # file names
    return True


def app_of(path, upstream):
    rel = os.path.relpath(path, upstream)
    parts = rel.split(os.sep)
    if parts[0] == "applications" and len(parts) > 2:
        return "/".join(parts[1:3])
    return "/".join(parts[:2])


def po_quote(s):
    return '"' + s + '"'


def po_entries(path):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from i18n_gen import parse_po

    return parse_po(path)


def write_entry(f, e, comments=""):
    f.write(comments)
    flags = sorted(x for x in e.get("flags", ()) if x)
    if flags:
        f.write(f"#, {', '.join(flags)}\n")
    if e.get("msgctxt") is not None:
        f.write(f"msgctxt {po_quote(e['msgctxt'])}\n")
    f.write(f"msgid {po_quote(e['msgid'])}\nmsgstr {po_quote(e.get('msgstr', ''))}\n\n")


def merge_po(pot, po):
    with open(po, encoding="utf-8") as f:
        text = f.read()
    header = text[: text.index("\n\n") + 2] if "\n\n" in text else ""
    old = {(e.get("msgctxt"), e["msgid"]): e for e in po_entries(po) if e["msgid"]}
    used = set()
    with open(pot, encoding="utf-8") as f:
        blocks = f.read().split("\n\n")[1:]
    with open(po, "w", encoding="utf-8") as f:
        f.write(header)
        for b in blocks:
            if not b.strip():
                continue
            comments = "".join(l + "\n" for l in b.splitlines() if l.startswith("#.") or l.startswith("#:"))
            e = {"msgid": re.search(r'^msgid "(.*)"$', b, re.M).group(1), "flags": set()}
            if "#, c-format" in b:
                e["flags"].add("c-format")
            prev = old.get((None, e["msgid"]))
            if prev:
                e["msgstr"] = prev.get("msgstr", "")
                e["flags"] |= {x for x in prev["flags"] if x in ("fuzzy", "no-c-format")}
                used.add((None, e["msgid"]))
            write_entry(f, e, comments)
        rest = [e for k, e in old.items() if k not in used]
        if rest:
            f.write("# ---- entries for one app (msgctxt) and strings from outside the sources ----\n\n")
            for e in rest:
                write_entry(f, e)
    print(f"{po}: {len(used)} template entries kept their translation, {len(rest)} extra entries")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("apps_cmake")
    ap.add_argument("pot")
    ap.add_argument("--upstream", default=os.path.join(os.path.dirname(__file__), "..", "upstream"))
    ap.add_argument("--extra", action="append", default=[], help="more source files or dirs")
    ap.add_argument("--po", help="rewrite this .po from the template, keeping its translations")
    args = ap.parse_args()
    upstream = os.path.abspath(args.upstream)

    with open(args.apps_cmake) as f:
        files = re.findall(r'"(/[^"]+\.c)"', f.read())
    for extra in args.extra:
        if os.path.isdir(extra):
            for root, _, names in os.walk(extra):
                files += [os.path.join(root, n) for n in names if n.endswith(".c")]
        else:
            files.append(extra)
    files = sorted(set(os.path.abspath(f) for f in files if not SKIP_FILES.search(f)))

    entries = {}  # msgid -> [refs, calls, app]
    order = []
    for path in files:
        if not os.path.exists(path):
            continue
        rel = os.path.relpath(path, os.path.dirname(upstream))
        for text, line, call in literals(path):
            if not wanted(text, call):
                continue
            if text not in entries:
                entries[text] = [[], set(), app_of(path, upstream)]
                order.append(text)
            entries[text][0].append(f"{rel}:{line}")
            if call:
                entries[text][1].add(call)

    order.sort(key=lambda t: (entries[t][2], entries[t][0][0].split(":")[0], int(entries[t][0][0].split(":")[1])))
    with open(args.pot, "w", encoding="utf-8") as f:
        f.write('msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n\n')
        for text in order:
            refs, calls, app = entries[text]
            if calls:
                f.write(f"#. {', '.join(sorted(calls))}\n")
            for r in refs[:6]:
                f.write(f"#: {r}\n")
            if SPEC.search(text.replace("%%", "")):
                f.write("#, c-format\n")
            f.write(f"msgid {po_quote(text)}\nmsgstr \"\"\n\n")
    print(f"{len(order)} strings from {len(files)} files -> {args.pot}")

    if args.po:
        merge_po(args.pot, args.po)


if __name__ == "__main__":
    main()
