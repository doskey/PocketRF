/* Additional host contracts. These are deliberately separate from MinUnit. */
#include <furi.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

static bool measure;
static bool sparse;
static unsigned samples = 2000;

static void flags_and_locks(void) {
    FuriMutex* m = furi_mutex_alloc(FuriMutexTypeRecursive);
    furi_check(furi_mutex_acquire(m, 0) == FuriStatusOk);
    furi_check(furi_mutex_acquire(m, 0) == FuriStatusOk);
    furi_check(furi_mutex_release(m) == FuriStatusOk);
    furi_check(furi_mutex_get_owner(m) == furi_thread_get_current_id());
    furi_check(furi_mutex_release(m) == FuriStatusOk);
    furi_check(furi_mutex_get_owner(m) == NULL);
    furi_mutex_free(m);

    FuriEventFlag* f = furi_event_flag_alloc();
    furi_check(furi_event_flag_set(f, 1) == 1);
    furi_check(furi_event_flag_wait(f, 3, FuriFlagWaitAll, 2) == FuriFlagErrorTimeout);
    furi_check(furi_event_flag_set(f, 2) == 3);
    furi_check(furi_event_flag_wait(f, 3, FuriFlagWaitAll | FuriFlagNoClear, 0) == 3);
    furi_check(furi_event_flag_wait(f, 1, FuriFlagWaitAny, 0) == 3);
    furi_check(furi_event_flag_get(f) == 2);
    furi_event_flag_free(f);
}

static int32_t receive_flags(void* p) {
    furi_check(furi_thread_flags_wait(3, FuriFlagWaitAll, 2000) == 3);
    furi_check(!furi_thread_flags_get());
    return 23;
}

static void reuse_thread(void) {
    FuriThread* t = furi_thread_alloc_ex("reuse", 2048, receive_flags, NULL);
    for(unsigned i = 0; i < 16; i++) {
        furi_thread_start(t);
        FuriThreadId id = furi_thread_get_id(t);
        furi_check(id);
        furi_thread_flags_set(id, 1);
        furi_thread_flags_set(id, 2);
        furi_check(furi_thread_join(t));
        furi_check(furi_thread_get_return_code(t) == 23);
    }
    furi_thread_free(t);
}

static void ordered_work(void* arg, uint32_t ticket) {
    atomic_uint* count = arg;
    furi_check(atomic_fetch_add(count, 1) == ticket);
}

typedef struct {
    FuriSemaphore* called;
    atomic_bool done;
} TimerState;

static void on_timer(void* arg) {
    TimerState* state = arg;
    furi_check(furi_semaphore_release(state->called) == FuriStatusOk);
    // The owner may call free as soon as it wakes.
    furi_delay_us(100);
    atomic_store(&state->done, true);
}

static void timers(void) {
    atomic_uint count = 0;
    for(uint32_t i = 0; i < 16; i++)
        furi_timer_pending_callback(ordered_work, &count, i);
    furi_timer_flush();
    furi_check(atomic_load(&count) == 16);

    TimerState state = {.called = furi_semaphore_alloc(1, 0), .done = false};
    FuriTimer* timer = furi_timer_alloc(on_timer, FuriTimerTypeOnce, &state);
    furi_check(furi_timer_start(timer, 10000) == FuriStatusOk);
    furi_check(furi_timer_stop(timer) == FuriStatusOk);
    furi_timer_flush();
    furi_check(!furi_timer_is_running(timer));
    furi_check(furi_timer_restart(timer, 5) == FuriStatusOk);
    furi_check(furi_semaphore_acquire(state.called, 2000) == FuriStatusOk);
    furi_timer_free(timer);
    furi_check(atomic_load(&state.done));
    furi_semaphore_free(state.called);
}

static uint64_t clock_ns(clockid_t id) {
    struct timespec ts;
    furi_check(clock_gettime(id, &ts) == 0);
    return ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static void measure_idle(void) {
    struct rusage before, after;
    getrusage(RUSAGE_SELF, &before);
    uint64_t wall = clock_ns(CLOCK_MONOTONIC);
    uint64_t cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID);
    furi_delay_tick(500);
    cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    wall = clock_ns(CLOCK_MONOTONIC) - wall;
    getrusage(RUSAGE_SELF, &after);
    fprintf(
        stderr,
        "idle wall_ms=%.3f cpu_ms=%.3f switches=%ld\n",
        wall / 1e6,
        cpu / 1e6,
        after.ru_nvcsw - before.ru_nvcsw + after.ru_nivcsw - before.ru_nivcsw);
}

