#pragma once

/* Private source compatibility for upstream event_loop*.c. No kernel ABI. */
#include <stdint.h>

typedef uint32_t TickType_t;
typedef int BaseType_t;
enum {
    pdFALSE,
    pdTRUE
};
