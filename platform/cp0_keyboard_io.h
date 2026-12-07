#pragma once
/* Backend side of the CardputerZero keyboard (see cp0_keyboard.h). All of
 * these run on the Cp0Io thread. */
#include "cp0_io.h"
#include "cp0_cjk.h"
#include <stdbool.h>
#include <stdint.h>

void cp0_kbd_init(void);

/** A Linux key event: value 1 press, 0 release, 2 autorepeat. `builtin`:
 *  from the CardputerZero keyboard, whose Sym layer borrows key codes. */
void cp0_kbd_key(int code, int value, bool builtin);

/** A typed character from a test script (typing mode only). */
void cp0_kbd_type_char(char ch);

/** Run every poll: Esc hold, button taps. True when the overlay changed. */
bool cp0_kbd_tick(void);

/** Draw the Esc hint/progress, if shown, into a Flipper-layout frame. */
void cp0_kbd_draw_overlay(uint8_t* fb, Cp0CjkOverlay* ov);
