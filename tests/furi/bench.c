/* Furi runtime micro-benchmarks on the FreeRTOS port.
 *
 * Every case runs inside Furi threads, the way applications use the runtime.
 * Prints one line per case:  name,iterations,p50_us,p99_us,max_us,mean_us
 * and at the end the process CPU time spent idle for 1 s with the usual
 * background threads (busy=0 means the runtime sleeps while idle).
 *
 * FURI_BENCH_SCALE=<n> multiplies the iteration counts (default 1). */
#include <furi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/resource.h>
#include <FreeRTOS.h>
#include <queue.h>

#undef printf
#define printf(...) fprintf(stderr, __VA_ARGS__)

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static double cpu_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static unsigned scale = 1;
static uint32_t* samples;

static int cmp_u32(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}

/* samples are in ns */
static void report(const char* name, size_t n) {
    uint64_t sum = 0;
    for(size_t i = 0; i < n; i++)
        sum += samples[i];
    qsort(samples, n, sizeof(uint32_t), cmp_u32);
    printf(
        "%s,%zu,%.3f,%.3f,%.3f,%.3f\n",
        name,
        n,
        samples[n / 2] / 1000.0,
        samples[(n * 99) / 100] / 1000.0,
        samples[n - 1] / 1000.0,
        (double)sum / n / 1000.0);
    
}

/* ---- queue ping-pong: two threads, two capacity-1 queues ---- */
static FuriMessageQueue *q_ping, *q_pong;
static volatile size_t pp_count;

static int32_t queue_echo(void* ctx) {
    UNUSED(ctx);
    uint32_t v;
    for(size_t i = 0; i < pp_count; i++) {
        furi_check(furi_message_queue_get(q_ping, &v, FuriWaitForever) == FuriStatusOk);
        furi_check(furi_message_queue_put(q_pong, &v, FuriWaitForever) == FuriStatusOk);
    }
    return 0;
}

static void bench_queue(size_t n, const char* name, FuriThreadPriority prio) {
    q_ping = furi_message_queue_alloc(1, sizeof(uint32_t));
    q_pong = furi_message_queue_alloc(1, sizeof(uint32_t));
    const size_t warm = 100;
    pp_count = n + warm;
    FuriThread* t = furi_thread_alloc_ex("echo", 1024, queue_echo, NULL);
    furi_thread_set_priority(t, prio);
    furi_thread_start(t);
    for(size_t i = 0; i < n + warm; i++) {
        uint32_t v = i, r;
        uint64_t t0 = now_ns();
        furi_check(furi_message_queue_put(q_ping, &v, FuriWaitForever) == FuriStatusOk);
        furi_check(furi_message_queue_get(q_pong, &r, FuriWaitForever) == FuriStatusOk);
        uint64_t dt = now_ns() - t0;
        furi_check(r == v);
        if(i >= warm) samples[i - warm] = dt;
    }
    furi_thread_join(t);
    furi_thread_free(t);
    furi_message_queue_free(q_ping);
    furi_message_queue_free(q_pong);
    report(name, n);
}

/* ---- thread flags ping-pong ---- */
static FuriThreadId flag_main, flag_peer;

static int32_t flags_echo(void* ctx) {
    UNUSED(ctx);
    for(size_t i = 0; i < pp_count; i++) {
        furi_check(furi_thread_flags_wait(1, FuriFlagWaitAny, FuriWaitForever) == 1);
        furi_thread_flags_set(flag_main, 2);
    }
    return 0;
}

static void bench_flags(size_t n) {
    const size_t warm = 100;
    pp_count = n + warm;
    flag_main = furi_thread_get_current_id();
    FuriThread* t = furi_thread_alloc_ex("flags", 1024, flags_echo, NULL);
    furi_thread_start(t);
    flag_peer = furi_thread_get_id(t);
    for(size_t i = 0; i < n + warm; i++) {
        uint64_t t0 = now_ns();
        furi_thread_flags_set(flag_peer, 1);
        furi_check(furi_thread_flags_wait(2, FuriFlagWaitAny, FuriWaitForever) == 2);
        uint64_t dt = now_ns() - t0;
        if(i >= warm) samples[i - warm] = dt;
    }
    furi_thread_join(t);
    furi_thread_free(t);
    report("thread_flags_roundtrip", n);
}

