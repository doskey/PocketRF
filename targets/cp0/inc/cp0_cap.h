#pragma once
/* CardputerZero Cap (expansion module) power, pin checks and detection. */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Load the Cap configuration (int/cap.conf) and power the Cap it describes.
 *
 *  - no configuration: nothing is powered and no Cap line is driven;
 *  - official CC1101 Cap: route HAT P0/P1 to GPIO, G26 (POWER_EN) high, EXT 5V
 *    on, load the NFC chip-select overlay when missing (as always);
 *  - third-party Cap: only what its configuration asks for, after checking
 *    that no line PocketRF will drive is held the other way by the board.
 *  Idempotent. POCKETRF_CAP_POWER=0 skips powering (Cap powered elsewhere). */
void cp0_cap_power_on(void);

/** Called after the radio HALs probed their chips. A third-party Cap radio
 *  that did not answer is switched off for this run (its lines released, the
 *  Cap powered down when nothing answered) and the result is saved. */
void cp0_cap_probe_finish(bool subghz_ok, bool nfc_ok);

/** Short human-readable description of the power state (for device info). */
const char* cp0_cap_power_state(void);

/** Exit path: restore the UART pin functions and the LCD's inversion mode.
 *  Cap power and the NFC overlay stay, because dropping them disturbs the LCD. */
void cp0_cap_power_off(void);

/** Re-send the LCD's INVON/INVOFF from the board's MIPI DBI firmware. */
bool cp0_panel_restore(void);

/** True once the CC1101 passed its power-on self test (furi_hal_subghz.c). */
bool cp0_subghz_ready(void);

typedef enum {
    Cp0CapRadioOff, /* not in the configuration */
    Cp0CapRadioOk,
    Cp0CapRadioFailed, /* configured, chip did not answer */
    Cp0CapRadioBlocked, /* configured, not started because of a pin problem */
} Cp0CapRadioResult;

typedef struct {
    bool done; /* cp0_cap_probe_finish ran */
    bool safe_mode; /* last start stopped during the Cap check: Cap left off */
    bool fresh; /* first start with a newly saved configuration */
    bool overlay_stale; /* NFC overlay still loaded although NFC is off (G22 held) */
    Cp0CapRadioResult subghz;
    Cp0CapRadioResult nfc;
    int8_t held_pin; /* a line the board holds the other way, or -1 */
    bool held_high; /* the level it is held at */
    bool held_busy; /* held_pin is owned by another driver (e.g. the NFC overlay) */
    /* CC1101 self test (furi_hal_subghz_init), for the Status page */
    uint8_t subghz_step; /* Cp0CapSubghzStep where it stopped */
    bool subghz_id_read; /* part/version below were read */
    uint8_t subghz_part;
    uint8_t subghz_version;
} Cp0CapReport;

typedef enum {
    Cp0CapSubghzStepNone, /* not run */
    Cp0CapSubghzStepId, /* part/version do not match a CC1101: SPI or chip select */
    Cp0CapSubghzStepGdo0Low, /* GDO0 line never went low */
    Cp0CapSubghzStepGdo0High, /* GDO0 line never went high */
    Cp0CapSubghzStepDone, /* passed */
} Cp0CapSubghzStep;

/** Record the CC1101 self test result (furi_hal_subghz.c). */
void cp0_cap_subghz_test(Cp0CapSubghzStep step, bool id_read, uint8_t part, uint8_t version);

const Cp0CapReport* cp0_cap_report(void);

/** True when the user should see the Cap setup at start: no configuration
 *  yet, or the last start stopped during the Cap check. */
bool cp0_cap_needs_setup(void);

/** Save a configuration for the next start (clears a pending safe mode). */
struct Cp0CapConfig;
bool cp0_cap_save(const struct Cp0CapConfig* config);

/** Start the Cap setup or check result app when needed (Settings > Cap Pins). */
void cp0_cap_app_autostart(void);

#ifdef __cplusplus
}
#endif
