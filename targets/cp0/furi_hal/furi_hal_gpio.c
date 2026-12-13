/* GPIO for CardputerZero.
 *
 * SoC lines use the Linux GPIO character device (uAPI v2, /dev/gpiochip0) so no
 * libgpiod is needed. Each line is requested on first use and re-requested when
 * its mode changes. Edge interrupts are delivered by cp0_gpio_poll(), called
 * from the platform IO thread, because FreeRTOS calls are only legal from tasks.
 * Virtual buttons are fed by the keyboard backend.
 */
#include <furi_hal_gpio.h>
#include <furi_hal_resources.h>
#include <cp0_gpio.h>
#include <cp0_gpio_ext.h>
#include <cp0_platform.h>
#include <cp0_wifi_board.h>
#include <cp0_cap_config.h>
#include <furi.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define TAG "FuriHalGpio"

#define CP0_SOC_LINES 64

GPIO_TypeDef cp0_gpio_chip_absent = {.kind = Cp0GpioKindAbsent, .name = "absent"};
GPIO_TypeDef cp0_gpio_chip_soc = {.kind = Cp0GpioKindSoc, .name = "/dev/gpiochip0"};
GPIO_TypeDef cp0_gpio_chip_buttons = {.kind = Cp0GpioKindButton, .name = "buttons"};
GPIO_TypeDef cp0_gpio_chip_spi_cs = {.kind = Cp0GpioKindSpiCs, .name = "spi-cs"};
GPIO_TypeDef cp0_gpio_chip_cap = {.kind = Cp0GpioKindCapRole, .name = "cap"};

typedef struct {
    int fd; /* line request fd, -1 when not requested */
    GpioMode mode;
    GpioPull pull;
    bool output_value;
    GpioExtiCallback callback;
    void* context;
    bool int_enabled;
    Cp0GpioCaptureCallback capture;
    void* capture_context;
    uint32_t capture_timeout_us;
    uint64_t capture_last_ns;
    bool capture_level;
    bool capture_timed_out;
    uint64_t capture_filter_ns; /* 0: every edge counts */
    uint64_t capture_pending_ns; /* edge waiting to outlast the filter */
    bool capture_pending;
} Cp0SocLine;

static Cp0SocLine soc_lines[CP0_SOC_LINES];
static int soc_chip_fd = -2; /* -2: not opened yet, -1: unavailable */
static bool soc_lines_initialized = false;

static volatile bool button_state[InputKeyMAX];
typedef struct {
    GpioExtiCallback callback;
    void* context;
    bool ready;
} Cp0ButtonIrq;

static Cp0ButtonIrq button_int[InputKeyMAX];

static void soc_lines_init(void) {
    if(soc_lines_initialized) return;
    for(size_t i = 0; i < CP0_SOC_LINES; i++) {
        soc_lines[i].fd = -1;
    }
    soc_lines_initialized = true;
}

static int soc_chip(void) {
    if(soc_chip_fd == -2) {
        const char* path = getenv("POCKETRF_GPIOCHIP");
        soc_chip_fd = open(path ? path : "/dev/gpiochip0", O_RDWR | O_CLOEXEC);
        if(soc_chip_fd < 0) {
            FURI_LOG_W(TAG, "gpiochip unavailable (%s), SoC GPIO disabled", strerror(errno));
            soc_chip_fd = -1;
        }
    }
    return soc_chip_fd;
}

/* Who holds a line we could not get (e.g. "pocketrf" from another instance,
 * a UART or LED driver), for the log. */
static void soc_holder(uint16_t offset, char* out, size_t out_size) {
    struct gpio_v2_line_info info;
    memset(&info, 0, sizeof(info));
    info.offset = offset;
    if(ioctl(soc_chip(), GPIO_V2_GET_LINEINFO_IOCTL, &info) != 0) {
        snprintf(out, out_size, "unknown");
    } else if(info.consumer[0]) {
        snprintf(out, out_size, "\"%.*s\"", (int)sizeof(info.consumer), info.consumer);
    } else {
        snprintf(out, out_size, "%s", (info.flags & GPIO_V2_LINE_FLAG_USED) ? "a kernel driver" : "nobody");
    }
}

