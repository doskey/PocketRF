/* Infrared for CardputerZero: IR LED on G12, demodulating receiver on G13.
 *
 * Two backends, picked per direction:
 *  - LIRC (/dev/lirc*, kernel overlays pwm-ir-tx/gpio-ir-tx on GPIO12 and
 *    gpio-ir on GPIO13): the kernel does the timing. Preferred when present.
 *  - GPIO: RX by timestamped edge capture of G13, TX by the realtime pulse
 *    player with a software carrier on G12 (or G10 for the external pin).
 * POCKETRF_IR_TX / POCKETRF_IR_RX name a LIRC device, or "gpio" to force GPIO.
 *
 * Callbacks keep their Flipper meaning: RX level 1 = mark (carrier present,
 * receiver output low), TX level true = carrier on. */
#include <furi_hal_infrared.h>
#include <furi_hal_resources.h>
#include <furi_hal_gpio.h>
#include <cp0_gpio_ext.h>
#include <cp0_platform.h>
#include <cp0_pulse.h>
#include <furi.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/lirc.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TAG "FuriHalInfrared"

#define INFRARED_TX_PACKAGE_MAX (2048u)

typedef enum {
    InfraredStateIdle,
    InfraredStateAsyncRx,
    InfraredStateAsyncTx,
} InfraredState;

static volatile InfraredState infrared_state = InfraredStateIdle;
static FuriHalInfraredTxPin infrared_tx_pin = FuriHalInfraredTxPinInternal;

/* ---------- LIRC device discovery ---------- */

static int infrared_lirc_open(const char* env, uint32_t need_feature, int flags) {
    const char* wanted = getenv(env);
    if(wanted && strcmp(wanted, "gpio") == 0) return -1;
    char path[64];
    for(int i = 0; i < 8; i++) {
        if(wanted) {
            if(i) break;
            snprintf(path, sizeof(path), "%s", wanted);
        } else {
            snprintf(path, sizeof(path), "/dev/lirc%d", i);
        }
        int fd = open(path, flags | O_CLOEXEC);
        if(fd < 0) continue;
        uint32_t features = 0;
        if(ioctl(fd, LIRC_GET_FEATURES, &features) == 0 && (features & need_feature)) {
            FURI_LOG_I(TAG, "using %s", path);
            return fd;
        }
        close(fd);
    }
    return -1;
}

/* ---------- RX ---------- */

typedef struct {
    FuriHalInfraredRxCaptureCallback capture_callback;
    void* capture_context;
    FuriHalInfraredRxTimeoutCallback timeout_callback;
    void* timeout_context;
    uint32_t timeout_us;
    int lirc_fd;
    uint64_t last_sample_us;
    bool timed_out;
} InfraredRx;

static InfraredRx infrared_rx = {.lirc_fd = -1};

static void infrared_rx_gpio_edge(void* context, bool level, uint32_t duration, bool timeout) {
    UNUSED(context);
    if(timeout) {
        if(level && infrared_rx.timeout_callback) {
            infrared_rx.timeout_callback(infrared_rx.timeout_context);
        }
        return;
    }
    if(infrared_rx.capture_callback) {
        infrared_rx.capture_callback(infrared_rx.capture_context, !level, duration);
    }
}

static void infrared_rx_lirc_hook(void* context) {
    UNUSED(context);
    uint32_t samples[64];
    for(;;) {
        ssize_t n = read(infrared_rx.lirc_fd, samples, sizeof(samples));
        if(n <= 0) break;
        for(ssize_t i = 0; i < n / (ssize_t)sizeof(uint32_t); i++) {
            uint32_t mode = LIRC_MODE2(samples[i]);
            uint32_t value = LIRC_VALUE(samples[i]);
            if(mode == LIRC_MODE2_PULSE || mode == LIRC_MODE2_SPACE) {
                bool mark = mode == LIRC_MODE2_PULSE;
                if(infrared_rx.timed_out && !mark) continue; /* idle gap before a frame */
                infrared_rx.timed_out = false;
                infrared_rx.last_sample_us = cp0_time_us();
                if(infrared_rx.capture_callback) {
                    infrared_rx.capture_callback(infrared_rx.capture_context, mark, value);
                }
            } else if(mode == LIRC_MODE2_TIMEOUT && !infrared_rx.timed_out) {
                infrared_rx.timed_out = true;
                if(infrared_rx.timeout_callback)
                    infrared_rx.timeout_callback(infrared_rx.timeout_context);
            }
        }
        if(n < (ssize_t)sizeof(samples)) break;
    }
    if(!infrared_rx.timed_out && infrared_rx.timeout_us &&
       cp0_time_us() - infrared_rx.last_sample_us > infrared_rx.timeout_us) {
        infrared_rx.timed_out = true;
        if(infrared_rx.timeout_callback) infrared_rx.timeout_callback(infrared_rx.timeout_context);
    }
}

