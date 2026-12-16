/* Cap power. The official Cap's sequence follows CardputerZero/Cap-CC1101-NFC (MIT):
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
 *
 * Third-party Caps (Settings > Cap pins) get only what their configuration
 * asks for. Before PocketRF drives a line it reads it with the pull-up and
 * the pull-down; a line the board holds at the other level is never driven.
 * After the radio HALs probed their chips, a radio that did not answer is
 * switched off for the run, and if none answered the Cap is powered down.
 */
#include <cp0_cap.h>
#include <cp0_platform.h>
#include <furi.h>
#include <furi_hal_gpio.h>
#include <furi_hal_resources.h>
#include <cp0_cap_config.h>
#include <cp0_gpio.h>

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

/* ---- third-party Caps: line checks before anything is driven ---- */

typedef enum {
    LineFree, /* follows the pull-up and the pull-down: nothing on the board drives it */
    LineHeldLow,
    LineHeldHigh,
    LineBusy, /* another driver (kernel, overlay, other program) owns it */
} LineHold;

static bool line_request_input(int chip, unsigned line, uint64_t bias, int* fd) {
    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = line;
    req.num_lines = 1;
    strncpy(req.consumer, "pocketrf-capcheck", sizeof(req.consumer) - 1);
    req.config.flags = GPIO_V2_LINE_FLAG_INPUT | bias;
    if(ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req) != 0) return false;
    *fd = req.fd;
    return true;
}

static int line_level(int fd) {
    struct gpio_v2_line_values values = {.mask = 1};
    if(ioctl(fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) != 0) return -1;
    return (int)(values.bits & 1);
}

/* Read the line with the SoC's pull-up, then with its pull-down (about
 * 50 kOhm). A line that keeps its level both times is held by the board: an
 * output, or a stronger pull resistor. Only an input request is made, so
 * the check itself never drives the line. */
static LineHold line_hold(unsigned line) {
    const char* path = getenv("POCKETRF_GPIOCHIP");
    int chip = open(path ? path : "/dev/gpiochip0", O_RDWR | O_CLOEXEC);
    if(chip < 0) return LineBusy;
    int fd = -1;
    LineHold hold = LineBusy;
    if(line_request_input(chip, line, GPIO_V2_LINE_FLAG_BIAS_PULL_UP, &fd)) {
        cp0_sleep_us(2000);
        int up = line_level(fd);
        struct gpio_v2_line_config config;
        memset(&config, 0, sizeof(config));
        config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN;
        int down = -1;
        if(ioctl(fd, GPIO_V2_LINE_SET_CONFIG_IOCTL, &config) == 0) {
            cp0_sleep_us(2000);
            down = line_level(fd);
        }
        /* leave it as a plain input with no pull, as it was */
        config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_BIAS_DISABLED;
        ioctl(fd, GPIO_V2_LINE_SET_CONFIG_IOCTL, &config);
        close(fd);
        if(up < 0 || down < 0) {
            hold = LineBusy;
        } else if(up == 1 && down == 0) {
            hold = LineFree;
        } else {
            hold = up ? LineHeldHigh : LineHeldLow;
        }
    }
    close(chip);
    return hold;
}

static Cp0CapReport report = {.held_pin = -1};
static const Cp0CapConfig* cap;

/* May PocketRF drive `line` to `level`? A line held at that same level takes
 * no current from us (pull resistor, or an output that agrees), so only a
 * line held the other way, or owned by someone else, is refused. */
static bool line_may_drive(int line, bool level) {
    if(line < 0) return true;
    LineHold hold = line_hold((unsigned)line);
    bool ok = hold == LineFree || (hold == LineHeldHigh && level) || (hold == LineHeldLow && !level);
    static const char* const names[] = {"free", "held low", "held high", "busy"};
    FURI_LOG_I(TAG, "G%d %s, will drive %s: %s", line, names[hold], level ? "high" : "low", ok ? "ok" : "REFUSED");
    if(!ok && report.held_pin < 0) {
        report.held_pin = (int8_t)line;
        report.held_high = hold == LineHeldHigh;
        report.held_busy = hold == LineBusy;
    }
    return ok;
}

static bool cap_uses_line(int line) {
    return (cp0_cap_config_lines(cap) >> line) & 1u;
}

static const GpioPin cap_power_pin = {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRolePower};
static const GpioPin cap_other_cs_pin = {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleOtherCs};
static bool ext_5v_switched;

