/* Host entry point for the firmware MinUnit Furi suite. */
#include <furi.h>
#include <minunit_vars.h>
#include <stdlib.h>
#include <sys/resource.h>

int run_minunit_test_furi(void);

int get_minunit_run(void) {
    return minunit_run;
}
int get_minunit_assert(void) {
    return minunit_assert;
}
int get_minunit_status(void) {
    return minunit_status;
}
void minunit_print_progress(void) {
}
void minunit_print_fail(const char* error) {
    fprintf(stderr, "FAIL %s\n", error);
}
void minunit_printf_warning(const char* format, ...) {
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

static void output(const char* data, size_t size, void* context) {
    UNUSED(context);
    fwrite(data, 1, size, stderr);
}

static double time_ms(clockid_t clock) {
    struct timespec ts;
    furi_check(clock_gettime(clock, &ts) == 0);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

static int32_t run(void* arg) {
    UNUSED(arg);
    furi_thread_set_stdout_callback(output, NULL);
    furi_log_set_level(FuriLogLevelNone);
    struct rusage before, after;
    getrusage(RUSAGE_SELF, &before);
    double wall = time_ms(CLOCK_MONOTONIC);
    double cpu = time_ms(CLOCK_PROCESS_CPUTIME_ID);
    int failures = run_minunit_test_furi();
    cpu = time_ms(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    wall = time_ms(CLOCK_MONOTONIC) - wall;
    getrusage(RUSAGE_SELF, &after);
    fprintf(
        stderr,
        "furi_official tests=%d assertions=%d failures=%d "
        "wall_ms=%.3f cpu_ms=%.3f voluntary=%ld involuntary=%ld\n",
        minunit_run,
        minunit_assert,
        failures,
        wall,
        cpu,
        after.ru_nvcsw - before.ru_nvcsw,
        after.ru_nivcsw - before.ru_nivcsw);
    exit(failures || minunit_run != 9 || !minunit_assert ? EXIT_FAILURE : EXIT_SUCCESS);
}

static int32_t scrub(void* arg) {
    UNUSED(arg);
    furi_background();
    return 0;
}

int main(void) {
    furi_init();
    furi_thread_start(furi_thread_alloc_ex("Scrub", 4096, scrub, NULL));
    furi_thread_start(furi_thread_alloc_ex("UnitTests", 8192, run, NULL));
    furi_run();
    return 1;
}