void furi_hal_infrared_async_rx_start(void) {
    furi_check(infrared_state == InfraredStateIdle);
    infrared_rx.timed_out = true;
    infrared_rx.lirc_fd = infrared_lirc_open("POCKETRF_IR_RX", LIRC_CAN_REC_MODE2, O_RDONLY | O_NONBLOCK);
    if(infrared_rx.lirc_fd >= 0) {
        uint32_t mode = LIRC_MODE_MODE2;
        ioctl(infrared_rx.lirc_fd, LIRC_SET_REC_MODE, &mode);
        uint32_t timeout = infrared_rx.timeout_us ? infrared_rx.timeout_us : 100000;
        ioctl(infrared_rx.lirc_fd, LIRC_SET_REC_TIMEOUT, &timeout);
        uint32_t enable = 1;
        ioctl(infrared_rx.lirc_fd, LIRC_SET_REC_TIMEOUT_REPORTS, &enable);
        cp0_irq_hook_add(infrared_rx_lirc_hook, NULL);
    } else if(!cp0_gpio_capture_start(
                  &gpio_infrared_rx, GpioPullUp, infrared_rx.timeout_us, infrared_rx_gpio_edge, NULL)) {
        FURI_LOG_E(TAG, "no IR receiver available");
    }
    infrared_state = InfraredStateAsyncRx;
}

void furi_hal_infrared_async_rx_stop(void) {
    furi_check(infrared_state == InfraredStateAsyncRx);
    if(infrared_rx.lirc_fd >= 0) {
        cp0_irq_hook_remove(infrared_rx_lirc_hook, NULL);
        close(infrared_rx.lirc_fd);
        infrared_rx.lirc_fd = -1;
    } else {
        cp0_gpio_capture_stop(&gpio_infrared_rx);
    }
    infrared_state = InfraredStateIdle;
}

void furi_hal_infrared_async_rx_set_timeout(uint32_t timeout_us) {
    infrared_rx.timeout_us = timeout_us;
    if(infrared_state == InfraredStateAsyncRx) {
        if(infrared_rx.lirc_fd >= 0) {
            ioctl(infrared_rx.lirc_fd, LIRC_SET_REC_TIMEOUT, &timeout_us);
        } else {
            cp0_gpio_capture_set_timeout(&gpio_infrared_rx, timeout_us);
        }
    }
}

void furi_hal_infrared_async_rx_set_capture_isr_callback(
    FuriHalInfraredRxCaptureCallback callback,
    void* ctx) {
    infrared_rx.capture_callback = callback;
    infrared_rx.capture_context = ctx;
}

void furi_hal_infrared_async_rx_set_timeout_isr_callback(
    FuriHalInfraredRxTimeoutCallback callback,
    void* ctx) {
    infrared_rx.timeout_callback = callback;
    infrared_rx.timeout_context = ctx;
}

bool furi_hal_infrared_is_busy(void) {
    return infrared_state != InfraredStateIdle;
}

/* ---------- TX ---------- */

typedef struct {
    FuriHalInfraredTxGetDataISRCallback data_callback;
    void* data_context;
    FuriHalInfraredTxSignalSentISRCallback signal_sent_callback;
    void* signal_sent_context;
    bool last_done; /* data callback reported LastDone */
    /* GPIO backend */
    Cp0PulseTx* player;
    const GpioPin* pin;
    /* LIRC backend */
    int lirc_fd;
    unsigned long thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    uint32_t* package; /* durations, alternating, first is a mark */
    size_t package_size;
    uint32_t trailing_space_us;
    bool package_ready; /* furi -> pthread */
    atomic_bool package_sent; /* pthread -> furi */
    atomic_bool thread_exit;
    atomic_bool thread_idle;
} InfraredTx;

static InfraredTx infrared_tx = {.lirc_fd = -1};

/* GPIO backend: data callback -> pulses, marking each package end. */
static size_t infrared_tx_refill(void* context, Cp0Pulse* buffer, size_t max, bool* end) {
    UNUSED(context);
    size_t count = 0;
    while(count < max) {
        if(infrared_tx.last_done) {
            *end = true;
            break;
        }
        uint32_t duration = 0;
        bool level = false;
        FuriHalInfraredTxGetDataState state =
            infrared_tx.data_callback(infrared_tx.data_context, &duration, &level);
        buffer[count].duration_us = duration;
        buffer[count].level = level;
        buffer[count].mark = state != FuriHalInfraredTxGetDataStateOk;
        count++;
        if(state == FuriHalInfraredTxGetDataStateLastDone) infrared_tx.last_done = true;
        if(state != FuriHalInfraredTxGetDataStateOk) break; /* let the sent callback run in order */
    }
    return count;
}

