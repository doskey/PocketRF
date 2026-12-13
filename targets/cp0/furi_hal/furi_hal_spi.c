/* SPI on Linux spidev.
 *
 * Flipper drivers frame a transaction with the chip-select GPIO (handle->cs):
 * low = start, high = end, with any number of tx/rx calls in between. Here
 * the kernel owns the CS lines, so each handle's cs is a virtual pin
 * (Cp0GpioKindSpiCs). While "low", every transfer is sent with cs_change on
 * its last segment, which tells the kernel to keep CS asserted after the
 * message; the "high" write sends an empty transfer that releases it.
 *
 * Devices (override with the environment variables):
 *   0  Sub-GHz CC1101 on the CC1101 Cap   POCKETRF_SPI_SUBGHZ  /dev/spidev0.1
 *   1  NFC ST25R3916 on the CC1101 Cap    POCKETRF_SPI_NFC     /dev/spidev0.2
 *   2  EXT header SPI (GPIO app)          POCKETRF_SPI_EXT     (none)
 *
 * The Cap configuration (cp0_cap_config.h) decides whether devices 0 and 1
 * are opened at all: a Cap radio that is not configured (or failed its check)
 * is never clocked, so its chip select line is never driven. When the Sub-GHz
 * chip select is not the kernel's (G7), device 0 runs with SPI_NO_CS and
 * PocketRF drives the configured line through its Cap role pin.
 */
#include <furi_hal_spi.h>
#include <furi_hal_spi_config.h>
#include <furi_hal_resources.h>
#include <cp0_gpio.h>
#include <cp0_platform.h>
#include <cp0_spi.h>
#include <cp0_cap_config.h>
#include <cp0_gpio_ext.h>
#include <furi.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/spi/spidev.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define TAG "FuriHalSpi"

#define CP0_SPI_MAX_CHUNK 4096

struct Cp0SpiDev {
    const char* env;
    const char* default_path;
    uint32_t max_speed_hz;
    int fd; /* -2 not opened yet, -1 unavailable */
    bool cs_active;
    uint8_t mode;
    uint32_t speed_hz;
    bool (*enabled)(void); /* NULL: always */
    bool soft_cs; /* SPI_NO_CS, chip select on a Cap role pin */
};

static const GpioPin cp0_spi_subghz_soft_cs = {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleSubghzCs};

static SPI_TypeDef cp0_spi_devs[] = {
    {.env = "POCKETRF_SPI_SUBGHZ",
     .default_path = "/dev/spidev0.1",
     .max_speed_hz = 4000000,
     .fd = -2,
     .enabled = cp0_cap_subghz_enabled},
    {.env = "POCKETRF_SPI_NFC",
     .default_path = "/dev/spidev0.2",
     .max_speed_hz = 5000000,
     .fd = -2,
     .enabled = cp0_cap_nfc_enabled},
    {.env = "POCKETRF_SPI_EXT", .default_path = NULL, .max_speed_hz = 2000000, .fd = -2},
};

static SPI_TypeDef* cp0_spi_dev_of(const FuriHalSpiBusHandle* handle) {
    if(handle->cs->port != &cp0_gpio_chip_spi_cs || handle->cs->pin >= COUNT_OF(cp0_spi_devs))
        return NULL;
    return &cp0_spi_devs[handle->cs->pin];
}

static void cp0_spi_soft_cs_setup(SPI_TypeDef* dev) {
    if(dev != &cp0_spi_devs[0]) return;
    const int line = cp0_cap_role_line(Cp0CapRoleSubghzCs);
    if(line < 0 || line == CP0_CAP_SUBGHZ_KERNEL_CS_LINE) return;
    dev->soft_cs = true;
    dev->mode |= SPI_NO_CS;
    if(ioctl(dev->fd, SPI_IOC_WR_MODE, &dev->mode) < 0) {
        FURI_LOG_E(TAG, "SPI_NO_CS: %s, Sub-GHz chip select not usable", strerror(errno));
        close(dev->fd);
        dev->fd = -1;
        return;
    }
    furi_hal_gpio_write(&cp0_spi_subghz_soft_cs, true);
    furi_hal_gpio_init(&cp0_spi_subghz_soft_cs, GpioModeOutputPushPull, GpioPullNo, GpioSpeedVeryHigh);
    furi_hal_gpio_write(&cp0_spi_subghz_soft_cs, true);
    FURI_LOG_I(TAG, "Sub-GHz chip select on G%d", line);
}

