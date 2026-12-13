#!/usr/bin/env python3
"""Build fonts/pocketrf-cjk.bin from the Fusion Pixel Font BDF files.

    scripts/make_cjk_font.py <fusion-pixel-8px-monospaced-zh_hans.bdf> \
        <fusion-pixel-10px-monospaced-zh_hans.bdf> fonts/pocketrf-cjk.bin

A regional variant (Japanese, Korean, Traditional Chinese glyph shapes) is
built from that variant's BDF files with --base: only characters whose
glyphs differ from the base file are written, and PocketRF looks them up
first while that language is selected:

    scripts/make_cjk_font.py <...-8px-monospaced-ja.bdf> <...-10px-monospaced-ja.bdf> \
        fonts/pocketrf-cjk-ja.bin --base fonts/pocketrf-cjk.bin

Fusion Pixel Font (https://github.com/TakWolf/fusion-pixel-font) is under the
SIL Open Font License 1.1 with the Reserved Font Name "Fusion Pixel"; this
converted subset is a Modified Version, so it goes by "PocketRF CJK".

Layout (little endian):
    header  "PRFCJK\\0\\1", u32 count, u32 reserved
    count x 36-byte records sorted by code point:
        u32 code point
        u8  advance of the 8 px glyph (Flipper pixels)
        u8  flags (bit 0: the 10 px glyph is present)
        u8  advance of the 10 px glyph
        u8  reserved
        u8  small[8]   8 px glyph, row 0 = baseline - 7 .. row 7 = baseline + 0,
                       bit 7 = leftmost column
        u16 big[10]    10 px glyph, row 0 = baseline - 9 .. row 9 = baseline + 0,
                       bit 15 = leftmost column
"""
import struct
import sys

# Everything a translated UI or a file name is likely to need, beyond ASCII.
RANGES = [
    (0x00A0, 0x024F),  # Latin-1, Latin Extended-A/B
    (0x0370, 0x03FF),  # Greek
    (0x0400, 0x04FF),  # Cyrillic
    (0x2000, 0x206F),  # General Punctuation
    (0x2070, 0x209F),  # super/subscripts
    (0x20A0, 0x20CF),  # currency
    (0x2100, 0x214F),  # letterlike
    (0x2150, 0x218F),  # number forms
    (0x2190, 0x21FF),  # arrows
    (0x2200, 0x22FF),  # math operators
    (0x2460, 0x24FF),  # enclosed alphanumerics
    (0x2500, 0x257F),  # box drawing
    (0x25A0, 0x25FF),  # geometric shapes
    (0x2600, 0x26FF),  # misc symbols
    (0x3000, 0x303F),  # CJK symbols and punctuation
    (0x3040, 0x30FF),  # kana
    (0x3100, 0x312F),  # bopomofo
    (0x3130, 0x318F),  # Hangul compatibility jamo
    (0x3200, 0x33FF),  # enclosed CJK, compatibility
    (0x4E00, 0x9FFF),  # CJK unified ideographs
    (0xAC00, 0xD7A3),  # Hangul syllables
    (0xF900, 0xFAFF),  # CJK compatibility ideographs
    (0xFE30, 0xFE4F),  # CJK compatibility forms
    (0xFF00, 0xFFEF),  # half/full width forms
]


def in_ranges(cp):
    return any(lo <= cp <= hi for lo, hi in RANGES)


def read_bdf(path):
    """{code point: (advance, rows)} with rows covering the font box top to bottom."""
    glyphs = {}
    ascent = descent = None
    with open(path, encoding="utf-8") as f:
        lines = iter(f.read().splitlines())
    for line in lines:
        if line.startswith("FONT_ASCENT "):
            ascent = int(line.split()[1])
        elif line.startswith("FONT_DESCENT "):
            descent = int(line.split()[1])
        elif line.startswith("STARTCHAR"):
            cp = adv = bbx = None
            for line in lines:
                if line.startswith("ENCODING "):
                    cp = int(line.split()[1])
                elif line.startswith("DWIDTH "):
                    adv = int(line.split()[1])
                elif line.startswith("BBX "):
                    bbx = [int(v) for v in line.split()[1:]]
                elif line == "BITMAP":
                    w, h, ox, oy = bbx
                    data = [int(next(lines), 16) for _ in range(h)]
                    nbytes = (w + 7) // 8
                    rows = [0] * (ascent + descent)
                    top = ascent - (oy + h)  # font-box row of the bitmap's first row
                    for i, v in enumerate(data):
                        r = top + i
                        if not 0 <= r < len(rows):
                            continue
                        for c in range(w):
                            x = ox + c
                            if (v >> (nbytes * 8 - 1 - c)) & 1 and 0 <= x < 16:
                                rows[r] |= 1 << (15 - x)
                    glyphs[cp] = (adv, rows)
                    break
    assert ascent is not None and descent is not None
    return glyphs, ascent, descent


def main():
    import argparse

    ap = argparse.ArgumentParser()
    ap.add_argument("small")
    ap.add_argument("big")
    ap.add_argument("out")
    ap.add_argument("--base", help="write only glyphs that differ from this font file")
    args = ap.parse_args()
    small_path, big_path, out = args.small, args.big, args.out
    base = {}
    if args.base:
        data = open(args.base, "rb").read()
        assert data[:8] == b"PRFCJK\0\1"
        for i in range(struct.unpack_from("<I", data, 8)[0]):
            rec = data[16 + i * 36 : 16 + (i + 1) * 36]
            base[struct.unpack_from("<I", rec)[0]] = rec
    small, sa, sd = read_bdf(small_path)
    big, ba, bd = read_bdf(big_path)
    assert (sa, sd) == (7, 1), (sa, sd)
    assert (ba, bd) == (9, 1), (ba, bd)
    cps = sorted(cp for cp in small if in_ranges(cp) and any(small[cp][1]))
    recs = []
    for cp in cps:
        adv8, rows8 = small[cp]
        flags, adv10, rows10 = 0, 0, [0] * 10
        if cp in big and any(big[cp][1]):
            flags = 1
            adv10, rows10 = big[cp]
        rec = struct.pack("<IBBBB", cp, adv8, flags, adv10, 0)
        rec += bytes((r >> 8) & 0xFF for r in rows8)
        rec += struct.pack("<10H", *rows10)
        assert len(rec) == 36
        if args.base and base.get(cp) == rec:
            continue
        recs.append(rec)
    with open(out, "wb") as f:
        f.write(b"PRFCJK\0\1" + struct.pack("<II", len(recs), 0))
        f.write(b"".join(recs))
    print(f"{out}: {len(recs)} glyphs, {sum(1 for r in recs if r[5] & 1)} with 10 px")


if __name__ == "__main__":
    main()
