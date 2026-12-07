#pragma once
/* CardputerZero status light: the board has no RGB LED, so the Flipper LED is
 * shown as a dot in the screen margin and LightBacklight drives the LCD
 * backlight through sysfs. */
#include <stdint.h>

/** Put the LCD backlight back to the level it had when PocketRF started
 *  (exit path, no furi calls). The Flipper dims it to 0 when idle, and the
 *  launcher does not turn it back on. */
void cp0_light_restore_backlight(void);

/** Called periodically by the IO thread to advance blinking. */
void cp0_light_tick(void);

/** Platform hook that shows the LED colour, provided by platform/cp0_io.c. */
void cp0_io_set_led(uint8_t r, uint8_t g, uint8_t b);
