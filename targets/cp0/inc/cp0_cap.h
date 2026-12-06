#pragma once
/* CardputerZero Cap (expansion module) power and detection. */
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Power the Cap bus: route HAT P0/P1 to GPIO, GPIO26 (POWER_EN) high, EXT 5V on,
 *  and load the NFC chip-select overlay when missing. Idempotent.
 *  POCKETRF_CAP_POWER=0 skips it (for a Cap that is powered some other way). */
void cp0_cap_power_on(void);

/** Short human-readable description of the power state (for device info). */
const char* cp0_cap_power_state(void);

/** Exit path: restore the UART pin functions and the LCD's inversion mode.
 *  Cap power and the NFC overlay stay, because dropping them disturbs the LCD. */
void cp0_cap_power_off(void);

/** Re-send the LCD's INVON/INVOFF from the board's MIPI DBI firmware. */
bool cp0_panel_restore(void);

#ifdef __cplusplus
}
#endif
