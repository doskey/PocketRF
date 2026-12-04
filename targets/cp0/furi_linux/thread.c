/* Native runtime for the Furi core prototype. One schedulable pthread per
 * Furi thread, plus the ordinary Furi background reaper. No periodic tick. */
#include "wait.h"
#include "notify/task.h"
#include <core/event_loop_thread_flag_interface.h>
#include <core/memmgr_heap.h>
#include <core/thread_list.h>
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
    FuriThread* next_active;
    _Atomic FuriThreadState state;
    _Atomic FuriThreadPriority priority;
    size_t stack_size;
    char* name;
    char* appid;
    bool service;
    bool heap_trace;
    bool completing;
    bool free_on_return;
    _Atomic bool suspended;
    FuriThreadStateCallback on_state;
    void* state_ctx;
    FuriThreadCallback callback;
    void* context;
    int32_t result;
    pthread_mutex_t signal_mutex;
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
static _Thread_local FuriThread* completing;
static _Atomic bool started;
static LinuxWait lifecycle;
static FuriThread* finished;
static FuriThread* active;
static uint64_t epoch;
static pthread_mutex_t critical = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
static _Thread_local bool kernel_locked;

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

/* Serialize cooperating critical sections. SCHED_OTHER cannot freeze
 * unrelated threads. Preserve Furi's previous-state/restore convention. */
int32_t furi_kernel_lock(void) {
    if(!started) return FuriStatusError;
    if(kernel_locked) return 1;
    pthread_mutex_lock(&critical);
    kernel_locked = true;
    return 0;
}

int32_t furi_kernel_unlock(void) {
    if(!started) return FuriStatusError;
    if(!kernel_locked) return 0;
    kernel_locked = false;
    pthread_mutex_unlock(&critical);
    return 1;
}

int32_t furi_kernel_restore_lock(int32_t lock) {
    if(!started || (lock != 0 && lock != 1)) return FuriStatusError;
    if(lock) furi_kernel_lock();
    else furi_kernel_unlock();
    return lock;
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

const char* furi_thread_get_appid(FuriThreadId id) {
    return id ? ((FuriThread*)id)->appid : "system";
}

void furi_thread_set_appid(FuriThread* t, const char* appid) {
    furi_check(t->state == FuriThreadStateStopped);
    char* copy = appid ? strdup(appid) : NULL;
    free(t->appid);
    t->appid = copy;
}

FuriThread* furi_thread_alloc(void) {
    FuriThread* t = calloc(1, sizeof(*t));
    wait_init(&t->wait);
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    furi_check(!pthread_mutex_init(&t->signal_mutex, &attr));
    pthread_mutexattr_destroy(&attr);
    const char* parent = current ? current->appid : NULL;
    furi_thread_set_appid(t, parent ? parent : (started ? "unknown" : "driver"));
    t->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    furi_check(t->wake_fd >= 0);
    t->unread = furi_string_alloc();
    t->output = furi_string_alloc();
    t->priority = FuriThreadPriorityNormal;
    return t;
}

FuriThread*
    furi_thread_alloc_service(const char* name, uint32_t stack, FuriThreadCallback fn, void* arg) {
    FuriThread* t = furi_thread_alloc_ex(name, stack, fn, arg);
    t->service = true;
    return t;
}

void furi_thread_set_state_callback(FuriThread* t, FuriThreadStateCallback cb) {
    furi_check(t->state == FuriThreadStateStopped);
    t->on_state = cb;
}

void furi_thread_set_state_context(FuriThread* t, void* context) {
    furi_check(t->state == FuriThreadStateStopped);
    t->state_ctx = context;
}

static void change_state(FuriThread* t, FuriThreadState state) {
    t->state = state;
    if(t->on_state) t->on_state(t, state, t->state_ctx);
}

void furi_thread_enable_heap_trace(FuriThread* t) {
    furi_check(t->state == FuriThreadStateStopped);
    t->heap_trace = true;
}

void furi_thread_disable_heap_trace(FuriThread* t) {
    furi_check(t->state == FuriThreadStateStopped);
    t->heap_trace = false;
}

size_t furi_thread_get_heap_size(FuriThread* t) {
    furi_check(t->heap_trace);
    return memmgr_heap_get_thread_memory(t);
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
    furi_check(priority <= FuriThreadPriorityIsr);
    t->priority = priority;
}

FuriThreadPriority furi_thread_get_priority(FuriThread* t) {
    return t->priority;
}
void furi_thread_set_current_priority(FuriThreadPriority priority) {
    furi_thread_set_priority(current, priority);
}
FuriThreadPriority furi_thread_get_current_priority(void) {
    return current->priority;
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
    t->next_active = active;
    active = t;
    pthread_mutex_unlock(&lifecycle.mutex);
    if(t->name) {
        char label[16] = {0};
        memcpy(label, t->name, strnlen(t->name, sizeof(label) - 1));
        pthread_setname_np(pthread_self(), label);
    }
    change_state(t, FuriThreadStateRunning);
    t->result = t->callback(t->context);
    furi_check(!t->service, "Service threads MUST NOT return");
    furi_thread_stdout_flush();
    change_state(t, FuriThreadStateStopping);
    pthread_mutex_lock(&lifecycle.mutex);
    FuriThread** link = &active;
    while(*link != t)
        link = &(*link)->next_active;
    *link = t->next_active;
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
    change_state(t, FuriThreadStateStarting);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    furi_check(pthread_attr_setstacksize(&attr, MAX(t->stack_size, (size_t)256 * 1024)) == 0);
    // Publish tid before the worker can finish and wake the reaper.
    pthread_mutex_lock(&lifecycle.mutex);
    furi_check(pthread_create(&t->tid, &attr, run_thread, t) == 0);
    pthread_mutex_unlock(&lifecycle.mutex);
    pthread_attr_destroy(&attr);
}

/* Stopped callbacks can send a message to the loader, or free the thread
 * themselves. Run them unlocked and keep joiners waiting until they finish. */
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
        t->completing = true;
        pthread_mutex_unlock(&t->wait.mutex);
        completing = t;
        change_state(t, FuriThreadStateStopped);
        completing = NULL;
        pthread_mutex_lock(&t->wait.mutex);
        bool release = t->free_on_return;
        t->completing = false;
        pthread_cond_broadcast(&t->wait.changed);
        pthread_mutex_unlock(&t->wait.mutex);
        if(release) furi_thread_free(t);
    }
}

