/* PWM on the EXT pins that the Flipper drives from timers (PA7 -> G10,
 * PA4 -> G7). The BCM2837 hardware PWM channels are on GPIO12/13 (used for
 * IR), so these are software PWM: a plain pthread toggles the line with
 * absolute-time sleeps. Accurate up to a few kHz, good for the signal
 * generator and buzzers. */
#include <furi_hal_pwm.h>
#include <furi_hal_resources.h>
#include <furi.h>

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <time.h>

#define TAG "FuriHalPwm"

typedef struct {
    const GpioPin* pin;
    pthread_t thread;
    atomic_bool running;
    _Atomic uint32_t freq;
    _Atomic uint8_t duty;
} Cp0Pwm;

static Cp0Pwm pwm[] = {
    [FuriHalPwmOutputIdNone] = {.pin = NULL},
    [FuriHalPwmOutputIdTim1PA7] = {.pin = &gpio_ext_pa7},
    [FuriHalPwmOutputIdLptim2PA4] = {.pin = &gpio_ext_pa4},
};

static void ts_add_ns(struct timespec* ts, uint64_t ns) {
    ns += ts->tv_nsec;
    ts->tv_sec += ns / 1000000000ull;
    ts->tv_nsec = ns % 1000000000ull;
}

/* Plain pthread: only touches the GPIO line, never furi/FreeRTOS. */
static void* pwm_thread(void* arg) {
    Cp0Pwm* p = arg;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    while(atomic_load(&p->running)) {
        uint32_t f = atomic_load(&p->freq);
        uint8_t d = atomic_load(&p->duty);
        uint64_t period = f ? 1000000000ull / f : 1000000ull;
        uint64_t high = period * d / 100;
        if(high) {
            furi_hal_gpio_write(p->pin, true);
            ts_add_ns(&t, high);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
        }
        if(period > high) {
            furi_hal_gpio_write(p->pin, false);
            ts_add_ns(&t, period - high);
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
        }
    }
    furi_hal_gpio_write(p->pin, false);
    return NULL;
}

void furi_hal_pwm_start(FuriHalPwmOutputId channel, uint32_t freq, uint8_t duty) {
    furi_check(channel < COUNT_OF(pwm) && pwm[channel].pin);
    Cp0Pwm* p = &pwm[channel];
    furi_check(!atomic_load(&p->running));
    furi_hal_gpio_init(p->pin, GpioModeOutputPushPull, GpioPullNo, GpioSpeedVeryHigh);
    atomic_store(&p->freq, freq);
    atomic_store(&p->duty, duty > 100 ? 100 : duty);
    atomic_store(&p->running, true);
    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    if(pthread_create(&p->thread, NULL, pwm_thread, p) != 0) atomic_store(&p->running, false);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
}

void furi_hal_pwm_stop(FuriHalPwmOutputId channel) {
    furi_check(channel < COUNT_OF(pwm) && pwm[channel].pin);
    Cp0Pwm* p = &pwm[channel];
    if(!atomic_exchange(&p->running, false)) return;
    pthread_join(p->thread, NULL);
    furi_hal_gpio_init(p->pin, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
}

void furi_hal_pwm_set_params(FuriHalPwmOutputId channel, uint32_t freq, uint8_t duty) {
    furi_check(channel < COUNT_OF(pwm) && pwm[channel].pin);
    atomic_store(&pwm[channel].freq, freq);
    atomic_store(&pwm[channel].duty, duty > 100 ? 100 : duty);
}

bool furi_hal_pwm_is_running(FuriHalPwmOutputId channel) {
    return channel < COUNT_OF(pwm) && pwm[channel].pin && atomic_load(&pwm[channel].running);
}
