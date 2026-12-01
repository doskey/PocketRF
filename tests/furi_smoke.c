/* Smoke test: furi threads, mutex, message queue on the FreeRTOS POSIX port. */
#include <furi.h>
#include <stdio.h>
#include <stdlib.h>

static FuriMessageQueue* queue;

static int32_t producer(void* ctx) {
    UNUSED(ctx);
    for(uint32_t i = 0; i < 5; i++) {
        furi_message_queue_put(queue, &i, FuriWaitForever);
        furi_delay_ms(10);
    }
    return 0;
}

static int32_t test_main(void* ctx) {
    UNUSED(ctx);
    queue = furi_message_queue_alloc(8, sizeof(uint32_t));
    FuriThread* t = furi_thread_alloc_ex("producer", 1024, producer, NULL);
    furi_thread_start(t);
    uint32_t sum = 0, v;
    for(int i = 0; i < 5; i++) {
        furi_check(furi_message_queue_get(queue, &v, 1000) == FuriStatusOk);
        sum += v;
    }
    furi_thread_join(t);
    furi_thread_free(t);
    FuriMutex* m = furi_mutex_alloc(FuriMutexTypeNormal);
    furi_check(furi_mutex_acquire(m, 0) == FuriStatusOk);
    furi_mutex_release(m);
    furi_mutex_free(m);
    uint32_t t0 = furi_get_tick();
    furi_delay_ms(100);
    uint32_t dt = furi_get_tick() - t0;
    fprintf(stderr, "furi_smoke: sum=%lu delay100=%lu ticks\n", (unsigned long)sum, (unsigned long)dt);
    exit(sum == 10 && dt >= 100 && dt < 150 ? 0 : 1);
    return 0;
}

static int32_t scrub_main(void* ctx) {
    UNUSED(ctx);
    furi_background(); /* reaps finished threads, never returns */
    return 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    furi_init();
    FuriThread* t = furi_thread_alloc_ex("test", 4096, test_main, NULL);
    furi_thread_start(t);
    FuriThread* scrub = furi_thread_alloc_ex("scrub", 4096, scrub_main, NULL);
    furi_thread_start(scrub);
    furi_run();
    return 1;
}