bool furi_thread_join(FuriThread* t) {
    furi_check(t && t != current && !t->service);
    if(t == completing) return true;
    pthread_mutex_lock(&t->wait.mutex);
    while(t->state != FuriThreadStateStopped || t->completing)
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
    if(t == completing) {
        t->free_on_return = true;
        return;
    }
    furi_thread_join(t);
    close(t->wake_fd);
    wait_destroy(&t->wait);
    pthread_mutex_destroy(&t->signal_mutex);
    furi_string_free(t->unread);
    furi_string_free(t->output);
    free(t->name);
    free(t->appid);
    free(t);
}

void furi_thread_yield(void) {
    sched_yield();
}

/* Removal waits for in-flight calls before the owner disposes of context.
 * Keep this mutex separate from the notification mutex used by stop(). */
void furi_thread_set_signal_callback(FuriThread* t, FuriThreadSignalCallback cb, void* context) {
    furi_check(t == current || t->state == FuriThreadStateStopped);
    pthread_mutex_lock(&t->signal_mutex);
    t->signal = cb;
    t->signal_ctx = context;
    pthread_mutex_unlock(&t->signal_mutex);
}

FuriThreadSignalCallback furi_thread_get_signal_callback(const FuriThread* t) {
    pthread_mutex_t* m = &((FuriThread*)t)->signal_mutex;
    pthread_mutex_lock(m);
    FuriThreadSignalCallback cb = t->signal;
    pthread_mutex_unlock(m);
    return cb;
}

bool furi_thread_signal(const FuriThread* t, uint32_t signal, void* arg) {
    pthread_mutex_t* m = &((FuriThread*)t)->signal_mutex;
    pthread_mutex_lock(m);
    bool handled = t->signal && t->signal(signal, arg, t->signal_ctx);
    pthread_mutex_unlock(m);
    return handled;
}

