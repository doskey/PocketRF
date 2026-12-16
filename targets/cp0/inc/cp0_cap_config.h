#pragma once
/* Cap pin configuration (int/cap.conf under the data root).
 *
 * Which Cap is attached and which SoC lines it uses. Read once, before the
 * Cap is powered: without a confirmed configuration PocketRF powers nothing
 * and drives no Cap line, so a third-party board is never driven by guess.
 * The settings app edits a copy and saves it; changes apply after a restart.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CP0_CAP_PIN_NONE (-1)
/** Antenna switch line 1 driven through the CC1101's GDO2 (official Cap). */
#define CP0_CAP_PIN_GDO2 (-2)
/** NFC chip select: fixed, it belongs to the spi0-spidev2-gpio22 overlay. */
#define CP0_CAP_NFC_CS_LINE 22
/** Kernel chip select of /dev/spidev0.1. */
#define CP0_CAP_SUBGHZ_KERNEL_CS_LINE 7
/** Suggested line for a 125 kHz UART reader's TX: UART RXD (EXT pin 14, Grove white). */
#define CP0_CAP_LF_UART_RX_LINE 15

typedef enum {
    Cp0CapProfileUnset, /* no (valid) cap.conf: ask the user, power nothing */
    Cp0CapProfileNone,
    Cp0CapProfileOfficial,
    Cp0CapProfileCustom,
} Cp0CapProfile;

typedef enum {
    Cp0CapAntennaNone,
    Cp0CapAntennaOfficial, /* RF_SW0 line + GDO2, CardputerZero Cap truth table */
    Cp0CapAntennaCustom, /* two lines, a level pair per band */
} Cp0CapAntenna;

typedef enum {
    Cp0CapStateUnverified, /* saved, not powered and checked yet */
    Cp0CapStateProbed, /* every enabled chip answered */
    Cp0CapStateFailed, /* a check failed; see the report */
} Cp0CapState;

typedef enum {
    Cp0CapBand315,
    Cp0CapBand433,
    Cp0CapBand868,
    Cp0CapBandCount,
} Cp0CapBand;

typedef struct Cp0CapConfig {
    Cp0CapProfile profile;
    bool logic_3v3; /* the user confirmed the board uses 3.3 V logic */
    bool ext_5v; /* switch the EXT 5 V output on */
    int8_t power_pin; /* power enable line or CP0_CAP_PIN_NONE */
    bool power_active_high;
    bool subghz;
    int8_t subghz_cs; /* 7 = kernel CS of spidev0.1, other = driven by PocketRF */
    int8_t subghz_gdo0;
    Cp0CapAntenna antenna;
    int8_t ant_sw0; /* line or NONE */
    int8_t ant_sw1; /* line, NONE or GDO2 */
    uint8_t ant_band[Cp0CapBandCount]; /* bit 0: SW0 level, bit 1: SW1 level */
    bool nfc;
    int8_t nfc_irq;
    /* Chip select of another chip on the Cap that shares the SPI bus but has
     * no PocketRF driver (e.g. the nRF24L01 of an NRF24 + CC1101 Cap): held
     * high for the whole run so that chip never answers on MISO. */
    int8_t other_cs;
    int8_t ibutton; /* 1-Wire line or NONE */
    /* 125 kHz UART reader (RDM6300 style): the line its TX is wired to, or
     * CP0_CAP_PIN_NONE. Not part of the Cap: kept with every profile, and it
     * may share a line with the Cap (the user's choice; the settings app
     * warns). PocketRF only listens on the line, it never drives it. */
    int8_t lf_uart_rx;
    Cp0CapState state;
} Cp0CapConfig;

/** Virtual pins (furi_hal_resources.c) that resolve through the configuration. */
typedef enum {
    Cp0CapRoleGdo0,
    Cp0CapRoleAntSw0,
    Cp0CapRoleAntSw1,
    Cp0CapRoleNfcIrq,
    Cp0CapRoleIbutton,
    Cp0CapRolePower,
    Cp0CapRoleSubghzCs,
    Cp0CapRoleOtherCs,
    Cp0CapRoleCount,
} Cp0CapRole;

