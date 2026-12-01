/* iButton for CardputerZero: a DIY 1-Wire probe on EXT pin 5 (G22) with a
 * 4.7k pull-up to 3.3V. G22 is the NFC chip select while the CC1101 Cap's
 * NFC overlay is loaded, so use iButton without that Cap.
 *
 * Reading and writing Dallas keys bit-bang the pin (lib/one_wire). The
 * periodic emulation timer (Cyfral/Metakom) becomes a realtime pthread that
 * runs the emulation callback at each period, with periods in 64 MHz ticks
 * like TIM1 on the Flipper. */
#include <furi_hal_ibutton.h>
#include <furi_hal_resources.h>
#include <cp0_platform.h>
#include <furi.h>

#include <stdatomic.h>
#include <string.h>

#define TAG "FuriHalIbutton"

#define FURI_HAL_IBUTTON_TICKS_PER_US (64u)

typedef enum {
    FuriHalIbuttonStateIdle,
    FuriHalIbuttonStateRunning,
} FuriHalIbuttonState;

typedef struct {
    FuriHalIbuttonState state;
    FuriHalIbuttonEmulateCallback callback;
    void* context;
    atomic_uint period; /* ticks */
    atomic_bool stop;
    unsigned long thread;
} FuriHalIbutton;

static FuriHalIbutton* furi_hal_ibutton = NULL;

/* Plain pthread: the emulation callbacks are ISR code (encoder yield + pin
 * write) and do not call the kernel. */
static void* furi_hal_ibutton_emulate_thread(void* arg) {
    UNUSED(arg);
    uint64_t t = cp0_time_us();
    uint64_t remainder_ticks = 0;
    while(!atomic_load(&furi_hal_ibutton->stop)) {
        furi_hal_ibutton->callback(furi_hal_ibutton->context);
        uint64_t ticks = atomic_load(&furi_hal_ibutton->period) + 1 + remainder_ticks;
        t += ticks / FURI_HAL_IBUTTON_TICKS_PER_US;
        remainder_ticks = ticks % FURI_HAL_IBUTTON_TICKS_PER_US;
        cp0_wait_until_us(t);
    }
    return NULL;
}

void furi_hal_ibutton_init(void) {
    furi_hal_ibutton = malloc(sizeof(FuriHalIbutton));
    memset(furi_hal_ibutton, 0, sizeof(FuriHalIbutton));
    furi_hal_ibutton->state = FuriHalIbuttonStateIdle;

    FURI_LOG_I(TAG, "Init OK");
}

void furi_hal_ibutton_emulate_start(
    uint32_t period,
    FuriHalIbuttonEmulateCallback callback,
    void* context) {
    furi_check(furi_hal_ibutton);
    furi_check(furi_hal_ibutton->state == FuriHalIbuttonStateIdle);

    furi_hal_ibutton->state = FuriHalIbuttonStateRunning;
    furi_hal_ibutton->callback = callback;
    furi_hal_ibutton->context = context;
    atomic_store(&furi_hal_ibutton->period, period);
    atomic_store(&furi_hal_ibutton->stop, false);

    if(!cp0_pthread_start(furi_hal_ibutton_emulate_thread, NULL, true, &furi_hal_ibutton->thread)) {
        FURI_LOG_E(TAG, "emulation thread failed");
        furi_hal_ibutton->state = FuriHalIbuttonStateIdle;
    }
}

void furi_hal_ibutton_emulate_set_next(uint32_t period) {
    atomic_store(&furi_hal_ibutton->period, period);
}

void furi_hal_ibutton_emulate_stop(void) {
    furi_check(furi_hal_ibutton);

    if(furi_hal_ibutton->state == FuriHalIbuttonStateRunning) {
        atomic_store(&furi_hal_ibutton->stop, true);
        cp0_pthread_join(furi_hal_ibutton->thread);
        furi_hal_ibutton->state = FuriHalIbuttonStateIdle;
        furi_hal_ibutton->callback = NULL;
        furi_hal_ibutton->context = NULL;
    }
}

void furi_hal_ibutton_pin_configure(void) {
    furi_hal_gpio_write(&gpio_ibutton, true);
    furi_hal_gpio_init(&gpio_ibutton, GpioModeOutputOpenDrain, GpioPullUp, GpioSpeedLow);
}

void furi_hal_ibutton_pin_reset(void) {
    furi_hal_gpio_write(&gpio_ibutton, true);
    furi_hal_gpio_init(&gpio_ibutton, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
}

void furi_hal_ibutton_pin_write(const bool state) {
    furi_hal_gpio_write(&gpio_ibutton, state);
}
