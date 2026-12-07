/* Headless backend for tests and CI. With POCKETRF_SCRIPT=<file> it plays a
 * script, one command per line:
 *   wait <ms>            sleep
 *   press <key>          short press (up/down/left/right/ok/back)
 *   hold <key> <ms>      long press
 *   type <text>          queue typed characters
 *   shot <file.pgm>      save the current 128x64 frame
 *   lcd <file.ppm>       save the LCD image (320x170, as on the device)
 *   mark <text>          log a marker line (to line up logs with the script)
 *   quit                 exit PocketRF (exit code 0)
 */
#include "cp0_io.h"
#include <cp0_platform.h>
#include <furi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG "Cp0Headless"

static struct {
    FILE* script;
    uint64_t resume_at_us;
    Cp0Key held;
    uint64_t release_at_us;
} headless;

static Cp0Key headless_key(const char* name) {
    static const struct {
        const char* name;
        Cp0Key key;
    } keys[] = {
        {"up", Cp0KeyUp},
        {"down", Cp0KeyDown},
        {"left", Cp0KeyLeft},
        {"right", Cp0KeyRight},
        {"ok", Cp0KeyOk},
        {"back", Cp0KeyBack},
    };
    for(size_t i = 0; i < COUNT_OF(keys); i++) {
        if(strcmp(name, keys[i].name) == 0) return keys[i].key;
    }
    return Cp0KeyNone;
}

/* The script player also runs next to the fbdev/SDL backends, so a test can
 * drive the real device (screen, radio) without anyone pressing keys. */
void cp0_script_open(void) {
    const char* path = getenv("POCKETRF_SCRIPT");
    if(path && !headless.script) {
        headless.script = fopen(path, "r");
        if(!headless.script) FURI_LOG_E(TAG, "cannot open script %s", path);
    }
}

static bool headless_init(void) {
    cp0_script_open();
    return true;
}

static void headless_deinit(void) {
    if(headless.script) fclose(headless.script);
    headless.script = NULL;
}

static void headless_present(const uint16_t* rgb565) {
    UNUSED(rgb565);
}

void cp0_script_poll(void) {
    uint64_t now = cp0_time_us();
    if(headless.held != Cp0KeyNone) {
        if(now < headless.release_at_us) return;
        cp0_io_key(headless.held, false);
        headless.held = Cp0KeyNone;
        headless.resume_at_us = now + 150 * 1000; /* let the GUI settle */
        return;
    }
    if(!headless.script || now < headless.resume_at_us) return;

    char line[256];
    if(!fgets(line, sizeof(line), headless.script)) {
        fclose(headless.script);
        headless.script = NULL;
        return;
    }
    line[strcspn(line, "\r\n")] = '\0';
    char cmd[32] = {0}, arg[200] = {0};
    int ms = 0;
    if(line[0] == '#' || sscanf(line, "%31s", cmd) != 1) return;

    if(strcmp(cmd, "wait") == 0 && sscanf(line, "%*s %d", &ms) == 1) {
        headless.resume_at_us = now + (uint64_t)ms * 1000;
    } else if(strcmp(cmd, "press") == 0 && sscanf(line, "%*s %199s", arg) == 1) {
        headless.held = headless_key(arg);
        if(headless.held != Cp0KeyNone) {
            cp0_io_key(headless.held, true);
            headless.release_at_us = now + 80 * 1000;
        }
    } else if(strcmp(cmd, "hold") == 0 && sscanf(line, "%*s %199s %d", arg, &ms) == 2) {
        headless.held = headless_key(arg);
        if(headless.held != Cp0KeyNone) {
            cp0_io_key(headless.held, true);
            headless.release_at_us = now + (uint64_t)ms * 1000;
        }
    } else if(strcmp(cmd, "type") == 0) {
        for(const char* p = line + 5; *p; p++) cp0_io_char((unsigned char)*p);
    } else if(strcmp(cmd, "shot") == 0 && sscanf(line, "%*s %199s", arg) == 1) {
        if(!cp0_io_save_pgm(arg)) FURI_LOG_E(TAG, "cannot write %s", arg);
    } else if(strcmp(cmd, "lcd") == 0 && sscanf(line, "%*s %199s", arg) == 1) {
        if(!cp0_io_save_lcd(arg)) FURI_LOG_E(TAG, "cannot write %s", arg);
    } else if(strcmp(cmd, "mark") == 0) {
        FURI_LOG_I(TAG, "MARK %s", line + 4);
    } else if(strcmp(cmd, "quit") == 0) {
        cp0_io_key(Cp0KeyQuit, true);
    } else {
        FURI_LOG_W(TAG, "bad script line: %s", line);
    }
}

const Cp0IoBackend cp0_io_backend_headless = {
    .name = "headless",
    .init = headless_init,
    .deinit = headless_deinit,
    .present = headless_present,
    .poll = cp0_script_poll,
};
