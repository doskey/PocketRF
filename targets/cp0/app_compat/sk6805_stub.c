/* Unleashed drives an optional SK6805 RGB backlight mod on the Flipper's
 * LCD. The CardputerZero has no such LEDs: report zero LEDs and ignore
 * colour updates, so the notification and backlight settings keep working. */
#include <SK6805.h>

void SK6805_init(void) {
}

uint8_t SK6805_get_led_count(void) {
    return 0;
}

void SK6805_set_led_color(uint8_t led_index, uint8_t r, uint8_t g, uint8_t b) {
    (void)led_index;
    (void)r;
    (void)g;
    (void)b;
}

void SK6805_update(void) {
}