static void soc_release(Cp0SocLine* line) {
    if(line->fd >= 0) {
        close(line->fd);
        line->fd = -1;
    }
}

/* G2/G3 are I2C1 SDA/SCL. On the C0 that bus is internal: the keyboard
 * (tca8418), battery gauge (bq27220), RTC and IMU sit on it, and it is only
 * shared with EXT pins 8/10. Requesting either line through the GPIO character
 * device switches the pin out of its I2C function, and releasing it does not
 * switch it back, so the whole bus hangs (keyboard dead, -110 timeouts) until
 * a reboot. WiFi apps do exactly that with gpio_ext_pc0 (module-detect pin).
 * Never hand these two lines out; they read as idle-high. */
static bool soc_reserved(uint16_t offset) {
    return offset == 2 || offset == 3;
}

/* The SoC line behind (port, pin), or -1. Cap role pins resolve through the
 * Cap configuration. A line the Cap uses can only be reached through its role
 * pin: anything else (GPIO app, WiFi apps, PWM...) gets -1, so it can neither
 * drive a third-party Cap's line nor take one the Cap HAL holds. */
static int soc_target(GPIO_TypeDef* port, uint16_t pin) {
    if(port->kind == Cp0GpioKindCapRole) {
        int line = cp0_cap_role_line((Cp0CapRole)pin);
        return line >= 0 && line < CP0_SOC_LINES ? line : -1;
    }
    if(port->kind != Cp0GpioKindSoc || pin >= CP0_SOC_LINES) return -1;
    if(cp0_cap_line_claimed(pin)) {
        static uint64_t reported;
        if(!(reported & (1ull << pin))) {
            FURI_LOG_W(TAG, "G%u belongs to the Cap (Settings > Cap pins), left alone", pin);
            reported |= 1ull << pin;
        }
        return -1;
    }
    return pin;
}

int cp0_gpio_soc_line(const GpioPin* pin) {
    return pin ? soc_target(pin->port, pin->pin) : -1;
}

static void soc_request(uint16_t offset, GpioMode mode, GpioPull pull) {
    soc_lines_init();
    furi_check(offset < CP0_SOC_LINES);
    Cp0SocLine* line = &soc_lines[offset];
    soc_release(line);
    line->mode = mode;
    line->pull = pull;
    if(mode == GpioModeAnalog || soc_chip() < 0) return;
    if(soc_reserved(offset)) {
        static bool reported[2];
        if(!reported[offset - 2]) {
            FURI_LOG_W(TAG, "G%u is the internal I2C bus (keyboard, battery), left alone", offset);
            reported[offset - 2] = true;
        }
        return;
    }

    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = offset;
    req.num_lines = 1;
    strncpy(req.consumer, "pocketrf", sizeof(req.consumer) - 1);

    uint64_t flags = 0;
    switch(mode) {
    case GpioModeOutputPushPull:
    case GpioModeAltFunctionPushPull:
        flags = GPIO_V2_LINE_FLAG_OUTPUT;
        break;
    case GpioModeOutputOpenDrain:
    case GpioModeAltFunctionOpenDrain:
        flags = GPIO_V2_LINE_FLAG_OUTPUT | GPIO_V2_LINE_FLAG_OPEN_DRAIN;
        break;
    case GpioModeInterruptRise:
    case GpioModeEventRise:
        flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING;
        break;
    case GpioModeInterruptFall:
    case GpioModeEventFall:
        flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_FALLING;
        break;
    case GpioModeInterruptRiseFall:
    case GpioModeEventRiseFall:
        flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING |
                GPIO_V2_LINE_FLAG_EDGE_FALLING;
        break;
    default:
        flags = GPIO_V2_LINE_FLAG_INPUT;
        break;
    }
    if(pull == GpioPullUp) flags |= GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
    if(pull == GpioPullDown) flags |= GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN;
    if(pull == GpioPullNo && !(flags & GPIO_V2_LINE_FLAG_OUTPUT)) flags |= GPIO_V2_LINE_FLAG_BIAS_DISABLED;
    req.config.flags = flags;
    if(flags & GPIO_V2_LINE_FLAG_OUTPUT) {
        req.config.num_attrs = 1;
        req.config.attrs[0].mask = 1;
        req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        req.config.attrs[0].attr.values = line->output_value ? 1 : 0;
    }

    if(ioctl(soc_chip(), GPIO_V2_GET_LINE_IOCTL, &req) < 0) {
        /* report a pin owned by someone else once, not on every re-init
         * (iButton polls G22, which the NFC Cap overlay holds as CS2) */
        static uint64_t reported;
        if(offset >= 64 || !(reported & (1ull << offset))) {
            int err = errno;
            char holder[48] = "";
            if(err == EBUSY) soc_holder(offset, holder, sizeof(holder));
            FURI_LOG_E(
                TAG,
                "request G%u failed: %s%s%s%s",
                offset,
                strerror(err),
                holder[0] ? ", held by " : "",
                holder,
                offset == 22 && err == EBUSY ? " (NFC Cap chip select; iButton needs G22 free)" : "");
            if(offset < 64) reported |= 1ull << offset;
        }
        return;
    }
    fcntl(req.fd, F_SETFL, fcntl(req.fd, F_GETFL) | O_NONBLOCK);
    line->fd = req.fd;
}

