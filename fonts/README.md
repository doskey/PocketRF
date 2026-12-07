# PocketRF CJK glyphs

`pocketrf-cjk.bin` holds the glyphs that Flipper's ASCII-only fonts lack:
CJK ideographs (all of GB2312 and more), CJK and full-width punctuation,
kana, Latin-1/Greek/Cyrillic, arrows and symbols. Each character has an 8 px
glyph and, for most, a 10 px glyph. See `platform/cp0_cjk.h` for how they are
drawn: the 8 px glyph goes into Flipper's 128x64 frame, and on the C0 LCD
the 10 px glyph is drawn twice as large (20 LCD pixels, the same size as one
8 px Flipper character scaled 2.5x).

The file is converted from [Fusion Pixel Font](https://github.com/TakWolf/fusion-pixel-font)
v2026.11.10 (`fusion-pixel-8px-monospaced-zh_hans.bdf` and
`fusion-pixel-10px-monospaced-zh_hans.bdf` from the BDF release):

    scripts/make_cjk_font.py fusion-pixel-8px-monospaced-zh_hans.bdf \
        fusion-pixel-10px-monospaced-zh_hans.bdf fonts/pocketrf-cjk.bin

## Licence

Fusion Pixel Font is Copyright (c) 2022, TakWolf, licensed under the SIL Open
Font License 1.1 with the Reserved Font Name "Fusion Pixel" (`OFL.txt`). This
converted subset is a Modified Version under the OFL and is therefore named
"PocketRF CJK", not "Fusion Pixel". It is installed as a separate data file
(`/usr/share/pocketrf/fonts`), not compiled into the GPLv3 program.

Fusion Pixel Font includes glyphs from other fonts; their licences are in
`LICENSES/` (Ark Pixel Font and Boutique Bitmap: OFL 1.1; Galmuri and
Miseki Bitmap: OFL 1.1; Misaki: free use, copy, modification and
redistribution).
