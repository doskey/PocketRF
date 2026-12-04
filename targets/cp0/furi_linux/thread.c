/* Native runtime for the Furi core prototype. One schedulable pthread per
 * Furi thread, plus the ordinary Furi background reaper. No periodic tick. */
#include "wait.h"
#include "notify/task.h"
#include <core/event_loop_thread_flag_interface.h>
#include <furi_hal_cortex.h>
#include <poll.h>
#include <sched.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

struct FuriThread {
    pthread_t tid;
    LinuxWait wait;
    FuriThread* next_finished;
    _Atomic FuriThreadState state;
    _Atomic FuriThreadPriority priority;
    size_t stack_size;
    char* name;
    FuriThreadCallback callback;
    void* context;
    int32_t result;
    FuriThreadSignalCallback signal;
    void* signal_ctx;
    uint32_t flags;
    uint32_t loop_bits;
    bool pending;
    int wake_fd;
    FuriThreadStdinReadCallback in;
    FuriThreadStdoutWriteCallback out;
    void* in_ctx;
    void* out_ctx;
    FuriString* unread;
    FuriString* output;
};

static _Thread_local FuriThread* current;
static _Atomic bool started;
static LinuxWait lifecycle;
static FuriThread* finished;
static uint64_t epoch;
static pthread_mutex_t critical = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;

void furi_init(void) {
    furi_check(!epoch);
    epoch = linux_now_ns();
    wait_init(&lifecycle);
    furi_log_init();
    furi_record_init();
}

void furi_run(void) {
    pthread_mutex_lock(&lifecycle.mutex);
    furi_check(!started);
    started = true;
    pthread_cond_broadcast(&lifecycle.changed);
    pthread_mutex_unlock(&lifecycle.mutex);
    for(;;)
        pause();
}

bool furi_kernel_is_running(void) {
    return started;
}
bool furi_kernel_is_irq_or_masked(void) {
    return false;
}
uint32_t furi_kernel_get_tick_frequency(void) {
    return 1000;
}
uint32_t furi_ms_to_ticks(uint32_t ms) {
    return ms;
}
uint32_t furi_get_tick(void) {
    return (linux_now_ns() - epoch) / 1000000;
}

void furi_delay_tick(uint32_t ticks) {
    if(!ticks) {
        sched_yield();
        return;
    }
    struct timespec when = linux_timespec(linux_now_ns() + ticks * 1000000ULL);
    while(clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &when, NULL) == EINTR) {
    }
}

void furi_delay_ms(uint32_t ms) {
    furi_delay_tick(ms);
}
void furi_delay_us(uint32_t us) {
    furi_hal_cortex_delay_us(us);
}

/* Protect upstream event-loop subscription lists. Does NOT suspend arbitrary
 * pthreads. Global scheduler locking and ISR emulation are outside this port. */
__FuriCriticalInfo __furi_critical_enter(void) {
    pthread_mutex_lock(&critical);
    return (__FuriCriticalInfo){0};
}

void __furi_critical_exit(__FuriCriticalInfo info) {
    UNUSED(info);
    pthread_mutex_unlock(&critical);
}

FuriThread* furi_thread_get_current(void) {
    return current;
}
FuriThreadId furi_thread_get_current_id(void) {
    return current;
}
const char* furi_thread_get_name(FuriThreadId id) {
    return id ? ((FuriThread*)id)->name : NULL;
}

FuriThread* furi_thread_alloc(void) {
    FuriThread* t = calloc(1, sizeof(*t));
    wait_init(&t->wait);
    t->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    furi_check(t->wake_fd >= 0);
    t->unread = furi_string_alloc();
    t->output = furi_string_alloc();
    t->priority = FuriThreadPriorityNormal;
    return t;
}

void furi_thread_set_name(FuriThread* t, const char* name) {
    furi_check(t->state == FuriThreadStateStopped);
    free(t->name);
    t->name = name ? strdup(name) : NULL;
}

void furi_thread_set_stack_size(FuriThread* t, size_t size) {
    furi_check(t->state == FuriThreadStateStopped);
    t->stack_size = size;
}

void furi_thread_set_context(FuriThread* t, void* context) {
    furi_check(t->state == FuriThreadStateStopped);
    t->context = context;
}

void furi_thread_set_callback(FuriThread* t, FuriThreadCallback callback) {
    furi_check(t->state == FuriThreadStateStopped);
    t->callback = callback;
}

FuriThread*
    furi_thread_alloc_ex(const char* name, uint32_t stack, FuriThreadCallback fn, void* arg) {
    FuriThread* t = furi_thread_alloc();
    furi_thread_set_name(t, name);
    t->stack_size = stack;
    t->callback = fn;
    t->context = arg;
    return t;
}

/* Priority is metadata only. Tests run unprivileged under SCHED_OTHER. */
void furi_thread_set_priority(FuriThread* t, FuriThreadPriority priority) {
    furi_check(t->state == FuriThreadStateStopped);
    t->priority = priority;
}

