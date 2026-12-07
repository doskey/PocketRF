#include "cp0_io.h"
#include <cp0_gpio.h>
#include <cp0_platform.h>
#include <cp0_light.h>
#include <furi.h>
#include <furi_hal_resources.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cp0_cjk.h"

#define TAG "Cp0Io"

#define CP0_IO_POLL_MS 4

/* Scaling of the 128x64 Flipper frame onto the 320x170 LCD (POCKETRF_SCALE):
 *   fit  (default) 2.5x, 320x160: full width, aspect kept, 5 px bars
 *   fill           320x170, slightly stretched vertically, no bars
 *   2              2x, 256x128: every Flipper pixel the same size */
static struct {
    int w, h, ox, oy;
    int16_t src_x[CP0_LCD_WIDTH]; /* LCD column -> Flipper column, -1 outside */
    int16_t src_y[CP0_LCD_HEIGHT];
} cp0_scale;

static void cp0_scale_init(void) {
    const char* mode = getenv("POCKETRF_SCALE");
    if(mode && strcmp(mode, "2") == 0) {
        cp0_scale.w = CP0_FLIPPER_WIDTH * 2;
        cp0_scale.h = CP0_FLIPPER_HEIGHT * 2;
    } else if(mode && strcmp(mode, "fill") == 0) {
        cp0_scale.w = CP0_LCD_WIDTH;
        cp0_scale.h = CP0_LCD_HEIGHT;
    } else {
        cp0_scale.w = CP0_LCD_WIDTH;
        cp0_scale.h = CP0_LCD_WIDTH * CP0_FLIPPER_HEIGHT / CP0_FLIPPER_WIDTH;
    }
    cp0_scale.ox = (CP0_LCD_WIDTH - cp0_scale.w) / 2;
    cp0_scale.oy = (CP0_LCD_HEIGHT - cp0_scale.h) / 2;
    for(int x = 0; x < CP0_LCD_WIDTH; x++) {
        int d = x - cp0_scale.ox;
        cp0_scale.src_x[x] = (d < 0 || d >= cp0_scale.w) ? -1 :
                                                            (int16_t)(d * CP0_FLIPPER_WIDTH / cp0_scale.w);
    }
    for(int y = 0; y < CP0_LCD_HEIGHT; y++) {
        int d = y - cp0_scale.oy;
        cp0_scale.src_y[y] = (d < 0 || d >= cp0_scale.h) ? -1 :
                                                            (int16_t)(d * CP0_FLIPPER_HEIGHT / cp0_scale.h);
    }
}

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

typedef struct {
    const char* name;
    uint16_t pixel_on;
    uint16_t pixel_off;
    uint16_t margin;
} Cp0Theme;

static Cp0Theme cp0_themes[] = {
    {"orange", 0, 0, 0}, /* Flipper LCD: black pixels on an orange backlight */
    {"white", 0, 0, 0},
    {"dark", 0, 0, 0},
};

static struct {
    const Cp0IoBackend* backend;
    const Cp0Theme* theme;
    FuriMutex* mutex;
    uint8_t frame[CP0_FLIPPER_FB_SIZE];
    Cp0CjkOverlay cjk; /* sharp CJK glyphs of the committed frame */
    Cp0CjkOverlay cjk_render; /* copy owned by the IO thread */
    volatile bool dirty;
    volatile uint32_t led; /* 0x00RRGGBB */
    volatile bool quit;
    FuriMessageQueue* chars;
    uint16_t lcd[CP0_LCD_WIDTH * CP0_LCD_HEIGHT];
} cp0_io;

static void cp0_io_themes_init(void) {
    cp0_themes[0].pixel_on = rgb565(0x00, 0x00, 0x00);
    cp0_themes[0].pixel_off = rgb565(0xFE, 0x8A, 0x2C);
    cp0_themes[0].margin = rgb565(0x10, 0x10, 0x10);
    cp0_themes[1].pixel_on = rgb565(0x00, 0x00, 0x00);
    cp0_themes[1].pixel_off = rgb565(0xF0, 0xF0, 0xF0);
    cp0_themes[1].margin = rgb565(0x20, 0x20, 0x20);
    cp0_themes[2].pixel_on = rgb565(0xFE, 0x8A, 0x2C);
    cp0_themes[2].pixel_off = rgb565(0x00, 0x00, 0x00);
    cp0_themes[2].margin = rgb565(0x00, 0x00, 0x00);
}

