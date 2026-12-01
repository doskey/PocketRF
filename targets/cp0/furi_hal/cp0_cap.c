/* Cap power sequence, following CardputerZero/Cap-CC1101-NFC (MIT):
 *  1. LED class "ext_usb_gpio_fun" = 0 routes HAT P0/P1 to GPIO26/GPIO23
 *  2. GPIO26 (Cap POWER_EN) driven high
 *  3. LED class "ext_5v_out" = 1 (older images: /dev/gpiochip1 line 12 high)
 *  4. /dev/spidev0.2 for the ST25R3916 needs overlay spi0-spidev2-gpio22
 */
#include <cp0_cap.h>
#include <cp0_platform.h>
#include <furi.h>
#include <furi_hal_gpio.h>
#include <furi_hal_resources.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TAG "Cp0Cap"

#define LED_ROOT "/sys/class/leds/"

static bool cap_powered = false;
static const char* cap_state = "off";
static int legacy_5v_fd = -1;

static bool led_set(const char* name, bool on) {
    char path[128];
    snprintf(path, sizeof(path), LED_ROOT "%s/brightness", name);
    if(access(path, F_OK) != 0) return false;
    if(!cp0_write_file(path, on ? "1" : "0")) {
        FURI_LOG_W(TAG, "%s: %s", path, strerror(errno));
        return false;
    }
    return true;
}

static bool legacy_5v_on(void) {
    int chip = open("/dev/gpiochip1", O_RDWR | O_CLOEXEC);
    if(chip < 0) return false;
    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = 12;
    req.num_lines = 1;
    strncpy(req.consumer, "filpper-ext5v", sizeof(req.consumer) - 1);
    req.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    req.config.num_attrs = 1;
    req.config.attrs[0].mask = 1;
    req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
    req.config.attrs[0].attr.values = 1;
    bool ok = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req) == 0;
    close(chip);
    if(ok) legacy_5v_fd = req.fd; /* keep it requested for the lifetime of the app */
    return ok;
}

static void nfc_overlay(void) {
    const char* dev = getenv("FILPPER_SPI_NFC");
    if(!dev) dev = "/dev/spidev0.2";
    if(access(dev, F_OK) == 0) return;
    if(getenv("FILPPER_NFC_OVERLAY") && strcmp(getenv("FILPPER_NFC_OVERLAY"), "0") == 0) return;
    if(access("/usr/bin/dtoverlay", X_OK) != 0) return;
    FURI_LOG_I(TAG, "loading overlay spi0-spidev2-gpio22 for %s", dev);
    int ret = system("/usr/bin/dtoverlay spi0-spidev2-gpio22 >/dev/null 2>&1");
    for(int i = 0; i < 40 && access(dev, F_OK) != 0; i++) {
        usleep(50000);
    }
    if(access(dev, F_OK) != 0) FURI_LOG_W(TAG, "overlay failed (%d), NFC Cap unavailable", ret);
}

void cp0_cap_power_on(void) {
    if(cap_powered) return;
    cap_powered = true;
    const char* env = getenv("FILPPER_CAP_POWER");
    if(env && strcmp(env, "0") == 0) {
        cap_state = "external";
        return;
    }
    led_set("ext_usb_gpio_fun", false);
    furi_hal_gpio_write(&gpio_ext_pc3, true);
    furi_hal_gpio_init(&gpio_ext_pc3, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
    furi_hal_gpio_write(&gpio_ext_pc3, true);
    if(led_set("ext_5v_out", true)) {
        cap_state = "on";
    } else if(legacy_5v_on()) {
        cap_state = "on (legacy 5V)";
    } else {
        cap_state = "on (5V rail unknown)";
    }
    usleep(20000); /* let the Cap regulators settle */
    nfc_overlay();
    FURI_LOG_I(TAG, "Cap power %s", cap_state);
}

const char* cp0_cap_power_state(void) {
    return cap_state;
}
