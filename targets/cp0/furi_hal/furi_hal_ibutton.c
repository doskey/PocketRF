/* iButton (1-Wire on the EXT header)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_ibutton.h>

void furi_hal_ibutton_init(void) {
}

void furi_hal_ibutton_emulate_start(uint32_t period, FuriHalIbuttonEmulateCallback callback, void* context) {
    UNUSED(period);
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_ibutton_emulate_set_next(uint32_t period) {
    UNUSED(period);
}

void furi_hal_ibutton_emulate_stop(void) {
}

void furi_hal_ibutton_pin_configure(void) {
}

void furi_hal_ibutton_pin_reset(void) {
}

void furi_hal_ibutton_pin_write(const bool state) {
    UNUSED(state);
}

