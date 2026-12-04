/* 125 kHz RFID: no hardware on CardputerZero (iButton uses its comparator API)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_rfid.h>

void furi_hal_rfid_init(void) {
}

void furi_hal_rfid_pins_reset(void) {
}

void furi_hal_rfid_pin_pull_release(void) {
}

void furi_hal_rfid_pin_pull_pulldown(void) {
}

void furi_hal_rfid_tim_read_start(float freq, float duty_cycle) {
    UNUSED(freq);
    UNUSED(duty_cycle);
}

void furi_hal_rfid_tim_read_pause(void) {
}

void furi_hal_rfid_tim_read_continue(void) {
}

void furi_hal_rfid_tim_read_stop(void) {
}

void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_rfid_tim_read_capture_stop(void) {
}

void furi_hal_rfid_tim_emulate_dma_start(uint32_t* duration, uint32_t* pulse, size_t length, FuriHalRfidDMACallback callback, void* context) {
    UNUSED(duration);
    UNUSED(pulse);
    UNUSED(length);
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_rfid_tim_emulate_dma_stop(void) {
}

void furi_hal_rfid_set_read_period(uint32_t period) {
    UNUSED(period);
}

void furi_hal_rfid_set_read_pulse(uint32_t pulse) {
    UNUSED(pulse);
}

void furi_hal_rfid_comp_start(void) {
}

void furi_hal_rfid_comp_stop(void) {
}

void furi_hal_rfid_comp_set_callback(FuriHalRfidCompCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_rfid_field_detect_start(void) {
}

void furi_hal_rfid_field_detect_stop(void) {
}

bool furi_hal_rfid_field_is_present(uint32_t* frequency) {
    UNUSED(frequency);
    return false;
}

