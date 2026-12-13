#ifndef _GNU_SOURCE
#define _GNU_SOURCE /* sched_setaffinity, CPU_SET */
#endif
/* digital_sequence and signal_reader drive the ST25R3916 "transparent mode"
 * pins with STM32 timers and DMA at 1/13.56 MHz resolution. Upstream uses
 * them for NFC emulation with custom framing: MIFARE Classic custom parity
 * and the ISO15693/SLIX listeners. On CardputerZero the listeners send their
 * waveforms through SPI instead (furi_hal_nfc_iso14443a_listener_tx_custom_
 * parity, furi_hal_nfc_iso15693_listener_tx_transparent), so digital_sequence
 * stays a stub. signal_reader is real (below). */
#include <digital_signal/digital_sequence.h>
#include <signal_reader/signal_reader.h>
#include <furi.h>
#include <cp0_nfc.h>
#include <cp0_platform.h>
#include <cp0_spi.h>
#include <cp0_gpio_ext.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/gpio.h>
#include <sched.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define TAG "NfcTransparent"

struct DigitalSequence {
    uint32_t unused;
};

static void transparent_warn(void) {
    static bool warned = false;
    if(!warned) {
        warned = true;
        FURI_LOG_W(TAG, "NFC transparent mode is not available on CardputerZero");
    }
}

DigitalSequence* digital_sequence_alloc(uint32_t size, const GpioPin* gpio) {
    UNUSED(size);
    UNUSED(gpio);
    return malloc(sizeof(DigitalSequence));
}

void digital_sequence_free(DigitalSequence* sequence) {
    free(sequence);
}

void digital_sequence_register_signal(
    DigitalSequence* sequence,
    uint8_t signal_index,
    const DigitalSignal* signal) {
    UNUSED(sequence);
    UNUSED(signal_index);
    UNUSED(signal);
}

void digital_sequence_add_signal(DigitalSequence* sequence, uint8_t signal_index) {
    UNUSED(sequence);
    UNUSED(signal_index);
}

void digital_sequence_transmit(DigitalSequence* sequence) {
    UNUSED(sequence);
    transparent_warn();
}

void digital_sequence_clear(DigitalSequence* sequence) {
    UNUSED(sequence);
}

/* signal_reader on CardputerZero. In transparent mode the ST25R3916 puts the
 * reader's demodulated pulses on its IRQ pin (an ISO15693 reader's pauses
 * show as 9.4 us highs). The STM32 samples that pin with a timer and DMA; here
 * a pin watcher thread (below) records when the pin changes, and the samples
 * are rebuilt from those times: sample k is the level at
 * t0 + (k + 0.5) * period, t0 being the first edge. The waiting NFC worker
 * calls cp0_signal_reader_poll() to turn queued edges into samples. Bits go
 * into bytes LSB first and each half buffer is handed to the callback, as on
 * the Flipper.
 *
 * The pin is requested from the kernel as a plain input (so nothing else
 * drives or claims it meanwhile), but read through the GPIO registers: the
 * kernel's edge events merge two edges 9.4 us apart into one interrupt and
 * take the direction from a later read of the pin (43% of them were wrong in
 * the first test). Without /dev/gpiomem the reader never sees an edge. */
struct SignalReader {
    const GpioPin* pin;
    int line; /* SoC line behind pin, set when the line is requested */
    uint32_t size;
    GpioPull pull;
    SignalReaderPolarity polarity;
    SignalReaderTrigger trigger;
    uint64_t period_ps;
    SignalReaderCallback callback;
    void* context;
    int fd;
    volatile uint32_t* regs;
    bool running;
    bool triggered;
    bool level;
    uint64_t t0_ns;
    uint64_t next_sample;
    uint8_t* buffer;
    uint32_t fill_bits;
    uint32_t half;
    SignalReaderEvent event;
    SignalReaderEventData event_data;
};

#define CP0_GPIO_GPLEV0 (0x34U / 4U)

