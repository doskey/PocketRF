#pragma once

#include <lib/print/wrappers.h>
#include <core/thread.h>

/* Upstream __wrap_ungetc passes &c, but the 1.5.1 stdin buffer calls
 * strlen before truncating to one byte. Supply a terminated buffer on
 * both backends. Keep the test, byte count and real unread function. */
static inline int test_ungetc(int ch, FILE* stream) {
    if(stream != stdin || ch == EOF) return EOF;
    char data[2] = {(char)ch, 0};
    furi_thread_stdin_unread(data, 1);
    return ch;
}

#define fgets   __wrap_fgets
#define getchar __wrap_getchar
#define ungetc  test_ungetc
#define fflush  __wrap_fflush
