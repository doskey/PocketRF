#pragma once
/* CardputerZero platform helpers shared by the Linux HAL. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FURI_PLATFORM_NORETURN __attribute__((__noreturn__))

#ifdef __cplusplus
extern "C" {
#endif

/** Data root, $POCKETRF_HOME or ~/.pocketrf. Holds int/, ext/ and state files. */
const char* cp0_data_root(void);

/** Join cp0_data_root() and a relative path into out. */
void cp0_data_path(char* out, size_t out_size, const char* relative);

/** Create a directory and its parents (mkdir -p). */
bool cp0_mkdirs(const char* path);

/** Monotonic microseconds. */
uint64_t cp0_time_us(void);

/** Busy-wait microseconds without yielding (for short protocol timings). */
void cp0_busy_wait_us(uint32_t us);

/** Sleep (coarse) then spin until the monotonic time `deadline_us`. For plain pthreads only. */
void cp0_wait_until_us(uint64_t deadline_us);
/** Sleep that survives the FreeRTOS tick signal (usleep returns early on EINTR). */
void cp0_sleep_us(uint64_t us);

/** Start a plain pthread with all signals blocked (required next to the FreeRTOS
 *  POSIX port). Such a thread must never call furi or FreeRTOS functions.
 *  `realtime` asks for SCHED_FIFO (ignored without the privilege). */
bool cp0_pthread_start(void* (*fn)(void*), void* arg, bool realtime, unsigned long* thread_out);

/** Join a thread started with cp0_pthread_start. */
void cp0_pthread_join(unsigned long thread);

/** Write a short string to a sysfs-style file. Returns false on error. */
bool cp0_write_file(const char* path, const char* value);

/** Read a sysfs-style file into buf (trailing newline removed). */
bool cp0_read_file(const char* path, char* buf, size_t size);

/** Hook called on furi_crash, used by the display to restore the console. */
extern void (*cp0_crash_hook)(const char* message);

/** Print a backtrace on SIGSEGV/SIGBUS/SIGILL/SIGFPE, then die as before. */
void cp0_check_install_signal_handlers(void);

/** Remember argv so that a "reboot" can re-exec the program. */
void cp0_platform_set_args(int argc, char** argv);

/** Leave PocketRF (back to the launcher), restoring the display first. */
FURI_PLATFORM_NORETURN void cp0_platform_exit(int code);

/** Restart PocketRF in place (what a Flipper reboot means here). */
FURI_PLATFORM_NORETURN void cp0_platform_restart(void);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** "Interrupt" sources (UART, GPIO edges, radios...) are polled: callbacks
 *  registered here run every 1 ms tick in the highest-priority furi thread
 *  ("Cp0Irq"), where they play the role of Flipper ISRs. Max 32 hooks. */
typedef void (*Cp0IrqHook)(void* context);
void cp0_irq_hook_add(Cp0IrqHook hook, void* context);
void cp0_irq_hook_remove(Cp0IrqHook hook, void* context);
/** Run all hooks once (called by the IRQ thread). */
void cp0_irq_hooks_run(void);

/** One pass of the ISR stand-in (GPIO edges, then hooks); Cp0Irq calls it. */
void cp0_irq_dispatch(void);

/** Wait until a dispatch pass in progress has finished. Called after a
 *  callback or hook was unregistered, so the caller can free its context:
 *  on the Flipper an ISR cannot be half way through while a task runs. */
void cp0_irq_sync(void);

/** Radio measurements that the LCD's SPI traffic would disturb (CC1101 RSSI)
 *  are bracketed by these; the display backend may register hooks that hold
 *  its flushes meanwhile. No-ops without hooks. */
void cp0_display_quiet_begin(void);
void cp0_display_quiet_end(void);
void cp0_display_set_quiet_hooks(void (*begin)(void), void (*end)(void));

/** A radio chip's SPI transaction is several spidev messages with its chip
 *  select held in between. A panel flush sent meanwhile would clock pixels
 *  into the selected chip, so the SPI layer brackets every chip-select-low
 *  span with these, and the display backend may register hooks that keep its
 *  flushes out of those spans. No-ops without hooks. */
void cp0_display_bus_begin(void);
void cp0_display_bus_end(void);
void cp0_display_set_bus_hooks(void (*begin)(void), void (*end)(void));

/** Card emulation must answer a reader within a few milliseconds, and a panel
 *  flush keeps SPI0 busy about that long. While held, the display backend may
 *  defer flushes, for a bounded time so the screen never freezes for long.
 *  No-op without a hook. */
void cp0_display_hold(bool hold);
void cp0_display_set_hold_hook(void (*hook)(bool hold));

/** True while the display backend has a frame, or rows of one, that it has
 *  not sent to the panel yet (for instance because the display is held).
 *  Card emulation that holds the display for a long session uses it to let a
 *  flush through when the reader is quiet. False without a hook. */
bool cp0_display_busy(void);
/** Counts the times the display backend has sent everything it had staged.
 *  0 without a hook. */
uint32_t cp0_display_flushes(void);
void cp0_display_set_busy_hooks(bool (*busy)(void), uint32_t (*flushes)(void));

/** True on the thread that runs the FreeRTOS tasks (set in port.c). All tasks
 *  share it, so per-task state must not live in __thread variables. */
extern __thread int cp0_port_is_task;
/** The running task, or the calling thread when it is not the task thread. */
void* cp0_self(void);
/** Start the IRQ thread. */
void cp0_irq_start(void);

#ifdef __cplusplus
}
#endif
