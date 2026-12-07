/* Cap power sequence, following CardputerZero/Cap-CC1101-NFC (MIT):
 *  1. LED class "ext_usb_gpio_fun" = 0 routes HAT P0/P1 to GPIO26/GPIO23
 *  2. GPIO26 (Cap POWER_EN) driven high
 *  3. LED class "ext_5v_out" = 1 (older images: /dev/gpiochip1 line 12 high)
 *  4. /dev/spidev0.2 for the ST25R3916 needs overlay spi0-spidev2-gpio22-overlay
 *
 * The LCD (panel-mipi-dbi on spi0.0) shares SPI0 and the Cap's 3.3 V rail.
 * Dropping POWER_EN or removing the overlay disturbs the panel: it comes
 * back with the wrong inversion mode (whole screen colour-inverted, the
 * launcher too) or frozen. So on exit Cap power and the overlay stay as they
 * are, like the reference app, and the panel's inversion mode is re-sent from
 * the board's MIPI DBI firmware file after Cap setup and on exit.
 */
#include <cp0_cap.h>
#include <cp0_platform.h>
#include <furi.h>
#include <furi_hal_gpio.h>
#include <furi_hal_resources.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <stdint.h>
#include <stdio.h>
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
    strncpy(req.consumer, "pocketrf-ext5v", sizeof(req.consumer) - 1);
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
static bool uart_pins_were_alt5;

static void nfc_overlay(void) {
    const char* dev = getenv("POCKETRF_SPI_NFC");
    if(!dev) dev = "/dev/spidev0.2";
    if(access(dev, F_OK) == 0) return;
    if(getenv("POCKETRF_NFC_OVERLAY") && strcmp(getenv("POCKETRF_NFC_OVERLAY"), "0") == 0) return;
    if(access("/usr/bin/dtoverlay", X_OK) != 0) return;
    for(size_t n = 0; n < COUNT_OF(nfc_overlay_names) && access(dev, F_OK) != 0; n++) {
        char cmd[128];
        /* never let a stuck dtoverlay hold up the start */
        snprintf(cmd, sizeof(cmd), "timeout 5 /usr/bin/dtoverlay %s >/dev/null 2>&1", nfc_overlay_names[n]);
        if(system(cmd) != 0) continue;
        FURI_LOG_I(TAG, "loaded overlay %s for %s", nfc_overlay_names[n], dev);
        for(int i = 0; i < 40 && access(dev, F_OK) != 0; i++) {
            cp0_sleep_us(50000);
        }
    }
    if(access(dev, F_OK) != 0) FURI_LOG_W(TAG, "no %s (overlay failed), NFC Cap unavailable", dev);
}

/* GPIO14/15 (Cap RF switch / GDO0) are the UART pins; put them back. */
static bool pins_are_alt5(void) {
    FILE* p = popen("timeout 2 /usr/bin/pinctrl get 14 2>/dev/null", "r");
    if(!p) return false;
    char line[128] = {0};
    /* The FreeRTOS tick (SIGALRM) interrupts the pipe read: retry on EINTR. */
    bool got = false;
    for(int i = 0; i < 100 && !got; i++) {
        errno = 0;
        got = fgets(line, sizeof(line), p) != NULL;
        if(got || errno != EINTR) break;
        clearerr(p);
    }
    bool alt5 = got && strstr(line, "a5");
    pclose(p);
    return alt5;
}

void cp0_cap_power_on(void) {
    if(cap_powered) return;
    cap_powered = true;
    const char* env = getenv("POCKETRF_CAP_POWER");
    if(env && strcmp(env, "0") == 0) {
        cap_state = "external";
        return;
    }
    FURI_LOG_I(TAG, "power on: checking UART pins");
    uart_pins_were_alt5 = access("/usr/bin/pinctrl", X_OK) == 0 && pins_are_alt5();
    FURI_LOG_I(TAG, "UART pins %s, switching Cap power", uart_pins_were_alt5 ? "alt5" : "not alt5");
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
    /* both chips answer about 12 ms after power-up; leave margin */
    cp0_sleep_us(30000);
    FURI_LOG_I(TAG, "NFC overlay");
    nfc_overlay();
    FURI_LOG_I(TAG, "panel restore");
    cp0_panel_restore();
    FURI_LOG_I(TAG, "Cap power %s", cap_state);
}

/* MIPI DBI firmware: 16-byte header, then (command, length, payload)*.
 * Returns 0x20 (INVOFF) or 0x21 (INVON) as the board sets it, or -1. */
static int panel_inversion_command(const uint8_t* fw, size_t size) {
    static const uint8_t header[16] = {'M', 'I', 'P', 'I', ' ', 'D', 'B', 'I', 0, 0, 0, 0, 0, 0, 0, 1};
    if(size < sizeof(header) || memcmp(fw, header, sizeof(header)) != 0) return -1;
    int inversion = -1;
    for(size_t off = sizeof(header); off < size;) {
        if(size - off < 2) return -1;
        uint8_t cmd = fw[off++], len = fw[off++];
        if(len > size - off) return -1;
        if(len == 0 && (cmd == 0x20 || cmd == 0x21)) inversion = cmd;
        off += len;
    }
    return inversion;
}

#define PANEL_DRI "/sys/kernel/debug/dri/spi0.0/"
#define PANEL_FIRMWARE "/lib/firmware/cardputerzero,st7789v_lcd.bin"

/* No furi calls: also used on the exit path. */
bool cp0_panel_restore(void) {
    char name[64] = {0};
    FILE* f = fopen(PANEL_DRI "name", "r");
    if(!f) return false;
    bool ours = fgets(name, sizeof(name), f) && strncmp(name, "panel-mipi-dbi", 14) == 0;
    fclose(f);
    if(!ours) return false;
    f = fopen(PANEL_FIRMWARE, "rb");
    if(!f) return false;
    uint8_t fw[4096];
    size_t size = fread(fw, 1, sizeof(fw), f);
    fclose(f);
    int cmd = panel_inversion_command(fw, size);
    if(cmd < 0) return false;
    bool ok = cp0_write_file(PANEL_DRI "command", cmd == 0x21 ? "21\n" : "20\n");
    fprintf(stderr, "[Cp0Cap] panel inversion 0x%02X %s\n", cmd, ok ? "restored" : "not restored");
    return ok;
}

/* Exit path (no furi calls). Cap power, 5V and the NFC overlay are kept (see
 * top of file); only the UART pin functions go back. */
void cp0_cap_power_off(void) {
    if(!cap_powered) return;
    cap_powered = false;
    if(uart_pins_were_alt5 && system("timeout 2 /usr/bin/pinctrl set 14,15 a5 >/dev/null 2>&1") != 0) {
    }
    cp0_panel_restore();
}

const char* cp0_cap_power_state(void) {
    return cap_state;
}