FuriThreadPriority furi_thread_get_priority(FuriThread* t) {
    return t->priority;
}
FuriThreadState furi_thread_get_state(FuriThread* t) {
    return t->state;
}
FuriThreadId furi_thread_get_id(FuriThread* t) {
    furi_check(t);
    return t;
}

static void* run_thread(void* arg) {
    FuriThread* t = arg;
    current = t;
    pthread_mutex_lock(&lifecycle.mutex);
    while(!started)
        wait_again(&lifecycle, UINT64_MAX);
    pthread_mutex_unlock(&lifecycle.mutex);
    t->state = FuriThreadStateRunning;
    t->result = t->callback(t->context);
    furi_thread_stdout_flush();
    t->state = FuriThreadStateStopping;
    pthread_mutex_lock(&lifecycle.mutex);
    t->next_finished = finished;
    finished = t;
    pthread_cond_signal(&lifecycle.changed);
    pthread_mutex_unlock(&lifecycle.mutex);
    return NULL;
}

void furi_thread_start(FuriThread* t) {
    furi_check(t->state == FuriThreadStateStopped && t->callback && t->stack_size);
    linux_loop_reset(t, 2);
    t->flags = t->loop_bits = 0;
    t->state = FuriThreadStateStarting;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    furi_check(pthread_attr_setstacksize(&attr, MAX(t->stack_size, (size_t)256 * 1024)) == 0);
    // Publish tid before the worker can finish and wake the reaper.
    pthread_mutex_lock(&lifecycle.mutex);
    furi_check(pthread_create(&t->tid, &attr, run_thread, t) == 0);
    pthread_mutex_unlock(&lifecycle.mutex);
    pthread_attr_destroy(&attr);
}

/* Publish Stopped only after the OS thread has exited. The owner can then
 * immediately recycle the thread instance and its eventfd. */
void furi_background(void) {
    for(;;) {
        pthread_mutex_lock(&lifecycle.mutex);
        while(!finished)
            wait_again(&lifecycle, UINT64_MAX);
        FuriThread* t = finished;
        finished = t->next_finished;
        pthread_mutex_unlock(&lifecycle.mutex);
        furi_check(pthread_join(t->tid, NULL) == 0);
        pthread_mutex_lock(&t->wait.mutex);
        t->state = FuriThreadStateStopped;
        pthread_cond_broadcast(&t->wait.changed);
        pthread_mutex_unlock(&t->wait.mutex);
    }
}

bool furi_thread_join(FuriThread* t) {
    furi_check(t && t != current);
    pthread_mutex_lock(&t->wait.mutex);
    while(t->state != FuriThreadStateStopped)
        wait_again(&t->wait, UINT64_MAX);
    pthread_mutex_unlock(&t->wait.mutex);
    return true;
}

int32_t furi_thread_get_return_code(FuriThread* t) {
    furi_check(t->state == FuriThreadStateStopped);
    return t->result;
}

void furi_thread_free(FuriThread* t) {
    furi_check(t->state == FuriThreadStateStopped);
    furi_thread_join(t);
    close(t->wake_fd);
    wait_destroy(&t->wait);
    furi_string_free(t->unread);
    furi_string_free(t->output);
    free(t->name);
    free(t);
}

void furi_thread_yield(void) {
    sched_yield();
}

/* Only the owner installs/removes the event loop's signal callback. */
void furi_thread_set_signal_callback(FuriThread* t, FuriThreadSignalCallback cb, void* context) {
    t->signal = cb;
    t->signal_ctx = context;
}

FuriThreadSignalCallback furi_thread_get_signal_callback(const FuriThread* t) {
    return t->signal;
}

uint32_t furi_thread_flags_set(FuriThreadId id, uint32_t flags) {
    FuriThread* t = id;
    if(!t || (flags & FuriFlagError)) return FuriFlagErrorParameter;
    pthread_mutex_lock(&t->wait.mutex);
    uint32_t result = t->flags |= flags;
    pthread_cond_broadcast(&t->wait.changed);
    pthread_mutex_unlock(&t->wait.mutex);
    furi_event_loop_thread_flag_callback(t);
    return result;
}

uint32_t furi_thread_flags_clear(uint32_t mask) {
    if(mask & FuriFlagError) return FuriFlagErrorParameter;
    pthread_mutex_lock(&current->wait.mutex);
    uint32_t previous = current->flags;
    current->flags &= ~mask;
    pthread_mutex_unlock(&current->wait.mutex);
    return previous;
}

uint32_t furi_thread_flags_get(void) {
    return furi_thread_flags_clear(0);
}

uint32_t furi_thread_flags_wait(uint32_t mask, uint32_t options, uint32_t timeout) {
    if(!mask || (mask & FuriFlagError)) return FuriFlagErrorParameter;
    uint64_t deadline = linux_deadline(timeout);
    pthread_mutex_lock(&current->wait.mutex);
    while(!flags_match(current->flags, mask, options) && wait_again(&current->wait, deadline)) {
    }
    uint32_t result = current->flags;
    if(!flags_match(result, mask, options)) {
        result = timeout ? FuriFlagErrorTimeout : FuriFlagErrorResource;
    } else if(!(options & FuriFlagNoClear)) {
        current->flags &= ~mask;
    }
    pthread_mutex_unlock(&current->wait.mutex);
    return result;
}

