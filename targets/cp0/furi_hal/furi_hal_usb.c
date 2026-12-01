/* USB device mode. The CardputerZero's USB port becomes a Linux gadget
 * (configfs) in a later phase; until then interface switches are accepted and
 * remembered so that apps flow normally, but nothing is presented to a host. */
#include <furi_hal_usb.h>
#include <furi.h>

#define TAG "FuriHalUsb"

FuriHalUsbInterface usb_cdc_single = {0};
FuriHalUsbInterface usb_cdc_dual = {0};
FuriHalUsbInterface usb_hid = {0};
FuriHalUsbInterface usb_hid_u2f = {0};

static struct {
    FuriHalUsbInterface* interface;
    void* context;
    bool locked;
    bool enabled;
    FuriHalUsbStateCallback callback;
    void* callback_context;
} usb = {.interface = &usb_cdc_single, .enabled = true};

void furi_hal_usb_init(void) {
}

bool furi_hal_usb_set_config(FuriHalUsbInterface* new_if, void* ctx) {
    if(usb.locked) return false;
    usb.interface = new_if;
    usb.context = ctx;
    return true;
}

FuriHalUsbInterface* furi_hal_usb_get_config(void) {
    return usb.interface;
}

void furi_hal_usb_lock(void) {
    usb.locked = true;
}

void furi_hal_usb_unlock(void) {
    usb.locked = false;
}

bool furi_hal_usb_is_locked(void) {
    return usb.locked;
}

void furi_hal_usb_disable(void) {
    usb.enabled = false;
}

void furi_hal_usb_enable(void) {
    usb.enabled = true;
}

void furi_hal_usb_set_state_callback(FuriHalUsbStateCallback cb, void* ctx) {
    usb.callback = cb;
    usb.callback_context = ctx;
}

void furi_hal_usb_reinit(void) {
}