static int cp0_spi_fd(SPI_TypeDef* dev) {
    if(dev->fd >= 0 && dev->enabled && !dev->enabled()) {
        /* the Cap check turned this radio off: never clock it again */
        close(dev->fd);
        dev->fd = -1;
    }
    if(dev->fd == -2) {
        if(dev->enabled && !dev->enabled()) {
            dev->fd = -1;
            return dev->fd;
        }
        const char* path = getenv(dev->env);
        if(!path) path = dev->default_path;
        dev->fd = path ? open(path, O_RDWR | O_CLOEXEC) : -1;
        if(path && dev->fd < 0) FURI_LOG_W(TAG, "%s: %s", path, strerror(errno));
        const char* speed = getenv("POCKETRF_SPI_MAX_HZ");
        if(speed) dev->max_speed_hz = strtoul(speed, NULL, 0);
        if(dev->fd >= 0) cp0_spi_soft_cs_setup(dev);
    }
    return dev->fd;
}

static bool cp0_spi_xfer(SPI_TypeDef* dev, const uint8_t* tx, uint8_t* rx, size_t size) {
    int fd = cp0_spi_fd(dev);
    if(fd < 0) {
        if(rx) memset(rx, 0, size);
        return false;
    }
    bool ok = true;
    size_t done = 0;
    do {
        size_t n = MIN(size - done, (size_t)CP0_SPI_MAX_CHUNK);
        struct spi_ioc_transfer xfer = {
            .tx_buf = (uintptr_t)(tx ? tx + done : NULL),
            .rx_buf = (uintptr_t)(rx ? rx + done : NULL),
            .len = n,
            .speed_hz = dev->speed_hz,
            .bits_per_word = 8,
            .cs_change = dev->cs_active ? 1 : 0,
        };
        if(ioctl(fd, SPI_IOC_MESSAGE(1), &xfer) < 0) ok = false;
        done += n;
    } while(done < size && ok);
    return ok;
}

void cp0_spi_cs_write(uint16_t index, bool state) {
    if(index >= COUNT_OF(cp0_spi_devs)) return;
    SPI_TypeDef* dev = &cp0_spi_devs[index];
    if(!state) {
        if(!dev->cs_active) {
            /* SPI0 also drives the LCD: keep panel flushes out until CS is released */
            cp0_display_bus_begin();
            if(dev->soft_cs && cp0_spi_fd(dev) >= 0)
                furi_hal_gpio_write(&cp0_spi_subghz_soft_cs, false);
            dev->cs_active = true;
        }
    } else if(dev->cs_active) {
        dev->cs_active = false;
        int fd = cp0_spi_fd(dev);
        if(fd >= 0) {
            struct spi_ioc_transfer xfer = {.len = 0, .speed_hz = dev->speed_hz, .cs_change = 0};
            ioctl(fd, SPI_IOC_MESSAGE(1), &xfer);
        }
        if(dev->soft_cs) furi_hal_gpio_write(&cp0_spi_subghz_soft_cs, true);
        cp0_display_bus_end();
    }
}

/* BCM283x GPIO registers through /dev/gpiomem, for holding SCLK (GPIO11)
 * high while cp0_spi_tx_unselected() streams. */
#define CP0_GPIO_GPFSEL1         (0x04U / 4U)
#define CP0_GPIO_GPSET0          (0x1CU / 4U)
#define CP0_GPIO_MOSI_FSEL_SHIFT (0U) /* GPIO10 */
#define CP0_GPIO_SCLK            (11U)
#define CP0_GPIO_SCLK_FSEL_SHIFT (3U)
#define CP0_GPIO_FSEL_MASK       (7U)
#define CP0_GPIO_FSEL_OUT        (1U)
#define CP0_GPIO_FSEL_ALT0       (4U) /* SPI0 */

static volatile uint32_t* cp0_spi_gpio;
static bool cp0_spi_gpio_tried;

static uint32_t cp0_spi_gpio_fsel(uint32_t fsel, uint32_t shift) {
    return (fsel >> shift) & CP0_GPIO_FSEL_MASK;
}

