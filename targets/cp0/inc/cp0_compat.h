#pragma once
/* Force-included in every translation unit (-include cp0_compat.h).
 * Papers over newlib/arm-none-eabi assumptions in upstream sources. */
/* STM32 SRAM base, only used upstream to shorten pointers in log lines. */
#define SRAM_BASE 0UL
#ifndef _ATTRIBUTE
#define _ATTRIBUTE(attrs) __attribute__(attrs)
#endif
#define FURI_HAL_TARGET_CP0 1
/* newlib <sys/cdefs.h> names that some apps use */
#ifndef __packed
#define __packed __attribute__((packed))
#endif
#ifndef __FBSDID
#define __FBSDID(s) struct __hack
#endif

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

/* CMSIS/STM32 helpers that Flipper apps get through the STM32 headers
 * (Unleashed uses them in the Sub-GHz and NFC apps). */
#ifndef SET_BIT
#define SET_BIT(REG, BIT)   ((REG) |= (BIT))
#define CLEAR_BIT(REG, BIT) ((REG) &= ~(BIT))
#define READ_BIT(REG, BIT)  ((REG) & (BIT))
#endif
#ifndef WRITE_REG
#define WRITE_REG(REG, VAL)                    ((REG) = (VAL))
#define READ_REG(REG)                          ((REG))
#define MODIFY_REG(REG, CLEARMASK, SETMASK)    WRITE_REG((REG), (((READ_REG(REG)) & (~(CLEARMASK))) | (SETMASK)))
#endif
#ifndef __COMPILER_BARRIER
#define __COMPILER_BARRIER() __atomic_signal_fence(__ATOMIC_SEQ_CST)
#endif
#ifndef __REV16
#define __REV16(x) ((uint32_t)((((uint32_t)(x) & 0xFF00FF00u) >> 8) | (((uint32_t)(x) & 0x00FF00FFu) << 8)))
#endif
