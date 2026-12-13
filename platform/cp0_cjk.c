#include "cp0_cjk.h"
#include "cp0_latin.h"
#include <furi.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAG "Cp0Cjk"

#define CJK_HEADER 16
#define CJK_REC    36
#define CJK12_REC  28

#ifndef POCKETRF_FONTS_DIR
#define POCKETRF_FONTS_DIR "/usr/share/pocketrf/fonts"
#endif

static struct {
    const uint8_t* recs;
    uint32_t count;
    const uint8_t* recs12; /* 12 px glyphs for large text, may be absent */
    uint32_t count12;
    bool large;
    /* regional glyph shapes (ja, ko, zh_tw): looked up before the base font */
    const uint8_t* var;
    uint32_t var_count;
    const uint8_t* var12;
    uint32_t var12_count;
    Cp0CjkOverlay overlay;
} cjk;

static inline uint32_t rd32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static const uint8_t* cjk_map(const char* path, const char* magic, uint32_t rec, uint32_t* count) {
    if(!path) return NULL;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if(fd < 0) return NULL;
    struct stat st;
    void* map = MAP_FAILED;
    if(fstat(fd, &st) == 0 && st.st_size >= CJK_HEADER)
        map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if(map == MAP_FAILED) return NULL;
    const uint8_t* p = map;
    uint32_t n = rd32(p + 8);
    if(memcmp(p, magic, 8) != 0 || (uint64_t)CJK_HEADER + (uint64_t)n * rec > (uint64_t)st.st_size) {
        munmap(map, st.st_size);
        FURI_LOG_E(TAG, "%s: not a PocketRF CJK font", path);
        return NULL;
    }
    *count = n;
    FURI_LOG_I(TAG, "%s: %lu glyphs", path, (unsigned long)n);
    return p + CJK_HEADER;
}

static bool cjk_load12(const char* path) {
    cjk.recs12 = cjk_map(path, "PRFCJK\0\2", CJK12_REC, &cjk.count12);
    return cjk.recs12 != NULL;
}

