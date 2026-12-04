/* Prototype timer service. A single Furi thread serializes callbacks.
 * Start/stop update the schedule synchronously. A FIFO barrier lets free
 * wait for in-flight callbacks without holding the schedule lock. */
#include "wait.h"

struct FuriTimer {
    FuriTimer* next;
    FuriTimerCallback callback;
    void* context;
    bool periodic;
    bool closing;
    uint64_t deadline;
    uint32_t period;
    uint32_t expire_tick;
};

typedef struct Work {
    struct Work* next;
    FuriTimerPendigCallback callback;
    void* context;
    uint32_t arg;
    uint64_t ticket;
} Work;

static pthread_once_t once = PTHREAD_ONCE_INIT;
static LinuxWait service;
static FuriThread* worker;
static FuriTimer* timers;
static Work* head;
static Work* tail;
static uint64_t issued, completed;

static int32_t timer_thread(void* arg) {
    pthread_mutex_lock(&service.mutex);
    for(;;) {
        if(head) {
            Work* work = head;
            head = work->next;
            if(!head) tail = NULL;
            pthread_mutex_unlock(&service.mutex);
            if(work->callback) work->callback(work->context, work->arg);
            pthread_mutex_lock(&service.mutex);
            completed = work->ticket;
            free(work);
            pthread_cond_broadcast(&service.changed);
            continue;
        }
        FuriTimer* due = NULL;
        for(FuriTimer* t = timers; t; t = t->next) {
            if(t->deadline && (!due || t->deadline < due->deadline)) due = t;
        }
        uint64_t now = linux_now_ns();
        if(!due || due->deadline > now) {
            wait_again(&service, due ? due->deadline : UINT64_MAX);
            continue;
        }
        if(due->periodic) {
            // Coalesce missed periods without moving the phase of the timer.
            uint64_t step = due->period * 1000000ULL;
            uint64_t periods = (now - due->deadline) / step + 1;
            due->deadline += periods * step;
            due->expire_tick += periods * due->period;
        } else {
            due->deadline = 0;
        }
        pthread_mutex_unlock(&service.mutex);
        due->callback(due->context);
        pthread_mutex_lock(&service.mutex);
    }
    return 0;
}

static void init_service(void) {
    wait_init(&service);
    worker = furi_thread_alloc_ex("TimersSrv", 4096, timer_thread, NULL);
    furi_thread_set_priority(worker, FuriThreadPriorityLow);
    furi_thread_start(worker);
}

void furi_timer_set_thread_priority(FuriTimerThreadPriority priority) {
    pthread_once(&once, init_service);
    furi_thread_set_priority(
        worker,
        priority == FuriTimerThreadPriorityElevated ? FuriThreadPriorityNormal :
                                                      FuriThreadPriorityLow);
}

FuriTimer* furi_timer_alloc(FuriTimerCallback cb, FuriTimerType type, void* context) {
    furi_check(cb && (type == FuriTimerTypeOnce || type == FuriTimerTypePeriodic));
    pthread_once(&once, init_service);
    FuriTimer* t = calloc(1, sizeof(*t));
    t->callback = cb;
    t->context = context;
    t->periodic = type == FuriTimerTypePeriodic;
    pthread_mutex_lock(&service.mutex);
    t->next = timers;
    timers = t;
    pthread_mutex_unlock(&service.mutex);
    return t;
}

FuriStatus furi_timer_start(FuriTimer* t, uint32_t ticks) {
    furi_check(t && ticks && ticks != FuriWaitForever);
    pthread_mutex_lock(&service.mutex);
    if(t->closing) {
        pthread_mutex_unlock(&service.mutex);
        return FuriStatusErrorResource;
    }
    t->period = ticks;
    t->expire_tick = furi_get_tick() + ticks;
    t->deadline = linux_deadline(ticks);
    pthread_cond_broadcast(&service.changed);
    pthread_mutex_unlock(&service.mutex);
    return FuriStatusOk;
}

FuriStatus furi_timer_restart(FuriTimer* t, uint32_t ticks) {
    return furi_timer_start(t, ticks);
}

FuriStatus furi_timer_stop(FuriTimer* t) {
    pthread_mutex_lock(&service.mutex);
    t->deadline = 0;
    pthread_cond_broadcast(&service.changed);
    pthread_mutex_unlock(&service.mutex);
    return FuriStatusOk;
}

uint32_t furi_timer_is_running(FuriTimer* t) {
    pthread_mutex_lock(&service.mutex);
    bool active = t->deadline != 0;
    pthread_mutex_unlock(&service.mutex);
    return active;
}

uint32_t furi_timer_get_expire_time(FuriTimer* t) {
    pthread_mutex_lock(&service.mutex);
    uint32_t tick = t->expire_tick;
    pthread_mutex_unlock(&service.mutex);
    return tick;
}

static uint64_t enqueue(FuriTimerPendigCallback cb, void* ctx, uint32_t arg) {
    Work* work = calloc(1, sizeof(*work));
    work->callback = cb;
    work->context = ctx;
    work->arg = arg;
    work->ticket = ++issued;
    if(tail)
        tail->next = work;
    else
        head = work;
    tail = work;
    pthread_cond_broadcast(&service.changed);
    return work->ticket;
}

void furi_timer_pending_callback(FuriTimerPendigCallback cb, void* ctx, uint32_t arg) {
    furi_check(cb);
    pthread_once(&once, init_service);
    pthread_mutex_lock(&service.mutex);
    enqueue(cb, ctx, arg);
    pthread_mutex_unlock(&service.mutex);
}

void furi_timer_flush(void) {
    pthread_once(&once, init_service);
    furi_check(furi_kernel_is_running() && furi_thread_get_current() != worker);
    pthread_mutex_lock(&service.mutex);
    uint64_t target = enqueue(NULL, NULL, 0);
    while(completed < target)
        wait_again(&service, UINT64_MAX);
    pthread_mutex_unlock(&service.mutex);
}

void furi_timer_free(FuriTimer* t) {
    pthread_mutex_lock(&service.mutex);
    FuriTimer** p = &timers;
    while(*p && *p != t)
        p = &(*p)->next;
    furi_check(*p && !t->closing);
    t->closing = true;
    t->deadline = 0;
    *p = t->next;
    pthread_mutex_unlock(&service.mutex);
    furi_timer_flush();
    free(t);
}
