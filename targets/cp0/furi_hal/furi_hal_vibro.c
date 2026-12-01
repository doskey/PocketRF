#include <furi_hal_vibro.h>

/* CardputerZero has no vibration motor. */
void furi_hal_vibro_init(void) {
}

void furi_hal_vibro_on(bool value) {
    (void)value;
}
