#pragma once
/* Force-included in every translation unit (-include cp0_compat.h).
 * Papers over newlib/arm-none-eabi assumptions in upstream sources. */
#ifndef _ATTRIBUTE
#define _ATTRIBUTE(attrs) __attribute__(attrs)
#endif
#define FURI_HAL_TARGET_CP0 1

/* Flipper code expects malloc() to return zeroed memory and to crash instead of
 * returning NULL. Route upstream allocations through cp0_zalloc without
 * replacing the libc allocator for the rest of the process. */
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void* cp0_zalloc(size_t size);
void* cp0_zcalloc(size_t count, size_t size);
#ifdef __cplusplus
}
#endif
#define malloc(size)        cp0_zalloc(size)
#define calloc(count, size) cp0_zcalloc(count, size)