static void ext_5v_set(bool on) {
    if(led_set("ext_5v_out", on)) return;
    if(on) {
        legacy_5v_on();
    } else if(legacy_5v_fd >= 0) {
        struct gpio_v2_line_values values = {.bits = 0, .mask = 1};
        ioctl(legacy_5v_fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
    }
}

/* Marker of a third-party Cap check in progress: if PocketRF does not get
 * past it (crash, hang, power loss), the next start leaves the Cap off. */
static void probe_marker_path(char* out, size_t size) {
    cp0_data_path(out, size, "int/.cap_check");
}

static void probe_marker_set(bool set) {
    char path[512];
    probe_marker_path(path, sizeof(path));
    if(set) {
        char dir[512];
        cp0_data_path(dir, sizeof(dir), "int");
        cp0_mkdirs(dir);
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if(fd >= 0) {
            fsync(fd);
            close(fd);
        }
    } else {
        unlink(path);
    }
}

static bool probe_marker_present(void) {
    char path[512];
    probe_marker_path(path, sizeof(path));
    return access(path, F_OK) == 0;
}

static void cap_radios_off(Cp0CapRadioResult why) {
    if(cap->subghz) report.subghz = why;
    if(cap->nfc) report.nfc = why;
    cp0_cap_disable_subghz();
    cp0_cap_disable_nfc();
}

static void cap_power_on_custom(void) {
    report.fresh = cap->state == Cp0CapStateUnverified;
    report.subghz = cap->subghz ? Cp0CapRadioOk : Cp0CapRadioOff;
    report.nfc = cap->nfc ? Cp0CapRadioOk : Cp0CapRadioOff;
    if(probe_marker_present()) {
        FURI_LOG_W(TAG, "last start stopped during the Cap check: Cap left off (safe mode)");
        report.safe_mode = true;
        cap_radios_off(Cp0CapRadioBlocked);
        cap_state = "safe mode";
        return;
    }
    probe_marker_set(true);

    const int power = cp0_cap_role_line(Cp0CapRolePower);
    if(!line_may_drive(power, cap->power_active_high)) {
        cap_radios_off(Cp0CapRadioBlocked);
        cap_state = "pin conflict";
        return;
    }
    /* Another chip on the shared SPI bus (nRF24 CSN): unless it is held
     * high it may answer on MISO while the CC1101 is read. */
    const int other_cs = cp0_cap_role_line(Cp0CapRoleOtherCs);
    const bool other_cs_ok = line_may_drive(other_cs, true);
    if(cap_uses_line(14) || cap_uses_line(15)) {
        uart_pins_were_alt5 = access("/usr/bin/pinctrl", X_OK) == 0 && pins_are_alt5();
    }
    /* G26/G23 reach HAT P0/P1 only through the USB/GPIO switch */
    if(cap_uses_line(23) || cap_uses_line(26)) led_set("ext_usb_gpio_fun", false);
    if(power >= 0) {
        furi_hal_gpio_write(&cap_power_pin, cap->power_active_high);
        furi_hal_gpio_init(&cap_power_pin, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
        furi_hal_gpio_write(&cap_power_pin, cap->power_active_high);
    }
    if(cap->ext_5v) {
        ext_5v_set(true);
        ext_5v_switched = true;
    }
    if(other_cs >= 0 && other_cs_ok) {
        furi_hal_gpio_write(&cap_other_cs_pin, true);
        furi_hal_gpio_init(&cap_other_cs_pin, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
        furi_hal_gpio_write(&cap_other_cs_pin, true);
    }
    cp0_sleep_us(30000);

    if(cap->nfc) {
        /* the overlay makes G22 a chip select output, idle high */
        if(access("/dev/spidev0.2", F_OK) == 0 || line_may_drive(CP0_CAP_NFC_CS_LINE, true)) {
            nfc_overlay();
        } else {
            report.nfc = Cp0CapRadioBlocked;
            cp0_cap_disable_nfc();
        }
    } else if(access("/dev/spidev0.2", F_OK) == 0) {
        /* an earlier official-Cap run loaded it: G22 stays an output until reboot */
        FURI_LOG_W(TAG, "NFC overlay still loaded: G22 is driven as a chip select until C0 restarts");
        report.overlay_stale = true;
    }

    /* Lines PocketRF drives for the CC1101, now that the board is powered and
     * a wrongly wired output would show. Idle levels: CS high, switches low. */
    if(cap->subghz) {
        const int cs = cp0_cap_role_line(Cp0CapRoleSubghzCs);
        bool ok = other_cs_ok;
        ok = ok && (cs == CP0_CAP_SUBGHZ_KERNEL_CS_LINE || line_may_drive(cs, true));
        ok = ok && line_may_drive(cp0_cap_role_line(Cp0CapRoleAntSw0), false);
        ok = ok && line_may_drive(cp0_cap_role_line(Cp0CapRoleAntSw1), false);
        if(!ok) {
            report.subghz = Cp0CapRadioBlocked;
            cp0_cap_disable_subghz();
        }
    }
    cp0_panel_restore();
    cap_state = power >= 0 || cap->ext_5v ? "on (third-party)" : "third-party";
}

void cp0_cap_power_on(void) {
    if(cap_powered) return;
    cap_powered = true;
    cp0_cap_config_load_active();
    cap = cp0_cap_active();

    switch(cap->profile) {
    case Cp0CapProfileUnset:
        FURI_LOG_I(TAG, "no Cap configuration yet: Cap left off");
        cap_state = "not configured";
        return;
    case Cp0CapProfileNone:
        cap_state = "no Cap";
        return;
    case Cp0CapProfileCustom: {
        const char* env = getenv("POCKETRF_CAP_POWER");
        if(env && strcmp(env, "0") == 0) {
            cap_state = "external";
            report.subghz = cap->subghz ? Cp0CapRadioOk : Cp0CapRadioOff;
            report.nfc = cap->nfc ? Cp0CapRadioOk : Cp0CapRadioOff;
            return;
        }
        cap_power_on_custom();
        return;
    }
    case Cp0CapProfileOfficial:
        break;
    }

    report.subghz = Cp0CapRadioOk;
    report.nfc = Cp0CapRadioOk;
    const char* env = getenv("POCKETRF_CAP_POWER");
    if(env && strcmp(env, "0") == 0) {
        cap_state = "external";
        return;
    }
    FURI_LOG_I(TAG, "power on: checking UART pins");
    uart_pins_were_alt5 = access("/usr/bin/pinctrl", X_OK) == 0 && pins_are_alt5();
    FURI_LOG_I(TAG, "UART pins %s, switching Cap power", uart_pins_were_alt5 ? "alt5" : "not alt5");
    led_set("ext_usb_gpio_fun", false);
    furi_hal_gpio_write(&cap_power_pin, true);
    furi_hal_gpio_init(&cap_power_pin, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
    furi_hal_gpio_write(&cap_power_pin, true);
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

static const GpioPin cap_role_pins[] = {
    {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleAntSw0},
    {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleAntSw1},
    {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleSubghzCs},
    {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleGdo0},
};

void cp0_cap_probe_finish(bool subghz_ok, bool nfc_ok) {
    if(!cap) cap = cp0_cap_active();
    report.done = true;
    if(cap->profile == Cp0CapProfileOfficial) {
        report.subghz = subghz_ok ? Cp0CapRadioOk : Cp0CapRadioFailed;
        report.nfc = nfc_ok ? Cp0CapRadioOk : Cp0CapRadioFailed;
        return;
    }
    if(cap->profile != Cp0CapProfileCustom || report.safe_mode) return;

    if(report.subghz == Cp0CapRadioOk && !subghz_ok) {
        report.subghz = Cp0CapRadioFailed;
        /* Stop driving the CC1101 lines before the role pins stop resolving.
         * Input, not Analog: releasing a line leaves a BCM output driving. */
        for(size_t i = 0; i < COUNT_OF(cap_role_pins); i++) {
            furi_hal_gpio_init(&cap_role_pins[i], GpioModeInput, GpioPullNo, GpioSpeedLow);
        }
        cp0_cap_disable_subghz();
    }
    if(report.nfc == Cp0CapRadioOk && !nfc_ok) {
        report.nfc = Cp0CapRadioFailed;
        cp0_cap_disable_nfc();
    }
    const bool any_ok = report.subghz == Cp0CapRadioOk || report.nfc == Cp0CapRadioOk;
    const bool all_ok = (report.subghz == Cp0CapRadioOk || report.subghz == Cp0CapRadioOff) &&
                        (report.nfc == Cp0CapRadioOk || report.nfc == Cp0CapRadioOff);
    if(!any_ok && (cap->subghz || cap->nfc)) {
        /* nothing answered: switch the board off again */
        /* (a no-op when the power line was refused: it was never requested) */
        furi_hal_gpio_write(&cap_power_pin, !cap->power_active_high);
        if(ext_5v_switched) ext_5v_set(false);
        /* don't feed the unpowered board through its chip select */
        furi_hal_gpio_init(&cap_other_cs_pin, GpioModeInput, GpioPullNo, GpioSpeedLow);
        cap_state = "off (check failed)";
        FURI_LOG_W(TAG, "no Cap chip answered: Cap switched off");
    }
    FURI_LOG_I(
        TAG, "Cap check: Sub-GHz %d, NFC %d%s", report.subghz, report.nfc, all_ok ? "" : " (failed)");

    Cp0CapState state = all_ok ? Cp0CapStateProbed : Cp0CapStateFailed;
    if(state != cap->state) {
        Cp0CapConfig saved = *cap;
        saved.state = state;
        char path[512];
        cp0_cap_config_path(path, sizeof(path));
        if(!cp0_cap_config_save_file(&saved, path)) FURI_LOG_W(TAG, "could not save the Cap check result");
    }
    probe_marker_set(false);
}

void cp0_cap_subghz_test(Cp0CapSubghzStep step, bool id_read, uint8_t part, uint8_t version) {
    report.subghz_step = (uint8_t)step;
    report.subghz_id_read = id_read;
    report.subghz_part = part;
    report.subghz_version = version;
}

const Cp0CapReport* cp0_cap_report(void) {
    return &report;
}

bool cp0_cap_save(const Cp0CapConfig* config) {
    char dir[512], path[512];
    cp0_data_path(dir, sizeof(dir), "int");
    cp0_mkdirs(dir);
    cp0_cap_config_path(path, sizeof(path));
    if(!cp0_cap_config_save_file(config, path)) return false;
    probe_marker_set(false); /* the user chose again: no safe mode next time */
    return true;
}

bool cp0_cap_needs_setup(void) {
    const Cp0CapConfig* c = cp0_cap_active();
    return c->profile == Cp0CapProfileUnset || report.safe_mode;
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
