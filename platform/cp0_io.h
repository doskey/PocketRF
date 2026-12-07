#pragma once
/* CardputerZero platform IO: puts Flipper's 128x64 frame on the 320x170 LCD
 * and turns the keyboard into Flipper buttons.
 *
 * Backends (chosen at start, POCKETRF_DISPLAY=fbdev|sdl|headless overrides):
 *   fbdev     /dev/fb0 + evdev keyboard (the device)
 *   sdl       desktop window + SDL keyboard (development)
 *   headless  no output; frames can be dumped as PGM (tests, CI)
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CP0_FLIPPER_WIDTH  128
#define CP0_FLIPPER_HEIGHT 64
#define CP0_FLIPPER_FB_SIZE (CP0_FLIPPER_WIDTH * CP0_FLIPPER_HEIGHT / 8)

#define CP0_LCD_WIDTH  320
#define CP0_LCD_HEIGHT 170

typedef enum {
    Cp0KeyNone,
    Cp0KeyUp,
    Cp0KeyDown,
    Cp0KeyLeft,
    Cp0KeyRight,
    Cp0KeyOk,
    Cp0KeyBack,
    Cp0KeyQuit, /* leave PocketRF and return to the launcher */
} Cp0Key;

typedef struct {
    const char* name;
    bool (*init)(void);
    void (*deinit)(void);
    /* Present a 320x170 RGB565 image. */
    void (*present)(const uint16_t* rgb565);
    /* Poll input; call cp0_io_key() for each change. Must not block. */
    void (*poll)(void);
} Cp0IoBackend;

/** Called by the u8g2 glue when the GUI commits a frame (u8g2 page layout). */
void cp0_io_frame(const uint8_t* buffer);

/** Report a key change from a backend. `ch` is the typed character or 0. */
void cp0_io_key(Cp0Key key, bool pressed);

/** Queue a typed character for text input (Unicode code point). */
void cp0_io_char(uint32_t ch);

/** Read a queued typed character, returns false when empty. */
bool cp0_io_char_get(uint32_t* ch);

/** Start the IO service thread. Call after furi_init(). */
void cp0_io_start(void);

/** True once a quit was requested (Ctrl+Q / Fn+Esc / window close). */
bool cp0_io_quit_requested(void);
void cp0_io_request_quit(void);

/** Copy of the last frame in Flipper layout, for tests. */
void cp0_io_last_frame(uint8_t out[CP0_FLIPPER_FB_SIZE]);

/** Write the last frame as a 128x64 PGM file. */
bool cp0_io_save_pgm(const char* path);

/** Write the LCD image as last rendered as a 320x170 PPM (IO thread only). */
bool cp0_io_save_lcd(const char* path);

/** Status LED colour (drawn in the screen margin, the device has no RGB LED). */
void cp0_io_set_led(uint8_t r, uint8_t g, uint8_t b);

extern const Cp0IoBackend cp0_io_backend_fbdev;
extern const Cp0IoBackend cp0_io_backend_sdl;
extern const Cp0IoBackend cp0_io_backend_headless;

/** POCKETRF_SCRIPT player (see backend_headless.c), usable with any backend. */
void cp0_script_open(void);
void cp0_script_poll(void);

#ifdef __cplusplus
}
#endif
