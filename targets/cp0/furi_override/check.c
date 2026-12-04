#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* CardputerZero replacement for upstream furi/core/check.c.
 * A crash prints the message, the current thread and a backtrace to stderr,
 * restores the terminal/display via the registered hook, then aborts. */
#include <core/check.h>
#include <core/common_defines.h>
#ifdef CP0_LINUX_FURI
#include <core/thread.h>
#else
#include <FreeRTOS.h>
#include <task.h>
#endif
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <string.h>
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

static const char* cp0_task_name(void) {
#ifdef CP0_LINUX_FURI
    return furi_thread_get_name(furi_thread_get_current_id());
#else
    if(xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        return pcTaskGetName(NULL);
    }
    return NULL;
#endif
}

static void cp0_check_report(const char* kind, const char* message) {
    const char* name = cp0_task_name();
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

/* Fatal signals: print where it happened, so a segfault on the device can be
 * symbolized against the unstripped build (addr2line -e filpper <offset>). */
static void cp0_fatal_signal(int sig, siginfo_t* info, void* uctx) {
    UNUSED(uctx);
    const char* name = cp0_task_name();
    Dl_info dl;
    void* base = dladdr((void*)cp0_fatal_signal, &dl) ? dl.dli_fbase : NULL;
    fprintf(
        stderr,
        "\r\n\033[0;31m[SIGNAL] %s (%d) at %p, task [%s], load base %p\033[0m\r\n",
        strsignal(sig),
        sig,
        info ? info->si_addr : NULL,
        name ? name : "?",
        base);
    void* frames[48];
    int count = backtrace(frames, 48);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
    for(int i = 0; i < count; i++) {
        fprintf(stderr, "  #%d +0x%lx\r\n", i, (unsigned long)((char*)frames[i] - (char*)base));
    }
    fflush(stderr);
    if(cp0_crash_hook) cp0_crash_hook("fatal signal");
    signal(sig, SIG_DFL);
    raise(sig);
}

void cp0_check_install_signal_handlers(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = cp0_fatal_signal;
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGFPE, &sa, NULL);
}
