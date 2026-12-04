/* USB HID keyboard + mouse + consumer control on a gadget hidg device.
 * Report descriptor and report handling are the STM32 code; the endpoint
 * becomes /dev/hidgN (writes = IN reports, reads = LED OUT reports). */
#include <furi.h>
#include <furi_hal_usb_hid.h>
#include <furi_hal_usb.h>
#include <cp0_platform.h>
#include "cp0_usb.h"
#include "usb.h"
#include "usb_hid.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#define TAG "FuriHalUsbHid"

#define HID_EP_SZ       0x10
#define HID_VID_DEFAULT 0x046D
#define HID_PID_DEFAULT 0xC529

enum HidReportId {
    ReportIdKeyboard = 1,
    ReportIdMouse = 2,
    ReportIdConsumer = 3,
};

/* HID report descriptor: keyboard + mouse + consumer control */
static const uint8_t hid_report_desc[] = {
    // clang-format off
    HID_USAGE_PAGE(HID_PAGE_DESKTOP),
    HID_USAGE(HID_DESKTOP_KEYBOARD),
    HID_COLLECTION(HID_APPLICATION_COLLECTION),
        HID_REPORT_ID(ReportIdKeyboard), 
        // Keyboard report
        HID_USAGE_PAGE(HID_DESKTOP_KEYPAD),
        HID_USAGE_MINIMUM(HID_KEYBOARD_L_CTRL),
        HID_USAGE_MAXIMUM(HID_KEYBOARD_R_GUI),
        HID_LOGICAL_MINIMUM(0),
        HID_LOGICAL_MAXIMUM(1),
        HID_REPORT_SIZE(1),
        HID_REPORT_COUNT(8),
        // Input - Modifier keys byte
        HID_INPUT(HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),
        
        HID_REPORT_COUNT(1),
        HID_REPORT_SIZE(8),
        // Input - Reserved byte
        HID_INPUT(HID_IOF_CONSTANT | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),

        HID_USAGE_PAGE(HID_PAGE_LED),
        HID_REPORT_COUNT(8),
        HID_REPORT_SIZE(1),
        HID_USAGE_MINIMUM(1),
        HID_USAGE_MAXIMUM(8),
        // Output - LEDs
        HID_OUTPUT(HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),

        HID_REPORT_COUNT(HID_KB_MAX_KEYS),
        HID_REPORT_SIZE(8),
        HID_LOGICAL_MINIMUM(0),
        HID_RI_LOGICAL_MAXIMUM(16, 255),
        HID_USAGE_PAGE(HID_DESKTOP_KEYPAD),
        HID_USAGE_MINIMUM(0),
        HID_RI_USAGE_MAXIMUM(16, 255),
        // Input - Key codes
        HID_INPUT(HID_IOF_DATA | HID_IOF_ARRAY | HID_IOF_ABSOLUTE),
    HID_END_COLLECTION,

    HID_USAGE_PAGE(HID_PAGE_DESKTOP),
    HID_USAGE(HID_DESKTOP_MOUSE),
    HID_COLLECTION(HID_APPLICATION_COLLECTION),
        HID_USAGE(HID_DESKTOP_POINTER),
        HID_COLLECTION(HID_PHYSICAL_COLLECTION),
            HID_REPORT_ID(ReportIdMouse),
            // Mouse report
            HID_USAGE_PAGE(HID_PAGE_BUTTON),
            HID_USAGE_MINIMUM(1),
            HID_USAGE_MAXIMUM(3),
            HID_LOGICAL_MINIMUM(0),
            HID_LOGICAL_MAXIMUM(1),
            HID_REPORT_COUNT(3),
            HID_REPORT_SIZE(1),
            // Input - Mouse keys
            HID_INPUT(HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),

            HID_REPORT_SIZE(1),
            HID_REPORT_COUNT(5),
            // Input - Mouse keys padding
            HID_INPUT(HID_IOF_CONSTANT | HID_IOF_VARIABLE | HID_IOF_ABSOLUTE),
            
            HID_USAGE_PAGE(HID_PAGE_DESKTOP),
            HID_USAGE(HID_DESKTOP_X),
            HID_USAGE(HID_DESKTOP_Y),
            HID_USAGE(HID_DESKTOP_WHEEL),
            HID_LOGICAL_MINIMUM(-127),
            HID_LOGICAL_MAXIMUM(127),
            HID_REPORT_SIZE(8),
            HID_REPORT_COUNT(3),
            // Input - Mouse movement data (x, y, scroll)
            HID_INPUT(HID_IOF_DATA | HID_IOF_VARIABLE | HID_IOF_RELATIVE),
        HID_END_COLLECTION,
    HID_END_COLLECTION,

    HID_USAGE_PAGE(HID_PAGE_CONSUMER),
    HID_USAGE(HID_CONSUMER_CONTROL),
    HID_COLLECTION(HID_APPLICATION_COLLECTION),
        HID_REPORT_ID(ReportIdConsumer),
        // Consumer report
        HID_LOGICAL_MINIMUM(0),
        HID_RI_LOGICAL_MAXIMUM(16, 0x3FF),
        HID_USAGE_MINIMUM(0),
        HID_RI_USAGE_MAXIMUM(16, 0x3FF),
        HID_REPORT_COUNT(HID_CONSUMER_MAX_KEYS),
        HID_REPORT_SIZE(16),
        // Input - Consumer control keys
        HID_INPUT(HID_IOF_DATA | HID_IOF_ARRAY | HID_IOF_ABSOLUTE),
    HID_END_COLLECTION,
    // clang-format on
};

