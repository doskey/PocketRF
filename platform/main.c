/* FilpperApp entry point: the CardputerZero counterpart of targets/f7/src/main.c. */
#include <furi.h>
#include <furi_hal.h>
#include <flipper.h>
#include <cp0_platform.h>
#include "cp0_io.h"

#include <signal.h>
#include <stdio.h>
#include <unistd.h>

#define TAG "Main"

static void cp0_log_to_stderr(const uint8_t* data, size_t size, void* context) {
    UNUSED(context);
    fwrite(data, 1, size, stderr);
}

static int32_t init_task(void* context) {
    UNUSED(context);
    furi_hal_init();
    flipper_init();
    furi_background(); /* reaps finished threads, never returns */
    return 0;
}

static void cp0_on_signal(int sig) {
    UNUSED(sig);
    cp0_io_request_quit();
}

int main(int argc, char** argv) {
    cp0_platform_set_args(argc, argv);
    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa = {0};
    sa.sa_handler = cp0_on_signal;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    cp0_check_install_signal_handlers();

    furi_init();
    furi_log_add_handler((FuriLogHandler){.callback = cp0_log_to_stderr, .context = NULL});
#ifdef CP0_LINUX_FURI
    FURI_LOG_I(TAG, "Furi runtime: Linux");
#else
    FURI_LOG_I(TAG, "Furi runtime: FreeRTOS");
#endif
    furi_hal_init_early();
    cp0_io_start();

    FuriThread* main_thread = furi_thread_alloc_ex("InitSrv", 4096, init_task, NULL);
    furi_thread_set_priority(main_thread, FuriThreadPriorityInit);
    furi_thread_start(main_thread);

    furi_run();
    furi_crash("Kernel is Dead");
}
