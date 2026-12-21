#pragma once
/* NFC HAL backend that sends ISO14443A frames through a Chameleon Ultra
 * (furi_hal_nfc_chameleon.c). Used when the C0 has no working ST25R3916. */
#include <furi_hal_nfc.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Whether the HAL runs on the Chameleon (set once at init). */
extern bool furi_hal_nfc_cu_enabled;

void furi_hal_nfc_cu_enable(void);

FuriHalNfcError furi_hal_nfc_cu_is_hal_ready(void);
FuriHalNfcError furi_hal_nfc_cu_acquire(void);
FuriHalNfcError furi_hal_nfc_cu_release(void);
void furi_hal_nfc_cu_field_off(void);
FuriHalNfcError furi_hal_nfc_cu_field_on(void);
FuriHalNfcError furi_hal_nfc_cu_set_mode(FuriHalNfcMode mode, FuriHalNfcTech tech);
FuriHalNfcError furi_hal_nfc_cu_reset_mode(void);

FuriHalNfcError furi_hal_nfc_cu_poller_tx(const uint8_t* tx_data, size_t tx_bits);
FuriHalNfcError furi_hal_nfc_cu_short_frame(FuriHalNfcaShortFrame frame);
FuriHalNfcError furi_hal_nfc_cu_poller_rx(uint8_t* rx_data, size_t rx_data_size, size_t* rx_bits);
FuriHalNfcEvent furi_hal_nfc_cu_wait_event(uint32_t timeout_ms);

void furi_hal_nfc_cu_block_tx_start(void);

#ifdef __cplusplus
}
#endif
