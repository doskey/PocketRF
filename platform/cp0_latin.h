#pragma once
/* Accented Latin and Cyrillic letters in the style of Flipper's fonts.
 *
 * Flipper's UI fonts hold ASCII only. For European languages a letter such
 * as é, ß or Ж is drawn into the 128x64 frame like any other letter, so it
 * matches the text around it:
 *   - from a sibling u8g2 font that has it (helvB08_tf for bold Latin-1,
 *     haxrcorp4089 Cyrillic for normal text, drawn twice 1 px apart for bold);
 *   - else, for Latin-1, from the base letter of the current font plus an
 *     accent (é = e + acute), or a small built-in bitmap (ß ¡ ¿ « »).
 * Characters it cannot draw (CJK, symbols) go on to the CJK font. */
#include <stdbool.h>
#include <stdint.h>
#include <u8g2.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Draw (or with draw false, only measure) cp at baseline x, y with the
 *  current font's style. Returns the advance, 0 when it cannot. */
int cp0_latin_glyph(u8g2_t* u8g2, int x, int y, uint16_t cp, bool draw);

#ifdef __cplusplus
}
#endif
