/* Each end of the FIFO serializes only its own callers. Publishing seq
 * both hands a slot to the reader and, on get, returns it to the writer. */
#include "wait.h"
#include <core/event_loop_link_i.h>
#include <sched.h>
#include <stdatomic.h>
#include <string.h>

typedef struct {
    LinuxWait wait;
    uint64_t last_park;
    uint32_t index; // wraps at capacity, independently of seq
    _Atomic uint32_t seq;
} QueueEnd;

struct FuriMessageQueue {
    FuriEventLoopLink link;
    uint32_t capacity, width, spin_ns;
    atomic_bool observed;
    atomic_uint sleepers[2];
    // Separate frequently written fields even on CPUs with 128-byte cache lines.
    _Alignas(128) QueueEnd reader;
    _Alignas(128) QueueEnd writer;
    uint8_t data[];
};

FuriMessageQueue* furi_message_queue_alloc(uint32_t n, uint32_t size) {
    furi_check(n && size && n <= (SIZE_MAX - sizeof(FuriMessageQueue)) / size);
    void* mem;
    size_t bytes = sizeof(FuriMessageQueue) + (size_t)n * size;
    furi_check(posix_memalign(&mem, _Alignof(FuriMessageQueue), bytes) == 0);
    FuriMessageQueue* q = mem;
    memset(q, 0, sizeof(*q));
    q->capacity = n;
    q->width = size;
    cpu_set_t cpus;
    if(CP0_QUEUE_SPIN_US && sched_getaffinity(0, sizeof(cpus), &cpus) == 0 &&
       CPU_COUNT(&cpus) > 1)
        q->spin_ns = CP0_QUEUE_SPIN_US * 1000;
    atomic_init(&q->reader.seq, 0);
    atomic_init(&q->writer.seq, 0);
    atomic_init(&q->observed, false);
    atomic_init(&q->sleepers[0], 0);
    atomic_init(&q->sleepers[1], 0);
    wait_init(&q->reader.wait);
    wait_init(&q->writer.wait);
    return q;
}

void furi_message_queue_free(FuriMessageQueue* q) {
    furi_check(!q->link.item_in && !q->link.item_out);
    wait_destroy(&q->reader.wait);
    wait_destroy(&q->writer.wait);
    free(q);
}

/* The caller holds its end's mutex. The unsigned distance between the
 * sequences is bounded by capacity, including across uint32_t rollover. */
static bool blocked(FuriMessageQueue* q, bool put) {
    return atomic_load(&q->writer.seq) - atomic_load(&q->reader.seq) ==
           (put ? q->capacity : 0);
}

static inline bool poll_peer(QueueEnd* peer, uint32_t busy) {
    for(unsigned i = 0; i < 64; ++i) {
        if(atomic_load(&peer->seq) != busy) return true;
    }
    return false;
}

static inline bool wait_ready(FuriMessageQueue* q, bool put, uint32_t timeout, uint64_t until) {
    if(!timeout) return false;
    QueueEnd* end = put ? &q->writer : &q->reader;
    QueueEnd* peer = put ? &q->reader : &q->writer;
    // Skip spinning if another caller already contends for this end.
    if(!until && q->spin_ns && !atomic_load(&q->sleepers[put])) {
        uint32_t busy = atomic_load_explicit(&end->seq, memory_order_relaxed) -
                        (put ? q->capacity : 0);
        // Try a short handoff before reading the clock on an active queue.
        if(!end->last_park && poll_peer(peer, busy)) return true;
        uint64_t now = linux_now_ns();
        until = timeout == FuriWaitForever ? UINT64_MAX : now + timeout * 1000000ULL;
        // Back off if successive waits are a tick or more apart. The
        // next pair of closely spaced waits enables spinning again.
        if(!end->last_park || now - end->last_park < 1000000) {
            do {
                if(poll_peer(peer, busy)) {
                    end->last_park = 0;
                    return true;
                }
            } while(linux_now_ns() < now + q->spin_ns);
        }
        end->last_park = now;
    }
    if(!until) until = linux_deadline(timeout);

    /* Register, then recheck. With seq_cst operations either we see the
     * peer's publication or it sees a sleeper and takes our mutex to signal.
     * A condition wait releases the mutex, so both sequences may change. */
    atomic_fetch_add(&q->sleepers[put], 1);
    bool ready = true;
    while(blocked(q, put)) {
        if(!wait_again(&end->wait, until)) {
            ready = !blocked(q, put);
            break;
        }
    }
    atomic_fetch_sub(&q->sleepers[put], 1);
    return ready;
}