static inline bool frame_pixel(const uint8_t* fb, int x, int y) {
    /* u8g2 vertical_top_lsb: 16 tiles per page row, 8 rows of pixels per byte */
    return fb[(y / 8) * CP0_FLIPPER_WIDTH + x] & (1u << (y & 7));
}

#define CP0_LED_MAX 6

static void cp0_io_render_led(void) {
    const Cp0Theme* t = cp0_io.theme;
    uint32_t led = cp0_io.led;
    /* The LED sits in the top bar; with no bar (fill) it is left out. */
    int size = cp0_scale.oy - 1;
    if(size > CP0_LED_MAX) size = CP0_LED_MAX;
    if(size < 3) return;
    uint16_t c = led ? rgb565(led >> 16, led >> 8, led) : t->margin;
    int x0 = CP0_LCD_WIDTH - size - 4, y0 = (cp0_scale.oy - size) / 2;
    for(int y = 0; y < size; y++)
        for(int x = 0; x < size; x++) {
            bool corner = (x == 0 || x == size - 1) && (y == 0 || y == size - 1);
            cp0_io.lcd[(y0 + y) * CP0_LCD_WIDTH + x0 + x] = corner ? t->margin : c;
        }
}

void cp0_io_set_led(uint8_t r, uint8_t g, uint8_t b) {
    uint32_t v = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    if(v != cp0_io.led) {
        cp0_io.led = v;
        cp0_io.dirty = true;
    }
}

/* LCD span [*lo, *hi) of Flipper span [v, v + n) along one axis. */
static void cp0_scale_span(int v, int n, int src_len, int dst_len, int origin, int* lo, int* hi) {
    *lo = origin + (v * dst_len + src_len - 1) / src_len;
    *hi = origin + ((v + n) * dst_len + src_len - 1) / src_len;
}

/* Sharp CJK glyphs, drawn at LCD resolution over the scaled frame. Where the
 * scale leaves a character less than 20 LCD pixels (POCKETRF_SCALE=2), the
 * 8 px glyph in the frame is already sharp and is left as it is. */
/* False if the frame no longer shows the glyph's 8 px form where the glyph
 * still owns pixels: something wrote the frame without going through the
 * canvas (e.g. an overlay drawn into the frame copy). Then the 8 px glyph,
 * as the frame has it, is the safer thing to show. */
static bool cp0_io_cjk_intact(const uint8_t* fb, const Cp0CjkOverlay* ov, int i) {
    const Cp0CjkGlyph* g = &ov->glyph[i];
    for(int r = 0; r < 8; r++)
        for(int c = 0; c < g->adv; c++) {
            int x = g->x + c, y = g->top + r;
            if(x < 0 || x >= CP0_FLIPPER_WIDTH || y < 0 || y >= CP0_FLIPPER_HEIGHT) continue;
            if(ov->owner[y][x] != i + 1) continue;
            bool want = (g->rec[8 + r] & (0x80 >> c)) ? g->fg : (g->under[r] & (0x80 >> c)) != 0;
            if(frame_pixel(fb, x, y) != want) return false;
        }
    return true;
}

static void cp0_io_render_cjk(const uint8_t* fb, const Cp0CjkOverlay* ov) {
    const Cp0Theme* t = cp0_io.theme;
    for(int i = 0; i < ov->count; i++) {
        const Cp0CjkGlyph* g = &ov->glyph[i];
        if(!cp0_io_cjk_intact(fb, ov, i)) continue;
        int x0, x1, y0, y1, w, h;
        cp0_scale_span(g->x, g->adv, CP0_FLIPPER_WIDTH, cp0_scale.w, cp0_scale.ox, &x0, &x1);
        cp0_scale_span(g->top, 8, CP0_FLIPPER_HEIGHT, cp0_scale.h, cp0_scale.oy, &y0, &y1);
        if(y1 - y0 < 20) continue;
        cp0_cjk_sharp_size(g, &w, &h);
        int gx0 = x0 + (x1 - x0 - w) / 2, gy0 = y0 + (y1 - y0 - h) / 2 - cp0_cjk_sharp_lift(g);
        for(int y = MAX(y0, cp0_scale.oy); y < MIN(y1, cp0_scale.oy + cp0_scale.h); y++) {
            int sy = cp0_scale.src_y[y];
            if(sy < 0) continue;
            uint16_t* row = &cp0_io.lcd[y * CP0_LCD_WIDTH];
            for(int x = MAX(x0, cp0_scale.ox); x < MIN(x1, cp0_scale.ox + cp0_scale.w); x++) {
                int sx = cp0_scale.src_x[x];
                if(sx < 0 || ov->owner[sy][sx] != i + 1) continue;
                bool on = cp0_cjk_sharp_pixel(g, x - gx0, y - gy0) ?
                              g->fg :
                              (g->under[sy - g->top] & (0x80 >> (sx - g->x))) != 0;
                row[x] = on ? t->pixel_on : t->pixel_off;
            }
        }
    }
}

