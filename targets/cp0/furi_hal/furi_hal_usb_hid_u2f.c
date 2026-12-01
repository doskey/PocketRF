/* USB U2F (gadget hidg)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_usb_hid_u2f.h>

bool furi_hal_hid_u2f_is_connected(void) {
    return false;
}

void furi_hal_hid_u2f_set_callback(HidU2fCallback cb, void* ctx) {
    UNUSED(cb);
    UNUSED(ctx);
}

uint32_t furi_hal_hid_u2f_get_request(uint8_t* data) {
    UNUSED(data);
    return (uint32_t)0;
}

void furi_hal_hid_u2f_send_response(uint8_t* data, uint8_t len) {
    UNUSED(data);
    UNUSED(len);
}

