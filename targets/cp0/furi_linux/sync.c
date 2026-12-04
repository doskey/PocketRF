/* All observable primitives have Object as their first member. The event
 * loop takes the subscription lock before querying a level: never notify
 * while holding the object's lock. Owners must join users before destruction. */
#include "wait.h"
#include <core/event_loop_link_i.h>
#include <string.h>

typedef struct {
    FuriEventLoopLink link;
    LinuxWait wait;
} Object;

static void* object_alloc(size_t size) {
    Object* obj = calloc(1, size);
    wait_init(&obj->wait);
    return obj;
}

static void object_free(void* ptr) {
    Object* obj = ptr;
    furi_check(!obj->link.item_in && !obj->link.item_out);
    wait_destroy(&obj->wait);
    free(obj);
}

static FuriEventLoopLink* get_link(void* ptr) {
    return &((Object*)ptr)->link;
}

static void lock(Object* obj) {
    pthread_mutex_lock(&obj->wait.mutex);
}
static void unlock(Object* obj) {
    pthread_mutex_unlock(&obj->wait.mutex);
}

static void changed(Object* obj, FuriEventLoopEvent event) {
    pthread_cond_broadcast(&obj->wait.changed);
    unlock(obj);
    furi_event_loop_link_notify(&obj->link, event);
}

static FuriStatus expired(Object* obj, uint32_t timeout) {
    unlock(obj);
    return timeout ? FuriStatusErrorTimeout : FuriStatusErrorResource;
}

struct FuriMutex {
    Object obj;
    pthread_t owner;
    FuriThreadId id;
    unsigned depth;
    bool recursive;
};

FuriMutex* furi_mutex_alloc(FuriMutexType type) {
    furi_check(type == FuriMutexTypeNormal || type == FuriMutexTypeRecursive);
    FuriMutex* m = object_alloc(sizeof(*m));
    m->recursive = type == FuriMutexTypeRecursive;
    return m;
}

void furi_mutex_free(FuriMutex* m) {
    furi_check(m->depth == 0);
    object_free(m);
}

FuriStatus furi_mutex_acquire(FuriMutex* m, uint32_t timeout) {
    uint64_t until = linux_deadline(timeout);
    lock(&m->obj);
    while(m->depth && !(m->recursive && pthread_equal(m->owner, pthread_self()))) {
        if(!wait_again(&m->obj.wait, until)) return expired(&m->obj, timeout);
    }
    m->owner = pthread_self();
    m->id = furi_thread_get_current_id();
    m->depth++;
    unlock(&m->obj);
    furi_event_loop_link_notify(&m->obj.link, FuriEventLoopEventOut);
    return FuriStatusOk;
}

FuriStatus furi_mutex_release(FuriMutex* m) {
    lock(&m->obj);
    if(!m->depth || !pthread_equal(m->owner, pthread_self())) return expired(&m->obj, 0);
    if(--m->depth == 0) m->id = NULL;
    changed(&m->obj, FuriEventLoopEventIn);
    return FuriStatusOk;
}

FuriThreadId furi_mutex_get_owner(FuriMutex* m) {
    lock(&m->obj);
    FuriThreadId id = m->id;
    unlock(&m->obj);
    return id;
}

static bool mutex_level(void* ptr, FuriEventLoopEvent e) {
    FuriMutex* m = ptr;
    lock(&m->obj);
    bool ready = !m->depth;
    unlock(&m->obj);
    return ready;
}

const FuriEventLoopContract furi_mutex_event_loop_contract = {get_link, mutex_level};

struct FuriSemaphore {
    Object obj;
    uint32_t max, count;
};

FuriSemaphore* furi_semaphore_alloc(uint32_t max, uint32_t initial) {
    furi_check(max && initial <= max);
    FuriSemaphore* s = object_alloc(sizeof(*s));
    s->max = max;
    s->count = initial;
    return s;
}

void furi_semaphore_free(FuriSemaphore* s) {
    object_free(s);
}

