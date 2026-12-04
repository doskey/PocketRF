#pragma once

#include "FreeRTOS.h"
#include <core/thread.h>
#include <core/kernel.h>

/* The only notification slot used by the upstream event loop (and its
 * stale-notification test) is slot 2. Slot 1 lives in Furi thread flags. */
typedef FuriThread* TaskHandle_t;
enum {
    eSetBits = 1
};

int linux_loop_notify(TaskHandle_t task, unsigned slot, uint32_t flags, int action);
int linux_loop_wait(unsigned slot, uint32_t entry, uint32_t exit, uint32_t* out, uint32_t ticks);
void linux_loop_reset(TaskHandle_t task, unsigned slot);
void linux_loop_clear(TaskHandle_t task, unsigned slot, uint32_t clear);

#define xTaskGetCurrentTaskHandle     furi_thread_get_current
#define xTaskGetTickCount             furi_get_tick
#define xTaskNotifyIndexed            linux_loop_notify
#define xTaskNotifyWaitIndexed        linux_loop_wait
#define xTaskNotifyStateClearIndexed  linux_loop_reset
#define ulTaskNotifyValueClearIndexed linux_loop_clear
/* Linux has no ISR context. Keep these branches type-checked by the compiler. */
#define xTaskNotifyIndexedFromISR(task, slot, flags, action, yield) \
    linux_loop_notify(task, slot, flags, action)
#define portYIELD_FROM_ISR(yield) ((void)(yield))
