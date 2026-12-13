/* Drives targets/cp0/furi_hal/cp0_lf.c against tests/lf/fake_chameleon.py on a
 * pseudo terminal: detect, read, emulate (and give the slot back), T5577
 * write, release. tests/lf/run.sh checks the fake's final state. */
#include <cp0_lf.h>
#include <furi.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* the furi calls cp0_lf.c makes, without a kernel */
uint32_t furi_get_tick(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}
void furi_delay_ms(uint32_t ms) {
    usleep(ms * 1000);
}
void furi_log_print_format(FuriLogLevel level, const char* tag, const char* format, ...) {
    (void)level;
    va_list args;
    va_start(args, format);
    fprintf(stderr, "[%s] ", tag);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}
size_t furi_thread_stdout_write(const char* data, size_t size) {
    return fwrite(data, 1, size, stdout);
}
bool cp0_cap_lf_uart_enabled(void) {
    return false;
}
int cp0_cap_lf_uart_line(void) {
    return -1;
}

static int failures;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if(!(cond)) {                                                            \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++;                                                          \
        }                                                                        \
    } while(0)

int main(int argc, char** argv) {
    if(argc < 2) return 2;
    setenv("POCKETRF_CHAMELEON_TTY", argv[1], 1);

    CHECK(cp0_lf_detect() == Cp0LfReaderChameleonUltra);
    CHECK(cp0_lf_caps() == (Cp0LfCanRead | Cp0LfCanEmulate | Cp0LfCanWriteT5577));
    CHECK(cp0_lf_can_read_protocol("EM4100") && cp0_lf_can_read_protocol("H10301"));
    CHECK(!cp0_lf_can_read_protocol("Indala26") && !cp0_lf_can_emulate_protocol("Indala26"));

    Cp0LfTag tag;
    CHECK(cp0_lf_read(Cp0LfReadAll, &tag, 5000, NULL, NULL) == Cp0LfOk);
    const uint8_t em[] = {0x1A, 0x2B, 0x3C, 0x4D, 0x5E};
    CHECK(strcmp(tag.protocol, "EM4100") == 0 && tag.size == 5 && memcmp(tag.data, em, 5) == 0);

    Cp0LfTag hid = {.protocol = "H10301", .data = {123, 0x11, 0xD7}, .size = 3};
    CHECK(cp0_lf_emulate_start(&hid));
    cp0_lf_emulate_stop();

    Cp0LfTag io = {.protocol = "IoProxXSF", .data = {0x65, 0x01, 0x12, 0x34}, .size = 4};
    CHECK(cp0_lf_emulate_start(&io));
    cp0_lf_emulate_stop();

    CHECK(cp0_lf_t5577_write_block(0, 0x00148040));
    CHECK(cp0_lf_t5577_write_block(1, 0xFF8C6526));
    CHECK(!cp0_lf_t5577_write_block(8, 0));

    cp0_lf_release();
    if(failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("lf_chameleon: driver checks passed\n");
    return 0;
}
