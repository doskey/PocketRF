/* FreeRTOS application hooks (upstream has these in furi/flipper.c). */
#include <FreeRTOS.h>
#include <task.h>
#include <core/memmgr.h>

__attribute__((weak)) void vApplicationGetIdleTaskMemory(
    StaticTask_t** tcb_ptr,
    StackType_t** stack_ptr,
    uint32_t* stack_size) {
    *tcb_ptr = memmgr_alloc_from_pool(sizeof(StaticTask_t));
    *stack_ptr = memmgr_alloc_from_pool(sizeof(StackType_t) * configIDLE_TASK_STACK_DEPTH);
    *stack_size = configIDLE_TASK_STACK_DEPTH;
}

__attribute__((weak)) void vApplicationGetTimerTaskMemory(
    StaticTask_t** tcb_ptr,
    StackType_t** stack_ptr,
    uint32_t* stack_size) {
    *tcb_ptr = memmgr_alloc_from_pool(sizeof(StaticTask_t));
    *stack_ptr = memmgr_alloc_from_pool(sizeof(StackType_t) * configTIMER_TASK_STACK_DEPTH);
    *stack_size = configTIMER_TASK_STACK_DEPTH;
}

/* The POSIX port has no WFI: without this the idle task spins a whole core.
 * The tick signal (or a yield) interrupts the sleep, so a task that becomes
 * ready still runs on the next tick, as with WFI on the Flipper. */
#include <time.h>
void vApplicationIdleHook(void) {
    struct timespec ts = {.tv_sec = 0, .tv_nsec = 1000000};
    nanosleep(&ts, NULL);
}