/* ---- semaphore ping-pong ---- */
static FuriSemaphore *sem_a, *sem_b;

static int32_t sem_echo(void* ctx) {
    UNUSED(ctx);
    for(size_t i = 0; i < pp_count; i++) {
        furi_check(furi_semaphore_acquire(sem_a, FuriWaitForever) == FuriStatusOk);
        furi_check(furi_semaphore_release(sem_b) == FuriStatusOk);
    }
    return 0;
}

static void bench_sem(size_t n) {
    const size_t warm = 100;
    pp_count = n + warm;
    sem_a = furi_semaphore_alloc(1, 0);
    sem_b = furi_semaphore_alloc(1, 0);
    FuriThread* t = furi_thread_alloc_ex("sem", 1024, sem_echo, NULL);
    furi_thread_start(t);
    for(size_t i = 0; i < n + warm; i++) {
        uint64_t t0 = now_ns();
        furi_check(furi_semaphore_release(sem_a) == FuriStatusOk);
        furi_check(furi_semaphore_acquire(sem_b, FuriWaitForever) == FuriStatusOk);
        uint64_t dt = now_ns() - t0;
        if(i >= warm) samples[i - warm] = dt;
    }
    furi_thread_join(t);
    furi_thread_free(t);
    furi_semaphore_free(sem_a);
    furi_semaphore_free(sem_b);
    report("semaphore_roundtrip", n);
}

/* ---- event flags ping-pong ---- */
static FuriEventFlag* ev;

static int32_t ev_echo(void* ctx) {
    UNUSED(ctx);
    for(size_t i = 0; i < pp_count; i++) {
        furi_event_flag_wait(ev, 1, FuriFlagWaitAny, FuriWaitForever);
        furi_event_flag_set(ev, 2);
    }
    return 0;
}

static void bench_event(size_t n) {
    const size_t warm = 100;
    pp_count = n + warm;
    ev = furi_event_flag_alloc();
    FuriThread* t = furi_thread_alloc_ex("ev", 1024, ev_echo, NULL);
    furi_thread_start(t);
    for(size_t i = 0; i < n + warm; i++) {
        uint64_t t0 = now_ns();
        furi_event_flag_set(ev, 1);
        furi_event_flag_wait(ev, 2, FuriFlagWaitAny, FuriWaitForever);
        uint64_t dt = now_ns() - t0;
        if(i >= warm) samples[i - warm] = dt;
    }
    furi_thread_join(t);
    furi_thread_free(t);
    furi_event_flag_free(ev);
    report("event_flag_roundtrip", n);
}

/* ---- yield between two equal-priority threads ---- */
static volatile bool yield_stop;

static int32_t yielder(void* ctx) {
    UNUSED(ctx);
    while(!yield_stop)
        furi_thread_yield();
    return 0;
}

static void bench_yield(size_t n) {
    yield_stop = false;
    FuriThread* t = furi_thread_alloc_ex("yield", 1024, yielder, NULL);
    furi_thread_set_priority(t, furi_thread_get_priority(furi_thread_get_current()));
    furi_thread_start(t);
    furi_thread_yield();
    for(size_t i = 0; i < n; i++) {
        uint64_t t0 = now_ns();
        furi_thread_yield(); /* there and back: two switches */
        samples[i] = now_ns() - t0;
    }
    yield_stop = true;
    furi_thread_join(t);
    furi_thread_free(t);
    report("yield_roundtrip", n);
}