FuriStatus furi_semaphore_acquire(FuriSemaphore* s, uint32_t timeout) {
    uint64_t until = linux_deadline(timeout);
    lock(&s->obj);
    while(!s->count) {
        if(!wait_again(&s->obj.wait, until)) return expired(&s->obj, timeout);
    }
    --s->count;
    changed(&s->obj, FuriEventLoopEventOut);
    return FuriStatusOk;
}

FuriStatus furi_semaphore_release(FuriSemaphore* s) {
    lock(&s->obj);
    if(s->count == s->max) return expired(&s->obj, 0);
    ++s->count;
    changed(&s->obj, FuriEventLoopEventIn);
    return FuriStatusOk;
}

uint32_t furi_semaphore_get_count(FuriSemaphore* s) {
    lock(&s->obj);
    uint32_t count = s->count;
    unlock(&s->obj);
    return count;
}

uint32_t furi_semaphore_get_space(FuriSemaphore* s) {
    return s->max - furi_semaphore_get_count(s);
}

static bool semaphore_level(void* ptr, FuriEventLoopEvent e) {
    return (e & FuriEventLoopEventIn) ? furi_semaphore_get_count(ptr) :
                                        furi_semaphore_get_space(ptr);
}

const FuriEventLoopContract furi_semaphore_event_loop_contract = {get_link, semaphore_level};

struct FuriMessageQueue {
    Object obj;
    uint32_t capacity, width, head, count;
    uint8_t data[];
};

FuriMessageQueue* furi_message_queue_alloc(uint32_t n, uint32_t size) {
    furi_check(n && size && n <= (SIZE_MAX - sizeof(FuriMessageQueue)) / size);
    FuriMessageQueue* q = object_alloc(sizeof(*q) + (size_t)n * size);
    q->capacity = n;
    q->width = size;
    return q;
}

void furi_message_queue_free(FuriMessageQueue* q) {
    object_free(q);
}

FuriStatus furi_message_queue_put(FuriMessageQueue* q, const void* msg, uint32_t timeout) {
    uint64_t until = linux_deadline(timeout);
    lock(&q->obj);
    while(q->count == q->capacity) {
        if(!wait_again(&q->obj.wait, until)) return expired(&q->obj, timeout);
    }
    size_t pos = ((size_t)q->head + q->count) % q->capacity;
    memcpy(q->data + pos * q->width, msg, q->width);
    ++q->count;
    changed(&q->obj, FuriEventLoopEventIn);
    return FuriStatusOk;
}

FuriStatus furi_message_queue_get(FuriMessageQueue* q, void* msg, uint32_t timeout) {
    uint64_t until = linux_deadline(timeout);
    lock(&q->obj);
    while(!q->count) {
        if(!wait_again(&q->obj.wait, until)) return expired(&q->obj, timeout);
    }
    memcpy(msg, q->data + (size_t)q->head * q->width, q->width);
    q->head = (q->head + 1) % q->capacity;
    --q->count;
    changed(&q->obj, FuriEventLoopEventOut);
    return FuriStatusOk;
}

uint32_t furi_message_queue_get_count(FuriMessageQueue* q) {
    lock(&q->obj);
    uint32_t n = q->count;
    unlock(&q->obj);
    return n;
}

uint32_t furi_message_queue_get_space(FuriMessageQueue* q) {
    return q->capacity - furi_message_queue_get_count(q);
}

uint32_t furi_message_queue_get_capacity(FuriMessageQueue* q) {
    return q->capacity;
}
uint32_t furi_message_queue_get_message_size(FuriMessageQueue* q) {
    return q->width;
}

FuriStatus furi_message_queue_reset(FuriMessageQueue* q) {
    lock(&q->obj);
    q->count = q->head = 0;
    changed(&q->obj, FuriEventLoopEventOut);
    return FuriStatusOk;
}

