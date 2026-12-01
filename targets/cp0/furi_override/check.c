/* CardputerZero replacement for upstream furi/core/check.c.
 * A crash prints the message, the current thread and a backtrace to stderr,
 * restores the terminal/display via the registered hook, then aborts. */
#include <core/check.h>
#include <core/common_defines.h>
#include <FreeRTOS.h>
#include <task.h>
#include <execinfo.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

const char* volatile __furi_check_message = NULL;

void (*cp0_crash_hook)(const char* message) = NULL;

static const char* cp0_check_resolve_message(const char* fallback) {
    const char* message = __furi_check_message;
    if(message == NULL) {
        message = fallback;
    } else if(message == (void*)__FURI_ASSERT_MESSAGE_FLAG) {
        message = "furi_assert failed";
    } else if(message == (void*)__FURI_CHECK_MESSAGE_FLAG) {
        message = "furi_check failed";
    }
    return message;
}

static void cp0_check_report(const char* kind, const char* message) {
    const char* name = NULL;
    if(xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        name = pcTaskGetName(NULL);
    }
    fprintf(stderr, "\r\n\033[0;31m[%s] [%s] %s\033[0m\r\n", kind, name ? name : "main", message);
    void* frames[32];
    int count = backtrace(frames, 32);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
    fflush(stderr);
    if(cp0_crash_hook) cp0_crash_hook(message);
}

FURI_NORETURN void __furi_crash_implementation(void) {
    const char* message = cp0_check_resolve_message("Fatal Error");
    cp0_check_report("CRASH", message);
    abort();
}

FURI_NORETURN void __furi_halt_implementation(void) {
    const char* message = cp0_check_resolve_message("System halt requested.");
    cp0_check_report("HALT", message);
    _exit(1);
}
