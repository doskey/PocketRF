/* See cp0_pulse.h. */
#include <cp0_pulse.h>
#include <cp0_gpio_ext.h>
#include <cp0_platform.h>
#include <furi.h>

#include <stdatomic.h>
#include <time.h>

#define TAG "Cp0Pulse"

#define CP0_PULSE_RING 8192u /* power of two */
#define CP0_PULSE_LEAD_US 300u

struct Cp0PulseTx {
    Cp0Pulse ring[CP0_PULSE_RING];
    atomic_uint head; /* written by refill (furi) */
    atomic_uint tail; /* written by player (pthread) */
    atomic_bool end; /* no more entries will be added */
    atomic_bool done; /* player finished */
    atomic_bool stop; /* ask the player to quit */
    atomic_uint underruns;
    atomic_uint marks_played;
    unsigned marks_reported;
    Cp0PulseMarkCallback mark_callback;
    void* mark_context;
    Cp0PulseRefill refill;
    void* context;
    int fd;
    uint32_t carrier_half_us_x16; /* half period, 1/16 us units */
    float duty;
    bool idle_level;
    unsigned long thread;
};

static void cp0_pulse_fill(Cp0PulseTx* tx) {
    if(atomic_load(&tx->end)) return;
    for(;;) {
        unsigned head = atomic_load_explicit(&tx->head, memory_order_relaxed);
        unsigned tail = atomic_load_explicit(&tx->tail, memory_order_acquire);
        unsigned free_space = CP0_PULSE_RING - (head - tail);
        if(free_space < 64) return;
        unsigned index = head & (CP0_PULSE_RING - 1);
        size_t contiguous = CP0_PULSE_RING - index;
        if(contiguous > free_space) contiguous = free_space;
        bool end = false;
        size_t n = tx->refill(tx->context, &tx->ring[index], contiguous, &end);
        atomic_store_explicit(&tx->head, head + (unsigned)n, memory_order_release);
        if(end) {
            atomic_store(&tx->end, true);
            return;
        }
        if(n == 0) return;
    }
}

static void cp0_pulse_report_marks(Cp0PulseTx* tx) {
    unsigned played = atomic_load(&tx->marks_played);
    while(tx->marks_reported != played) {
        tx->marks_reported++;
        if(tx->mark_callback) tx->mark_callback(tx->mark_context);
    }
}

static void cp0_pulse_hook(void* context) {
    Cp0PulseTx* tx = context;
    cp0_pulse_report_marks(tx);
    cp0_pulse_fill(tx);
}

void cp0_pulse_tx_set_mark_callback(Cp0PulseTx* tx, Cp0PulseMarkCallback callback, void* context) {
    tx->mark_context = context;
    tx->mark_callback = callback;
}

/* Hold `level` until deadline, toggling a carrier during high periods. */
static void cp0_pulse_hold(Cp0PulseTx* tx, bool level, uint64_t start, uint64_t deadline) {
    if(!level || tx->carrier_half_us_x16 == 0) {
        cp0_gpio_line_set(tx->fd, level);
        cp0_wait_until_us(deadline);
        return;
    }
    const uint64_t period_x16 = tx->carrier_half_us_x16 * 2ull;
    const uint64_t on_x16 = (uint64_t)(period_x16 * tx->duty);
    uint64_t cycle = 0;
    for(;;) {
        uint64_t cycle_start = start + (cycle * period_x16) / 16;
        if(cycle_start >= deadline) break;
        cp0_gpio_line_set(tx->fd, true);
        uint64_t off = start + (cycle * period_x16 + on_x16) / 16;
        while(cp0_time_us() < off) {
        }
        cp0_gpio_line_set(tx->fd, false);
        cycle++;
        uint64_t next = start + (cycle * period_x16) / 16;
        if(next > deadline) next = deadline;
        while(cp0_time_us() < next) {
        }
    }
    cp0_gpio_line_set(tx->fd, false);
}

