/* Non-blocking sub-process helpers for the WiFi board backend.
 *
 * The CardputerZero port runs every furi task on one OS thread (PR 4), so a
 * blocking popen()/system()/waitpid() would freeze the whole UI. These helpers
 * fork+exec, read the child's stdout through a non-blocking pipe and call
 * furi_delay_ms() between polls, which yields to the scheduler. Call them only
 * from a furi worker thread, never from a draw or input callback. */
#pragma once

#include <stdbool.h>
#include <stddef.h>

/* Run argv[] (NUL-terminated list), capture stdout+stderr into out (always
 * NUL-terminated). Yields cooperatively. Returns the child exit code, or -1 on
 * spawn failure, or -2 if it ran longer than timeout_ms (child is killed). */
int cp0_wifi_proc_capture(
    const char* const argv[],
    char* out,
    size_t out_size,
    int timeout_ms);

/* Run a command for its exit status only, output discarded. Same rules. */
int cp0_wifi_proc_run(const char* const argv[], int timeout_ms);

/* When set true, an in-flight capture kills its child and returns -3 at its
 * next poll instead of waiting for the command to finish or time out. The
 * board sets it while detaching so quitting a WiFi app mid-scan is prompt.
 * Reset it to false before starting new work. */
void cp0_wifi_proc_set_abort(bool abort);
