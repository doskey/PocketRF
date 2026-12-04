#pragma once
/* Force-included in every translation unit (-include cp0_compat.h).
 * Papers over newlib/arm-none-eabi assumptions in upstream sources. */
/* STM32 SRAM base, only used upstream to shorten pointers in log lines. */
#define SRAM_BASE 0UL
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

/* Upstream printf family -> targets/cp0/print (see wrappers.c). */
#include <stdarg.h>
#ifdef __cplusplus
extern "C" {
#endif
int cp0_printf(const char* format, ...);
int cp0_vprintf(const char* format, va_list args);
int cp0_snprintf(char* str, size_t size, const char* format, ...);
int cp0_vsnprintf(char* str, size_t size, const char* format, va_list args);
int cp0_puts(const char* str);
int cp0_putchar(int ch);
#ifdef __cplusplus
}
#endif
#define printf(...)    cp0_printf(__VA_ARGS__)
#define vprintf(...)   cp0_vprintf(__VA_ARGS__)
#define snprintf(...)  cp0_snprintf(__VA_ARGS__)
#define vsnprintf(...) cp0_vsnprintf(__VA_ARGS__)
#define puts(s)        cp0_puts(s)

/* CMSIS byte reverse, used directly by some apps. */
#ifndef __REV
#define __REV(x) __builtin_bswap32(x)
#endif