static void infrared_tx_package_played(void* context) {
    UNUSED(context);
    if(infrared_tx.signal_sent_callback)
        infrared_tx.signal_sent_callback(infrared_tx.signal_sent_context);
}

/* LIRC backend: gather one package from the data callback (furi context). */
static bool infrared_tx_gather_package(void) {
    size_t n = 0;
    bool last_level = false;
    uint32_t leading_space = 0;
    infrared_tx.trailing_space_us = 0;
    for(;;) {
        uint32_t duration = 0;
        bool level = false;
        FuriHalInfraredTxGetDataState state =
            infrared_tx.data_callback(infrared_tx.data_context, &duration, &level);
        if(n == 0 && !level) {
            leading_space += duration;
        } else if(n > 0 && level == last_level) {
            infrared_tx.package[n - 1] += duration;
        } else if(n < INFRARED_TX_PACKAGE_MAX) {
            infrared_tx.package[n++] = duration;
            last_level = level;
        }
        if(state == FuriHalInfraredTxGetDataStateLastDone) infrared_tx.last_done = true;
        if(state != FuriHalInfraredTxGetDataStateOk) break;
    }
    if(n > 0 && !last_level) {
        infrared_tx.trailing_space_us = infrared_tx.package[n - 1];
        n--;
    }
    infrared_tx.trailing_space_us += leading_space; /* a leading gap is just a pause */
    infrared_tx.package_size = n;
    return true;
}

static void* infrared_tx_lirc_thread(void* arg) {
    UNUSED(arg);
    for(;;) {
        pthread_mutex_lock(&infrared_tx.lock);
        while(!infrared_tx.package_ready && !atomic_load(&infrared_tx.thread_exit)) {
            atomic_store(&infrared_tx.thread_idle, true);
            pthread_cond_wait(&infrared_tx.cond, &infrared_tx.lock);
        }
        atomic_store(&infrared_tx.thread_idle, false);
        bool exit_now = atomic_load(&infrared_tx.thread_exit) && !infrared_tx.package_ready;
        pthread_mutex_unlock(&infrared_tx.lock);
        if(exit_now) break;

        if(infrared_tx.package_size) {
            size_t bytes = infrared_tx.package_size * sizeof(uint32_t);
            if(write(infrared_tx.lirc_fd, infrared_tx.package, bytes) < 0) {
                /* nothing to report from here; the package counts as sent */
            }
        }
        if(infrared_tx.trailing_space_us) {
            cp0_wait_until_us(cp0_time_us() + infrared_tx.trailing_space_us);
        }
        pthread_mutex_lock(&infrared_tx.lock);
        infrared_tx.package_ready = false;
        pthread_mutex_unlock(&infrared_tx.lock);
        atomic_store(&infrared_tx.package_sent, true);
    }
    atomic_store(&infrared_tx.thread_idle, true);
    return NULL;
}

static void infrared_tx_lirc_submit(void) {
    infrared_tx_gather_package();
    pthread_mutex_lock(&infrared_tx.lock);
    infrared_tx.package_ready = true;
    pthread_cond_signal(&infrared_tx.cond);
    pthread_mutex_unlock(&infrared_tx.lock);
}

static void infrared_tx_lirc_hook(void* context) {
    UNUSED(context);
    if(!atomic_exchange(&infrared_tx.package_sent, false)) return;
    infrared_tx_package_played(NULL);
    if(!infrared_tx.last_done) infrared_tx_lirc_submit();
}

static bool infrared_tx_lirc_done(void) {
    return infrared_tx.last_done && atomic_load(&infrared_tx.thread_idle) &&
           !infrared_tx.package_ready && !atomic_load(&infrared_tx.package_sent);
}

void furi_hal_infrared_async_tx_set_data_isr_callback(
    FuriHalInfraredTxGetDataISRCallback callback,
    void* context) {
    furi_check(infrared_state == InfraredStateIdle);
    infrared_tx.data_callback = callback;
    infrared_tx.data_context = context;
}

void furi_hal_infrared_async_tx_set_signal_sent_isr_callback(
    FuriHalInfraredTxSignalSentISRCallback callback,
    void* context) {
    infrared_tx.signal_sent_callback = callback;
    infrared_tx.signal_sent_context = context;
}

