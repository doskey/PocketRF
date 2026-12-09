#include "cp0_wifi_proc.h"

#include <furi.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define TAG "WifiProc"

/* FreeRTOS port tick mask (port.c); all tasks share one OS thread. */
extern void cp0_port_preempt_disable(void);
extern void cp0_port_preempt_enable(void);

/* Set true to make an in-flight capture abort (kill the child and return)
 * at its next poll. The board sets it when detaching so quitting a WiFi app
 * mid-scan doesn't stall the app exit for the whole scan timeout. One worker
 * runs captures, so a plain flag is enough. */
static volatile sig_atomic_t s_abort = 0;

void cp0_wifi_proc_set_abort(bool abort) {
    s_abort = abort ? 1 : 0;
}

int cp0_wifi_proc_capture(
    const char* const argv[],
    char* out,
    size_t out_size,
    int timeout_ms) {
    if(out && out_size) out[0] = '\0';

    int fds[2];
    if(pipe(fds) != 0) return -1;

    /* glibc fork() takes every malloc arena lock across the clone (its atfork
     * prepare handler) and releases it afterwards. Every task runs on one
     * cooperative OS thread, so if the scheduler tick (SIGALRM) preempts us
     * mid-fork while those locks are held, the next task to allocate blocks on
     * the arena futex forever and the holder can never run again. Mask the
     * tick across the fork, exactly as the allocator wrappers do. The child
     * only calls async-signal-safe functions (dup2/close/execvp/_exit) before
     * it execs, so it needs nothing more. */
    cp0_port_preempt_disable();
    pid_t pid = fork();
    if(pid == 0) {
        /* child */
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        execvp(argv[0], (char* const*)argv);
        _exit(127);
    }
    cp0_port_preempt_enable();
    if(pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }

    /* parent */
    close(fds[1]);
    fcntl(fds[0], F_SETFL, O_NONBLOCK);

    size_t n = 0;
    int elapsed = 0;
    bool child_done = false;
    int status = 0;

    for(;;) {
        char buf[512];
        ssize_t r = read(fds[0], buf, sizeof(buf));
        if(r > 0) {
            if(out && out_size) {
                size_t space = (n < out_size - 1) ? (out_size - 1 - n) : 0;
                size_t copy = ((size_t)r < space) ? (size_t)r : space;
                if(copy) {
                    memcpy(out + n, buf, copy);
                    n += copy;
                }
            }
            continue; /* drain fast while data is flowing */
        }
        if(r == 0) break; /* EOF: child closed the pipe */
        if(errno == EINTR) continue;
        if(errno != EAGAIN && errno != EWOULDBLOCK) break;

        /* no data right now */
        if(!child_done && waitpid(pid, &status, WNOHANG) == pid) {
            child_done = true;
            /* loop once more to drain anything still in the pipe */
            continue;
        }
        if(s_abort) {
            FURI_LOG_I(TAG, "%s aborted", argv[0]);
            kill(pid, SIGKILL);
            close(fds[0]);
            waitpid(pid, &status, 0);
            if(out && out_size) out[n] = '\0';
            return -3;
        }
        furi_delay_ms(20);
        elapsed += 20;
        if(timeout_ms > 0 && elapsed >= timeout_ms) {
            FURI_LOG_W(TAG, "%s timed out after %dms", argv[0], elapsed);
            kill(pid, SIGKILL);
            close(fds[0]);
            waitpid(pid, &status, 0);
            if(out && out_size) out[n] = '\0';
            return -2;
        }
    }

    close(fds[0]);
    if(out && out_size) out[n] = '\0';
    if(!child_done) waitpid(pid, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int cp0_wifi_proc_run(const char* const argv[], int timeout_ms) {
    return cp0_wifi_proc_capture(argv, NULL, 0, timeout_ms);
}