static void cp0_io_render(const uint8_t* fb) {
    const Cp0Theme* t = cp0_io.theme;
    for(size_t i = 0; i < CP0_LCD_WIDTH * CP0_LCD_HEIGHT; i++) cp0_io.lcd[i] = t->margin;
    cp0_io_render_led();
    int prev = -1;
    for(int y = cp0_scale.oy; y < cp0_scale.oy + cp0_scale.h; y++) {
        uint16_t* row = &cp0_io.lcd[y * CP0_LCD_WIDTH];
        int sy = cp0_scale.src_y[y];
        if(sy == prev) {
            memcpy(row + cp0_scale.ox, row - CP0_LCD_WIDTH + cp0_scale.ox, cp0_scale.w * sizeof(uint16_t));
            continue;
        }
        prev = sy;
        for(int x = cp0_scale.ox; x < cp0_scale.ox + cp0_scale.w; x++) {
            row[x] = frame_pixel(fb, cp0_scale.src_x[x], sy) ? t->pixel_on : t->pixel_off;
        }
    }
    cp0_io_render_cjk(fb, &cp0_io.cjk_render);
}

void cp0_io_frame(const uint8_t* buffer) {
    if(!cp0_io.mutex) return;
    furi_mutex_acquire(cp0_io.mutex, FuriWaitForever);
    memcpy(cp0_io.frame, buffer, CP0_FLIPPER_FB_SIZE);
    cp0_cjk_overlay_copy(&cp0_io.cjk, cp0_cjk_overlay());
    cp0_io.dirty = true;
    furi_mutex_release(cp0_io.mutex);
}

void cp0_io_last_frame(uint8_t out[CP0_FLIPPER_FB_SIZE]) {
    furi_mutex_acquire(cp0_io.mutex, FuriWaitForever);
    memcpy(out, cp0_io.frame, CP0_FLIPPER_FB_SIZE);
    furi_mutex_release(cp0_io.mutex);
}

bool cp0_io_save_pgm(const char* path) {
    uint8_t fb[CP0_FLIPPER_FB_SIZE];
    cp0_io_last_frame(fb);
    FILE* f = fopen(path, "wb");
    if(!f) return false;
    fprintf(f, "P5\n%d %d\n255\n", CP0_FLIPPER_WIDTH, CP0_FLIPPER_HEIGHT);
    for(int y = 0; y < CP0_FLIPPER_HEIGHT; y++) {
        for(int x = 0; x < CP0_FLIPPER_WIDTH; x++) {
            fputc(frame_pixel(fb, x, y) ? 0 : 255, f);
        }
    }
    fclose(f);
    return true;
}

/* Write the LCD image as last rendered (320x170 PPM). Call from the IO thread
 * (the script player runs there). */
