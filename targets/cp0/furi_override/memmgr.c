/* CardputerZero replacement for upstream furi/core/memmgr.c and memmgr_heap.c.
 * The process heap is the libc heap; the FreeRTOS heap API maps onto it.
 *
 * Free heap is configTOTAL_HEAP_SIZE minus what the process has allocated
 * since start, as glibc counts it (all arenas, mmapped blocks included).
 * Counting our own allocations does not work: upstream code frees and
 * reallocates through libc, so such a count only ever grows. */
#include <core/memmgr.h>
#include <core/memmgr_heap.h>
#include <core/check.h>
#include <FreeRTOS.h>
#include <malloc.h>
#include <stdint.h>
#include <string.h>
#include <stdatomic.h>

#undef malloc
#undef calloc
void* calloc(size_t nmemb, size_t size);

static size_t cp0_heap_base = 0; /* in use before furi started */
static atomic_size_t cp0_heap_min_free = SIZE_MAX;

void cp0_port_preempt_disable(void);
void cp0_port_preempt_enable(void);

static size_t cp0_heap_in_use_now(void) {
    /* walks the arenas under their locks: not to be interrupted by a task
     * switch (see the FreeRTOS port) */
    cp0_port_preempt_disable();
    struct mallinfo2 mi = mallinfo2();
    cp0_port_preempt_enable();
    return mi.uordblks + mi.hblkhd;
}

__attribute__((constructor)) static void cp0_heap_base_init(void) {
    cp0_heap_base = cp0_heap_in_use_now();
}

static void* cp0_alloc_checked(size_t size) {
    void* p = calloc(1, size ? size : 1);
    furi_check(p, size ? "out of memory" : "malloc(0)");
    return p;
}

void* cp0_zalloc(size_t size) {
    return cp0_alloc_checked(size);
}

void* cp0_zcalloc(size_t count, size_t size) {
    return cp0_alloc_checked(count * size);
}

void* pvPortMalloc(size_t size) {
    return cp0_alloc_checked(size);
}

void* pvPortCalloc(size_t count, size_t size) {
    return cp0_alloc_checked(count * size);
}

void vPortFree(void* pv) {
    free(pv);
}

size_t xPortGetTotalHeapSize(void) {
    return configTOTAL_HEAP_SIZE;
}

size_t xPortGetFreeHeapSize(void) {
    size_t now = cp0_heap_in_use_now();
    size_t used = now > cp0_heap_base ? now - cp0_heap_base : 0;
    size_t free_size = used < configTOTAL_HEAP_SIZE ? configTOTAL_HEAP_SIZE - used : 0;
    size_t min = atomic_load(&cp0_heap_min_free);
    while(free_size < min && !atomic_compare_exchange_weak(&cp0_heap_min_free, &min, free_size)) {
    }
    return free_size;
}

size_t xPortGetMinimumEverFreeHeapSize(void) {
    size_t free_size = xPortGetFreeHeapSize();
    size_t min = atomic_load(&cp0_heap_min_free);
    return min < free_size ? min : free_size;
}

void vPortInitialiseBlocks(void) {
}

void memmgr_heap_init(void) {
}

size_t memmgr_get_free_heap(void) {
    return xPortGetFreeHeapSize();
}

size_t memmgr_get_total_heap(void) {
    return configTOTAL_HEAP_SIZE;
}

size_t memmgr_get_minimum_free_heap(void) {
    return xPortGetMinimumEverFreeHeapSize();
}

void* memmgr_alloc_from_pool(size_t size) {
    return cp0_alloc_checked(size);
}

size_t memmgr_pool_get_free(void) {
    return 0;
}

size_t memmgr_pool_get_max_block(void) {
    return 0;
}

void* aligned_malloc(size_t size, size_t alignment) {
    void* p = NULL;
    if(alignment < sizeof(void*)) alignment = sizeof(void*);
    if(posix_memalign(&p, alignment, size ? size : 1) != 0) return NULL;
    memset(p, 0, size);
    return p;
}

void aligned_free(void* p) {
    free(p);
}

/* Per-thread heap tracing is a debugging aid on Flipper; not tracked here. */
void memmgr_heap_enable_thread_trace(FuriThreadId thread_id) {
    UNUSED(thread_id);
}

void memmgr_heap_disable_thread_trace(FuriThreadId thread_id) {
    UNUSED(thread_id);
}

size_t memmgr_heap_get_thread_memory(FuriThreadId thread_id) {
    UNUSED(thread_id);
    return MEMMGR_HEAP_UNKNOWN;
}

size_t memmgr_heap_get_max_free_block(void) {
    return xPortGetFreeHeapSize();
}

void memmgr_heap_printf_free_blocks(void) {
}
