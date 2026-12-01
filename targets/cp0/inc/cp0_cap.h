#pragma once
/* CardputerZero Cap (expansion module) power and detection. */
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Power the Cap bus: route HAT P0/P1 to GPIO, GPIO26 (POWER_EN) high, EXT 5V on,
 *  and load the NFC chip-select overlay when missing. Idempotent.
 *  FILPPER_CAP_POWER=0 skips it (for a Cap that is powered some other way). */
void cp0_cap_power_on(void);

/** Short human-readable description of the power state (for device info). */
const char* cp0_cap_power_state(void);

/** Undo cp0_cap_power_on() (overlay, 5V, POWER_EN, UART pin functions). Exit path. */
void cp0_cap_power_off(void);

#ifdef __cplusplus
}
#endif
