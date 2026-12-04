#pragma once

#include <furi.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>

static inline uint64_t linux_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static inline struct timespec linux_timespec(uint64_t ns) {
    return (struct timespec){.tv_sec = ns / 1000000000, .tv_nsec = ns % 1000000000};
}

/* One absolute deadline per operation, including retries after spurious wakeups. */
static inline uint64_t linux_deadline(uint32_t ticks) {
    if(ticks == FuriWaitForever) return UINT64_MAX;
    return ticks ? linux_now_ns() + ticks * 1000000ULL : 0;
}

typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
} LinuxWait;

static inline void wait_init(LinuxWait* w) {
    furi_check(pthread_mutex_init(&w->mutex, NULL) == 0);
    furi_check(pthread_cond_init(&w->changed, NULL) == 0);
}

static inline void wait_destroy(LinuxWait* w) {
    furi_check(pthread_cond_destroy(&w->changed) == 0);
    furi_check(pthread_mutex_destroy(&w->mutex) == 0);
}

static inline bool wait_again(LinuxWait* w, uint64_t deadline) {
    if(!deadline) return false;
    if(deadline == UINT64_MAX) {
        furi_check(pthread_cond_wait(&w->changed, &w->mutex) == 0);
        return true;
    }
    struct timespec until = linux_timespec(deadline);
    int ret = pthread_cond_clockwait(&w->changed, &w->mutex, CLOCK_MONOTONIC, &until);
    furi_check(ret == 0 || ret == ETIMEDOUT);
    return ret == 0;
}

static inline bool flags_match(uint32_t value, uint32_t mask, uint32_t options) {
    return (options & FuriFlagWaitAll) ? (value & mask) == mask : (value & mask) != 0;
}
