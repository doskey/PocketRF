#include <furi_hal_light.h>
#include <cp0_light.h>
#include <cp0_platform.h>
#include <furi.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>

#define TAG "FuriHalLight"

static struct {
    uint8_t value[3]; /* r, g, b */
    bool blink;
    uint8_t blink_brightness;
    Light blink_light;
    uint16_t on_time, period; /* ms */
    uint64_t blink_start_us;
    char backlight[128];
    int backlight_max;
    int backlight_last;
    int backlight_start; /* sysfs level found at start, -1 unknown */
} light = {.backlight_last = -1, .backlight_start = -1};

static void light_backlight_find(void) {
    const char* base = "/sys/class/backlight";
    DIR* dir = opendir(base);
    if(!dir) return;
    struct dirent* e;
    while((e = readdir(dir))) {
        if(e->d_name[0] == '.') continue;
        char path[160];
        snprintf(path, sizeof(path), "%s/%s/max_brightness", base, e->d_name);
        FILE* f = fopen(path, "r");
        if(!f) continue;
        int max = 0;
        if(fscanf(f, "%d", &max) == 1 && max > 0) {
            light.backlight_max = max;
            snprintf(light.backlight, sizeof(light.backlight), "%s/%s/brightness", base, e->d_name);
        }
        fclose(f);
        if(light.backlight_max) break;
    }
    closedir(dir);
}

static void light_backlight_set(uint8_t value) {
    if(!light.backlight_max || value == light.backlight_last) return;
    light.backlight_last = value;
    FILE* f = fopen(light.backlight, "w");
    if(!f) return;
    int level = (value * light.backlight_max + 254) / 255;
    if(value && level == 0) level = 1;
    fprintf(f, "%d", level);
    fclose(f);
}

void furi_hal_light_init(void) {
    light_backlight_find();
    if(!light.backlight_max) return;
    FILE* f = fopen(light.backlight, "r");
    if(f) {
        if(fscanf(f, "%d", &light.backlight_start) != 1) light.backlight_start = -1;
        fclose(f);
    }
    /* Started while the screen was dark (e.g. after a crash): come back lit. */
    if(light.backlight_start == 0) light.backlight_start = -1;
    FURI_LOG_I(TAG, "backlight %s, level %d", light.backlight, light.backlight_start);
}

void cp0_light_restore_backlight(void) {
    if(!light.backlight_max) return;
    int level = light.backlight_start >= 0 ? light.backlight_start :
                                             light.backlight_max * 6 / 10;
    FILE* f = fopen(light.backlight, "w");
    if(!f) return;
    fprintf(f, "%d", level);
    fclose(f);
}

static void light_show(const uint8_t rgb[3]) {
    cp0_io_set_led(rgb[0], rgb[1], rgb[2]);
}

void furi_hal_light_set(Light light_mask, uint8_t value) {
    if(light_mask & LightRed) light.value[0] = value;
    if(light_mask & LightGreen) light.value[1] = value;
    if(light_mask & LightBlue) light.value[2] = value;
    if(light_mask & LightBacklight) light_backlight_set(value);
    if(!light.blink) light_show(light.value);
}

void furi_hal_light_blink_start(Light light_mask, uint8_t brightness, uint16_t on_time, uint16_t period) {
    light.blink_light = light_mask;
    light.blink_brightness = brightness;
    light.on_time = on_time;
    light.period = period ? period : 1;
    light.blink_start_us = cp0_time_us();
    light.blink = true;
}

void furi_hal_light_blink_stop(void) {
    light.blink = false;
    light_show(light.value);
}

void furi_hal_light_blink_set_color(Light light_mask) {
    light.blink_light = light_mask;
}

void furi_hal_light_sequence(const char* sequence) {
    /* Sequence characters as in upstream: R G B r g b (on/off) and . (wait) are
     * only used by the LED test in the debug app; apply the final state. */
    for(const char* c = sequence; c && *c; c++) {
        switch(*c) {
        case 'R': light.value[0] = 0xFF; break;
        case 'r': light.value[0] = 0; break;
        case 'G': light.value[1] = 0xFF; break;
        case 'g': light.value[1] = 0; break;
        case 'B': light.value[2] = 0xFF; break;
        case 'b': light.value[2] = 0; break;
        default: break;
        }
    }
    light_show(light.value);
}

void cp0_light_tick(void) {
    if(!light.blink) return;
    uint64_t ms = (cp0_time_us() - light.blink_start_us) / 1000;
    bool on = (ms % light.period) < light.on_time;
    uint8_t rgb[3] = {0, 0, 0};
    if(on) {
        if(light.blink_light & LightRed) rgb[0] = light.blink_brightness;
        if(light.blink_light & LightGreen) rgb[1] = light.blink_brightness;
        if(light.blink_light & LightBlue) rgb[2] = light.blink_brightness;
    }
    light_show(rgb);
}

/* Default when linked without the platform IO layer (unit tests). */
__attribute__((weak)) void cp0_io_set_led(uint8_t r, uint8_t g, uint8_t b) {
    (void)r;
    (void)g;
    (void)b;
}