/* eventfd is a doorbell, not the flags themselves. The ready bit and
 * notification value change under one mutex so a reset cannot lose a wake. */
static void consume(FuriThread* t) {
    if(!t->pending) return;
    eventfd_t count;
    int rc;
    do {
        rc = eventfd_read(t->wake_fd, &count);
    } while(rc && errno == EINTR);
    furi_check(rc == 0);
    t->pending = false;
}

int linux_loop_notify(TaskHandle_t t, unsigned slot, uint32_t flags, int action) {
    furi_check(slot == 2 && action == eSetBits);
    pthread_mutex_lock(&t->wait.mutex);
    t->loop_bits |= flags;
    if(!t->pending) {
        int rc;
        do {
            rc = eventfd_write(t->wake_fd, 1);
        } while(rc && errno == EINTR);
        furi_check(rc == 0);
        t->pending = true;
    }
    pthread_mutex_unlock(&t->wait.mutex);
    return pdTRUE;
}

void linux_loop_reset(TaskHandle_t t, unsigned slot) {
    furi_check(slot == 2);
    pthread_mutex_lock(&t->wait.mutex);
    consume(t);
    pthread_mutex_unlock(&t->wait.mutex);
}

void linux_loop_clear(TaskHandle_t t, unsigned slot, uint32_t clear) {
    furi_check(slot == 2);
    pthread_mutex_lock(&t->wait.mutex);
    t->loop_bits &= ~clear;
    pthread_mutex_unlock(&t->wait.mutex);
}

int linux_loop_wait(
    unsigned slot,
    uint32_t entry,
    uint32_t exit_bits,
    uint32_t* out,
    uint32_t ticks) {
    furi_check(slot == 2 && entry == 0);
    FuriThread* t = current;
    uint64_t deadline = linux_deadline(ticks);
    for(;;) {
        pthread_mutex_lock(&t->wait.mutex);
        *out = t->loop_bits;
        if(t->pending) {
            consume(t);
            t->loop_bits &= ~exit_bits;
            pthread_mutex_unlock(&t->wait.mutex);
            return pdTRUE;
        }
        pthread_mutex_unlock(&t->wait.mutex);
        uint64_t now = linux_now_ns();
        if(now >= deadline) return pdFALSE;
        struct timespec left = linux_timespec(deadline - now);
        struct pollfd fd = {.fd = t->wake_fd, .events = POLLIN};
        int rc = ppoll(&fd, 1, deadline == UINT64_MAX ? NULL : &left, NULL);
        furi_check(rc >= 0 || errno == EINTR);
        furi_check(rc <= 0 || (fd.revents & POLLIN));
    }
}

void furi_thread_get_stdout_callback(FuriThreadStdoutWriteCallback* cb, void** context) {
    *cb = current->out;
    *context = current->out_ctx;
}

void furi_thread_set_stdout_callback(FuriThreadStdoutWriteCallback cb, void* context) {
    furi_thread_stdout_flush();
    current->out = cb;
    current->out_ctx = context;
}

int32_t furi_thread_stdout_flush(void) {
    FuriString* buf = current->output;
    size_t n = furi_string_size(buf);
    if(n) {
        const char* data = furi_string_get_cstr(buf);
        if(current->out)
            current->out(data, n, current->out_ctx);
        else
            furi_log_tx((const uint8_t*)data, n);
        furi_string_reset(buf);
    }
    return 0;
}

size_t furi_thread_stdout_write(const char* data, size_t size) {
    if(!data || !size) return furi_thread_stdout_flush();
    for(size_t i = 0; i < size; i++) {
        furi_string_push_back(current->output, data[i]);
        if(data[i] == '\n') furi_thread_stdout_flush();
    }
    return size;
}

void furi_thread_get_stdin_callback(FuriThreadStdinReadCallback* cb, void** context) {
    *cb = current->in;
    *context = current->in_ctx;
}

void furi_thread_set_stdin_callback(FuriThreadStdinReadCallback cb, void* context) {
    current->in = cb;
    current->in_ctx = context;
}

size_t furi_thread_stdin_read(char* data, size_t size, FuriWait timeout) {
    size_t prefix = MIN(size, furi_string_size(current->unread));
    memcpy(data, furi_string_get_cstr(current->unread), prefix);
    furi_string_right(current->unread, prefix);
    if(prefix == size || !current->in) return prefix;
    return prefix + current->in(data + prefix, size - prefix, timeout, current->in_ctx);
}

void furi_thread_stdin_unread(char* data, size_t size) {
    FuriString* buf = furi_string_alloc();
    // The caller can pass a single byte. m-string's set_strn calls strlen.
    for(size_t i = 0; i < size; i++)
        furi_string_push_back(buf, data[i]);
    furi_string_cat(buf, current->unread);
    furi_string_free(current->unread);
    current->unread = buf;
}
