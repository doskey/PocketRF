#!/usr/bin/env python3
"""Compile a translation catalog (gettext .po) into C for platform/cp0_i18n.c.

    scripts/i18n_gen.py i18n/zh_Hans.po zh_hans out.c [--font fonts/pocketrf-cjk.bin]
        [--extra i18n/packs/zh_Hans.po]

Entries without a translation, or marked fuzzy, are left out. msgctxt is an
app id: the entry only applies to that app's screens. Entries flagged
c-format match drawn text with the values filled in (see cp0_i18n.h).
With --font, every non-ASCII character of a translation must be in the CJK
font or be a Russian letter А-я (no Ё/ё) (drawn from Flipper-style u8g2 fonts, see
platform/cp0_latin.h), so the UI never draws a missing glyph.
"""
import argparse
import re
import struct
import sys

SPEC = re.compile(r"%(?:(\d+)\$)?[-+ 0#]*\d*(?:\.\d*)?(?:hh|h|ll|l|z|j|t|L|q)*([diuxXofFeEgGcsp])")


def po_unquote(s):
    s = s.strip()
    assert s.startswith('"') and s.endswith('"'), s
    return s[1:-1]


def c_unescape(s):
    out = bytearray()
    i = 0
    b = s.encode("utf-8")
    while i < len(b):
        c = b[i]
        if c != 0x5C:
            out.append(c)
            i += 1
            continue
        n = chr(b[i + 1])
        i += 2
        simple = {"n": 10, "t": 9, "r": 13, '"': 34, "\\": 92, "'": 39, "a": 7, "b": 8, "f": 12, "v": 11, "?": 63, "e": 27}
        if n in simple:
            out.append(simple[n])
        elif n == "x":
            m = re.match(rb"[0-9a-fA-F]{1,2}", b[i:])
            out.append(int(m.group(0), 16))
            i += len(m.group(0))
        elif n in "01234567":
            m = re.match(rb"[0-7]{0,2}", b[i:])
            out.append(int(n + m.group(0).decode(), 8))
            i += len(m.group(0))
        else:
            raise ValueError("bad escape \\" + n)
    return bytes(out)


def parse_po(path):
    entries = []
    cur = None
    field = None
    flags = set()

    def flush():
        nonlocal cur
        if cur and "msgid" in cur:
            cur["flags"] = cur.get("flags", set())
            entries.append(cur)
        cur = None

    with open(path, encoding="utf-8") as f:
        for lineno, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if not line.strip():
                flush()
                continue
            if cur is None:
                cur = {"line": lineno}
            if line.startswith("#,"):
                cur.setdefault("flags", set()).update(x.strip() for x in line[2:].split(","))
            elif line.startswith("#"):
                continue
            elif line.startswith("msgctxt "):
                field = "msgctxt"
                cur[field] = po_unquote(line[8:])
            elif line.startswith("msgid "):
                field = "msgid"
                cur[field] = po_unquote(line[6:])
            elif line.startswith("msgstr "):
                field = "msgstr"
                cur[field] = po_unquote(line[7:])
            elif line.startswith('"'):
                cur[field] += po_unquote(line)
            else:
                raise SystemExit(f"{path}:{lineno}: cannot parse: {line}")
    flush()
    return entries


def specs(s):
    return [(m.group(1), m.group(2)) for m in SPEC.finditer(s.replace("%%", ""))]


