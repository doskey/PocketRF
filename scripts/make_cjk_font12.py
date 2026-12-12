#!/usr/bin/env python3
"""Build fonts/pocketrf-cjk12.bin: 12 px glyphs for large CJK text.

    scripts/make_cjk_font12.py fusion-pixel-12px-monospaced-zh_hans.bdf \
        fonts/pocketrf-cjk.bin fonts/pocketrf-cjk12.bin

Large text (the main menu) draws full-width characters from this file at
twice their size: 24 LCD pixels, about as tall as Flipper's capitals scaled
2.5x. Only characters of pocketrf-cjk.bin that are full width there (advance
8) are included. Source and licence: see fonts/README.md.

A regional variant takes --base fonts/pocketrf-cjk12.bin and keeps only
the glyphs that differ from it (see make_cjk_font.py).

Layout (little endian):
    header  "PRFCJK\\0\\2", u32 count, u32 reserved
    count x 28-byte records sorted by code point:
        u32 code point
        u16 rows[12]   row 0 = baseline - 10 .. row 11 = baseline + 1,
                       bit 15 = leftmost column
"""
import struct
import sys

from make_cjk_font import read_bdf


def main():
    import argparse

    ap = argparse.ArgumentParser()
    ap.add_argument("bdf")
    ap.add_argument("font")
    ap.add_argument("out")
    ap.add_argument("--base")
    args = ap.parse_args()
    bdf, base, out = args.bdf, args.font, args.out
    prev = {}
    if args.base:
        d12 = open(args.base, "rb").read()
        assert d12[:8] == b"PRFCJK\0\2"
        for i in range(struct.unpack_from("<I", d12, 8)[0]):
            rec = d12[16 + i * 28 : 16 + (i + 1) * 28]
            prev[struct.unpack_from("<I", rec)[0]] = rec
    glyphs, ascent, descent = read_bdf(bdf)
    assert (ascent, descent) == (10, 2), (ascent, descent)
    data = open(base, "rb").read()
    assert data[:8] == b"PRFCJK\0\1"
    count = struct.unpack_from("<I", data, 8)[0]
    cps = []
    for i in range(count):
        cp, adv8 = struct.unpack_from("<IB", data, 16 + i * 36)
        if adv8 == 8 and cp in glyphs and any(glyphs[cp][1]):
            cps.append(cp)
    recs = [struct.pack("<I12H", cp, *glyphs[cp][1]) for cp in cps]
    if args.base:
        recs = [r for r in recs if prev.get(struct.unpack_from("<I", r)[0]) != r]
    with open(out, "wb") as f:
        f.write(b"PRFCJK\0\2" + struct.pack("<II", len(recs), 0))
        f.write(b"".join(recs))
    print(f"{out}: {len(recs)} glyphs")


if __name__ == "__main__":
    main()
