#pragma once
/* CardputerZero platform helpers shared by the Linux HAL. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FURI_PLATFORM_NORETURN __attribute__((__noreturn__))

#ifdef __cplusplus
extern "C" {
#endif

/** Data root, $FILPPER_HOME or ~/.filpper. Holds int/, ext/ and state files. */
const char* cp0_data_root(void);

/** Join cp0_data_root() and a relative path into out. */
void cp0_data_path(char* out, size_t out_size, const char* relative);

/** Create a directory and its parents (mkdir -p). */
bool cp0_mkdirs(const char* path);

/** Monotonic microseconds. */
uint64_t cp0_time_us(void);

/** Busy-wait microseconds without yielding (for short protocol timings). */
void cp0_busy_wait_us(uint32_t us);

/** Hook called on furi_crash, used by the display to restore the console. */
extern void (*cp0_crash_hook)(const char* message);

/** Remember argv so that a "reboot" can re-exec the program. */
void cp0_platform_set_args(int argc, char** argv);

/** Leave FilpperApp (back to the launcher), restoring the display first. */
FURI_PLATFORM_NORETURN void cp0_platform_exit(int code);

/** Restart FilpperApp in place (what a Flipper reboot means here). */
FURI_PLATFORM_NORETURN void cp0_platform_restart(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** "Interrupt" sources (UART, GPIO edges, radios...) are polled: callbacks
 *  registered here run every few ms in the highest-priority furi thread,
 *  where they play the role of Flipper ISRs. Max 16 hooks. */
typedef void (*Cp0IrqHook)(void* context);
void cp0_irq_hook_add(Cp0IrqHook hook, void* context);
void cp0_irq_hook_remove(Cp0IrqHook hook, void* context);
/** Run all hooks once (called by the IO thread). */
void cp0_irq_hooks_run(void);

#ifdef __cplusplus
}
#endif