bool cp0_io_save_lcd(const char* path) {
    FILE* f = fopen(path, "wb");
    if(!f) return false;
    fprintf(f, "P6\n%d %d\n255\n", CP0_LCD_WIDTH, CP0_LCD_HEIGHT);
    for(size_t i = 0; i < CP0_LCD_WIDTH * CP0_LCD_HEIGHT; i++) {
        uint16_t c = cp0_io.lcd[i];
        uint8_t rgb[3] = {
            (uint8_t)((c >> 8) & 0xF8), (uint8_t)((c >> 3) & 0xFC), (uint8_t)((c << 3) & 0xF8)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return true;
}

void cp0_io_key(Cp0Key key, bool pressed) {
    switch(key) {
    case Cp0KeyUp:
        cp0_gpio_button_set(InputKeyUp, pressed);
        break;
    case Cp0KeyDown:
        cp0_gpio_button_set(InputKeyDown, pressed);
        break;
    case Cp0KeyLeft:
        cp0_gpio_button_set(InputKeyLeft, pressed);
        break;
    case Cp0KeyRight:
        cp0_gpio_button_set(InputKeyRight, pressed);
        break;
    case Cp0KeyOk:
        cp0_gpio_button_set(InputKeyOk, pressed);
        break;
    case Cp0KeyBack:
        cp0_gpio_button_set(InputKeyBack, pressed);
        break;
    case Cp0KeyQuit:
        if(pressed) cp0_io.quit = true;
        break;
    default:
        break;
    }
}

void cp0_io_char(uint32_t ch) {
    if(cp0_io.chars) furi_message_queue_put(cp0_io.chars, &ch, 0);
}

bool cp0_io_char_get(uint32_t* ch) {
    return cp0_io.chars && furi_message_queue_get(cp0_io.chars, ch, 0) == FuriStatusOk;
}

/* Async-signal-safe: SIGTERM/SIGINT/SIGHUP take the normal quit path. */
void cp0_io_request_quit(void) {
    cp0_io.quit = true;
}

bool cp0_io_quit_requested(void) {
    return cp0_io.quit;
}

static const Cp0IoBackend* cp0_io_pick_backend(void) {
    const char* wanted = getenv("POCKETRF_DISPLAY");
    const Cp0IoBackend* candidates[] = {
        &cp0_io_backend_fbdev, &cp0_io_backend_sdl, &cp0_io_backend_headless};
    for(size_t i = 0; i < COUNT_OF(candidates); i++) {
        if(wanted && strcmp(wanted, candidates[i]->name) != 0) continue;
        if(!wanted && candidates[i] == &cp0_io_backend_sdl && !getenv("DISPLAY") &&
           !getenv("WAYLAND_DISPLAY"))
            continue;
        if(candidates[i]->init()) return candidates[i];
        FURI_LOG_W(TAG, "backend %s unavailable", candidates[i]->name);
    }
    furi_check(cp0_io_backend_headless.init());
    return &cp0_io_backend_headless;
}

static void cp0_io_restore(const char* message) {
    UNUSED(message);
    if(cp0_io.backend && cp0_io.backend->deinit) cp0_io.backend->deinit();
    cp0_io.backend = NULL;
}

/* Flipper ISR stand-in: GPIO edges and polled hooks, every 1 ms tick. */
static int32_t cp0_irq_thread(void* context) {
    UNUSED(context);
    for(;;) {
        cp0_irq_dispatch();
        furi_delay_tick(1);
    }
    return 0;
}

void cp0_irq_start(void) {
    FuriThread* thread = furi_thread_alloc_service("Cp0Irq", 4096, cp0_irq_thread, NULL);
    furi_thread_set_priority(thread, FuriThreadPriorityIsr);
    furi_thread_start(thread);
}

static int32_t cp0_io_thread(void* context) {
    UNUSED(context);
    for(;;) {
        cp0_io.backend->poll();
        if(cp0_io.backend != &cp0_io_backend_headless) cp0_script_poll();
        cp0_light_tick();
        if(cp0_io.quit) {
            FURI_LOG_I(TAG, "quit requested");
            cp0_platform_exit(0);
        }
        if(cp0_io.dirty) {
            uint8_t fb[CP0_FLIPPER_FB_SIZE];
            furi_mutex_acquire(cp0_io.mutex, FuriWaitForever);
            memcpy(fb, cp0_io.frame, sizeof(fb));
            cp0_cjk_overlay_copy(&cp0_io.cjk_render, &cp0_io.cjk);
            cp0_io.dirty = false;
            furi_mutex_release(cp0_io.mutex);
            cp0_io_render(fb);
            cp0_io.backend->present(cp0_io.lcd);
        }
        furi_delay_ms(CP0_IO_POLL_MS);
    }
    return 0;
}

void cp0_io_start(void) {
    cp0_io_themes_init();
    cp0_scale_init();
    cp0_io.theme = &cp0_themes[0];
    const char* theme = getenv("POCKETRF_THEME");
    for(size_t i = 0; theme && i < COUNT_OF(cp0_themes); i++) {
        if(strcmp(theme, cp0_themes[i].name) == 0) cp0_io.theme = &cp0_themes[i];
    }
    cp0_io.mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    cp0_io.chars = furi_message_queue_alloc(64, sizeof(uint32_t));
    cp0_io.backend = cp0_io_pick_backend();
    cp0_crash_hook = cp0_io_restore;
    if(cp0_io.backend != &cp0_io_backend_headless) cp0_script_open();
    FURI_LOG_I(TAG, "display backend: %s", cp0_io.backend->name);

    cp0_irq_start();

    FuriThread* thread = furi_thread_alloc_service("Cp0Io", 4096, cp0_io_thread, NULL);
    furi_thread_set_priority(thread, FuriThreadPriorityHighest);
    furi_thread_start(thread);
}
