#pragma once
/* CJK (and other non-ASCII) text for the Flipper canvas.
 *
 * Flipper's fonts only hold ASCII. Glyphs they lack are drawn from
 * fonts/pocketrf-cjk.bin (converted from Fusion Pixel Font, OFL-1.1):
 *   - an 8 px glyph goes into the 128x64 frame, so the layout, screenshots
 *     and every backend see the text as on a Flipper (one CJK character is
 *     8x8 Flipper pixels, the line height of FontPrimary/FontSecondary);
 *   - the same character is also recorded in an overlay, and cp0_io draws
 *     its 10 px glyph at twice its size (20 LCD pixels) straight onto the
 *     LCD over the scaled frame, which is far sharper than the 8 px glyph
 *     scaled 2.5x.
 * Anything drawn later on top of a character takes those pixels back from
 * the overlay (the u8g2 line routine is wrapped), so dialogs and boxes still
 * cover text correctly. */
#include <stdbool.h>
#include <stdint.h>
#include <u8g2.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CP0_CJK_MAX_GLYPHS 512

typedef struct {
    int16_t x; /* Flipper pixels: left edge of the character cell */
    int16_t top; /* top row of the cell (baseline - 7); the cell is 8 rows */
    uint8_t adv; /* cell width in Flipper pixels (8, or 4 for narrow glyphs) */
    uint8_t fg; /* 1: glyph pixels are set, 0: glyph pixels are cleared */
    uint8_t bold;
    uint8_t under[8]; /* frame pixels of the cell before the glyph, bit 7 = column 0 */
    const uint8_t* rec; /* font record */
} Cp0CjkGlyph;

typedef struct {
    uint16_t count;
    /* per Flipper pixel: 1 + index of the glyph shown there, 0 = none */
    uint16_t owner[64][128];
    Cp0CjkGlyph glyph[CP0_CJK_MAX_GLYPHS];
} Cp0CjkOverlay;

/** Load the font and hook it into u8g2. Call once the canvas u8g2 is set up. */
void cp0_cjk_setup(u8g2_t* u8g2);

/** The overlay of the frame being drawn (GUI thread). */
const Cp0CjkOverlay* cp0_cjk_overlay(void);

/** Copy only the used part of an overlay. */
void cp0_cjk_overlay_copy(Cp0CjkOverlay* dst, const Cp0CjkOverlay* src);

/** Pixel of a glyph's sharp version: size w x h LCD pixels (see .c). */
void cp0_cjk_sharp_size(const Cp0CjkGlyph* g, int* w, int* h);
bool cp0_cjk_sharp_pixel(const Cp0CjkGlyph* g, int gx, int gy);

/** LCD pixels to draw the sharp glyph above the centre of its cell. */
int cp0_cjk_sharp_lift(const Cp0CjkGlyph* g);

/** Draw one character from the CJK font outside the canvas (8 px glyph into
 *  u8g2's buffer; with ov, also listed there for its sharp version).
 *  Returns its width, 0 if the font lacks it. */
uint8_t cp0_cjk_draw_glyph(u8g2_t* u8g2, int x, int y, uint16_t cp, Cp0CjkOverlay* ov);
uint8_t cp0_cjk_glyph_width(uint16_t cp);

#ifdef __cplusplus
}
#endif