typedef enum {
    Cp0CapErrorNone,
    Cp0CapErrorLogicLevel, /* board is not 3.3 V logic */
    Cp0CapErrorPinUsedTwice, /* pin = the line */
    Cp0CapErrorPinNotAllowed, /* pin = the line */
    Cp0CapErrorNfcCsTaken, /* G22 is the NFC chip select */
    Cp0CapErrorSubghzPins, /* Sub-GHz on without CS or GDO0 */
    Cp0CapErrorNfcIrq, /* NFC on without IRQ */
    Cp0CapErrorAntennaPins, /* custom antenna switch without lines */
    Cp0CapErrorGdo2NeedsSubghz,
} Cp0CapError;

typedef struct {
    Cp0CapError error;
    int8_t pin; /* the line the error is about, or NONE */
} Cp0CapCheck;

/** Selectable lines for Cap roles (EXT header and HAT P1), ascending. */
extern const int8_t cp0_cap_selectable_lines[];
extern const size_t cp0_cap_selectable_lines_count;

void cp0_cap_config_defaults(Cp0CapConfig* config, Cp0CapProfile profile);

/** Third-party preset: an NRF24L01 + CC1101 Cap made for the Cardputer-Adv
 *  EXT header (Adv labels CC1101 CS G15, GDO0 G13, nRF24 CSN G4, CE G3).
 *  On the C0 that is CC1101 CS G15, GDO0 G14, nRF24 CSN G23 (held high),
 *  CE G26 (left alone), powered from the 5 V output. */
void cp0_cap_config_nrf24_cc1101(Cp0CapConfig* config);

/** EXT header pin number of a line (1..14), or 0 when it has none. */
int cp0_cap_ext_pin(int8_t line);

/** Parse the file; false (and config = Unset defaults) when missing or broken. */
bool cp0_cap_config_load_file(Cp0CapConfig* config, const char* path);
bool cp0_cap_config_save_file(const Cp0CapConfig* config, const char* path);

/** Path of cap.conf under the data root. */
void cp0_cap_config_path(char* out, size_t out_size);

/** Whether `line` may take `role` at all (independent of other roles). */
bool cp0_cap_line_allowed(Cp0CapRole role, int8_t line);

/** Full check of a configuration about to be saved or used. */
Cp0CapCheck cp0_cap_config_check(const Cp0CapConfig* config);

/** True when the 125 kHz reader's line is also used by the Cap or iButton. */
bool cp0_cap_config_lf_overlaps(const Cp0CapConfig* config);

/** Lines the configuration uses (bit n = line n). */
uint64_t cp0_cap_config_lines(const Cp0CapConfig* config);

/** "G15", "None", "GDO2". */
const char* cp0_cap_pin_name(int8_t pin);
bool cp0_cap_pin_parse(const char* text, int8_t* pin);

/* ---- the configuration this run uses (loaded by cp0_cap_power_on) ---- */

/** Load cap.conf (and $POCKETRF_CAP_PROFILE) into the active configuration. */
void cp0_cap_config_load_active(void);
const Cp0CapConfig* cp0_cap_active(void);
/** SoC line of a role in this run, or -1. */
int cp0_cap_role_line(Cp0CapRole role);
/** True when `line` belongs to the Cap in this run: only Cap role pins may use it. */
bool cp0_cap_line_claimed(unsigned line);
/** Sub-GHz / NFC usable in this run (configured, powered, probe passed). */
bool cp0_cap_subghz_enabled(void);
bool cp0_cap_nfc_enabled(void);
/** Turn a radio off for the rest of the run (its probe failed). */
/** 125 kHz UART reader configured for this run. */
bool cp0_cap_lf_uart_enabled(void);
/** Its line in this run, or -1. */
int cp0_cap_lf_uart_line(void);
void cp0_cap_disable_subghz(void);
void cp0_cap_disable_nfc(void);

#ifdef __cplusplus
}
#endif
