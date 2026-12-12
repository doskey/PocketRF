/* Accented Latin and Cyrillic letters in Flipper's own fonts, see cp0_latin.h. */
#include "cp0_latin.h"

#include <stddef.h>

/* u8g2 internals (u8g2_font.c) used to read a glyph's box */
const uint8_t* u8g2_font_get_glyph_data(u8g2_t* u8g2, uint16_t encoding);
uint8_t u8g2_font_decode_get_unsigned_bits(u8g2_font_decode_t* f, uint8_t cnt);
int8_t u8g2_font_decode_get_signed_bits(u8g2_font_decode_t* f, uint8_t cnt);

static bool is_cyrillic(uint16_t cp) {
    return cp >= 0x400 && cp <= 0x4FF;
}

/* A font of the same family that has the character. *bold: draw it twice,
 * one pixel apart (the bold font has no Cyrillic). */
static const uint8_t* latin_alt_font(const uint8_t* font, uint16_t cp, bool* bold) {
    bool cyr = is_cyrillic(cp);
    bool lat1 = cp >= 0xA0 && cp <= 0xFF;
    *bold = false;
    if(font == u8g2_font_helvB08_tr) {
        if(lat1) return u8g2_font_helvB08_tf;
        *bold = cyr;
        return cyr ? u8g2_font_haxrcorp4089_t_cyrillic : NULL;
    }
    if(font == u8g2_font_profont11_mr) {
        if(lat1) return u8g2_font_profont11_mf;
    } else if(font == u8g2_font_5x7_tr) {
        if(lat1) return u8g2_font_5x7_tf;
        if(cyr) return u8g2_font_5x7_t_cyrillic;
    } else if(font == u8g2_font_5x8_tr) {
        if(lat1) return u8g2_font_5x8_tf;
        if(cyr) return u8g2_font_5x8_t_cyrillic;
    } else if(font == u8g2_font_6x10_tr) {
        if(lat1) return u8g2_font_6x10_tf;
    }
    /* any other font: Cyrillic from the font of the secondary text */
    if(cyr && font != u8g2_font_haxrcorp4089_t_cyrillic && font != u8g2_font_5x7_t_cyrillic &&
       font != u8g2_font_5x8_t_cyrillic)
        return u8g2_font_haxrcorp4089_t_cyrillic;
    return NULL;
}

/* Latin-1 letters U+00C0..U+00FF: base letter and accent
 * (1 grave, 2 acute, 3 circumflex, 4 tilde, 5 diaeresis, 6 ring, 7 cedilla). */
static const char latin_base[] = "AAAAAA CEEEEIIII NOOOOO  UUUUY  aaaaaa ceeeeiiii nooooo  uuuuy y";
static const char latin_mark[] = "1234560712351235041234500123520012345607123512350412345001235205";

enum {
    MarkNone,
    MarkGrave,
    MarkAcute,
    MarkCirc,
    MarkTilde,
    MarkDiaer,
    MarkRing,
    MarkCedilla,
};

/* Accent bitmaps: rows top to bottom, bit 7 = left column. */
typedef struct {
    uint8_t w, h;
    uint8_t rows[3];
} Mark;

static const Mark marks[] = {
    [MarkGrave] = {2, 2, {0x80, 0x40}},
    [MarkAcute] = {2, 2, {0x40, 0x80}},
    [MarkCirc] = {3, 2, {0x40, 0xA0}},
    [MarkTilde] = {4, 2, {0x50, 0xA0}},
    [MarkDiaer] = {3, 1, {0xA0}},
    [MarkRing] = {3, 3, {0x40, 0xA0, 0x40}},
    [MarkCedilla] = {2, 2, {0x40, 0xC0}},
};

/* Whole characters the small fonts lack. Rows top to bottom; the last row
 * sits `below` rows under the baseline row. */
typedef struct {
    uint16_t cp;
    uint8_t w, h, below, adv;
    uint8_t rows[7];
} Extra;

static const Extra extras[] = {
    {0x00DF, 4, 7, 0, 5, {0x60, 0x90, 0xA0, 0x90, 0x90, 0x90, 0xA0}}, /* ß */
    {0x00A1, 1, 7, 2, 2, {0x80, 0x00, 0x80, 0x80, 0x80, 0x80, 0x80}}, /* ¡ */
    {0x00BF, 4, 7, 2, 5, {0x20, 0x00, 0x20, 0x40, 0x80, 0x90, 0x60}}, /* ¿ */
    {0x00AB, 5, 5, 0, 6, {0x28, 0x50, 0xA0, 0x50, 0x28}}, /* « */
    {0x00BB, 5, 5, 0, 6, {0xA0, 0x50, 0x28, 0x50, 0xA0}}, /* » */
    {0x00BA, 3, 4, 3, 4, {0x40, 0xA0, 0x40, 0xE0}}, /* º */
    {0x00AA, 3, 4, 3, 4, {0x60, 0xA0, 0x60, 0xE0}}, /* ª */
};

static const Extra* latin_extra(uint16_t cp) {
    for(size_t i = 0; i < sizeof(extras) / sizeof(extras[0]); i++)
        if(extras[i].cp == cp) return &extras[i];
    return NULL;
}

