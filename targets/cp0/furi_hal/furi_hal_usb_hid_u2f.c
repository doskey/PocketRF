/* FIDO U2F HID on a gadget hidg device (64-byte reports, no report id). */
#include <furi.h>
#include <furi_hal_usb_hid_u2f.h>
#include <furi_hal_usb.h>
#include <cp0_platform.h>
#include "cp0_usb.h"
#include "usb.h"
#include "usb_hid.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define TAG "FuriHalUsbU2f"

#define HID_PAGE_FIDO   0xF1D0
#define HID_FIDO_U2F    0x01
#define HID_FIDO_INPUT  0x20
#define HID_FIDO_OUTPUT 0x21

static const uint8_t hid_u2f_report_desc[] = {
    HID_RI_USAGE_PAGE(16, HID_PAGE_FIDO),
    HID_USAGE(HID_FIDO_U2F),
    HID_COLLECTION(HID_APPLICATION_COLLECTION),
    HID_USAGE(HID_FIDO_INPUT),
    HID_LOGICAL_MINIMUM(0x00),
    HID_RI_LOGICAL_MAXIMUM(16, 0xFF),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(HID_U2F_PACKET_LEN),
    HID_INPUT(HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),
    HID_USAGE(HID_FIDO_OUTPUT),
    HID_LOGICAL_MINIMUM(0x00),
    HID_RI_LOGICAL_MAXIMUM(16, 0xFF),
    HID_REPORT_SIZE(8),
    HID_REPORT_COUNT(HID_U2F_PACKET_LEN),
    HID_OUTPUT(HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),
    HID_END_COLLECTION,
};

static bool u2f_enabled = false;
static size_t u2f_function = 0;
static int u2f_fd = -1;
static bool u2f_connected = false;
static HidU2fCallback u2f_callback = NULL;
static void* u2f_cb_ctx = NULL;
static uint8_t u2f_request[HID_U2F_PACKET_LEN];
static volatile bool u2f_request_pending = false;
static uint32_t u2f_poll_divider = 0;

bool furi_hal_hid_u2f_is_connected(void) {
    return u2f_connected;
}

void furi_hal_hid_u2f_set_callback(HidU2fCallback cb, void* ctx) {
    if(u2f_callback != NULL) {
        if(u2f_connected == true) u2f_callback(HidU2fDisconnected, u2f_cb_ctx);
    }

    u2f_callback = cb;
    u2f_cb_ctx = ctx;

    if(u2f_callback != NULL) {
        if(u2f_connected == true) u2f_callback(HidU2fConnected, u2f_cb_ctx);
    }
}

static void u2f_set_connected(bool connected) {
    if(u2f_connected == connected) return;
    u2f_connected = connected;
    if(u2f_callback) u2f_callback(connected ? HidU2fConnected : HidU2fDisconnected, u2f_cb_ctx);
}

static void u2f_hook(void* context) {
    UNUSED(context);
    if((u2f_poll_divider++ % 50) == 0) {
        bool configured = cp0_gadget_configured();
        if(configured && u2f_fd < 0) {
            const char* dev = cp0_gadget_function_device(u2f_function);
            if(dev) u2f_fd = open(dev, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        } else if(!configured && u2f_fd >= 0) {
            close(u2f_fd);
            u2f_fd = -1;
        }
        u2f_set_connected(configured && u2f_fd >= 0);
    }
    if(u2f_fd >= 0 && !u2f_request_pending) {
        ssize_t n = read(u2f_fd, u2f_request, sizeof(u2f_request));
        if(n > 0) {
            if(n < (ssize_t)sizeof(u2f_request)) memset(u2f_request + n, 0, sizeof(u2f_request) - n);
            u2f_request_pending = true;
            if(u2f_callback) u2f_callback(HidU2fRequest, u2f_cb_ctx);
        }
    }
}

void cp0_usb_u2f_describe(Cp0GadgetConfig* config) {
    config->vid = 0x0483;
    config->pid = 0x5741;
    config->product = "U2F Token";
    if(config->function_count < CP0_GADGET_MAX_FUNCTIONS) {
        Cp0GadgetFunction* fn = &config->functions[config->function_count++];
        fn->kind = Cp0GadgetFunctionHid;
        fn->report_desc = hid_u2f_report_desc;
        fn->report_desc_size = sizeof(hid_u2f_report_desc);
        fn->report_length = HID_U2F_PACKET_LEN;
        fn->protocol = 0;
        fn->subclass = 0;
    }
}

void cp0_usb_u2f_start(size_t function) {
    u2f_function = function;
    u2f_request_pending = false;
    if(!u2f_enabled) {
        cp0_irq_hook_add(u2f_hook, NULL);
        u2f_enabled = true;
    }
}

void cp0_usb_u2f_stop(void) {
    if(!u2f_enabled) return;
    cp0_irq_hook_remove(u2f_hook, NULL);
    u2f_enabled = false;
    u2f_set_connected(false);
    if(u2f_fd >= 0) close(u2f_fd);
    u2f_fd = -1;
}

uint32_t furi_hal_hid_u2f_get_request(uint8_t* data) {
    if(!u2f_request_pending) return 0;
    memcpy(data, u2f_request, HID_U2F_PACKET_LEN);
    u2f_request_pending = false;
    return HID_U2F_PACKET_LEN;
}

void furi_hal_hid_u2f_send_response(uint8_t* data, uint8_t len) {
    if(u2f_fd < 0 || !u2f_connected) return;
    uint8_t packet[HID_U2F_PACKET_LEN] = {0};
    memcpy(packet, data, len > HID_U2F_PACKET_LEN ? HID_U2F_PACKET_LEN : len);
    for(int tries = 0; tries < 100; tries++) {
        ssize_t n = write(u2f_fd, packet, sizeof(packet));
        if(n == (ssize_t)sizeof(packet)) return;
        if(n < 0 && errno != EAGAIN) return;
        furi_delay_tick(1);
    }
}