static SignalReader* cp0_signal_reader_active;
static SignalReader* cp0_signal_reader_owner; /* holds the pin's line */
static void cp0_sr_watch_start(SignalReader* instance);
static void cp0_sr_watch_stop(void);
Cp0SignalReaderStats cp0_signal_reader_stats;

static uint64_t cp0_sr_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

SignalReader* signal_reader_alloc(const GpioPin* gpio_pin, uint32_t size) {
    furi_check(size >= 2 && (size % 2) == 0);
    SignalReader* instance = malloc(sizeof(SignalReader));
    memset(instance, 0, sizeof(SignalReader));
    instance->pin = gpio_pin;
    instance->size = size;
    instance->fd = -1;
    instance->period_ps = 1000000;
    instance->buffer = malloc(size);
    return instance;
}

/* Close the line so the pin's owner (the NFC IRQ input) can take it back. */
void cp0_signal_reader_release_line(void) {
    cp0_sr_watch_stop();
    SignalReader* instance = cp0_signal_reader_owner;
    if(!instance) return;
    signal_reader_stop(instance);
    if(instance->fd >= 0) close(instance->fd);
    instance->fd = -1;
    cp0_signal_reader_owner = NULL;
}

void signal_reader_free(SignalReader* instance) {
    signal_reader_stop(instance);
    if(cp0_signal_reader_owner == instance) {
        cp0_sr_watch_stop();
        cp0_signal_reader_owner = NULL;
    }
    if(instance->fd >= 0) close(instance->fd);
    free(instance->buffer);
    free(instance);
}

void signal_reader_set_pull(SignalReader* instance, GpioPull pull) {
    instance->pull = pull;
}

void signal_reader_set_polarity(SignalReader* instance, SignalReaderPolarity polarity) {
    instance->polarity = polarity;
}

void signal_reader_set_sample_rate(
    SignalReader* instance,
    SignalReaderTimeUnit time_unit,
    uint32_t time) {
    UNUSED(time_unit); /* 64 MHz ticks */
    instance->period_ps = (uint64_t)time * 1000000ull / 64ull;
}

void signal_reader_set_trigger(SignalReader* instance, SignalReaderTrigger trigger) {
    instance->trigger = trigger;
}

static int cp0_sr_request(SignalReader* instance) {
    instance->regs = cp0_gpio_regs();
    if(!instance->regs) {
        FURI_LOG_E(TAG, "signal reader: /dev/gpiomem is not available");
        return -1;
    }
    /* the NFC IRQ is a Cap role pin: its line comes from the Cap configuration */
    instance->line = cp0_gpio_soc_line(instance->pin);
    if(instance->line < 0) {
        FURI_LOG_E(TAG, "signal reader: pin has no SoC line");
        return -1;
    }
    const char* path = getenv("POCKETRF_GPIOCHIP");
    int chip = open(path ? path : "/dev/gpiochip0", O_RDWR | O_CLOEXEC);
    if(chip < 0) return -1;
    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = instance->line;
    req.num_lines = 1;
    strncpy(req.consumer, "pocketrf-sigread", sizeof(req.consumer) - 1);
    uint64_t flags = GPIO_V2_LINE_FLAG_INPUT;
    if(instance->pull == GpioPullUp) flags |= GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
    else if(instance->pull == GpioPullDown) flags |= GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN;
    req.config.flags = flags;
    int ret = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req);
    int err = errno;
    close(chip);
    if(ret < 0) {
        FURI_LOG_E(TAG, "signal reader: request G%d failed: %s", instance->line, strerror(err));
        return -1;
    }
    return req.fd;
}

void signal_reader_start(SignalReader* instance, SignalReaderCallback callback, void* context) {
    furi_check(callback);
    instance->callback = callback;
    instance->context = context;
    if(instance->fd < 0) {
        instance->fd = cp0_sr_request(instance);
        if(instance->fd >= 0) cp0_signal_reader_owner = instance;
    }
    instance->triggered = instance->trigger == SignalReaderTriggerNone;
    instance->t0_ns = cp0_sr_now_ns();
    instance->level = false;
    if(instance->fd >= 0) {
        instance->level = (instance->regs[CP0_GPIO_GPLEV0] >> instance->line) & 1U;
        cp0_sr_watch_start(instance);
    }
    instance->next_sample = 0;
    instance->fill_bits = 0;
    instance->half = 0;
    memset(instance->buffer, 0, instance->size);
    instance->running = true;
    cp0_signal_reader_active = instance;
}

