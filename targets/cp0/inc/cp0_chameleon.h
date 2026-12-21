#pragma once
/* The Chameleon Ultra / Lite link, shared by 125 kHz (cp0_lf.c owns it) and
 * 13.56 MHz (furi_hal_nfc_chameleon.c, cp0_nfc_chameleon_emu.c). The two are
 * never used at the same time: only one app runs. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Find and open a Chameleon (Ultra or Lite). */
bool cp0_chameleon_acquire(void);
/** Find and open a Chameleon Ultra and put it in reader mode. */
bool cp0_chameleon_reader_acquire(void);
bool cp0_chameleon_is_lite(void);

/** One command; status is the reply's status. False: no reply / no device. */
bool cp0_chameleon_cmd(
    uint16_t cmd,
    const uint8_t* data,
    uint16_t size,
    uint16_t* status,
    uint8_t* out,
    size_t* out_size,
    uint32_t timeout_ms);

/** The device mode was changed by a caller: reader mode must be set again. */
void cp0_chameleon_forget_reader_mode(void);

#ifdef __cplusplus
}
#endif