static bool queue_level(void* ptr, FuriEventLoopEvent e) {
    return (e & FuriEventLoopEventIn) ? furi_message_queue_get_count(ptr) :
                                        furi_message_queue_get_space(ptr);
}

const FuriEventLoopContract furi_message_queue_event_loop_contract = {get_link, queue_level};

struct FuriStreamBuffer {
    Object obj;
    size_t capacity, trigger, head, count, waiting;
    uint8_t data[];
};

FuriStreamBuffer* furi_stream_buffer_alloc(size_t size, size_t trigger) {
    furi_check(size && size <= SIZE_MAX - sizeof(FuriStreamBuffer) && trigger <= size);
    FuriStreamBuffer* b = object_alloc(sizeof(*b) + size);
    b->capacity = size;
    b->trigger = trigger ? trigger : 1;
    return b;
}

void furi_stream_buffer_free(FuriStreamBuffer* b) {
    object_free(b);
}

bool furi_stream_set_trigger_level(FuriStreamBuffer* b, size_t trigger) {
    if(trigger > b->capacity) return false;
    lock(&b->obj);
    b->trigger = trigger ? trigger : 1;
    unlock(&b->obj);
    return true;
}

size_t furi_stream_get_trigger_level(FuriStreamBuffer* b) {
    lock(&b->obj);
    size_t n = b->trigger;
    unlock(&b->obj);
    return n;
}

size_t
    furi_stream_buffer_send(FuriStreamBuffer* b, const void* data, size_t len, uint32_t timeout) {
    if(!len) return 0;
    uint64_t until = linux_deadline(timeout);
    lock(&b->obj);
    size_t want = MIN(len, b->capacity);
    ++b->waiting;
    while(b->capacity - b->count < want && wait_again(&b->obj.wait, until)) {
    }
    --b->waiting;
    size_t n = MIN(want, b->capacity - b->count);
    size_t start = (b->head + b->count) % b->capacity;
    size_t first = MIN(n, b->capacity - start);
    memcpy(b->data + start, data, first);
    memcpy(b->data, (const uint8_t*)data + first, n - first);
    b->count += n;
    if(n && b->count >= b->trigger)
        changed(&b->obj, FuriEventLoopEventIn);
    else
        unlock(&b->obj);
    return n;
}

size_t furi_stream_buffer_receive(FuriStreamBuffer* b, void* data, size_t len, uint32_t timeout) {
    if(!len) return 0;
    uint64_t until = linux_deadline(timeout);
    lock(&b->obj);
    /* A waiting reader wakes at the trigger or its deadline. An immediate
     * read can take any available bytes, even below the trigger. */
    if(!b->count) {
        ++b->waiting;
        while(b->count < b->trigger && wait_again(&b->obj.wait, until)) {
        }
        --b->waiting;
    }
    size_t n = MIN(len, b->count);
    size_t first = MIN(n, b->capacity - b->head);
    memcpy(data, b->data + b->head, first);
    memcpy((uint8_t*)data + first, b->data, n - first);
    b->head = (b->head + n) % b->capacity;
    b->count -= n;
    if(n)
        changed(&b->obj, FuriEventLoopEventOut);
    else
        unlock(&b->obj);
    return n;
}

size_t furi_stream_buffer_bytes_available(FuriStreamBuffer* b) {
    lock(&b->obj);
    size_t n = b->count;
    unlock(&b->obj);
    return n;
}

size_t furi_stream_buffer_spaces_available(FuriStreamBuffer* b) {
    return b->capacity - furi_stream_buffer_bytes_available(b);
}

bool furi_stream_buffer_is_empty(FuriStreamBuffer* b) {
    return furi_stream_buffer_bytes_available(b) == 0;
}

bool furi_stream_buffer_is_full(FuriStreamBuffer* b) {
    return furi_stream_buffer_spaces_available(b) == 0;
}

FuriStatus furi_stream_buffer_reset(FuriStreamBuffer* b) {
    lock(&b->obj);
    if(b->waiting) return expired(&b->obj, 0);
    b->head = b->count = 0;
    changed(&b->obj, FuriEventLoopEventOut);
    return FuriStatusOk;
}