static void cp0_spi_sclk_set_function(volatile uint32_t* regs, uint32_t function) {
    const uint32_t fsel = regs[CP0_GPIO_GPFSEL1];
    regs[CP0_GPIO_GPFSEL1] = (fsel & ~(CP0_GPIO_FSEL_MASK << CP0_GPIO_SCLK_FSEL_SHIFT)) |
                             (function << CP0_GPIO_SCLK_FSEL_SHIFT);
}

/* Map the registers once. MOSI and SCLK must both be SPI0 pins, else this is
 * not the expected chip; SCLK left a GPIO output means an earlier run stopped
 * while holding it, so it is given back to SPI0. */
static volatile uint32_t* cp0_spi_gpio_regs(void) {
    if(cp0_spi_gpio_tried) return cp0_spi_gpio;
    cp0_spi_gpio_tried = true;
    const int fd = open("/dev/gpiomem", O_RDWR | O_SYNC | O_CLOEXEC);
    if(fd < 0) {
        FURI_LOG_W(TAG, "SCLK cannot be held: /dev/gpiomem: %s", strerror(errno));
        return NULL;
    }
    void* map = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if(map == MAP_FAILED) {
        FURI_LOG_W(TAG, "SCLK cannot be held: mmap: %s", strerror(errno));
        return NULL;
    }
    volatile uint32_t* regs = map;
    uint32_t fsel = regs[CP0_GPIO_GPFSEL1];
    if(cp0_spi_gpio_fsel(fsel, CP0_GPIO_MOSI_FSEL_SHIFT) == CP0_GPIO_FSEL_ALT0 &&
       cp0_spi_gpio_fsel(fsel, CP0_GPIO_SCLK_FSEL_SHIFT) == CP0_GPIO_FSEL_OUT) {
        FURI_LOG_W(TAG, "SCLK was left a GPIO output, giving it back to SPI0");
        cp0_spi_sclk_set_function(regs, CP0_GPIO_FSEL_ALT0);
        fsel = regs[CP0_GPIO_GPFSEL1];
    }
    if(cp0_spi_gpio_fsel(fsel, CP0_GPIO_MOSI_FSEL_SHIFT) != CP0_GPIO_FSEL_ALT0 ||
       cp0_spi_gpio_fsel(fsel, CP0_GPIO_SCLK_FSEL_SHIFT) != CP0_GPIO_FSEL_ALT0) {
        FURI_LOG_W(TAG, "SCLK cannot be held: GPFSEL1 0x%08lx", (unsigned long)fsel);
        munmap(map, 4096);
        return NULL;
    }
    cp0_spi_gpio = regs;
    return cp0_spi_gpio;
}

volatile uint32_t* cp0_gpio_regs(void) {
    return cp0_spi_gpio_regs();
}

bool cp0_spi_no_cs(const FuriHalSpiBusHandle* handle, bool on) {
    furi_check(handle);
    SPI_TypeDef* dev = cp0_spi_dev_of(handle);
    int fd = dev ? cp0_spi_fd(dev) : -1;
    if(fd < 0) return false;
    furi_check(!dev->cs_active);
    uint8_t mode = dev->mode | (on ? SPI_NO_CS : 0);
    return ioctl(fd, SPI_IOC_WR_MODE, &mode) == 0;
}

bool cp0_spi_stream(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* stream,
    size_t size,
    uint32_t speed_hz) {
    furi_check(handle);
    furi_check(stream);
    SPI_TypeDef* dev = cp0_spi_dev_of(handle);
    int fd = dev ? cp0_spi_fd(dev) : -1;
    if(fd < 0 || size == 0 || size > CP0_SPI_UNSELECTED_MAX_SIZE) return false;
    struct spi_ioc_transfer xfer = {
        .tx_buf = (uintptr_t)stream,
        .len = size,
        .speed_hz = speed_hz,
        .bits_per_word = 8,
    };
    return ioctl(fd, SPI_IOC_MESSAGE(1), &xfer) >= 0;
}

bool cp0_spi_sclk_hold(bool hold) {
    volatile uint32_t* const gpio = cp0_spi_gpio_regs();
    if(!gpio) return false;
    if(hold) {
        gpio[CP0_GPIO_GPSET0] = 1U << CP0_GPIO_SCLK;
        cp0_spi_sclk_set_function(gpio, CP0_GPIO_FSEL_OUT);
    } else {
        cp0_spi_sclk_set_function(gpio, CP0_GPIO_FSEL_ALT0);
    }
    return true;
}

