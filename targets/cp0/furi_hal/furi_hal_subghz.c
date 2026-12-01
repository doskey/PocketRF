/* Sub-GHz (CC1101 on the CC1101 Cap)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_subghz.h>

void furi_hal_subghz_set_async_mirror_pin(const GpioPin* pin) {
    UNUSED(pin);
}

const GpioPin* furi_hal_subghz_get_data_gpio(void) {
    return NULL;
}

void furi_hal_subghz_init(void) {
}

void furi_hal_subghz_sleep(void) {
}

void furi_hal_subghz_dump_state(void) {
}

void furi_hal_subghz_load_custom_preset(const uint8_t* preset_data) {
    UNUSED(preset_data);
}

void furi_hal_subghz_load_registers(const uint8_t* data) {
    UNUSED(data);
}

void furi_hal_subghz_load_patable(const uint8_t data[8]) {
    UNUSED(data);
}

void furi_hal_subghz_write_packet(const uint8_t* data, uint8_t size) {
    UNUSED(data);
    UNUSED(size);
}

bool furi_hal_subghz_rx_pipe_not_empty(void) {
    return false;
}

bool furi_hal_subghz_is_rx_data_crc_valid(void) {
    return false;
}

void furi_hal_subghz_read_packet(uint8_t* data, uint8_t* size) {
    UNUSED(data);
    UNUSED(size);
}

void furi_hal_subghz_flush_rx(void) {
}

void furi_hal_subghz_flush_tx(void) {
}

void furi_hal_subghz_shutdown(void) {
}

void furi_hal_subghz_reset(void) {
}

void furi_hal_subghz_idle(void) {
}

void furi_hal_subghz_rx(void) {
}

bool furi_hal_subghz_tx(void) {
    return false;
}

float furi_hal_subghz_get_rssi(void) {
    return 0;
}

uint8_t furi_hal_subghz_get_lqi(void) {
    return (uint8_t)0;
}

bool furi_hal_subghz_is_frequency_valid(uint32_t value) {
    UNUSED(value);
    return false;
}

uint32_t furi_hal_subghz_set_frequency_and_path(uint32_t value) {
    UNUSED(value);
    return (uint32_t)0;
}

uint32_t furi_hal_subghz_set_frequency(uint32_t value) {
    UNUSED(value);
    return (uint32_t)0;
}

void furi_hal_subghz_set_path(FuriHalSubGhzPath path) {
    UNUSED(path);
}

void furi_hal_subghz_start_async_rx(FuriHalSubGhzCaptureCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_subghz_stop_async_rx(void) {
}

bool furi_hal_subghz_start_async_tx(FuriHalSubGhzAsyncTxCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
    return false;
}

bool furi_hal_subghz_is_async_tx_complete(void) {
    return false;
}

void furi_hal_subghz_stop_async_tx(void) {
}