static const uint8_t* cjk_search(const uint8_t* recs, uint32_t count, uint32_t size, uint16_t cp) {
    uint32_t lo = 0, hi = count;
    while(lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        uint32_t v = rd32(recs + mid * size);
        if(v == cp) return recs + mid * size;
        if(v < cp)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

static const uint8_t* cjk_find12(uint16_t cp) {
    const uint8_t* r = cjk.var12 ? cjk_search(cjk.var12, cjk.var12_count, CJK12_REC, cp) : NULL;
    return r ? r : cjk_search(cjk.recs12, cjk.count12, CJK12_REC, cp);
}

void cp0_cjk_set_large(bool large) {
    cjk.large = large;
}

static bool cjk_load(const char* path) {
    if(!path) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if(fd < 0) return false;
    struct stat st;
    void* map = MAP_FAILED;
    if(fstat(fd, &st) == 0 && st.st_size >= CJK_HEADER)
        map = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if(map == MAP_FAILED) return false;
    const uint8_t* p = map;
    uint32_t count = rd32(p + 8);
    if(memcmp(p, "PRFCJK\0\1", 8) != 0 ||
       (uint64_t)CJK_HEADER + (uint64_t)count * CJK_REC > (uint64_t)st.st_size) {
        munmap(map, st.st_size);
        FURI_LOG_E(TAG, "%s: not a PocketRF CJK font", path);
        return false;
    }
    cjk.recs = p + CJK_HEADER;
    cjk.count = count;
    FURI_LOG_I(TAG, "%s: %lu glyphs", path, (unsigned long)count);
    return true;
}

static const uint8_t* cjk_find(uint16_t cp) {
    const uint8_t* r = cjk.var ? cjk_search(cjk.var, cjk.var_count, CJK_REC, cp) : NULL;
    return r ? r : cjk_search(cjk.recs, cjk.count, CJK_REC, cp);
}

/* Variant files are mapped once and kept. */
static struct {
    char name[8];
    const uint8_t* recs;
    uint32_t count;
    const uint8_t* recs12;
    uint32_t count12;
} cjk_variants[4];

static void cjk_map_variant(const char* name, const char* file, const char* magic, uint32_t rec,
                            const uint8_t** recs, uint32_t* count) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s-%s.bin", POCKETRF_FONTS_DIR, file, name);
    *recs = cjk_map(path, magic, rec, count);
#ifdef POCKETRF_SOURCE_FONTS_DIR
    if(!*recs) {
        snprintf(path, sizeof(path), "%s/%s-%s.bin", POCKETRF_SOURCE_FONTS_DIR, file, name);
        *recs = cjk_map(path, magic, rec, count);
    }
#endif
}

void cp0_cjk_set_variant(const char* name) {
    if(!name || !name[0]) {
        cjk.var = cjk.var12 = NULL;
        return;
    }
    size_t i;
    for(i = 0; i < sizeof(cjk_variants) / sizeof(cjk_variants[0]); i++) {
        if(cjk_variants[i].name[0] == '\0') {
            snprintf(cjk_variants[i].name, sizeof(cjk_variants[i].name), "%s", name);
            cjk_map_variant(name, "pocketrf-cjk", "PRFCJK\0\1", CJK_REC, &cjk_variants[i].recs,
                            &cjk_variants[i].count);
            cjk_map_variant(name, "pocketrf-cjk12", "PRFCJK\0\2", CJK12_REC,
                            &cjk_variants[i].recs12, &cjk_variants[i].count12);
            break;
        }
        if(strcmp(cjk_variants[i].name, name) == 0) break;
    }
    if(i == sizeof(cjk_variants) / sizeof(cjk_variants[0])) return;
    /* clear first so a reader never pairs one variant's count with another's records */
    cjk.var = cjk.var12 = NULL;
    cjk.var_count = cjk_variants[i].count;
    cjk.var12_count = cjk_variants[i].count12;
    cjk.var = cjk_variants[i].recs;
    cjk.var12 = cjk_variants[i].recs12;
}

static inline bool frame_get(u8g2_t* u8g2, int x, int y) {
    return u8g2->tile_buf_ptr[(y / 8) * 128 + x] & (1u << (y & 7));
}

/* Large glyphs: the main menu, and every bold (FontPrimary) text, whose
 * Latin letters are taller and heavier than the 10 px glyphs. */
static inline bool cjk_large(u8g2_t* u8g2) {
    return cjk.large || u8g2->font == u8g2_font_helvB08_tr;
}

static int8_t cjk_width(u8g2_t* u8g2, uint16_t cp) {
    int lw = cp0_latin_glyph(u8g2, 0, 0, cp, false);
    if(lw > 0) return (int8_t)lw;
    const uint8_t* rec = cjk_find(cp);
    if(!rec) return 0;
    if(cjk_large(u8g2) && rec[4] == 8 && cjk_find12(cp)) return CP0_CJK_LARGE_CELL;
    return (int8_t)rec[4];
}

bool cp0_cjk_frame_glyph_bit(const Cp0CjkGlyph* g, int c, int r) {
    int o = g->rec12 ? 1 : 0; /* large cells show the 8 px glyph inset by 1 */
    c -= o;
    r -= o;
    if(c < 0 || r < 0 || c >= 8 || r >= 8) return false;
    return g->rec[8 + r] & (0x80 >> c);
}

static u8g2_uint_t cjk_draw_ov(
    u8g2_t* u8g2,
    u8g2_uint_t ux,
    u8g2_uint_t uy,
    uint16_t cp,
    Cp0CjkOverlay* ov) {
    const uint8_t* rec = cjk_find(cp);
    if(!rec) return 0;
    const uint8_t* rec12 = (cjk_large(u8g2) && ov == &cjk.overlay && rec[4] == 8) ? cjk_find12(cp) : NULL;
    uint8_t adv = rec12 ? CP0_CJK_LARGE_CELL : rec[4];
    uint8_t rows = rec12 ? CP0_CJK_LARGE_CELL : 8;
    /* u8g2 coordinates wrap below 0; the canvas never draws text beyond +-32k */
    int x = (int16_t)ux, top = (int16_t)uy - (rows - 1);
    if(u8g2->font_decode.dir != 0) return adv; /* rotated text: not supported */

    uint16_t under[CP0_CJK_LARGE_CELL] = {0};
    for(int r = 0; r < rows; r++)
        for(int c = 0; c < adv; c++) {
            int px = x + c, py = top + r;
            if(px >= 0 && px < 128 && py >= 0 && py < 64 && frame_get(u8g2, px, py))
                under[r] |= 0x8000 >> c;
        }

    Cp0CjkGlyph tmp = {.rec = rec, .rec12 = rec12};
    for(int r = 0; r < rows; r++)
        for(int c = 0; c < adv; c++)
            if(cp0_cjk_frame_glyph_bit(&tmp, c, r)) u8g2_DrawPixel(u8g2, x + c, top + r);

    /* XOR text has no single colour; it stays in its 8 px form */
    if(!ov || u8g2->draw_color > 1 || ov->count >= CP0_CJK_MAX_GLYPHS) return adv;
    Cp0CjkGlyph* g = &ov->glyph[ov->count++];
    g->x = x;
    g->top = top;
    g->adv = adv;
    g->rows = rows;
    g->fg = u8g2->draw_color;
    g->bold = u8g2->font == u8g2_font_helvB08_tr;
    memcpy(g->under, under, sizeof(under));
    g->rec = rec;
    g->rec12 = rec12;
    for(int r = 0; r < rows; r++)
        for(int c = 0; c < adv; c++) {
            int px = x + c, py = top + r;
            if(px >= 0 && px < 128 && py >= 0 && py < 64) ov->owner[py][px] = ov->count;
        }
    return adv;
}

static u8g2_uint_t cjk_draw(u8g2_t* u8g2, u8g2_uint_t ux, u8g2_uint_t uy, uint16_t cp) {
    int lw = cp0_latin_glyph(u8g2, (int16_t)ux, (int16_t)uy, cp, true);
    if(lw > 0) return lw;
    return cjk_draw_ov(u8g2, ux, uy, cp, &cjk.overlay);
}

uint8_t cp0_cjk_draw_glyph(u8g2_t* u8g2, int x, int y, uint16_t cp, Cp0CjkOverlay* ov) {
    return cjk_draw_ov(u8g2, (u8g2_uint_t)x, (u8g2_uint_t)y, cp, ov);
}

uint8_t cp0_cjk_glyph_width(uint16_t cp) {
    const uint8_t* rec = cjk_find(cp);
    return rec ? rec[4] : 0;
}

/* Every pixel drawn after a glyph takes that pixel back from the overlay. */
static void cjk_hvline(u8g2_t* u8g2, u8g2_uint_t x, u8g2_uint_t y, u8g2_uint_t len, uint8_t dir) {
    Cp0CjkOverlay* ov = &cjk.overlay;
    if(ov->count) {
        if(dir == 0) {
            for(u8g2_uint_t i = 0; i < len && x + i < 128; i++)
                if(y < 64) ov->owner[y][x + i] = 0;
        } else {
            for(u8g2_uint_t i = 0; i < len && y + i < 64; i++)
                if(x < 128) ov->owner[y + i][x] = 0;
        }
    }
    u8g2_ll_hvline_vertical_top_lsb(u8g2, x, y, len, dir);
}

static void cjk_clear(u8g2_t* u8g2) {
    UNUSED(u8g2);
    if(cjk.overlay.count) {
        memset(cjk.overlay.owner, 0, sizeof(cjk.overlay.owner));
        cjk.overlay.count = 0;
    }
}

void cp0_cjk_setup(u8g2_t* u8g2) {
    if(!cjk.recs) {
        const char* env = getenv("POCKETRF_CJK_FONT");
        if(env) {
            /* a test font: its 12 px companion sits beside it as ...12.bin */
            char p12[512];
            const char* dot = strrchr(env, '.');
            if(dot && (size_t)(dot - env) + 8 < sizeof(p12)) {
                snprintf(p12, sizeof(p12), "%.*s12.bin", (int)(dot - env), env);
                cjk_load12(p12);
            }
        }
        if(!cjk.recs12) {
            (void)(cjk_load12(POCKETRF_FONTS_DIR "/pocketrf-cjk12.bin")
#ifdef POCKETRF_SOURCE_FONTS_DIR
                   || cjk_load12(POCKETRF_SOURCE_FONTS_DIR "/pocketrf-cjk12.bin")
#endif
            );
        }
        bool ok = (env && cjk_load(env)) || cjk_load(POCKETRF_FONTS_DIR "/pocketrf-cjk.bin")
#ifdef POCKETRF_SOURCE_FONTS_DIR
                  || cjk_load(POCKETRF_SOURCE_FONTS_DIR "/pocketrf-cjk.bin")
#endif
            ;
        if(!ok) {
            FURI_LOG_W(TAG, "no CJK font, non-ASCII text stays blank");
            return;
        }
    }
    u8g2->ll_hvline = cjk_hvline;
    u8g2_fallback_width = cjk_width;
    u8g2_fallback_draw = cjk_draw;
    u8g2_clear_hook = cjk_clear;
}

const Cp0CjkOverlay* cp0_cjk_overlay(void) {
    return &cjk.overlay;
}

void cp0_cjk_overlay_copy(Cp0CjkOverlay* dst, const Cp0CjkOverlay* src) {
    if(src->count || dst->count) memcpy(dst->owner, src->owner, sizeof(dst->owner));
    memcpy(dst->glyph, src->glyph, src->count * sizeof(src->glyph[0]));
    dst->count = src->count;
}

/* The sharp glyph: the 10 px glyph doubled (20 LCD pixels high), or the 8 px
 * one doubled where the 10 px font lacks the character. */
void cp0_cjk_sharp_size(const Cp0CjkGlyph* g, int* w, int* h) {
    if(g->rec12) {
        *w = 24;
        *h = 24;
    } else if(g->rec[5] & 1) {
        *w = g->rec[6] * 2;
        *h = 20;
    } else {
        *w = g->adv * 2;
        *h = 16;
    }
}

static bool sharp_bit(const Cp0CjkGlyph* g, int gx, int gy) {
    int w, h;
    cp0_cjk_sharp_size(g, &w, &h);
    if(gx < 0 || gy < 0 || gx >= w || gy >= h) return false;
    int c = gx / 2, r = gy / 2;
    if(g->rec12) {
        const uint8_t* row = g->rec12 + 4 + r * 2;
        return (row[0] | (row[1] << 8)) & (0x8000 >> c);
    }
    if(g->rec[5] & 1) {
        const uint8_t* row = g->rec + 16 + r * 2;
        return (row[0] | (row[1] << 8)) & (0x8000 >> c);
    }
    return g->rec[8 + r] & (0x80 >> c);
}

/* CJK glyphs leave the 10 px font's top row empty and use its descender row,
 * so they sit 2 LCD pixels lower than Flipper's capitals and digits; lift
 * them so both line up. Glyphs that use the top row stay where they are. */
int cp0_cjk_sharp_lift(const Cp0CjkGlyph* g) {
    if(g->rec12) return 0;
    if(!(g->rec[5] & 1)) return 0;
    return (g->rec[16] | g->rec[17]) ? 0 : 2;
}

/* Bold (FontPrimary) thickens strokes by one LCD pixel to the right and one
 * up, so vertical and horizontal strokes both grow from 2 to 3 pixels and
 * the 1-pixel-wide gaps of dense glyphs stay open. */
bool cp0_cjk_sharp_pixel(const Cp0CjkGlyph* g, int gx, int gy) {
    if(sharp_bit(g, gx, gy)) return true;
    if(!g->bold) return false;
    /* large glyphs are dense enough: thicken vertical strokes only */
    if(g->rec12) return sharp_bit(g, gx - 1, gy);
    return sharp_bit(g, gx - 1, gy) || sharp_bit(g, gx, gy + 1) || sharp_bit(g, gx - 1, gy + 1);
}