/* The stream goes out with SPI_NO_CS set on the device for one message: the
 * kernel then leaves the CS GPIO alone, so it stays high. Changing the mode
 * runs spi_setup(), which only ever deasserts CS.
 *
 * The sequence runs in a critical section, as the Flipper sends its
 * transparent-mode signals. The stream takes over a tick, and the tick that
 * comes due meanwhile would otherwise switch to the Cp0Irq task as soon as the
 * stream returns, delaying the closing command by a few hundred microseconds.
 * For the ST25R3916 that keeps the chip in transparent mode, deaf, while the
 * reader already sends its next command. The bus gate is taken outside: it
 * may have to wait for a panel flush.
 *
 * SCLK is held high only around the stream: the chip select of every device
 * on SPI0 is high then, so no chip sees the pin change. */
bool cp0_spi_tx_unselected(
    const FuriHalSpiBusHandle* handle,
    uint8_t before,
    const uint8_t* stream,
    size_t size,
    uint32_t speed_hz,
    uint8_t after) {
    furi_check(handle);
    furi_check(stream);
    SPI_TypeDef* dev = cp0_spi_dev_of(handle);
    int fd = dev ? cp0_spi_fd(dev) : -1;
    if(fd < 0) return false;
    furi_check(!dev->cs_active);
    if(size == 0 || size > CP0_SPI_UNSELECTED_MAX_SIZE) return false;

    const char* failed = NULL;
    int failed_errno = 0;
    bool restore_failed = false;
    volatile uint32_t* const gpio = cp0_spi_gpio_regs();
    cp0_display_bus_begin();
    FURI_CRITICAL_ENTER();

    struct spi_ioc_transfer cmd = {
        .tx_buf = (uintptr_t)&before,
        .len = 1,
        .speed_hz = dev->speed_hz,
        .bits_per_word = 8,
    };
    if(ioctl(fd, SPI_IOC_MESSAGE(1), &cmd) < 0) {
        failed = "command before";
        failed_errno = errno;
    }

    if(!failed) {
        uint8_t mode = dev->mode | SPI_NO_CS;
        if(ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0) {
            failed = "SPI_NO_CS";
            failed_errno = errno;
        } else {
            struct spi_ioc_transfer xfer = {
                .tx_buf = (uintptr_t)stream,
                .len = size,
                .speed_hz = speed_hz,
                .bits_per_word = 8,
            };
            if(gpio) {
                gpio[CP0_GPIO_GPSET0] = 1U << CP0_GPIO_SCLK;
                cp0_spi_sclk_set_function(gpio, CP0_GPIO_FSEL_OUT);
            }
            if(ioctl(fd, SPI_IOC_MESSAGE(1), &xfer) < 0) {
                failed = "stream";
                failed_errno = errno;
            }
            if(gpio) cp0_spi_sclk_set_function(gpio, CP0_GPIO_FSEL_ALT0);
            mode = dev->mode;
            if(ioctl(fd, SPI_IOC_WR_MODE, &mode) < 0) {
                restore_failed = true;
                failed = "mode restore";
                failed_errno = errno;
            }
        }
    }

    cmd.tx_buf = (uintptr_t)&after;
    if(ioctl(fd, SPI_IOC_MESSAGE(1), &cmd) < 0 && !failed) {
        failed = "command after";
        failed_errno = errno;
    }

    FURI_CRITICAL_EXIT();
    cp0_display_bus_end();

    if(restore_failed) {
        /* the chip could never be selected again: say so every time */
        FURI_LOG_E(TAG, "Restoring SPI mode failed: %s", strerror(failed_errno));
    } else if(failed) {
        static bool reported;
        if(!reported) FURI_LOG_W(TAG, "Unselected TX failed (%s): %s", failed, strerror(failed_errno));
        reported = true;
    }
    return failed == NULL;
}

static void cp0_spi_apply_preset(SPI_TypeDef* dev, const LL_SPI_InitTypeDef* preset) {
    int fd = cp0_spi_fd(dev);
    uint8_t mode = (preset->ClockPolarity ? SPI_CPOL : 0) | (preset->ClockPhase ? SPI_CPHA : 0) |
                   (dev->soft_cs ? SPI_NO_CS : 0);
    uint32_t speed = MIN(preset->BaudRate, dev->max_speed_hz);
    if(fd >= 0 && mode != dev->mode) ioctl(fd, SPI_IOC_WR_MODE, &mode);
    dev->mode = mode;
    dev->speed_hz = speed;
}

