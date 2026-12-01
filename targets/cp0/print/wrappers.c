/* printf family for upstream code: cp0_compat.h maps printf/snprintf/vsnprintf
 * onto these so Flipper's "%lu with uint32_t" convention prints correctly on LP64,
 * and stdout goes through furi thread stdout (CLI sessions) like on Flipper. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <core/thread.h>
#include "printf_tiny.h"

#undef printf
#undef snprintf
#undef vsnprintf
#undef sprintf
#undef vprintf
#undef puts
#undef putchar

void _putchar(char character) {
    furi_thread_stdout_write(&character, 1);
}

int cp0_printf(const char* format, ...) {
    va_list args;
    va_start(args, format);
    int ret = vprintf_(format, args);
    va_end(args);
    return ret;
}

int cp0_vprintf(const char* format, va_list args) {
    return vprintf_(format, args);
}

int cp0_vsnprintf(char* str, size_t size, const char* format, va_list args) {
    return vsnprintf_(str, size, format, args);
}

int cp0_snprintf(char* str, size_t size, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int ret = vsnprintf_(str, size, format, args);
    va_end(args);
    return ret;
}

int cp0_puts(const char* str) {
    size_t size = furi_thread_stdout_write(str, strlen(str));
    size += furi_thread_stdout_write("\n", 1);
    return (int)size;
}

int cp0_putchar(int ch) {
    char c = (char)ch;
    return (int)furi_thread_stdout_write(&c, 1);
}
