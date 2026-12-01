/* USB CDC (gadget ACM)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_usb_cdc.h>

void furi_hal_cdc_set_callbacks(uint8_t if_num, CdcCallbacks* cb, void* context) {
    UNUSED(if_num);
    UNUSED(cb);
    UNUSED(context);
}

struct usb_cdc_line_coding* furi_hal_cdc_get_port_settings(uint8_t if_num) {
    UNUSED(if_num);
    return NULL;
}

uint8_t furi_hal_cdc_get_ctrl_line_state(uint8_t if_num) {
    UNUSED(if_num);
    return (uint8_t)0;
}

void furi_hal_cdc_send(uint8_t if_num, uint8_t* buf, uint16_t len) {
    UNUSED(if_num);
    UNUSED(buf);
    UNUSED(len);
}

int32_t furi_hal_cdc_receive(uint8_t if_num, uint8_t* buf, uint16_t max_len) {
    UNUSED(if_num);
    UNUSED(buf);
    UNUSED(max_len);
    return (int32_t)0;
}