void furi_hal_infrared_async_tx_start(uint32_t freq, float duty_cycle) {
    if((duty_cycle > 1) || (duty_cycle <= 0) || (freq > INFRARED_MAX_FREQUENCY) ||
       (freq < INFRARED_MIN_FREQUENCY) || (infrared_tx.data_callback == NULL)) {
        furi_crash();
    }
    furi_check(infrared_state == InfraredStateIdle);
    infrared_tx.last_done = false;

    if(infrared_tx_pin == FuriHalInfraredTxPinInternal) {
        infrared_tx.lirc_fd = infrared_lirc_open("POCKETRF_IR_TX", LIRC_CAN_SEND_PULSE, O_WRONLY);
    }
    if(infrared_tx.lirc_fd >= 0) {
        uint32_t carrier = freq;
        uint32_t duty = (uint32_t)(duty_cycle * 100.f);
        if(duty < 1) duty = 1;
        if(duty > 99) duty = 99;
        ioctl(infrared_tx.lirc_fd, LIRC_SET_SEND_CARRIER, &carrier);
        ioctl(infrared_tx.lirc_fd, LIRC_SET_SEND_DUTY_CYCLE, &duty);
        if(!infrared_tx.package) {
            infrared_tx.package = malloc(INFRARED_TX_PACKAGE_MAX * sizeof(uint32_t));
            pthread_mutex_init(&infrared_tx.lock, NULL);
            pthread_cond_init(&infrared_tx.cond, NULL);
        }
        infrared_tx.package_ready = false;
        atomic_store(&infrared_tx.package_sent, false);
        atomic_store(&infrared_tx.thread_exit, false);
        atomic_store(&infrared_tx.thread_idle, false);
        infrared_state = InfraredStateAsyncTx;
        infrared_tx_lirc_submit();
        cp0_irq_hook_add(infrared_tx_lirc_hook, NULL);
        furi_check(cp0_pthread_start(infrared_tx_lirc_thread, NULL, true, &infrared_tx.thread));
        return;
    }

    infrared_tx.pin = infrared_tx_pin == FuriHalInfraredTxPinExtPA7 ? &gpio_ext_pa7 :
                                                                      &gpio_infrared_tx;
    furi_hal_gpio_write(infrared_tx.pin, false);
    furi_hal_gpio_init(infrared_tx.pin, GpioModeOutputPushPull, GpioPullNo, GpioSpeedVeryHigh);
    infrared_state = InfraredStateAsyncTx;
    infrared_tx.player =
        cp0_pulse_tx_start(infrared_tx.pin, freq, duty_cycle, false, infrared_tx_refill, NULL);
    if(infrared_tx.player) {
        cp0_pulse_tx_set_mark_callback(infrared_tx.player, infrared_tx_package_played, NULL);
    } else {
        FURI_LOG_E(TAG, "no IR transmitter available");
    }
}

static bool infrared_tx_finished(void) {
    if(infrared_tx.lirc_fd >= 0) return infrared_tx_lirc_done();
    return !infrared_tx.player || cp0_pulse_tx_is_done(infrared_tx.player);
}

static void infrared_tx_release(void) {
    if(infrared_tx.lirc_fd >= 0) {
        cp0_irq_hook_remove(infrared_tx_lirc_hook, NULL);
        pthread_mutex_lock(&infrared_tx.lock);
        atomic_store(&infrared_tx.thread_exit, true);
        infrared_tx.package_ready = false;
        pthread_cond_signal(&infrared_tx.cond);
        pthread_mutex_unlock(&infrared_tx.lock);
        cp0_pthread_join(infrared_tx.thread);
        close(infrared_tx.lirc_fd);
        infrared_tx.lirc_fd = -1;
    } else {
        cp0_pulse_tx_stop(infrared_tx.player);
        infrared_tx.player = NULL;
        furi_hal_gpio_write(infrared_tx.pin, false);
        furi_hal_gpio_init(infrared_tx.pin, GpioModeAnalog, GpioPullDown, GpioSpeedLow);
    }
    infrared_state = InfraredStateIdle;
}

void furi_hal_infrared_async_tx_wait_termination(void) {
    furi_check(infrared_state == InfraredStateAsyncTx);
    while(!infrared_tx_finished()) {
        furi_delay_tick(1);
    }
    infrared_tx_release();
}

void furi_hal_infrared_async_tx_stop(void) {
    furi_check(infrared_state == InfraredStateAsyncTx);
    /* Like the STM32 code: let the current package finish, then stop. */
    FURI_CRITICAL_ENTER();
    infrared_tx.last_done = true;
    FURI_CRITICAL_EXIT();
    furi_hal_infrared_async_tx_wait_termination();
}

FuriHalInfraredTxPin furi_hal_infrared_detect_tx_output(void) {
    return FuriHalInfraredTxPinInternal;
}

void furi_hal_infrared_set_tx_output(FuriHalInfraredTxPin tx_pin) {
    furi_check(tx_pin < FuriHalInfraredTxPinMax);
    furi_check(infrared_state == InfraredStateIdle);
    infrared_tx_pin = tx_pin;
}
