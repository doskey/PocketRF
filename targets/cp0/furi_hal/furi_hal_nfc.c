/* NFC (ST25R3916 on the CC1101 Cap)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_nfc.h>

FuriHalNfcError furi_hal_nfc_init(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_is_hal_ready(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_acquire(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_release(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_low_power_mode_start(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_low_power_mode_stop(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_set_mode(FuriHalNfcMode mode, FuriHalNfcTech tech) {
    UNUSED(mode);
    UNUSED(tech);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_reset_mode(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_field_detect_start(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_field_detect_stop(void) {
    return (FuriHalNfcError)0;
}

bool furi_hal_nfc_field_is_present(void) {
    return false;
}

FuriHalNfcError furi_hal_nfc_poller_field_on(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcEvent furi_hal_nfc_poller_wait_event(uint32_t timeout_ms) {
    UNUSED(timeout_ms);
    return (FuriHalNfcEvent)0;
}

FuriHalNfcEvent furi_hal_nfc_listener_wait_event(uint32_t timeout_ms) {
    UNUSED(timeout_ms);
    return (FuriHalNfcEvent)0;
}

FuriHalNfcError furi_hal_nfc_poller_tx(const uint8_t* tx_data, size_t tx_bits) {
    UNUSED(tx_data);
    UNUSED(tx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_poller_rx(uint8_t* rx_data, size_t rx_data_size, size_t* rx_bits) {
    UNUSED(rx_data);
    UNUSED(rx_data_size);
    UNUSED(rx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_listener_tx(const uint8_t* tx_data, size_t tx_bits) {
    UNUSED(tx_data);
    UNUSED(tx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_listener_rx(uint8_t* rx_data, size_t rx_data_size, size_t* rx_bits) {
    UNUSED(rx_data);
    UNUSED(rx_data_size);
    UNUSED(rx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_listener_sleep(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_listener_idle(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_listener_enable_rx(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_trx_reset(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_event_start(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_event_stop(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_abort(void) {
    return (FuriHalNfcError)0;
}

void furi_hal_nfc_timer_fwt_start(uint32_t time_fc) {
    UNUSED(time_fc);
}

void furi_hal_nfc_timer_fwt_stop(void) {
}

void furi_hal_nfc_timer_block_tx_start(uint32_t time_fc) {
    UNUSED(time_fc);
}

void furi_hal_nfc_timer_block_tx_start_us(uint32_t time_us) {
    UNUSED(time_us);
}

void furi_hal_nfc_timer_block_tx_stop(void) {
}

bool furi_hal_nfc_timer_block_tx_is_running(void) {
    return false;
}

FuriHalNfcError furi_hal_nfc_iso14443a_poller_trx_short_frame(FuriHalNfcaShortFrame frame) {
    UNUSED(frame);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_iso14443a_tx_sdd_frame(const uint8_t* tx_data, size_t tx_bits) {
    UNUSED(tx_data);
    UNUSED(tx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_iso14443a_rx_sdd_frame(uint8_t* rx_data, size_t rx_data_size, size_t* rx_bits) {
    UNUSED(rx_data);
    UNUSED(rx_data_size);
    UNUSED(rx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_iso14443a_poller_tx_custom_parity(const uint8_t* tx_data, size_t tx_bits) {
    UNUSED(tx_data);
    UNUSED(tx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_iso14443a_listener_set_col_res_data(uint8_t* uid, uint8_t uid_len, uint8_t* atqa, uint8_t sak) {
    UNUSED(uid);
    UNUSED(uid_len);
    UNUSED(atqa);
    UNUSED(sak);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_iso14443a_listener_tx_custom_parity(const uint8_t* tx_data, const uint8_t* tx_parity, size_t tx_bits) {
    UNUSED(tx_data);
    UNUSED(tx_parity);
    UNUSED(tx_bits);
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_iso15693_listener_tx_sof(void) {
    return (FuriHalNfcError)0;
}

FuriHalNfcError furi_hal_nfc_felica_listener_set_sensf_res_data(const uint8_t* idm, const uint8_t idm_len, const uint8_t* pmm, const uint8_t pmm_len, const uint16_t sys_code) {
    UNUSED(idm);
    UNUSED(idm_len);
    UNUSED(pmm);
    UNUSED(pmm_len);
    UNUSED(sys_code);
    return (FuriHalNfcError)0;
}