/* ---- bus / handle plumbing (mirrors targets/f7/furi_hal/furi_hal_spi_config.c) ---- */

const LL_SPI_InitTypeDef furi_hal_spi_preset_2edge_low_8m = {.ClockPhase = 1, .BaudRate = 8000000};
const LL_SPI_InitTypeDef furi_hal_spi_preset_1edge_low_8m = {.ClockPhase = 0, .BaudRate = 8000000};
const LL_SPI_InitTypeDef furi_hal_spi_preset_1edge_low_4m = {.ClockPhase = 0, .BaudRate = 4000000};
const LL_SPI_InitTypeDef furi_hal_spi_preset_1edge_low_16m = {.ClockPhase = 0, .BaudRate = 16000000};
const LL_SPI_InitTypeDef furi_hal_spi_preset_1edge_low_2m = {.ClockPhase = 0, .BaudRate = 2000000};

static FuriMutex* spi_bus_r_mutex;
static FuriMutex* spi_bus_d_mutex;

static void spi_bus_event(FuriHalSpiBus* bus, FuriHalSpiBusEvent event, FuriMutex** mutex) {
    if(event == FuriHalSpiBusEventInit) {
        *mutex = furi_mutex_alloc(FuriMutexTypeNormal);
        bus->current_handle = NULL;
    } else if(event == FuriHalSpiBusEventDeinit) {
        furi_mutex_free(*mutex);
    } else if(event == FuriHalSpiBusEventLock) {
        furi_check(furi_mutex_acquire(*mutex, FuriWaitForever) == FuriStatusOk);
    } else if(event == FuriHalSpiBusEventUnlock) {
        furi_check(furi_mutex_release(*mutex) == FuriStatusOk);
    }
}

static void spi_bus_r_event(FuriHalSpiBus* bus, FuriHalSpiBusEvent event) {
    spi_bus_event(bus, event, &spi_bus_r_mutex);
}

static void spi_bus_d_event(FuriHalSpiBus* bus, FuriHalSpiBusEvent event) {
    spi_bus_event(bus, event, &spi_bus_d_mutex);
}

FuriHalSpiBus furi_hal_spi_bus_r = {.spi = NULL, .callback = spi_bus_r_event};
FuriHalSpiBus furi_hal_spi_bus_d = {.spi = NULL, .callback = spi_bus_d_event};

static void spi_handle_event(
    const FuriHalSpiBusHandle* handle,
    FuriHalSpiBusHandleEvent event,
    const LL_SPI_InitTypeDef* preset) {
    if(event == FuriHalSpiBusHandleEventInit || event == FuriHalSpiBusHandleEventDeinit) {
        furi_hal_gpio_write(handle->cs, true);
    } else if(event == FuriHalSpiBusHandleEventActivate) {
        SPI_TypeDef* dev = cp0_spi_dev_of(handle);
        if(dev) cp0_spi_apply_preset(dev, preset);
        furi_hal_gpio_write(handle->cs, false);
    } else if(event == FuriHalSpiBusHandleEventDeactivate) {
        furi_hal_gpio_write(handle->cs, true);
    }
}

static void spi_handle_subghz_event(const FuriHalSpiBusHandle* h, FuriHalSpiBusHandleEvent e) {
    spi_handle_event(h, e, &furi_hal_spi_preset_1edge_low_8m);
}

/* As on the Flipper, the ST25R3916 driver frames every access with CS itself:
 * the NFC handle stays acquired for a whole session, so activating it must not
 * select the chip. */
static void spi_handle_nfc_event(const FuriHalSpiBusHandle* h, FuriHalSpiBusHandleEvent e) {
    if(e == FuriHalSpiBusHandleEventActivate) {
        SPI_TypeDef* dev = cp0_spi_dev_of(h);
        if(dev) cp0_spi_apply_preset(dev, &furi_hal_spi_preset_2edge_low_8m);
    } else {
        spi_handle_event(h, e, &furi_hal_spi_preset_2edge_low_8m);
    }
}

