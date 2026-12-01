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
#include <furi.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TAG "FuriHalGpio"

#define CP0_SOC_LINES 64

GPIO_TypeDef cp0_gpio_chip_absent = {.kind = Cp0GpioKindAbsent, .name = "absent"};
GPIO_TypeDef cp0_gpio_chip_soc = {.kind = Cp0GpioKindSoc, .name = "/dev/gpiochip0"};
GPIO_TypeDef cp0_gpio_chip_buttons = {.kind = Cp0GpioKindButton, .name = "buttons"};
GPIO_TypeDef cp0_gpio_chip_spi_cs = {.kind = Cp0GpioKindSpiCs, .name = "spi-cs"};

typedef struct {
    int fd; /* line request fd, -1 when not requested */
    GpioMode mode;
    GpioPull pull;
    bool output_value;
    GpioExtiCallback callback;
    void* context;
    bool int_enabled;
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
        const char* path = getenv("FILPPER_GPIOCHIP");
        soc_chip_fd = open(path ? path : "/dev/gpiochip0", O_RDWR | O_CLOEXEC);
        if(soc_chip_fd < 0) {
            FURI_LOG_W(TAG, "gpiochip unavailable (%s), SoC GPIO disabled", strerror(errno));
            soc_chip_fd = -1;
        }
    }
    return soc_chip_fd;
}

static void soc_release(Cp0SocLine* line) {
    if(line->fd >= 0) {
        close(line->fd);
        line->fd = -1;
    }
}

static void soc_request(uint16_t offset, GpioMode mode, GpioPull pull) {
    soc_lines_init();
    furi_check(offset < CP0_SOC_LINES);
    Cp0SocLine* line = &soc_lines[offset];
    soc_release(line);
    line->mode = mode;
    line->pull = pull;
    if(mode == GpioModeAnalog || soc_chip() < 0) return;

    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = offset;
    req.num_lines = 1;
    strncpy(req.consumer, "filpper", sizeof(req.consumer) - 1);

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
        FURI_LOG_E(TAG, "request G%u failed: %s", offset, strerror(errno));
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
    if(gpio->port->kind == Cp0GpioKindSoc) {
        soc_request(gpio->pin, mode, pull);
    }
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
    } else if(gpio->port->kind == Cp0GpioKindSoc) {
        soc_lines_init();
        Cp0SocLine* line = &soc_lines[gpio->pin];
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
    } else if(gpio->port->kind == Cp0GpioKindSoc) {
        soc_lines[gpio->pin].int_enabled = true;
    }
}

void furi_hal_gpio_disable_int_callback(const GpioPin* gpio) {
    furi_check(gpio);
    if(gpio->port->kind == Cp0GpioKindButton) {
        button_int[gpio->pin].ready = false;
    } else if(gpio->port->kind == Cp0GpioKindSoc) {
        soc_lines[gpio->pin].int_enabled = false;
    }
}

void furi_hal_gpio_remove_int_callback(const GpioPin* gpio) {
    furi_check(gpio);
    if(gpio->port->kind == Cp0GpioKindButton) {
        button_int[gpio->pin].callback = NULL;
        button_int[gpio->pin].context = NULL;
        button_int[gpio->pin].ready = false;
    } else if(gpio->port->kind == Cp0GpioKindSoc) {
        soc_lines[gpio->pin].callback = NULL;
        soc_lines[gpio->pin].context = NULL;
        soc_lines[gpio->pin].int_enabled = false;
    }
}

void furi_hal_gpio_write_port_pin(GPIO_TypeDef* port, uint16_t pin, const bool state) {
    if(port->kind == Cp0GpioKindSoc) {
        soc_write(pin, state);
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
        return soc_read(pin);
    case Cp0GpioKindButton:
        return pin < InputKeyMAX ? button_state[pin] : false;
    default:
        return false;
    }
}

bool furi_hal_gpio_read(const GpioPin* gpio) {
    return furi_hal_gpio_read_port_pin(gpio->port, gpio->pin);
}

void cp0_gpio_button_set(uint8_t button, bool pressed) {
    if(button >= InputKeyMAX) return;
    if(button_state[button] == pressed) return;
    button_state[button] = pressed;
    Cp0ButtonIrq* irq = &button_int[button];
    if(irq->callback && irq->ready) irq->callback(irq->context);
}

void cp0_gpio_poll(void) {
    if(!soc_lines_initialized) return;
    for(size_t i = 0; i < CP0_SOC_LINES; i++) {
        Cp0SocLine* line = &soc_lines[i];
        if(line->fd < 0 || line->callback == NULL) continue;
        struct gpio_v2_line_event events[16];
        ssize_t n = read(line->fd, events, sizeof(events));
        if(n > 0 && line->int_enabled) {
            for(ssize_t e = 0; e < n / (ssize_t)sizeof(events[0]); e++) {
                line->callback(line->context);
            }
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
