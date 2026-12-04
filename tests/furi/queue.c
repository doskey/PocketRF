/* Linux-only contention tests. The shared official suite covers event-loop
 * delivery; here callers run concurrently without the Furi scheduler. */
#include <furi.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

static uint64_t now_ns(void) {
    struct timespec ts;
    furi_check(!clock_gettime(CLOCK_MONOTONIC, &ts));
    return ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static void fifo(void) {
    FuriMessageQueue* q = furi_message_queue_alloc(3, sizeof(unsigned));
    furi_check(furi_message_queue_get_capacity(q) == 3);
    furi_check(furi_message_queue_get_message_size(q) == sizeof(unsigned));
    unsigned msg = 0;
    for(unsigned i = 0; i < 200; ++i) {
        furi_check(furi_message_queue_put(q, &i, 0) == FuriStatusOk);
        if(i >= 2) {
            furi_check(furi_message_queue_get_space(q) == 0);
            furi_check(furi_message_queue_get(q, &msg, 0) == FuriStatusOk);
            furi_check(msg == i - 2);
        }
    }
    furi_check(furi_message_queue_get_count(q) == 2);
    furi_check(furi_message_queue_reset(q) == FuriStatusOk);
    furi_check(furi_message_queue_get(q, &msg, 0) == FuriStatusErrorResource);
    uint64_t start = now_ns();
    furi_check(furi_message_queue_get(q, &msg, 2) == FuriStatusErrorTimeout);
    furi_check(now_ns() - start >= 2000000);
    for(unsigned i = 0; i < 3; ++i)
        furi_check(furi_message_queue_put(q, &i, 0) == FuriStatusOk);
    furi_check(furi_message_queue_put(q, &msg, 0) == FuriStatusErrorResource);
    start = now_ns();
    furi_check(furi_message_queue_put(q, &msg, 2) == FuriStatusErrorTimeout);
    furi_check(now_ns() - start >= 2000000);
    for(unsigned i = 0; i < 3; ++i) {
        furi_check(furi_message_queue_get(q, &msg, 0) == FuriStatusOk);
        furi_check(msg == i);
    }
    furi_message_queue_free(q);
}

static void* put_after_reset(void* arg) {
    unsigned value = 1;
    furi_check(furi_message_queue_put(arg, &value, FuriWaitForever) == FuriStatusOk);
    return NULL;
}

static void reset_full(void) {
    FuriMessageQueue* q = furi_message_queue_alloc(1, sizeof(unsigned));
    unsigned msg = 0;
    furi_check(furi_message_queue_put(q, &msg, 0) == FuriStatusOk);
    pthread_t t;
    furi_check(!pthread_create(&t, NULL, put_after_reset, q));
    // Give the writer time to park on the full queue.
    nanosleep(&(struct timespec){.tv_nsec = 5000000}, NULL);
    furi_check(furi_message_queue_reset(q) == FuriStatusOk);
    furi_check(furi_message_queue_get(q, &msg, 2000) == FuriStatusOk);
    furi_check(msg == 1);
    furi_check(!pthread_join(t, NULL));
    furi_message_queue_free(q);
}

enum { Pairs = 4, Messages = 500, Words = 35 };
typedef struct {
    FuriMessageQueue* q;
    atomic_bool seen[Pairs * Messages];
    atomic_uint next;
} State;

static void* produce(void* arg) {
    State* s = arg;
    for(unsigned i = 0; i < Messages; ++i) {
        uint32_t msg[Words];
        unsigned id = atomic_fetch_add(&s->next, 1);
        for(unsigned j = 0; j < Words; ++j)
            msg[j] = id ^ j;
        furi_check(furi_message_queue_put(s->q, msg, 2000) == FuriStatusOk);
    }
    return NULL;
}

static void* consume(void* arg) {
    State* s = arg;
    for(unsigned i = 0; i < Messages; ++i) {
        uint32_t msg[Words];
        furi_check(furi_message_queue_get(s->q, msg, 2000) == FuriStatusOk);
        unsigned id = msg[0];
        furi_check(id < Pairs * Messages);
        furi_check(!atomic_exchange(&s->seen[id], true));
        for(unsigned j = 1; j < Words; ++j)
            furi_check(msg[j] == (id ^ j));
        furi_check(furi_message_queue_get_count(s->q) <= furi_message_queue_get_capacity(s->q));
    }
    return NULL;
}

static void contend(unsigned capacity) {
    State s = {.q = furi_message_queue_alloc(capacity, sizeof(uint32_t) * Words)};
    pthread_t readers[Pairs], writers[Pairs];
    for(unsigned i = 0; i < Pairs; ++i) {
        furi_check(!pthread_create(&readers[i], NULL, consume, &s));
        furi_check(!pthread_create(&writers[i], NULL, produce, &s));
    }
    for(unsigned i = 0; i < Pairs; ++i) {
        furi_check(!pthread_join(writers[i], NULL));
        furi_check(!pthread_join(readers[i], NULL));
    }
    for(unsigned i = 0; i < Pairs * Messages; ++i)
        furi_check(atomic_load(&s.seen[i]));
    furi_check(furi_message_queue_get_count(s.q) == 0);
    furi_message_queue_free(s.q);
}

int main(void) {
    fifo();
    reset_full();
    contend(1);
    contend(7);
    return 0;
}