void signal_reader_stop(SignalReader* instance) {
    instance->running = false;
    if(cp0_signal_reader_active == instance) cp0_signal_reader_active = NULL;
    /* the watcher keeps queueing edges until the line is released */
}

static void cp0_sr_push_bit(SignalReader* instance, bool bit) {
    const uint32_t half_bytes = instance->size / 2;
    uint8_t* half = &instance->buffer[instance->half * half_bytes];
    const uint32_t byte = instance->fill_bits / 8;
    if((instance->fill_bits % 8) == 0) half[byte] = 0;
    if(bit) half[byte] |= 1U << (instance->fill_bits % 8);
    instance->fill_bits++;
    if(instance->fill_bits == half_bytes * 8) {
        instance->fill_bits = 0;
        instance->event.type = instance->half ? SignalReaderEventTypeFullBufferFilled :
                                                SignalReaderEventTypeHalfBufferFilled;
        instance->event_data.data = half;
        instance->event_data.len = half_bytes;
        instance->event.data = &instance->event_data;
        instance->half ^= 1;
        instance->callback(instance->event, instance->context);
    }
}

/* Take every sample due before `until_ns` with the current level. */
static void cp0_sr_sample_until(SignalReader* instance, uint64_t until_ns) {
    for(;;) {
        const uint64_t t = instance->t0_ns +
                           (instance->next_sample * instance->period_ps + instance->period_ps / 2) /
                               1000ull;
        if(t >= until_ns || !instance->running) return;
        bool bit = instance->level;
        if(instance->polarity == SignalReaderPolarityInverted) bit = !bit;
        instance->next_sample++;
        cp0_sr_push_bit(instance, bit);
    }
}

bool cp0_signal_reader_busy(void) {
    const SignalReader* instance = cp0_signal_reader_active;
    return instance && instance->running && instance->triggered;
}

/* Pin watcher. A SCHED_FIFO pthread on CPU 3 reads GPLEV0 in a loop and
 * queues each change of the pin with the time it was seen; reads are well
 * under a microsecond apart. The NFC worker turns edge times into samples and
 * knows every edge up to the watcher's latest read, so the FreeRTOS tick and
 * the worker's own pauses (tens of microseconds, while one slot is 9.4 us)
 * no longer move a sample. */
#define CP0_SR_RING (4096U)
static struct {
    atomic_bool run;
    bool started;
    unsigned long thread;
    volatile uint32_t* regs;
    uint32_t mask;
    uint64_t ts[CP0_SR_RING];
    bool level[CP0_SR_RING];
    atomic_uint head; /* written by the watcher */
    atomic_uint tail; /* written by the NFC worker */
    atomic_uint_fast64_t checked_ns; /* every edge seen before this is queued */
    atomic_uint missed; /* ring full */
} cp0_sr_watch;