static void spi_handle_external_event(const FuriHalSpiBusHandle* h, FuriHalSpiBusHandleEvent e) {
    spi_handle_event(h, e, &furi_hal_spi_preset_1edge_low_2m);
}

static void spi_handle_absent_event(const FuriHalSpiBusHandle* h, FuriHalSpiBusHandleEvent e) {
    UNUSED(h);
    UNUSED(e);
}

static const GpioPin spi_cs_ext = {.port = &cp0_gpio_chip_spi_cs, .pin = 2};

const FuriHalSpiBusHandle furi_hal_spi_bus_handle_subghz = {
    .bus = &furi_hal_spi_bus_r,
    .callback = spi_handle_subghz_event,
    .miso = &gpio_spi_r_miso,
    .mosi = &gpio_spi_r_mosi,
    .sck = &gpio_spi_r_sck,
    .cs = &gpio_subghz_cs,
};

const FuriHalSpiBusHandle furi_hal_spi_bus_handle_nfc = {
    .bus = &furi_hal_spi_bus_r,
    .callback = spi_handle_nfc_event,
    .miso = &gpio_spi_r_miso,
    .mosi = &gpio_spi_r_mosi,
    .sck = &gpio_spi_r_sck,
    .cs = &gpio_nfc_cs,
};

const FuriHalSpiBusHandle furi_hal_spi_bus_handle_external = {
    .bus = &furi_hal_spi_bus_r,
    .callback = spi_handle_external_event,
    .miso = &gpio_spi_r_miso,
    .mosi = &gpio_spi_r_mosi,
    .sck = &gpio_spi_r_sck,
    .cs = &spi_cs_ext,
};

/* Flipper's display and SD card are not on SPI here (fbdev / Linux storage). */
const FuriHalSpiBusHandle furi_hal_spi_bus_handle_display = {
    .bus = &furi_hal_spi_bus_d,
    .callback = spi_handle_absent_event,
    .miso = &gpio_spi_d_miso,
    .mosi = &gpio_spi_d_mosi,
    .sck = &gpio_spi_d_sck,
    .cs = &gpio_display_cs,
};

const FuriHalSpiBusHandle furi_hal_spi_bus_handle_sd_fast = {
    .bus = &furi_hal_spi_bus_d,
    .callback = spi_handle_absent_event,
    .miso = &gpio_spi_d_miso,
    .mosi = &gpio_spi_d_mosi,
    .sck = &gpio_spi_d_sck,
    .cs = &gpio_sdcard_cs,
};

const FuriHalSpiBusHandle furi_hal_spi_bus_handle_sd_slow = {
    .bus = &furi_hal_spi_bus_d,
    .callback = spi_handle_absent_event,
    .miso = &gpio_spi_d_miso,
    .mosi = &gpio_spi_d_mosi,
    .sck = &gpio_spi_d_sck,
    .cs = &gpio_sdcard_cs,
};

void furi_hal_spi_config_init_early(void) {
    furi_hal_spi_bus_init(&furi_hal_spi_bus_d);
    furi_hal_spi_bus_handle_init(&furi_hal_spi_bus_handle_display);
}

void furi_hal_spi_config_deinit_early(void) {
    furi_hal_spi_bus_handle_deinit(&furi_hal_spi_bus_handle_display);
    furi_hal_spi_bus_deinit(&furi_hal_spi_bus_d);
}

void furi_hal_spi_config_init(void) {
    /* map the GPIO registers now: gives SCLK back to SPI0 if a run stopped holding it */
    cp0_spi_gpio_regs();
    furi_hal_spi_bus_init(&furi_hal_spi_bus_r);
    furi_hal_spi_bus_handle_init(&furi_hal_spi_bus_handle_subghz);
    furi_hal_spi_bus_handle_init(&furi_hal_spi_bus_handle_nfc);
    furi_hal_spi_bus_handle_init(&furi_hal_spi_bus_handle_sd_fast);
    furi_hal_spi_bus_handle_init(&furi_hal_spi_bus_handle_sd_slow);
}

void furi_hal_spi_dma_init(void) {
}

/* ---- generic API (mirrors targets/f7/furi_hal/furi_hal_spi.c) ---- */

void furi_hal_spi_bus_init(FuriHalSpiBus* bus) {
    furi_check(bus);
    bus->callback(bus, FuriHalSpiBusEventInit);
}