static inline FuriStatus transfer(
    FuriMessageQueue* q, const void* src, void* dst, bool put, uint32_t timeout) {
    QueueEnd* end = put ? &q->writer : &q->reader;
    QueueEnd* peer = put ? &q->reader : &q->writer;
    uint64_t until = 0;
    // Avoid reading the clock for ready operations, but count time lost
    // to mutex contention against the same deadline as condition waits.
    if(pthread_mutex_trylock(&end->wait.mutex) != 0) {
        until = linux_deadline(timeout);
        pthread_mutex_lock(&end->wait.mutex);
    }
    if(blocked(q, put) && !wait_ready(q, put, timeout, until)) {
        pthread_mutex_unlock(&end->wait.mutex);
        return timeout ? FuriStatusErrorTimeout : FuriStatusErrorResource;
    }
    uint8_t* slot = q->data + (size_t)end->index * q->width;
    if(put) memcpy(slot, src, q->width);
    else memcpy(dst, slot, q->width);
    if(++end->index == q->capacity) end->index = 0;
    atomic_store(&end->seq, atomic_load_explicit(&end->seq, memory_order_relaxed) + 1);
    pthread_mutex_unlock(&end->wait.mutex);

    // Never hold either queue lock while notifying the event loop.
    if(atomic_load(&q->sleepers[!put])) {
        pthread_mutex_lock(&peer->wait.mutex);
        pthread_cond_signal(&peer->wait.changed);
        pthread_mutex_unlock(&peer->wait.mutex);
    }
    if(atomic_load(&q->observed))
        furi_event_loop_link_notify(&q->link, put ? FuriEventLoopEventIn : FuriEventLoopEventOut);
    return FuriStatusOk;
}

FuriStatus furi_message_queue_put(FuriMessageQueue* q, const void* msg, uint32_t timeout) {
    return transfer(q, msg, NULL, true, timeout);
}

FuriStatus furi_message_queue_get(FuriMessageQueue* q, void* msg, uint32_t timeout) {
    return transfer(q, NULL, msg, false, timeout);
}

uint32_t furi_message_queue_get_count(FuriMessageQueue* q) {
    pthread_mutex_lock(&q->reader.wait.mutex);
    uint32_t n = atomic_load(&q->writer.seq) - atomic_load(&q->reader.seq);
    pthread_mutex_unlock(&q->reader.wait.mutex);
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
    pthread_mutex_lock(&q->reader.wait.mutex);
    pthread_mutex_lock(&q->writer.wait.mutex);
    q->reader.index = q->writer.index;
    atomic_store(&q->reader.seq, atomic_load(&q->writer.seq));
    pthread_cond_broadcast(&q->writer.wait.changed);
    pthread_mutex_unlock(&q->writer.wait.mutex);
    pthread_mutex_unlock(&q->reader.wait.mutex);
    if(atomic_load(&q->observed)) furi_event_loop_link_notify(&q->link, FuriEventLoopEventOut);
    return FuriStatusOk;
}

/* Subscription sets this before the initial level check. It remains set
 * after unsubscribe so we never inspect mutable link pointers unlocked. */
static FuriEventLoopLink* queue_link(void* ptr) {
    FuriMessageQueue* q = ptr;
    atomic_store(&q->observed, true);
    return &q->link;
}

static bool queue_level(void* ptr, FuriEventLoopEvent e) {
    return (e & FuriEventLoopEventIn) ? furi_message_queue_get_count(ptr) :
                                        furi_message_queue_get_space(ptr);
}

const FuriEventLoopContract furi_message_queue_event_loop_contract = {queue_link, queue_level};