typedef struct {
    FuriMessageQueue* tx;
    FuriMessageQueue* rx;
    unsigned rounds;
} Echo;

static int32_t echo(void* arg) {
    Echo* e = arg;
    for(unsigned i = 0; i < e->rounds; i++) {
        unsigned n;
        furi_check(furi_message_queue_get(e->tx, &n, 2000) == FuriStatusOk);
        furi_check(n == i);
        furi_check(furi_message_queue_put(e->rx, &n, 2000) == FuriStatusOk);
    }
    return 0;
}

static int compare(const void* a, const void* b) {
    uint64_t x = *(const uint64_t*)a;
    uint64_t y = *(const uint64_t*)b;
    return (x > y) - (x < y);
}

static void queue_echo(void) {
    enum { Warmup = 100 };
    Echo e = {
        furi_message_queue_alloc(1, sizeof(unsigned)),
        furi_message_queue_alloc(1, sizeof(unsigned)),
        measure ? Warmup + samples : Warmup};
    uint64_t* times = measure ? malloc(sizeof(uint64_t) * samples) : NULL;
    FuriThread* t = furi_thread_alloc_ex("echo", 2048, echo, &e);
    struct rusage before, after;
    uint64_t cpu = 0, wall = 0;
    if(measure) {
        getrusage(RUSAGE_SELF, &before);
        cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID);
        wall = clock_ns(CLOCK_MONOTONIC);
    }
    furi_thread_start(t);
    for(unsigned i = 0; i < e.rounds; i++) {
        unsigned n;
        if(sparse) furi_delay_ms(1);
        uint64_t start = clock_ns(CLOCK_MONOTONIC);
        furi_check(furi_message_queue_put(e.tx, &i, 2000) == FuriStatusOk);
        furi_check(furi_message_queue_get(e.rx, &n, 2000) == FuriStatusOk);
        furi_check(n == i);
        if(i >= Warmup) times[i - Warmup] = clock_ns(CLOCK_MONOTONIC) - start;
    }
    furi_check(furi_thread_join(t));
    if(measure) {
        wall = clock_ns(CLOCK_MONOTONIC) - wall;
        cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
        getrusage(RUSAGE_SELF, &after);
        fprintf(
            stderr,
            "batch rounds=%u wall_ms=%.3f cpu_ms=%.3f switches=%ld\n",
            e.rounds,
            wall / 1e6,
            cpu / 1e6,
            after.ru_nvcsw - before.ru_nvcsw + after.ru_nivcsw - before.ru_nivcsw);
    }
    furi_thread_free(t);
    furi_message_queue_free(e.tx);
    furi_message_queue_free(e.rx);
    if(measure) {
        qsort(times, samples, sizeof(*times), compare);
        fprintf(
            stderr,
            "echo samples=%u p50_us=%.3f p99_us=%.3f max_us=%.3f\n",
            samples,
            times[samples / 2 - 1] / 1e3,
            times[samples * 99 / 100 - 1] / 1e3,
            times[samples - 1] / 1e3);
    }
    free(times);
}

static int32_t run(void* arg) {
    flags_and_locks();
    reuse_thread();
    timers();
    if(measure) measure_idle();
    queue_echo();
    fprintf(stderr, "furi_contracts PASS\n");
    exit(EXIT_SUCCESS);
}

static int32_t scrub(void* arg) {
    furi_background();
    return 0;
}

int main(int argc, char** argv) {
    if(argc > 1) {
        if(argc != 2) return 2;
        measure = true;
        if(!strcmp(argv[1], "--sustained")) samples = 200000;
        else if(!strcmp(argv[1], "--sparse")) {
            sparse = true;
            samples = 500;
        } else if(strcmp(argv[1], "--measure")) return 2;
    }
    furi_init();
    furi_thread_start(furi_thread_alloc_ex("Scrub", 4096, scrub, NULL));
    furi_thread_start(furi_thread_alloc_ex("Contracts", 8192, run, NULL));
    furi_run();
    return 1;
}
