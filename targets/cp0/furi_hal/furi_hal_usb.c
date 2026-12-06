/* USB device mode for CardputerZero on a Linux gadget (see cp0_usb_gadget.h).
 *
 *   usb_cdc_single  CLI on ttyGS0. Only presented when POCKETRF_USB_CLI=1, so
 *                   that the default interface never takes the port away
 *                   from the system's own gadget.
 *   usb_cdc_dual    CLI + USB-UART bridge (two ACM ports)
 *   usb_hid         keyboard + mouse + consumer control (BadUSB, remotes)
 *   usb_hid_u2f     FIDO U2F authenticator
 */
#include <furi_hal_usb.h>
#include <furi_hal_version.h>
#include <furi.h>
#include "cp0_usb.h"

#include <string.h>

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
    FuriMutex* mutex;
} usb = {.interface = &usb_cdc_single, .enabled = true};

static void usb_stop_backends(void) {
    cp0_usb_cdc_stop();
    cp0_usb_hid_stop();
    cp0_usb_u2f_stop();
    cp0_gadget_stop();
}

static void usb_apply(FuriHalUsbInterface* interface, void* context) {
    usb_stop_backends();
    if(!usb.enabled) return;

    Cp0GadgetConfig config;
    memset(&config, 0, sizeof(config));
    config.vid = 0x0483;
    config.pid = 0x5740;
    config.manufacturer = "PocketRF";
    config.product = "CardputerZero";
    config.serial = CP0_USB_SERIAL;

    bool want_gadget = true;
    if(interface == &usb_cdc_single) {
        const char* cli = getenv("POCKETRF_USB_CLI");
        want_gadget = cli && strcmp(cli, "1") == 0;
        cp0_usb_cdc_describe(&config, 1);
    } else if(interface == &usb_cdc_dual) {
        config.pid = 0x5741;
        cp0_usb_cdc_describe(&config, 2);
    } else if(interface == &usb_hid) {
        cp0_usb_hid_describe(&config, context);
    } else if(interface == &usb_hid_u2f) {
        cp0_usb_u2f_describe(&config);
    } else {
        FURI_LOG_W(TAG, "unsupported USB interface");
        return;
    }

    if(want_gadget && !cp0_gadget_start(&config)) {
        FURI_LOG_W(TAG, "USB gadget unavailable, interface is local only");
    }

    if(interface == &usb_cdc_single) {
        cp0_usb_cdc_start(0, 1);
    } else if(interface == &usb_cdc_dual) {
        cp0_usb_cdc_start(0, 2);
    } else if(interface == &usb_hid) {
        cp0_usb_hid_start(0);
    } else if(interface == &usb_hid_u2f) {
        cp0_usb_u2f_start(0);
    }
}

void furi_hal_usb_init(void) {
    usb.mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    usb_apply(usb.interface, usb.context);
    FURI_LOG_I(TAG, "Init OK");
}

bool furi_hal_usb_set_config(FuriHalUsbInterface* new_if, void* ctx) {
    if(usb.locked) return false;
    if(usb.mutex) furi_mutex_acquire(usb.mutex, FuriWaitForever);
    usb.interface = new_if;
    usb.context = ctx;
    usb_apply(new_if, ctx);
    if(usb.mutex) furi_mutex_release(usb.mutex);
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
    if(!usb.enabled) return;
    usb.enabled = false;
    usb_stop_backends();
}

void furi_hal_usb_enable(void) {
    if(usb.enabled) return;
    usb.enabled = true;
    usb_apply(usb.interface, usb.context);
}

void furi_hal_usb_set_state_callback(FuriHalUsbStateCallback cb, void* ctx) {
    usb.callback = cb;
    usb.callback_context = ctx;
}

void furi_hal_usb_reinit(void) {
    usb_apply(usb.interface, usb.context);
}
