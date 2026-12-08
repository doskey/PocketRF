#pragma once
/* FreeRTOS configuration for the CardputerZero (Linux, FreeRTOS POSIX port). */
#include <stdint.h>
#include <errno.h>

#define configUSE_PREEMPTION             1
#define configSUPPORT_STATIC_ALLOCATION  1
#define configSUPPORT_DYNAMIC_ALLOCATION 1
#define configUSE_MALLOC_FAILED_HOOK     0
#define configUSE_IDLE_HOOK              1
#define configUSE_TICK_HOOK              0
#define configCPU_CLOCK_HZ               (1000000000UL)
#define configTICK_RATE_HZ_RAW           1000
#define configTICK_RATE_HZ               ((TickType_t)configTICK_RATE_HZ_RAW)
#define configTICK_TYPE_WIDTH_IN_BITS    TICK_TYPE_WIDTH_32_BITS
#define configUSE_16_BIT_TICKS           0
#define configMAX_PRIORITIES             (32)
/* POSIX port runs each task on its own pthread, stack size is only advisory. */
#define configMINIMAL_STACK_SIZE         ((uint16_t)4096) /* unused by the port: tasks get 256 KiB pthread stacks; PTHREAD_STACK_MIN is 128 KiB on aarch64 and would truncate to 0 */
#define configUSE_POSIX_ERRNO            0

#define configTOTAL_HEAP_SIZE   ((size_t)(64 * 1024 * 1024))
#define configMAX_TASK_NAME_LEN (32)

#define configGENERATE_RUN_TIME_STATS 0
#define configUSE_TRACE_FACILITY                1
#define configUSE_MUTEXES                       1
#define configQUEUE_REGISTRY_SIZE               0
#define configCHECK_FOR_STACK_OVERFLOW          0
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configENABLE_BACKWARD_COMPATIBILITY     1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 0
#define configRECORD_STACK_HIGH_ADDRESS         1
#define configUSE_NEWLIB_REENTRANT              0

#define configMESSAGE_BUFFER_LENGTH_TYPE        size_t
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 1
#define configUSE_CO_ROUTINES 0

#define configUSE_TIMERS              1
#define configTIMER_TASK_PRIORITY     (2)
#define configTIMER_QUEUE_LENGTH      32
#define configTIMER_TASK_STACK_DEPTH  configMINIMAL_STACK_SIZE
#define configIDLE_TASK_STACK_DEPTH   configMINIMAL_STACK_SIZE
#define configTIMER_SERVICE_TASK_NAME "TimersSrv"

#define configIDLE_TASK_NAME        "(-_-)"

#define INCLUDE_xTaskGetHandle              1
#define INCLUDE_eTaskGetState               1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_uxTaskPriorityGet           1
#define INCLUDE_vTaskCleanUpResources       0
#define INCLUDE_vTaskDelay                  1
#define INCLUDE_vTaskDelayUntil             1
#define INCLUDE_vTaskDelete                 1
#define INCLUDE_vTaskPrioritySet            1
#define INCLUDE_vTaskSuspend                1
#define INCLUDE_xQueueGetMutexHolder        1
#define INCLUDE_xTaskGetCurrentTaskHandle   1
#define INCLUDE_xTaskGetSchedulerState      1
#define INCLUDE_xTimerPendFunctionCall      1
#define INCLUDE_xTaskGetIdleTaskHandle      1
#define INCLUDE_xTaskAbortDelay             1

/* 0: system primitives, 1: thread events, 2: FuriEventLoop */
#define configTASK_NOTIFICATION_ARRAY_ENTRIES 3

/* As on the Z0: kernel asserts only in debug builds. Release Z0 firmware
 * tolerates e.g. a stream buffer trigger level above its size (an app bug
 * in nfc_apdu_runner), so release PocketRF does too. */
#ifdef FURI_DEBUG
#define configASSERT(x)                \
    if((x) == 0) {                     \
        furi_crash("FreeRTOS Assert"); \
    }
#endif

#include <limits.h>
#include <pthread.h>

// Must be last line of config because of recursion
#include <core/check.h>