struct HidReportMouse {
    uint8_t report_id;
    uint8_t btn;
    int8_t x;
    int8_t y;
    int8_t wheel;
} FURI_PACKED;

struct HidReportKB {
    uint8_t report_id;
    struct {
        uint8_t mods;
        uint8_t reserved;
        uint8_t btn[HID_KB_MAX_KEYS];
    } boot;
} FURI_PACKED;

struct HidReportConsumer {
    uint8_t report_id;
    uint16_t btn[HID_CONSUMER_MAX_KEYS];
} FURI_PACKED;

struct HidReportLED {
    uint8_t report_id;
    uint8_t led_state;
} FURI_PACKED;

static struct HidReport {
    struct HidReportKB keyboard;
    struct HidReportMouse mouse;
    struct HidReportConsumer consumer;
} FURI_PACKED hid_report;


static FuriHalUsbHidConfig hid_config;
static bool hid_enabled = false;
static size_t hid_function = 0;
static int hid_fd = -1;
static bool hid_connected = false;
static HidStateCallback callback;
static void* cb_ctx;
static uint8_t led_state;
static uint32_t hid_poll_divider = 0;

bool furi_hal_hid_is_connected(void) {
    return hid_connected;
}

uint8_t furi_hal_hid_get_led_state(void) {
    return led_state;
}

void furi_hal_hid_set_state_callback(HidStateCallback cb, void* ctx) {
    if(callback != NULL) {
        if(hid_connected == true) callback(false, cb_ctx);
    }

    callback = cb;
    cb_ctx = ctx;

    if(callback != NULL) {
        if(hid_connected == true) callback(true, cb_ctx);
    }
}

static void hid_set_connected(bool connected) {
    if(hid_connected == connected) return;
    hid_connected = connected;
    if(callback != NULL) callback(connected, cb_ctx);
}

