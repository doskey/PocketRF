/* CardputerZero replacement for upstream furi/core/memmgr.c and memmgr_heap.c.
 * The process heap is the libc heap; the FreeRTOS heap API maps onto it. */
#include <core/memmgr.h>
#include <core/memmgr_heap.h>
#include <core/check.h>
#include <FreeRTOS.h>
#include <malloc.h>
#include <string.h>
#include <stdatomic.h>

#undef malloc
#undef calloc
void* calloc(size_t nmemb, size_t size);

static atomic_size_t cp0_heap_in_use = 0;

static void* cp0_alloc_checked(size_t size) {
    void* p = calloc(1, size ? size : 1);
    furi_check(p, size ? "out of memory" : "malloc(0)");
    atomic_fetch_add(&cp0_heap_in_use, malloc_usable_size(p));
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
    if(pv) {
        atomic_fetch_sub(&cp0_heap_in_use, malloc_usable_size(pv));
        free(pv);
    }
}

size_t xPortGetTotalHeapSize(void) {
    return configTOTAL_HEAP_SIZE;
}

size_t xPortGetFreeHeapSize(void) {
    size_t used = atomic_load(&cp0_heap_in_use);
    return used < configTOTAL_HEAP_SIZE ? configTOTAL_HEAP_SIZE - used : 0;
}

size_t xPortGetMinimumEverFreeHeapSize(void) {
    return xPortGetFreeHeapSize();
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