void furi_hal_spi_bus_deinit(FuriHalSpiBus* bus) {
    furi_check(bus);
    bus->callback(bus, FuriHalSpiBusEventDeinit);
}

void furi_hal_spi_bus_handle_init(const FuriHalSpiBusHandle* handle) {
    furi_check(handle);
    handle->callback(handle, FuriHalSpiBusHandleEventInit);
}

void furi_hal_spi_bus_handle_deinit(const FuriHalSpiBusHandle* handle) {
    furi_check(handle);
    handle->callback(handle, FuriHalSpiBusHandleEventDeinit);
}

void furi_hal_spi_acquire(const FuriHalSpiBusHandle* handle) {
    furi_check(handle);
    handle->bus->callback(handle->bus, FuriHalSpiBusEventLock);
    handle->bus->callback(handle->bus, FuriHalSpiBusEventActivate);
    furi_check(handle->bus->current_handle == NULL);
    handle->bus->current_handle = handle;
    handle->callback(handle, FuriHalSpiBusHandleEventActivate);
}

void furi_hal_spi_release(const FuriHalSpiBusHandle* handle) {
    furi_check(handle);
    furi_check(handle->bus->current_handle == handle);
    handle->callback(handle, FuriHalSpiBusHandleEventDeactivate);
    handle->bus->current_handle = NULL;
    handle->bus->callback(handle->bus, FuriHalSpiBusEventDeactivate);
    handle->bus->callback(handle->bus, FuriHalSpiBusEventUnlock);
}

bool furi_hal_spi_bus_rx(
    const FuriHalSpiBusHandle* handle,
    uint8_t* buffer,
    size_t size,
    uint32_t timeout) {
    return furi_hal_spi_bus_trx(handle, NULL, buffer, size, timeout);
}

bool furi_hal_spi_bus_tx(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* buffer,
    size_t size,
    uint32_t timeout) {
    return furi_hal_spi_bus_trx(handle, buffer, NULL, size, timeout);
}

/* On the Flipper the CC1101 driver waits for MISO (CHIP_RDYn) to drop after
 * chip select before every access, which covers wake-up from SPWD. spidev
 * cannot sample MISO between CS and the first clock, so when the chip may be
 * asleep (at start, or after SPWD/SXOFF) poll SNOP until the status byte
 * reports ready; the first byte sent to a sleeping chip is otherwise lost. */
static bool cc1101_asleep = true;

static bool cc1101_wait_ready(SPI_TypeDef* dev) {
    if(!cc1101_asleep) return true;
    for(int i = 0; i < 50; i++) {
        uint8_t tx = 0x3D, rx = 0xFF; /* SNOP */
        if(!cp0_spi_xfer(dev, &tx, &rx, 1)) return false;
        if(!(rx & 0x80)) {
            cc1101_asleep = false;
            return true;
        }
        cp0_sleep_us(200);
    }
    return false;
}

bool furi_hal_spi_bus_trx(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* tx_buffer,
    uint8_t* rx_buffer,
    size_t size,
    uint32_t timeout) {
    furi_check(handle);
    furi_check(handle->bus->current_handle == handle);
    furi_check(size > 0);
    UNUSED(timeout);
    SPI_TypeDef* dev = cp0_spi_dev_of(handle);
    if(!dev) {
        if(rx_buffer) memset(rx_buffer, 0, size);
        return false;
    }
    if(handle == &furi_hal_spi_bus_handle_subghz && !cc1101_wait_ready(dev)) {
        if(rx_buffer) memset(rx_buffer, 0xFF, size);
        return false;
    }
    bool ok = cp0_spi_xfer(dev, tx_buffer, rx_buffer, size);
    /* SPWD / SXOFF sleep the CC1101 and SRES restarts it: wait before the next access */
    if(handle == &furi_hal_spi_bus_handle_subghz && tx_buffer && size == 1 &&
       (tx_buffer[0] == 0x39 || tx_buffer[0] == 0x38 || tx_buffer[0] == 0x30))
        cc1101_asleep = true;
    return ok;
}

bool furi_hal_spi_bus_trx_dma(
    const FuriHalSpiBusHandle* handle,
    uint8_t* tx_buffer,
    uint8_t* rx_buffer,
    size_t size,
    uint32_t timeout_ms) {
    return furi_hal_spi_bus_trx(handle, tx_buffer, rx_buffer, size, timeout_ms);
}