/* ---- uncontended mutex / critical section ---- */
static void bench_mutex(size_t n) {
    FuriMutex* m = furi_mutex_alloc(FuriMutexTypeNormal);
    for(size_t i = 0; i < n; i++) {
        uint64_t t0 = now_ns();
        furi_mutex_acquire(m, FuriWaitForever);
        furi_mutex_release(m);
        samples[i] = now_ns() - t0;
    }
    furi_mutex_free(m);
    report("mutex_uncontended", n);

    for(size_t i = 0; i < n; i++) {
        uint64_t t0 = now_ns();
        FURI_CRITICAL_ENTER();
        FURI_CRITICAL_EXIT();
        samples[i] = now_ns() - t0;
    }
    report("critical_section", n);

    FuriMessageQueue* q = furi_message_queue_alloc(4, sizeof(uint32_t));
    for(size_t i = 0; i < n; i++) {
        uint32_t v = i;
        uint64_t t0 = now_ns();
        furi_message_queue_put(q, &v, 0);
        furi_message_queue_get(q, &v, 0);
        samples[i] = now_ns() - t0;
    }
    furi_message_queue_free(q);
    report("queue_put_get_same_thread", n);
}

/* ---- timer: furi_delay_tick(1) wake-up error and a 1 ms timer ---- */
static void bench_delay(size_t n) {
    for(size_t i = 0; i < n; i++) {
        uint64_t t0 = now_ns();
        furi_delay_ms(1);
        samples[i] = now_ns() - t0;
    }
    report("delay_ms_1", n);
}

/* ---- wake-up of a higher-priority thread by a lower-priority one ---- */
static volatile uint64_t wake_sent;

static int32_t high_waiter(void* ctx) {
    UNUSED(ctx);
    for(size_t i = 0; i < pp_count; i++) {
        furi_thread_flags_wait(1, FuriFlagWaitAny, FuriWaitForever);
        samples[i] = (uint32_t)(now_ns() - wake_sent);
    }
    return 0;
}

static void bench_preempt(size_t n) {
    pp_count = n;
    FuriThread* t = furi_thread_alloc_ex("high", 1024, high_waiter, NULL);
    furi_thread_set_priority(t, FuriThreadPriorityHighest);
    furi_thread_start(t);
    FuriThreadId id = furi_thread_get_id(t);
    for(size_t i = 0; i < n; i++) {
        furi_delay_tick(0);
        wake_sent = now_ns();
        furi_thread_flags_set(id, 1); /* switches to the waiter right here */
    }
    furi_thread_join(t);
    furi_thread_free(t);
    report("preempt_wake_latency", n);
}

static void bench_idle(void) {
    furi_delay_ms(50);
    double c0 = cpu_ms();
    struct rusage r0, r1;
    getrusage(RUSAGE_SELF, &r0);
    furi_delay_ms(1000);
    getrusage(RUSAGE_SELF, &r1);
    double c = cpu_ms() - c0;
    printf(
        "idle_1s_cpu_ms,%.3f,voluntary_cs,%ld,involuntary_cs,%ld\n",
        c,
        r1.ru_nvcsw - r0.ru_nvcsw,
        r1.ru_nivcsw - r0.ru_nivcsw);
}

/* ---- the same paths timed as whole loops (no clock reads inside) ---- */
static void loop_report(const char* name, size_t n, uint64_t ns) {
    printf("%s,%zu,loop_mean_us,%.4f\n", name, n, ns / 1000.0 / n);
}

