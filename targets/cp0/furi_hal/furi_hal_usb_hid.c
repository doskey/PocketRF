/* USB HID (gadget hidg)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_usb_hid.h>

bool furi_hal_hid_is_connected(void) {
    return false;
}

uint8_t furi_hal_hid_get_led_state(void) {
    return (uint8_t)0;
}

void furi_hal_hid_set_state_callback(HidStateCallback cb, void* ctx) {
    UNUSED(cb);
    UNUSED(ctx);
}

bool furi_hal_hid_kb_press(uint16_t button) {
    UNUSED(button);
    return false;
}

bool furi_hal_hid_kb_release(uint16_t button) {
    UNUSED(button);
    return false;
}

bool furi_hal_hid_kb_release_all(void) {
    return false;
}

bool furi_hal_hid_mouse_move(int8_t dx, int8_t dy) {
    UNUSED(dx);
    UNUSED(dy);
    return false;
}

bool furi_hal_hid_mouse_press(uint8_t button) {
    UNUSED(button);
    return false;
}

bool furi_hal_hid_mouse_release(uint8_t button) {
    UNUSED(button);
    return false;
}

bool furi_hal_hid_mouse_scroll(int8_t delta) {
    UNUSED(delta);
    return false;
}

bool furi_hal_hid_consumer_key_press(uint16_t button) {
    UNUSED(button);
    return false;
}

bool furi_hal_hid_consumer_key_release(uint16_t button) {
    UNUSED(button);
    return false;
}

bool furi_hal_hid_consumer_key_release_all(void) {
    return false;
}

