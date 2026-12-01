#pragma once
/* Minimal stand-in for CMSIS on Linux. There are no interrupts in user space:
 * "IRQ mode" never happens, and masking is emulated by the FreeRTOS POSIX port. */
#include <stdint.h>
#ifndef __STATIC_INLINE
#define __STATIC_INLINE static inline
#endif
#ifndef __STATIC_FORCEINLINE
#define __STATIC_FORCEINLINE __attribute__((always_inline)) static inline
#endif
#ifndef __ALWAYS_INLINE
#define __ALWAYS_INLINE __attribute__((always_inline))
#endif
#ifndef __WEAK
#define __WEAK __attribute__((weak))
#endif
#ifndef __PACKED
#define __PACKED __attribute__((packed))
#endif
#ifndef __NO_RETURN
#define __NO_RETURN __attribute__((__noreturn__))
#endif
#ifndef __ASM
#define __ASM __asm
#endif
static inline uint32_t __get_IPSR(void) { return 0; }
static inline uint32_t __get_PRIMASK(void) { return 0; }
static inline void __disable_irq(void) {}
static inline void __enable_irq(void) {}
static inline void __set_PRIMASK(uint32_t v) { (void)v; }
#define __NOP() __asm volatile("" ::: "memory")
#define __DSB() __sync_synchronize()
#define __ISB() __sync_synchronize()
#define __DMB() __sync_synchronize()
#define __WFI() ((void)0)
#define __BKPT(x) __builtin_trap()