static void bench_loops(size_t n) {
    uint64_t t0;
    q_ping = furi_message_queue_alloc(1, sizeof(uint32_t));
    q_pong = furi_message_queue_alloc(1, sizeof(uint32_t));
    pp_count = n;
    FuriThread* t = furi_thread_alloc_ex("echo", 1024, queue_echo, NULL);
    furi_thread_start(t);
    t0 = now_ns();
    for(size_t i = 0; i < n; i++) {
        uint32_t v = i, r;
        furi_message_queue_put(q_ping, &v, FuriWaitForever);
        furi_message_queue_get(q_pong, &r, FuriWaitForever);
    }
    loop_report("loop_queue_roundtrip", n, now_ns() - t0);
    furi_thread_join(t);
    furi_thread_free(t);
    furi_message_queue_free(q_ping);
    furi_message_queue_free(q_pong);

    yield_stop = false;
    t = furi_thread_alloc_ex("yield", 1024, yielder, NULL);
    furi_thread_start(t);
    furi_thread_yield();
    t0 = now_ns();
    for(size_t i = 0; i < n; i++)
        furi_thread_yield();
    loop_report("loop_yield_roundtrip", n, now_ns() - t0);
    yield_stop = true;
    furi_thread_join(t);
    furi_thread_free(t);

    FuriMutex* m = furi_mutex_alloc(FuriMutexTypeNormal);
    t0 = now_ns();
    for(size_t i = 0; i < n; i++) {
        furi_mutex_acquire(m, FuriWaitForever);
        furi_mutex_release(m);
    }
    loop_report("loop_mutex_uncontended", n, now_ns() - t0);
    furi_mutex_free(m);

    t0 = now_ns();
    for(size_t i = 0; i < n; i++) {
        FURI_CRITICAL_ENTER();
        FURI_CRITICAL_EXIT();
    }
    loop_report("loop_critical_section", n, now_ns() - t0);

    t0 = now_ns();
    for(size_t i = 0; i < n; i++) {
        taskENTER_CRITICAL();
        taskEXIT_CRITICAL();
    }
    loop_report("loop_freertos_critical", n, now_ns() - t0);

    QueueHandle_t rq = xQueueCreate(4, sizeof(uint32_t));
    t0 = now_ns();
    for(size_t i = 0; i < n; i++) {
        uint32_t v = i;
        xQueueSend(rq, &v, 0);
        xQueueReceive(rq, &v, 0);
    }
    loop_report("loop_freertos_queue_put_get", n, now_ns() - t0);
    vQueueDelete(rq);

    FuriMessageQueue* q = furi_message_queue_alloc(4, sizeof(uint32_t));
    t0 = now_ns();
    for(size_t i = 0; i < n; i++) {
        uint32_t v = i;
        furi_message_queue_put(q, &v, 0);
        furi_message_queue_get(q, &v, 0);
    }
    loop_report("loop_furi_queue_put_get", n, now_ns() - t0);
    furi_message_queue_free(q);

    t0 = now_ns();
    for(size_t i = 0; i < n; i++)
        (void)now_ns();
    loop_report("loop_clock_gettime", n, now_ns() - t0);
}

static int32_t run(void* ctx) {
    UNUSED(ctx);
    const char* s = getenv("FURI_BENCH_SCALE");
    if(s) scale = (unsigned)atoi(s);
    if(!scale) scale = 1;
    const size_t n = 20000 * scale;
    samples = calloc(n, sizeof(uint32_t));
    furi_log_set_level(FuriLogLevelNone);
    printf("name,iterations,p50_us,p99_us,max_us,mean_us\n");
    double w0 = now_ns() / 1e6, c0 = cpu_ms();
    bench_queue(n, "queue_roundtrip", FuriThreadPriorityNormal);
    bench_queue(n, "queue_roundtrip_high_peer", FuriThreadPriorityHigh);
    bench_flags(n);
    bench_sem(n);
    bench_event(n);
    bench_yield(n);
    bench_preempt(n);
    bench_mutex(n);
    bench_delay(500);
    bench_loops(n * 5);
    printf("total_wall_ms,%.1f,total_cpu_ms,%.1f\n", now_ns() / 1e6 - w0, cpu_ms() - c0);
    bench_idle();
    free(samples);
    exit(0);
    return 0;
}

static int32_t scrub_main(void* ctx) {
    UNUSED(ctx);
    furi_background(); /* reaps finished threads, never returns */
    return 0;
}

int main(void) {
    furi_init();
    FuriThread* scrub = furi_thread_alloc_ex("scrub", 4096, scrub_main, NULL);
    furi_thread_start(scrub);
    FuriThread* t = furi_thread_alloc_ex("bench", 4096, run, NULL);
    furi_thread_start(t);
    furi_run();
    return 1;
}