static bool stream_level(void* ptr, FuriEventLoopEvent e) {
    return (e & FuriEventLoopEventIn) ? !furi_stream_buffer_is_empty(ptr) :
                                        !furi_stream_buffer_is_full(ptr);
}

const FuriEventLoopContract furi_stream_buffer_event_loop_contract = {get_link, stream_level};

/* A set must wake ALL matching waiters with the same snapshot, even if one
 * requests clear-on-exit. A plain cond_broadcast with competing readers
 * loses notifications. Nodes live on the waiting threads' stacks. */
#define FLAG_MASK 0xffffffu
typedef struct FlagWaiter {
    uint32_t mask, options, result;
    struct FlagWaiter* next;
} FlagWaiter;

struct FuriEventFlag {
    Object obj;
    uint32_t bits;
    FlagWaiter* waiters;
};

FuriEventFlag* furi_event_flag_alloc(void) {
    return object_alloc(sizeof(FuriEventFlag));
}
void furi_event_flag_free(FuriEventFlag* flag) {
    object_free(flag);
}

uint32_t furi_event_flag_set(FuriEventFlag* f, uint32_t bits) {
    furi_check(!(bits & ~FLAG_MASK));
    lock(&f->obj);
    f->bits |= bits;
    uint32_t clear = 0;
    for(FlagWaiter* w = f->waiters; w; w = w->next) {
        if(!w->result && flags_match(f->bits, w->mask, w->options)) {
            w->result = f->bits;
            if(!(w->options & FuriFlagNoClear)) clear |= w->mask;
        }
    }
    f->bits &= ~clear;
    uint32_t result = f->bits;
    pthread_cond_broadcast(&f->obj.wait.changed);
    unlock(&f->obj);
    if(result & bits) furi_event_loop_link_notify(&f->obj.link, FuriEventLoopEventIn);
    return result;
}

uint32_t furi_event_flag_clear(FuriEventFlag* f, uint32_t bits) {
    furi_check(!(bits & ~FLAG_MASK));
    lock(&f->obj);
    uint32_t result = f->bits;
    f->bits &= ~bits;
    unlock(&f->obj);
    if(result & bits) furi_event_loop_link_notify(&f->obj.link, FuriEventLoopEventOut);
    return result;
}

uint32_t furi_event_flag_get(FuriEventFlag* f) {
    lock(&f->obj);
    uint32_t bits = f->bits;
    unlock(&f->obj);
    return bits;
}

uint32_t
    furi_event_flag_wait(FuriEventFlag* f, uint32_t mask, uint32_t options, uint32_t timeout) {
    furi_check(mask && !(mask & ~FLAG_MASK));
    uint64_t until = linux_deadline(timeout);
    lock(&f->obj);
    uint32_t result;
    if(flags_match(f->bits, mask, options)) {
        result = f->bits;
        if(!(options & FuriFlagNoClear)) f->bits &= ~mask;
    } else {
        FlagWaiter waiter = {.mask = mask, .options = options, .next = f->waiters};
        f->waiters = &waiter;
        while(!waiter.result && wait_again(&f->obj.wait, until)) {
        }
        FlagWaiter** next = &f->waiters;
        while(*next != &waiter)
            next = &(*next)->next;
        *next = waiter.next;
        if(!waiter.result) return (uint32_t)expired(&f->obj, timeout);
        result = waiter.result;
    }
    unlock(&f->obj);
    furi_event_loop_link_notify(&f->obj.link, FuriEventLoopEventOut);
    return result;
}

static bool flag_level(void* ptr, FuriEventLoopEvent e) {
    uint32_t bits = furi_event_flag_get(ptr);
    return (e & FuriEventLoopEventIn) ? bits != 0 : bits != FLAG_MASK;
}

const FuriEventLoopContract furi_event_flag_event_loop_contract = {get_link, flag_level};
