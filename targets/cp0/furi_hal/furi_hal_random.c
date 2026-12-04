#include <furi_hal_random.h>
#include <furi.h>
#include <sys/random.h>

void furi_hal_random_init(void) {
}

uint32_t furi_hal_random_get(void) {
    uint32_t v;
    furi_hal_random_fill_buf((uint8_t*)&v, sizeof(v));
    return v;
}

void furi_hal_random_fill_buf(uint8_t* buf, uint32_t len) {
    size_t done = 0;
    while(done < len) {
        ssize_t n = getrandom(buf + done, len - done, 0);
        furi_check(n > 0);
        done += n;
    }
}

void srand(unsigned seed) {
    UNUSED(seed);
}

int rand(void) {
    return (int)(furi_hal_random_get() & RAND_MAX);
}

long random(void) {
    return (long)(furi_hal_random_get() & 0x7FFFFFFF);
}