static void hid_hook(void* context) {
    UNUSED(context);
    if((hid_poll_divider++ % 50) == 0) {
        bool configured = cp0_gadget_configured();
        if(configured && hid_fd < 0) {
            const char* dev = cp0_gadget_function_device(hid_function);
            if(dev) hid_fd = open(dev, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        } else if(!configured && hid_fd >= 0) {
            close(hid_fd);
            hid_fd = -1;
        }
        hid_set_connected(configured && hid_fd >= 0);
    }
    if(hid_fd >= 0) {
        struct HidReportLED leds;
        ssize_t n = read(hid_fd, &leds, sizeof(leds));
        if(n == 2 && leds.report_id == ReportIdKeyboard) {
            led_state = leds.led_state;
        } else if(n == 1) {
            led_state = leds.report_id; /* boot protocol: no report id */
        }
    }
}

void cp0_usb_hid_describe(Cp0GadgetConfig* config, const FuriHalUsbHidConfig* hid_cfg) {
    if(hid_cfg) {
        hid_config = *hid_cfg;
    } else {
        memset(&hid_config, 0, sizeof(hid_config));
        hid_config.vid = HID_VID_DEFAULT;
        hid_config.pid = HID_PID_DEFAULT;
    }
    config->vid = hid_config.vid ? hid_config.vid : HID_VID_DEFAULT;
    config->pid = hid_config.pid ? hid_config.pid : HID_PID_DEFAULT;
    config->manufacturer = hid_config.manuf[0] ? hid_config.manuf : "Logitech";
    config->product = hid_config.product[0] ? hid_config.product : "USB Receiver";
    if(config->function_count < CP0_GADGET_MAX_FUNCTIONS) {
        Cp0GadgetFunction* fn = &config->functions[config->function_count++];
        fn->kind = Cp0GadgetFunctionHid;
        fn->report_desc = hid_report_desc;
        fn->report_desc_size = sizeof(hid_report_desc);
        fn->report_length = HID_EP_SZ;
        fn->protocol = 0;
        fn->subclass = 0;
    }
}

void cp0_usb_hid_start(size_t function) {
    hid_function = function;
    memset(&hid_report, 0, sizeof(hid_report));
    hid_report.keyboard.report_id = ReportIdKeyboard;
    hid_report.mouse.report_id = ReportIdMouse;
    hid_report.consumer.report_id = ReportIdConsumer;
    led_state = 0;
    if(!hid_enabled) {
        cp0_irq_hook_add(hid_hook, NULL);
        hid_enabled = true;
    }
}

void cp0_usb_hid_stop(void) {
    if(!hid_enabled) return;
    cp0_irq_hook_remove(hid_hook, NULL);
    hid_enabled = false;
    hid_set_connected(false);
    if(hid_fd >= 0) close(hid_fd);
    hid_fd = -1;
}

static bool hid_send_report(uint8_t report_id) {
    if(!hid_connected || hid_fd < 0) return false;
    const void* data;
    size_t size;
    if(report_id == ReportIdKeyboard) {
        data = &hid_report.keyboard;
        size = sizeof(hid_report.keyboard);
    } else if(report_id == ReportIdMouse) {
        data = &hid_report.mouse;
        size = sizeof(hid_report.mouse);
    } else {
        data = &hid_report.consumer;
        size = sizeof(hid_report.consumer);
    }
    /* wait for the host to take the previous report, without blocking the kernel */
    for(int tries = 0; tries < 100; tries++) {
        ssize_t n = write(hid_fd, data, size);
        if(n == (ssize_t)size) return true;
        if(n < 0 && errno != EAGAIN) return false;
        furi_delay_tick(1);
        if(!hid_connected) return false;
    }
    return false;
}

bool furi_hal_hid_kb_press(uint16_t button) {
    for(uint8_t key_nb = 0; key_nb < HID_KB_MAX_KEYS; key_nb++) {
        if(hid_report.keyboard.boot.btn[key_nb] == 0) {
            hid_report.keyboard.boot.btn[key_nb] = button & 0xFF;
            break;
        }
    }
    hid_report.keyboard.boot.mods |= (button >> 8);
    return hid_send_report(ReportIdKeyboard);
}

bool furi_hal_hid_kb_release(uint16_t button) {
    for(uint8_t key_nb = 0; key_nb < HID_KB_MAX_KEYS; key_nb++) {
        if(hid_report.keyboard.boot.btn[key_nb] == (button & 0xFF)) {
            hid_report.keyboard.boot.btn[key_nb] = 0;
            break;
        }
    }
    hid_report.keyboard.boot.mods &= ~(button >> 8);
    return hid_send_report(ReportIdKeyboard);
}

bool furi_hal_hid_kb_release_all(void) {
    for(uint8_t key_nb = 0; key_nb < HID_KB_MAX_KEYS; key_nb++) {
        hid_report.keyboard.boot.btn[key_nb] = 0;
    }
    hid_report.keyboard.boot.mods = 0;
    return hid_send_report(ReportIdKeyboard);
}

bool furi_hal_hid_mouse_move(int8_t dx, int8_t dy) {
    hid_report.mouse.x = dx;
    hid_report.mouse.y = dy;
    bool state = hid_send_report(ReportIdMouse);
    hid_report.mouse.x = 0;
    hid_report.mouse.y = 0;
    return state;
}

bool furi_hal_hid_mouse_press(uint8_t button) {
    hid_report.mouse.btn |= button;
    return hid_send_report(ReportIdMouse);
}

bool furi_hal_hid_mouse_release(uint8_t button) {
    hid_report.mouse.btn &= ~button;
    return hid_send_report(ReportIdMouse);
}

bool furi_hal_hid_mouse_scroll(int8_t delta) {
    hid_report.mouse.wheel = delta;
    bool state = hid_send_report(ReportIdMouse);
    hid_report.mouse.wheel = 0;
    return state;
}

bool furi_hal_hid_consumer_key_press(uint16_t button) {
    for(uint8_t key_nb = 0; key_nb < HID_CONSUMER_MAX_KEYS; key_nb++) {
        if(hid_report.consumer.btn[key_nb] == 0) {
            hid_report.consumer.btn[key_nb] = button;
            break;
        }
    }
    return hid_send_report(ReportIdConsumer);
}

bool furi_hal_hid_consumer_key_release(uint16_t button) {
    for(uint8_t key_nb = 0; key_nb < HID_CONSUMER_MAX_KEYS; key_nb++) {
        if(hid_report.consumer.btn[key_nb] == button) {
            hid_report.consumer.btn[key_nb] = 0;
            break;
        }
    }
    return hid_send_report(ReportIdConsumer);
}

bool furi_hal_hid_consumer_key_release_all(void) {
    for(uint8_t key_nb = 0; key_nb < HID_CONSUMER_MAX_KEYS; key_nb++) {
        hid_report.consumer.btn[key_nb] = 0;
    }
    return hid_send_report(ReportIdConsumer);
}
