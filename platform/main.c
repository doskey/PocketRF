/* PocketRF entry point: the CardputerZero counterpart of targets/f7/src/main.c. */
#include <furi.h>
#include <furi_hal.h>
#include <flipper.h>
#include <cp0_platform.h>
#include <cp0_expansion_stub.h>
#include <cp0_cap.h>
#include "cp0_io.h"
#include "cp0_i18n.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>

#define TAG "Main"

#define LOG_FILE  "/tmp/pocketrf.log"
#define LOCK_FILE "/tmp/pocketrf.lock"

/* The log also goes to /tmp/pocketrf.log (the previous run's to .log.1),
 * written unbuffered, so a start that hangs from the launcher leaves a
 * trace of how far it got. */
static int log_fd = -1;

static void cp0_log_to_stderr(const uint8_t* data, size_t size, void* context) {
    UNUSED(context);
    fwrite(data, 1, size, stderr);
    if(log_fd >= 0 && write(log_fd, data, size) < 0) {
    }
}

static void log_file_open(int argc, char** argv) {
    rename(LOG_FILE, LOG_FILE ".1");
    log_fd = open(LOG_FILE, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0644);
    if(log_fd < 0) return;
    char head[512];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    int n = snprintf(
        head,
        sizeof(head),
        "PocketRF start %04d-%02d-%02d %02d:%02d:%02d pid %d uid %d euid %d SUDO_USER=%s HOME=%s argc %d\n",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec,
        (int)getpid(),
        (int)getuid(),
        (int)geteuid(),
        getenv("SUDO_USER") ? getenv("SUDO_USER") : "",
        getenv("HOME") ? getenv("HOME") : "",
        argc);
    UNUSED(argv);
    if(n > 0 && write(log_fd, head, (size_t)n) < 0) {
    }
}

/* One PocketRF at a time: a second one would find the Cap pins and the
 * Bluetooth adapter taken by the first and fail in confusing ways. */
static void single_instance(void) {
    int fd = open(LOCK_FILE, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0644);
    if(fd < 0) fd = open(LOCK_FILE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if(fd < 0) return; /* no lock possible: carry on rather than refuse to start */
    if(flock(fd, LOCK_EX | LOCK_NB) == 0) {
        char pid[16];
        int n = snprintf(pid, sizeof(pid), "%d\n", (int)getpid());
        if(ftruncate(fd, 0) == 0 && pwrite(fd, pid, (size_t)n, 0) < 0) {
        }
        return; /* keep fd open (and locked) until exit */
    }
    char other[16] = {0};
    if(pread(fd, other, sizeof(other) - 1, 0) < 0) other[0] = '\0';
    other[strcspn(other, "\n")] = '\0';
    char msg[160];
    int n = snprintf(
        msg,
        sizeof(msg),
        "PocketRF is already running (pid %s); not starting a second one. "
        "Stop it with: sudo pkill -f APPLaunch/bin/PocketRF\n",
        other[0] ? other : "?");
    fputs(msg, stderr);
    if(log_fd >= 0 && write(log_fd, msg, (size_t)n) < 0) {
    }
    exit(1);
}

static int32_t init_task(void* context) {
    UNUSED(context);
    furi_hal_init();
    FURI_LOG_I(TAG, "starting services");
    flipper_init();
    cp0_expansion_stub_init(); /* RECORD_EXPANSION for WiFi apps */
    cp0_cap_app_autostart(); /* first start: which Cap is attached? */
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
    /* A second instance must not touch the first one's log. */
    int lock_probe = open(LOCK_FILE, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    bool other_running = lock_probe >= 0 && flock(lock_probe, LOCK_SH | LOCK_NB) != 0;
    if(lock_probe >= 0) close(lock_probe);
    if(!other_running) log_file_open(argc, argv);
    single_instance();

    furi_init();
    furi_log_add_handler((FuriLogHandler){.callback = cp0_log_to_stderr, .context = NULL});
    furi_hal_init_early();
    cp0_i18n_init();
    cp0_io_start();

    FuriThread* main_thread = furi_thread_alloc_ex("InitSrv", 4096, init_task, NULL);
    furi_thread_set_priority(main_thread, FuriThreadPriorityInit);
    furi_thread_start(main_thread);

    furi_run();
    furi_crash("Kernel is Dead");
}