static void* cp0_pulse_player(void* arg) {
    Cp0PulseTx* tx = arg;
    uint64_t t = cp0_time_us() + CP0_PULSE_LEAD_US;
    cp0_wait_until_us(t);
    for(;;) {
        if(atomic_load(&tx->stop)) break;
        unsigned tail = atomic_load_explicit(&tx->tail, memory_order_relaxed);
        unsigned head = atomic_load_explicit(&tx->head, memory_order_acquire);
        if(tail == head) {
            if(atomic_load(&tx->end)) {
                /* re-check: entries may have been added just before end was set */
                if(atomic_load_explicit(&tx->head, memory_order_acquire) == tail) break;
                continue;
            }
            atomic_fetch_add(&tx->underruns, 1);
            while(!atomic_load(&tx->stop) && !atomic_load(&tx->end) &&
                  atomic_load_explicit(&tx->head, memory_order_acquire) == tail) {
                struct timespec ts = {.tv_sec = 0, .tv_nsec = 50000};
                nanosleep(&ts, NULL);
            }
            t = cp0_time_us();
            continue;
        }
        Cp0Pulse pulse = tx->ring[tail & (CP0_PULSE_RING - 1)];
        atomic_store_explicit(&tx->tail, tail + 1, memory_order_release);
        uint64_t deadline = t + pulse.duration_us;
        cp0_pulse_hold(tx, pulse.level, t, deadline);
        if(pulse.mark) atomic_fetch_add(&tx->marks_played, 1);
        t = deadline;
    }
    cp0_gpio_line_set(tx->fd, tx->idle_level);
    atomic_store(&tx->done, true);
    return NULL;
}

Cp0PulseTx* cp0_pulse_tx_start(
    const GpioPin* pin,
    uint32_t carrier_hz,
    float duty_cycle,
    bool idle_level,
    Cp0PulseRefill refill,
    void* context) {
    furi_check(refill);
    int fd = cp0_gpio_line_fd(pin);
    if(fd < 0) {
        FURI_LOG_E(TAG, "pin is not an SoC output");
        return NULL;
    }
    Cp0PulseTx* tx = malloc(sizeof(Cp0PulseTx));
    memset(tx, 0, sizeof(*tx));
    tx->refill = refill;
    tx->context = context;
    tx->fd = fd;
    tx->idle_level = idle_level;
    tx->duty = duty_cycle > 0.f && duty_cycle < 1.f ? duty_cycle : 0.33f;
    tx->carrier_half_us_x16 = carrier_hz ? (uint32_t)(8000000ull / carrier_hz) : 0;
    cp0_gpio_line_set(fd, idle_level);
    cp0_pulse_fill(tx);
    cp0_irq_hook_add(cp0_pulse_hook, tx);
    if(!cp0_pthread_start(cp0_pulse_player, tx, true, &tx->thread)) {
        cp0_irq_hook_remove(cp0_pulse_hook, tx);
        free(tx);
        return NULL;
    }
    return tx;
}

bool cp0_pulse_tx_is_done(Cp0PulseTx* tx) {
    if(!atomic_load(&tx->done)) return false;
    return atomic_load(&tx->marks_played) == tx->marks_reported;
}

uint32_t cp0_pulse_tx_underruns(Cp0PulseTx* tx) {
    return atomic_load(&tx->underruns);
}

void cp0_pulse_tx_stop(Cp0PulseTx* tx) {
    if(!tx) return;
    cp0_irq_hook_remove(cp0_pulse_hook, tx);
    atomic_store(&tx->stop, true);
    /* the player only sleeps for short slices, so the join is quick */
    cp0_pthread_join(tx->thread);
    if(atomic_load(&tx->underruns)) {
        FURI_LOG_W(TAG, "%u underruns", (unsigned)atomic_load(&tx->underruns));
    }
    free(tx);
}