static void soc_write(uint16_t offset, bool state) {
    soc_lines_init();
    if(offset >= CP0_SOC_LINES) return;
    Cp0SocLine* line = &soc_lines[offset];
    line->output_value = state;
    if(line->fd < 0) return;
    struct gpio_v2_line_values values = {.bits = state ? 1 : 0, .mask = 1};
    ioctl(line->fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
}

static bool soc_read(uint16_t offset) {
    soc_lines_init();
    if(offset >= CP0_SOC_LINES) return false;
    if(soc_reserved(offset)) return true; /* I2C lines idle high */
    Cp0SocLine* line = &soc_lines[offset];
    if(line->fd < 0) return line->output_value;
    struct gpio_v2_line_values values = {.mask = 1};
    if(ioctl(line->fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) return false;
    return values.bits & 1;
}

void furi_hal_gpio_init_simple(const GpioPin* gpio, const GpioMode mode) {
    furi_hal_gpio_init(gpio, mode, GpioPullNo, GpioSpeedLow);
}

void furi_hal_gpio_init(
    const GpioPin* gpio,
    const GpioMode mode,
    const GpioPull pull,
    const GpioSpeed speed) {
    furi_hal_gpio_init_ex(gpio, mode, pull, speed, GpioAltFnUnused);
}

void furi_hal_gpio_init_ex(
    const GpioPin* gpio,
    const GpioMode mode,
    const GpioPull pull,
    const GpioSpeed speed,
    const GpioAltFn alt_fn) {
    furi_check(gpio);
    UNUSED(speed);
    UNUSED(alt_fn);
    int line = soc_target(gpio->port, gpio->pin);
    if(line >= 0) soc_request(line, mode, pull);
}

void furi_hal_gpio_add_int_callback(const GpioPin* gpio, GpioExtiCallback cb, void* ctx) {
    furi_check(gpio);
    furi_check(cb);
    if(gpio->port->kind == Cp0GpioKindButton) {
        furi_check(gpio->pin < InputKeyMAX);
        furi_check(button_int[gpio->pin].callback == NULL);
        button_int[gpio->pin].callback = cb;
        button_int[gpio->pin].context = ctx;
        button_int[gpio->pin].ready = true;
    } else if(soc_target(gpio->port, gpio->pin) >= 0) {
        soc_lines_init();
        Cp0SocLine* line = &soc_lines[soc_target(gpio->port, gpio->pin)];
        furi_check(line->callback == NULL);
        line->callback = cb;
        line->context = ctx;
        line->int_enabled = true;
    }
}

void furi_hal_gpio_enable_int_callback(const GpioPin* gpio) {
    furi_check(gpio);
    if(gpio->port->kind == Cp0GpioKindButton) {
        button_int[gpio->pin].ready = true;
    } else if(soc_target(gpio->port, gpio->pin) >= 0) {
        soc_lines[soc_target(gpio->port, gpio->pin)].int_enabled = true;
    }
}

void furi_hal_gpio_disable_int_callback(const GpioPin* gpio) {
    furi_check(gpio);
    if(gpio->port->kind == Cp0GpioKindButton) {
        button_int[gpio->pin].ready = false;
    } else if(soc_target(gpio->port, gpio->pin) >= 0) {
        soc_lines[soc_target(gpio->port, gpio->pin)].int_enabled = false;
    }
}

void furi_hal_gpio_remove_int_callback(const GpioPin* gpio) {
    furi_check(gpio);
    if(gpio->port->kind == Cp0GpioKindButton) {
        button_int[gpio->pin].callback = NULL;
        button_int[gpio->pin].context = NULL;
        button_int[gpio->pin].ready = false;
    } else if(soc_target(gpio->port, gpio->pin) >= 0) {
        Cp0SocLine* line = &soc_lines[soc_target(gpio->port, gpio->pin)];
        line->int_enabled = false;
        __atomic_store_n(&line->callback, NULL, __ATOMIC_RELEASE);
        cp0_irq_sync();
        line->context = NULL;
    }
}

void furi_hal_gpio_write_port_pin(GPIO_TypeDef* port, uint16_t pin, const bool state) {
    if(port->kind == Cp0GpioKindSoc || port->kind == Cp0GpioKindCapRole) {
        int line = soc_target(port, pin);
        if(line >= 0) soc_write(line, state);
    } else if(port->kind == Cp0GpioKindSpiCs) {
        cp0_spi_cs_write(pin, state);
    }
}

void furi_hal_gpio_write(const GpioPin* gpio, const bool state) {
    furi_hal_gpio_write_port_pin(gpio->port, gpio->pin, state);
}

bool furi_hal_gpio_read_port_pin(GPIO_TypeDef* port, uint16_t pin) {
    switch(port->kind) {
    case Cp0GpioKindSoc:
    case Cp0GpioKindCapRole: {
        int line = soc_target(port, pin);
        return line >= 0 ? soc_read(line) : false;
    }
    case Cp0GpioKindButton:
        return pin < InputKeyMAX ? button_state[pin] : false;
    default:
        return false;
    }
}

bool furi_hal_gpio_read(const GpioPin* gpio) {
    /* WiFi apps poll the module-detect pin (PC0): low = module attached. While
     * the virtual WiFi board stands in for the ESP companion, report attached
     * so the app runs and does not immediately exit on "module disconnected". */
    if(gpio == &gpio_ext_pc0 && cp0_wifi_board_active()) return false;
    return furi_hal_gpio_read_port_pin(gpio->port, gpio->pin);
}

void cp0_gpio_button_set(uint8_t button, bool pressed) {
    if(button >= InputKeyMAX) return;
    if(button_state[button] == pressed) return;
    button_state[button] = pressed;
    Cp0ButtonIrq* irq = &button_int[button];
    if(irq->callback && irq->ready) irq->callback(irq->context);
}

static uint64_t monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

bool cp0_gpio_capture_start(
    const GpioPin* pin,
    int pull,
    uint32_t timeout_us,
    Cp0GpioCaptureCallback callback,
    void* context) {
    furi_check(pin && callback);
    const int offset = soc_target(pin->port, pin->pin);
    if(offset < 0 || soc_chip() < 0) return false;
    soc_lines_init();
    Cp0SocLine* line = &soc_lines[offset];
    soc_release(line);
    line->capture = NULL;

    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = offset;
    req.num_lines = 1;
    req.event_buffer_size = 1024;
    strncpy(req.consumer, "pocketrf-capture", sizeof(req.consumer) - 1);
    uint64_t flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING |
                     GPIO_V2_LINE_FLAG_EDGE_FALLING;
    if(pull == GpioPullUp) flags |= GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
    else if(pull == GpioPullDown) flags |= GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN;
    else flags |= GPIO_V2_LINE_FLAG_BIAS_DISABLED;
    req.config.flags = flags;
    if(ioctl(soc_chip(), GPIO_V2_GET_LINE_IOCTL, &req) < 0) {
        FURI_LOG_E(TAG, "capture G%d failed: %s", offset, strerror(errno));
        return false;
    }
    fcntl(req.fd, F_SETFL, fcntl(req.fd, F_GETFL) | O_NONBLOCK);
    line->fd = req.fd;
    line->mode = GpioModeInterruptRiseFall;
    line->pull = pull;
    line->capture_context = context;
    line->capture_timeout_us = timeout_us;
    line->capture_last_ns = monotonic_ns();
    line->capture_level = soc_read(offset);
    line->capture_timed_out = true;
    line->capture_filter_ns = 0;
    line->capture_pending = false;
    __atomic_store_n(&line->capture, callback, __ATOMIC_RELEASE);
    return true;
}

void cp0_gpio_capture_stop(const GpioPin* pin) {
    const int offset = soc_target(pin->port, pin->pin);
    if(offset < 0) return;
    soc_lines_init();
    Cp0SocLine* line = &soc_lines[offset];
    __atomic_store_n(&line->capture, NULL, __ATOMIC_RELEASE);
    cp0_irq_sync(); /* a capture pass may still be using the callback and fd */
    soc_release(line);
    line->mode = GpioModeAnalog;
}

void cp0_gpio_capture_set_timeout(const GpioPin* pin, uint32_t timeout_us) {
    const int offset = soc_target(pin->port, pin->pin);
    if(offset < 0) return;
    soc_lines_init();
    soc_lines[offset].capture_timeout_us = timeout_us;
}

void cp0_gpio_capture_set_filter(const GpioPin* pin, uint32_t filter_us) {
    const int offset = soc_target(pin->port, pin->pin);
    if(offset < 0) return;
    soc_lines_init();
    soc_lines[offset].capture_filter_ns = (uint64_t)filter_us * 1000u;
}

/* The level changed at `ts`: report the period that ended there. */
static void capture_commit(Cp0SocLine* line, Cp0GpioCaptureCallback cb, uint64_t ts) {
    uint64_t duration = ts > line->capture_last_ns ? (ts - line->capture_last_ns) / 1000 : 0;
    if(duration > UINT32_MAX) duration = UINT32_MAX;
    line->capture_last_ns = ts;
    if(!line->capture_timed_out || duration < line->capture_timeout_us ||
       !line->capture_timeout_us) {
        cb(line->capture_context, line->capture_level, (uint32_t)duration, false);
    }
    line->capture_level = !line->capture_level;
    line->capture_timed_out = false;
}

/* With a filter an edge only counts once the new level has held for the
 * filter time; a pulse back to the old level before that is dropped whole,
 * as the STM32 timer input filter does. */
static void capture_edge_filtered(Cp0SocLine* line, Cp0GpioCaptureCallback cb, bool level_after, uint64_t ts) {
    if(line->capture_pending) {
        if(level_after != line->capture_level) return; /* repeat of the pending edge */
        if(ts - line->capture_pending_ns < line->capture_filter_ns) {
            line->capture_pending = false; /* glitch */
            return;
        }
        capture_commit(line, cb, line->capture_pending_ns);
        /* level_after now differs from the committed level: pend this edge */
    } else if(level_after == line->capture_level) {
        return; /* missed edge, keep in phase */
    }
    line->capture_pending = true;
    line->capture_pending_ns = ts;
}

static void capture_poll(Cp0SocLine* line) {
    Cp0GpioCaptureCallback cb = __atomic_load_n(&line->capture, __ATOMIC_ACQUIRE);
    if(!cb || line->fd < 0) return;
    struct gpio_v2_line_event events[64];
    for(;;) {
        ssize_t n = read(line->fd, events, sizeof(events));
        if(n <= 0) break;
        for(ssize_t e = 0; e < n / (ssize_t)sizeof(events[0]); e++) {
            bool level_after = events[e].id == GPIO_V2_LINE_EVENT_RISING_EDGE;
            uint64_t ts = events[e].timestamp_ns;
            if(line->capture_filter_ns) {
                capture_edge_filtered(line, cb, level_after, ts);
                continue;
            }
            if(level_after == line->capture_level) {
                line->capture_last_ns = ts; /* missed edge, keep in phase */
                continue;
            }
            capture_commit(line, cb, ts);
        }
        if(n < (ssize_t)sizeof(events)) break;
    }
    if(line->capture_pending &&
       monotonic_ns() - line->capture_pending_ns >= line->capture_filter_ns) {
        line->capture_pending = false;
        capture_commit(line, cb, line->capture_pending_ns);
    }
    if(line->capture_timeout_us && !line->capture_timed_out && !line->capture_pending) {
        uint64_t elapsed = (monotonic_ns() - line->capture_last_ns) / 1000;
        if(elapsed >= line->capture_timeout_us) {
            line->capture_timed_out = true;
            cb(line->capture_context, line->capture_level, (uint32_t)elapsed, true);
        }
    }
}

int cp0_gpio_line_fd(const GpioPin* pin) {
    const int offset = soc_target(pin->port, pin->pin);
    if(offset < 0) return -1;
    soc_lines_init();
    return soc_lines[offset].fd;
}

void cp0_gpio_line_set(int fd, bool state) {
    if(fd < 0) return;
    struct gpio_v2_line_values values = {.bits = state ? 1 : 0, .mask = 1};
    ioctl(fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
}

bool cp0_gpio_line_get(int fd) {
    if(fd < 0) return false;
    struct gpio_v2_line_values values = {.mask = 1};
    if(ioctl(fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0) return false;
    return values.bits & 1;
}

void cp0_gpio_poll(void) {
    if(!soc_lines_initialized) return;
    for(size_t i = 0; i < CP0_SOC_LINES; i++) {
        Cp0SocLine* line = &soc_lines[i];
        if(line->capture) {
            capture_poll(line);
            continue;
        }
        if(line->fd < 0 || line->callback == NULL) continue;
        struct gpio_v2_line_event events[16];
        ssize_t n = read(line->fd, events, sizeof(events));
        for(ssize_t e = 0; n > 0 && e < n / (ssize_t)sizeof(events[0]); e++) {
            GpioExtiCallback cb = __atomic_load_n(&line->callback, __ATOMIC_ACQUIRE);
            if(!cb || !line->int_enabled) break;
            cb(line->context);
        }
    }
}

uint32_t LL_GPIO_GetPinMode(GPIO_TypeDef* port, uint32_t pin) {
    if(port != &cp0_gpio_chip_soc || pin >= CP0_SOC_LINES) return LL_GPIO_MODE_INPUT;
    switch(soc_lines[pin].mode) {
    case GpioModeOutputPushPull:
    case GpioModeOutputOpenDrain:
        return LL_GPIO_MODE_OUTPUT;
    case GpioModeAltFunctionPushPull:
    case GpioModeAltFunctionOpenDrain:
        return LL_GPIO_MODE_ALTERNATE;
    case GpioModeAnalog:
        return LL_GPIO_MODE_ANALOG;
    default:
        return LL_GPIO_MODE_INPUT;
    }
}