def font_chars(path):
    with open(path, "rb") as f:
        data = f.read()
    count = struct.unpack_from("<I", data, 8)[0]
    return {struct.unpack_from("<I", data, 16 + i * 36)[0] for i in range(count)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("po")
    ap.add_argument("name")
    ap.add_argument("out")
    ap.add_argument("--font")
    ap.add_argument(
        "--extra",
        action="append",
        default=[],
        help="more catalogs (app packs); an entry the main catalog already has is skipped",
    )
    args = ap.parse_args()

    entries = [dict(e, file=args.po) for e in parse_po(args.po)]
    main_keys = {(e.get("msgctxt"), e["msgid"]) for e in entries if e.get("msgstr")}
    for extra in args.extra:
        entries += [
            dict(e, file=extra)
            for e in parse_po(extra)
            if (e.get("msgctxt"), e["msgid"]) not in main_keys
        ]
    glyphs = font_chars(args.font) if args.font else None
    errors = []
    exact, fmt = [], []
    seen = set()
    for e in entries:
        en, tr = e["msgid"], e.get("msgstr", "")
        if not en or not tr or "fuzzy" in e["flags"]:
            continue
        ctx = e.get("msgctxt")
        key = (ctx, en)
        where = f"{e['file']}:{e['line']}"
        if key in seen:
            errors.append(f"{where}: duplicate entry {en!r}")
        seen.add(key)
        if glyphs is not None:
            for ch in c_unescape(tr).decode("utf-8"):
                if ord(ch) >= 0x80 and ord(ch) not in glyphs and not 0x0410 <= ord(ch) <= 0x044F:
                    errors.append(f"{where}: {ch!r} (U+{ord(ch):04X}) is not in the CJK font")
        if "c-format" in e["flags"] and "no-c-format" not in e["flags"]:
            se, st = specs(en), specs(tr)
            if any(a for a, _ in st):
                n = len(se)
                idx = sorted(int(a) for a, _ in st)
                if any(i < 1 or i > n for i in idx):
                    errors.append(f"{where}: positional argument out of range")
            elif len(se) != len(st):
                errors.append(f"{where}: {len(se)} conversions in msgid, {len(st)} in msgstr")
            if not any(c.isalpha() for c in SPEC.sub("", en)):
                errors.append(f"{where}: format without words would match anything: {en!r}")
            fmt.append((ctx, en, tr))
        else:
            exact.append((ctx, en, tr))
    if errors:
        print("\n".join(errors), file=sys.stderr)
        sys.exit(1)

    # Apps often build text a line at a time ("\nKeys Found: %u/%u"), and
    # drawn text with several lines that has no entry of its own is looked up
    # line by line. So every line of an entry is also an entry, when the
    # translation has as many lines (explicit entries win).
    have = {(ctx, en) for ctx, en, _ in exact + fmt}
    derived_exact, derived_fmt = [], []
    for ctx, en, tr in exact + fmt:
        el, tl = en.split("\\n"), tr.split("\\n")
        if len(el) != len(tl) or (len(el) == 1):
            continue
        for e1, t1 in zip(el, tl):
            e1s, t1s = e1.rstrip("\\r").rstrip(), t1.rstrip("\\r").rstrip()
            if e1s.startswith("\\e") and t1s.startswith(e1s[:3]):
                e1s, t1s = e1s[3:], t1s[3:]
            for marker in ("\\e#", "\\e*", "\\e!"):
                if e1s.endswith(marker) and t1s.endswith(marker):
                    e1s, t1s = e1s[: -len(marker)], t1s[: -len(marker)]
            if not t1s or not re.search(r"[A-Za-z]", SPEC.sub("", e1s)) or e1s == t1s:
                continue
            if (ctx, e1s) in have:
                continue
            se, st = specs(e1s), specs(t1s)
            if se or st:
                if len(se) != len(st) or any(a for a, _ in st):
                    continue
                derived_fmt.append((ctx, e1s, t1s))
            else:
                derived_exact.append((ctx, e1s, t1s))
            have.add((ctx, e1s))
    exact += derived_exact
    fmt += derived_fmt

    exact.sort(key=lambda t: (c_unescape(t[1]), t[0] or ""))
    # longer literal prefixes first so that specific formats beat general ones
    fmt.sort(key=lambda t: (-len(SPEC.sub("", t[1])), t[1]))

    def lit(s):
        return "NULL" if s is None else '"' + s + '"'

    with open(args.out, "w", encoding="utf-8") as f:
        f.write(f"/* generated by scripts/i18n_gen.py from {args.po}, do not edit */\n")
        f.write('#include "cp0_i18n_catalog.h"\n\n')
        f.write(f"static const Cp0I18nEntry exact_{args.name}[] = {{\n")
        for ctx, en, tr in exact:
            f.write(f"    {{{lit(ctx)}, {lit(en)}, {lit(tr)}}},\n")
        f.write("};\n\n")
        f.write(f"static const Cp0I18nEntry format_{args.name}[] = {{\n")
        for ctx, en, tr in fmt:
            f.write(f"    {{{lit(ctx)}, {lit(en)}, {lit(tr)}}},\n")
        f.write("};\n\n")
        f.write(f"const Cp0I18nCatalog cp0_i18n_catalog_{args.name} = {{\n")
        f.write(f"    exact_{args.name}, sizeof(exact_{args.name}) / sizeof(exact_{args.name}[0]),\n")
        f.write(f"    format_{args.name}, sizeof(format_{args.name}) / sizeof(format_{args.name}[0]),\n")
        f.write("};\n")
    print(f"i18n {args.name}: {len(exact)} strings, {len(fmt)} formats ({len(derived_exact) + len(derived_fmt)} from lines)")


if __name__ == "__main__":
    main()