typedef struct {
    int w, h, xo, yo, dx;
} Box;

static bool glyph_box(u8g2_t* u8g2, uint16_t cp, Box* b) {
    const uint8_t* g = u8g2_font_get_glyph_data(u8g2, cp);
    if(!g) return false;
    u8g2_font_decode_t d = {0};
    d.decode_ptr = g;
    d.decode_bit_pos = 0;
    b->w = u8g2_font_decode_get_unsigned_bits(&d, u8g2->font_info.bits_per_char_width);
    b->h = u8g2_font_decode_get_unsigned_bits(&d, u8g2->font_info.bits_per_char_height);
    b->xo = u8g2_font_decode_get_signed_bits(&d, u8g2->font_info.bits_per_char_x);
    b->yo = u8g2_font_decode_get_signed_bits(&d, u8g2->font_info.bits_per_char_y);
    b->dx = u8g2_font_decode_get_signed_bits(&d, u8g2->font_info.bits_per_delta_x);
    return true;
}

static bool decompose(uint16_t cp, char* base, int* mark) {
    if(cp < 0xC0 || cp > 0xFF) return false;
    char b = latin_base[cp - 0xC0];
    if(b == ' ') return false;
    *base = b;
    *mark = latin_mark[cp - 0xC0] - '0';
    return true;
}

static void put_rows(u8g2_t* u8g2, int x, int top, const uint8_t* rows, int w, int h) {
    for(int r = 0; r < h; r++)
        for(int c = 0; c < w; c++)
            if(rows[r] & (0x80 >> c)) u8g2_DrawPixel(u8g2, x + c, top + r);
}

static int alt_glyph(u8g2_t* u8g2, const uint8_t* alt, bool bold, uint16_t cp, int x, int y, bool draw) {
    const uint8_t* cur = u8g2->font;
    int w = 0;
    u8g2_SetFont(u8g2, alt);
    if(u8g2_font_get_glyph_data(u8g2, cp)) {
        if(draw) {
            w = u8g2_DrawGlyph(u8g2, x, y, cp);
            if(bold) u8g2_DrawGlyph(u8g2, x + 1, y, cp);
        } else {
            w = u8g2_GetGlyphWidth(u8g2, cp);
        }
        if(bold && w > 0) w++;
    }
    u8g2_SetFont(u8g2, cur);
    return w;
}

int cp0_latin_glyph(u8g2_t* u8g2, int x, int y, uint16_t cp, bool draw) {
    if(cp < 0xA0) return 0;
    bool bold;
    const uint8_t* alt = latin_alt_font(u8g2->font, cp, &bold);
    if(alt) {
        int w = alt_glyph(u8g2, alt, bold, cp, x, y, draw);
        if(w > 0) return w;
    }
    if(u8g2->font_decode.dir != 0) return 0;

    char base;
    int mark;
    if(decompose(cp, &base, &mark)) {
        Box b, xb;
        if(!glyph_box(u8g2, (uint8_t)base, &b)) return 0;
        if(!draw) return b.dx;
        int left = x + b.xo, top = y - b.h - b.yo, bottom = y - b.yo - 1;
        bool dotless = base == 'i';
        int xtop = glyph_box(u8g2, 'x', &xb) ? y - xb.h - xb.yo : top;
        if(dotless) {
            /* ı: the stem of i up to the x-height, the accent replaces the dot */
            for(int c = 0; c < b.w; c++)
                u8g2_DrawVLine(u8g2, left + c, xtop, bottom - xtop + 1);
            top = xtop;
        } else {
            u8g2_DrawGlyph(u8g2, x, y, (uint8_t)base);
        }
        const Mark* m = &marks[mark];
        if(mark == MarkCedilla) {
            put_rows(u8g2, left + (b.w - m->w + 1) / 2, bottom + 1, m->rows, m->w, m->h);
            return b.dx;
        }
        /* lower case: one blank row between letter and accent;
         * capitals and tall letters: the accent sits right on top */
        bool small = top >= xtop;
        int mtop = top - m->h - (small ? 1 : 0);
        if(mark == MarkDiaer) {
            /* the dots go over the outer strokes of narrow letters */
            int x0 = left + (b.w > 4 ? 1 : 0);
            int x1 = left + b.w - 1 - (b.w > 4 ? 1 : 0);
            if(x1 - x0 < 2) {
                x0 = left + (b.w - 3) / 2;
                x1 = x0 + 2;
            }
            u8g2_DrawPixel(u8g2, x0, mtop);
            u8g2_DrawPixel(u8g2, x1, mtop);
        } else {
            put_rows(u8g2, left + (b.w - m->w + 1) / 2, mtop, m->rows, m->w, m->h);
        }
        return b.dx;
    }

    const Extra* e = latin_extra(cp);
    if(e) {
        if(draw) {
            int bottom = y - 1 + e->below;
            put_rows(u8g2, x, bottom - e->h + 1, e->rows, e->w, e->h);
        }
        return e->adv;
    }
    return 0;
}