static void* cp0_sr_watch_thread(void* arg) {
    UNUSED(arg);
    cpu_set_t cpus;
    CPU_ZERO(&cpus);
    CPU_SET(3, &cpus);
    sched_setaffinity(0, sizeof(cpus), &cpus);
    volatile uint32_t* const regs = cp0_sr_watch.regs;
    const uint32_t mask = cp0_sr_watch.mask;
    bool level = regs[CP0_GPIO_GPLEV0] & mask;
    uint64_t prev = cp0_sr_now_ns();
    while(atomic_load_explicit(&cp0_sr_watch.run, memory_order_relaxed)) {
        const uint64_t t = cp0_sr_now_ns();
        const bool now_level = regs[CP0_GPIO_GPLEV0] & mask;
        if(now_level != level) {
            const unsigned h = atomic_load_explicit(&cp0_sr_watch.head, memory_order_relaxed);
            const unsigned tail = atomic_load_explicit(&cp0_sr_watch.tail, memory_order_acquire);
            if(h - tail < CP0_SR_RING) {
                /* it changed between the two reads: take the middle */
                cp0_sr_watch.ts[h % CP0_SR_RING] = prev + (t - prev) / 2;
                cp0_sr_watch.level[h % CP0_SR_RING] = now_level;
                atomic_store_explicit(&cp0_sr_watch.head, h + 1, memory_order_release);
            } else {
                atomic_fetch_add_explicit(&cp0_sr_watch.missed, 1, memory_order_relaxed);
            }
            level = now_level;
        }
        atomic_store_explicit(&cp0_sr_watch.checked_ns, t, memory_order_release);
        prev = t;
    }
    return NULL;
}

static void cp0_sr_watch_start(SignalReader* instance) {
    if(cp0_sr_watch.started) return;
    cp0_sr_watch.regs = instance->regs;
    cp0_sr_watch.mask = 1U << instance->line;
    atomic_store(&cp0_sr_watch.head, 0);
    atomic_store(&cp0_sr_watch.tail, 0);
    atomic_store(&cp0_sr_watch.missed, 0);
    atomic_store(&cp0_sr_watch.checked_ns, cp0_sr_now_ns());
    atomic_store(&cp0_sr_watch.run, true);
    cp0_sr_watch.started =
        cp0_pthread_start(cp0_sr_watch_thread, NULL, true, &cp0_sr_watch.thread);
    if(!cp0_sr_watch.started) FURI_LOG_E(TAG, "signal reader: pin watcher thread failed");
}

static void cp0_sr_watch_stop(void) {
    if(!cp0_sr_watch.started) return;
    atomic_store(&cp0_sr_watch.run, false);
    cp0_pthread_join(cp0_sr_watch.thread);
    cp0_sr_watch.started = false;
    cp0_signal_reader_stats.missed_edges += atomic_load(&cp0_sr_watch.missed);
}

void cp0_signal_reader_discard(void) {
    if(!cp0_sr_watch.started) return;
    /* the worker owns tail: no other thread moves it */
    atomic_store_explicit(
        &cp0_sr_watch.tail,
        atomic_load_explicit(&cp0_sr_watch.head, memory_order_acquire),
        memory_order_release);
}

/* One edge at `ts`, the pin now at `level`. */
static void cp0_sr_edge(SignalReader* instance, uint64_t ts, bool level) {
    Cp0SignalReaderStats* st = &cp0_signal_reader_stats;
    st->edges++;
    st->last_edge_ns = ts;
    if(!instance->triggered) {
        if(ts < instance->t0_ns) {
            instance->level = level;
            return; /* came before this start */
        }
        instance->triggered = true;
        instance->t0_ns = ts;
        instance->next_sample = 0;
        st->frames_started++;
    } else {
        cp0_sr_sample_until(instance, ts);
    }
    instance->level = level;
}

void cp0_signal_reader_poll(void) {
    SignalReader* instance = cp0_signal_reader_active;
    if(!instance || !instance->running || !cp0_sr_watch.started) return;
    /* checked before head: every edge seen before `checked` is queued */
    const uint64_t checked = atomic_load_explicit(&cp0_sr_watch.checked_ns, memory_order_acquire);
    const unsigned head = atomic_load_explicit(&cp0_sr_watch.head, memory_order_acquire);
    unsigned tail = atomic_load_explicit(&cp0_sr_watch.tail, memory_order_relaxed);
    for(; tail != head && instance->running; tail++) {
        cp0_sr_edge(
            instance, cp0_sr_watch.ts[tail % CP0_SR_RING], cp0_sr_watch.level[tail % CP0_SR_RING]);
    }
    atomic_store_explicit(&cp0_sr_watch.tail, tail, memory_order_release);
    if(instance->running && instance->triggered) cp0_sr_sample_until(instance, checked);
}