void furi_thread_suspend(FuriThreadId id) {
    furi_check(current && id == current, "Only self-suspend is supported");
    pthread_mutex_lock(&current->wait.mutex);
    current->suspended = true;
    while(current->suspended)
        wait_again(&current->wait, UINT64_MAX);
    pthread_mutex_unlock(&current->wait.mutex);
}

void furi_thread_resume(FuriThreadId id) {
    FuriThread* t = id;
    pthread_mutex_lock(&t->wait.mutex);
    t->suspended = false;
    pthread_cond_broadcast(&t->wait.changed);
    pthread_mutex_unlock(&t->wait.mutex);
}

bool furi_thread_is_suspended(FuriThreadId id) {
    return ((FuriThread*)id)->suspended;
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

/* The CLI can inspect the list after a thread exits. Own the strings in
 * the snapshot rather than pointing at thread storage freed by the loader. */
struct FuriThreadList {
    FuriThreadListItem** items;
    size_t count;
    uint32_t wall_us;
};

FuriThreadList* furi_thread_list_alloc(void) {
    return calloc(1, sizeof(FuriThreadList));
}

void furi_thread_list_free(FuriThreadList* list) {
    for(size_t i = 0; i < list->count; ++i) {
        FuriThreadListItem* item = list->items[i];
        free((void*)item->app_id);
        free((void*)item->name);
        free(item);
    }
    free(list->items);
    free(list);
}

size_t furi_thread_list_size(FuriThreadList* list) {
    return list->count;
}

FuriThreadListItem* furi_thread_list_get_at(FuriThreadList* list, size_t index) {
    furi_check(index < list->count);
    return list->items[index];
}

static FuriThreadListItem* lookup(FuriThreadList* list, FuriThread* t) {
    for(size_t i = 0; i < list->count; ++i) {
        if(list->items[i]->thread == t) return list->items[i];
    }
    return NULL;
}

FuriThreadListItem* furi_thread_list_get_or_insert(FuriThreadList* list, FuriThread* t) {
    FuriThreadListItem* item = lookup(list, t);
    if(item) return item;
    list->items = realloc(list->items, sizeof(*list->items) * (list->count + 1));
    furi_check(list->items);
    item = calloc(1, sizeof(*item));
    item->thread = t;
    list->items[list->count++] = item;
    return item;
}

float furi_thread_list_get_isr_time(FuriThreadList* list) {
    return 0; // No MCU interrupts.
}

bool furi_thread_enumerate(FuriThreadList* list) {
    FuriThreadList* snapshot = furi_thread_list_alloc();
    pthread_mutex_lock(&lifecycle.mutex);
    snapshot->wall_us = linux_now_ns() / 1000;
    uint32_t elapsed = snapshot->wall_us - list->wall_us;
    for(FuriThread* t = active; t; t = t->next_active) {
        FuriThreadListItem* item = furi_thread_list_get_or_insert(snapshot, t);
        item->name = strdup(t->name ? t->name : "");
        item->app_id = strdup(t->appid ? t->appid : "");
        item->state = t->suspended ? "Suspended" : "Running";
        item->priority = t->priority;
        item->stack_size = MAX(t->stack_size, (size_t)256 * 1024);
        item->heap = memmgr_heap_get_thread_memory(t);
        item->tick = furi_get_tick();

        clockid_t clock;
        struct timespec cpu;
        if(!pthread_getcpuclockid(t->tid, &clock) && !clock_gettime(clock, &cpu)) {
            item->counter_current = cpu.tv_sec * 1000000ULL + cpu.tv_nsec / 1000;
            FuriThreadListItem* prev = lookup(list, t);
            if(prev && elapsed && prev->counter_current <= item->counter_current) {
                item->counter_previous = prev->counter_current;
                item->cpu = 100.0f * (item->counter_current - item->counter_previous) / elapsed;
            }
        }
    }
    pthread_mutex_unlock(&lifecycle.mutex);
    FuriThreadList old = *list;
    *list = *snapshot;
    *snapshot = old;
    furi_thread_list_free(snapshot);
    return true;
}
