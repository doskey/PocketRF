/* Cap power sequence, following CardputerZero/Cap-CC1101-NFC (MIT):
 *  1. LED class "ext_usb_gpio_fun" = 0 routes HAT P0/P1 to GPIO26/GPIO23
 *  2. GPIO26 (Cap POWER_EN) driven high
 *  3. LED class "ext_5v_out" = 1 (older images: /dev/gpiochip1 line 12 high)
 *  4. /dev/spidev0.2 for the ST25R3916 needs overlay spi0-spidev2-gpio22-overlay
 * cp0_cap_power_off() undoes all of it on exit.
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

/* The BSP ships it as spi0-spidev2-gpio22-overlay.dtbo; older notes call
 * it spi0-spidev2-gpio22. */
static const char* const nfc_overlay_names[] = {"spi0-spidev2-gpio22-overlay", "spi0-spidev2-gpio22"};
static const char* nfc_overlay_loaded;
static bool uart_pins_were_alt5;
static bool power_5v_set;
static bool power_en_set;

static void nfc_overlay(void) {
    const char* dev = getenv("FILPPER_SPI_NFC");
    if(!dev) dev = "/dev/spidev0.2";
    if(access(dev, F_OK) == 0) return;
    if(getenv("FILPPER_NFC_OVERLAY") && strcmp(getenv("FILPPER_NFC_OVERLAY"), "0") == 0) return;
    if(access("/usr/bin/dtoverlay", X_OK) != 0) return;
    for(size_t n = 0; n < COUNT_OF(nfc_overlay_names) && access(dev, F_OK) != 0; n++) {
        char cmd[128];
        snprintf(cmd, sizeof(cmd), "/usr/bin/dtoverlay %s >/dev/null 2>&1", nfc_overlay_names[n]);
        if(system(cmd) != 0) continue;
        FURI_LOG_I(TAG, "loaded overlay %s for %s", nfc_overlay_names[n], dev);
        nfc_overlay_loaded = nfc_overlay_names[n];
        for(int i = 0; i < 40 && access(dev, F_OK) != 0; i++) {
            cp0_sleep_us(50000);
        }
    }
    if(access(dev, F_OK) != 0) FURI_LOG_W(TAG, "no %s (overlay failed), NFC Cap unavailable", dev);
}

/* GPIO14/15 (Cap RF switch / GDO0) are the UART pins; put them back. */
static bool pins_are_alt5(void) {
    FILE* p = popen("/usr/bin/pinctrl get 14 2>/dev/null", "r");
    if(!p) return false;
    char line[128] = {0};
    bool alt5 = fgets(line, sizeof(line), p) && strstr(line, "a5");
    pclose(p);
    return alt5;
}

void cp0_cap_power_on(void) {
    if(cap_powered) return;
    cap_powered = true;
    const char* env = getenv("FILPPER_CAP_POWER");
    if(env && strcmp(env, "0") == 0) {
        cap_state = "external";
        return;
    }
    uart_pins_were_alt5 = access("/usr/bin/pinctrl", X_OK) == 0 && pins_are_alt5();
    led_set("ext_usb_gpio_fun", false);
    furi_hal_gpio_write(&gpio_ext_pc3, true);
    furi_hal_gpio_init(&gpio_ext_pc3, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
    furi_hal_gpio_write(&gpio_ext_pc3, true);
    power_en_set = true;
    if(led_set("ext_5v_out", true)) {
        cap_state = "on";
        power_5v_set = true;
    } else if(legacy_5v_on()) {
        cap_state = "on (legacy 5V)";
    } else {
        cap_state = "on (5V rail unknown)";
    }
    /* both chips answer about 12 ms after power-up; leave margin */
    cp0_sleep_us(30000);
    nfc_overlay();
    FURI_LOG_I(TAG, "Cap power %s", cap_state);
}

/* Exit path (no furi calls): leave the Cap and pins as we found them. */
void cp0_cap_power_off(void) {
    if(!cap_powered) return;
    cap_powered = false;
    if(nfc_overlay_loaded) {
        char cmd[128];
        snprintf(cmd, sizeof(cmd), "/usr/bin/dtoverlay -r %s >/dev/null 2>&1", nfc_overlay_loaded);
        if(system(cmd) != 0) {
        }
        nfc_overlay_loaded = NULL;
    }
    if(power_5v_set) led_set("ext_5v_out", false);
    if(legacy_5v_fd >= 0) {
        close(legacy_5v_fd);
        legacy_5v_fd = -1;
    }
    if(power_en_set) {
        furi_hal_gpio_write(&gpio_ext_pc3, false);
        furi_hal_gpio_init(&gpio_ext_pc3, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    }
    if(uart_pins_were_alt5 && system("/usr/bin/pinctrl set 14,15 a5 >/dev/null 2>&1") != 0) {
    }
    cap_state = "off";
}

const char* cp0_cap_power_state(void) {
    return cap_state;
}
