/* Host test of the 125 kHz reader glue (targets/cp0/furi_hal/cp0_lf_map.c):
 * Chameleon <-> Flipper card layouts, Chameleon frames, UART reader frames. */
#include <cp0_lf.h>
#include <cp0_lf_chameleon.h>

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if(!(cond)) {                                                            \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++;                                                          \
        }                                                                        \
    } while(0)

static bool tag_is(const Cp0LfTag* t, const char* protocol, const uint8_t* data, size_t size) {
    return strcmp(t->protocol, protocol) == 0 && t->size == size && memcmp(t->data, data, size) == 0;
}

static void test_scans(void) {
    Cp0LfTag t;
    /* EM410x: type 103 (RF/64) + 5 bytes */
    const uint8_t em[] = {0x00, 103, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E};
    const uint8_t em_data[] = {0x1A, 0x2B, 0x3C, 0x4D, 0x5E};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_EM410X_SCAN, em, sizeof(em), &t));
    CHECK(tag_is(&t, "EM4100", em_data, 5));
    const uint8_t em32[] = {0x00, 102, 1, 2, 3, 4, 5};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_EM410X_SCAN, em32, sizeof(em32), &t));
    CHECK(strcmp(t.protocol, "EM4100/32") == 0);
    const uint8_t em_bad[] = {0x00, 99, 1, 2, 3, 4, 5};
    CHECK(!cp0_lf_from_chameleon(CHAMELEON_CMD_EM410X_SCAN, em_bad, sizeof(em_bad), &t));

    /* HID H10301: FC 123, CN 4567 */
    uint8_t hid[16] = {1, 0, 0, 0, 123, 0, 0, 0, 0x11, 0xD7, 0, 0, 0};
    const uint8_t h10301[] = {123, 0x11, 0xD7};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_HIDPROX_SCAN, hid, sizeof(hid), &t));
    CHECK(tag_is(&t, "H10301", h10301, 3));
    hid[0] = 2; /* another Wiegand format: no Flipper protocol here */
    CHECK(!cp0_lf_from_chameleon(CHAMELEON_CMD_HIDPROX_SCAN, hid, sizeof(hid), &t));

    /* ioProx: Chameleon version, FC, CN; Flipper FC, version, CN */
    const uint8_t io[16] = {0x01, 0x65, 0x12, 0x34};
    const uint8_t io_data[] = {0x65, 0x01, 0x12, 0x34};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_IOPROX_SCAN, io, sizeof(io), &t));
    CHECK(tag_is(&t, "IoProxXSF", io_data, 4));

    const uint8_t vk[] = {0xDE, 0xAD, 0xBE, 0xEF};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_VIKING_SCAN, vk, 4, &t));
    CHECK(tag_is(&t, "Viking", vk, 4));

    const uint8_t jb[] = {0x12, 0x34, 0x56, 0x78, 0x9A};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_JABLOTRON_SCAN, jb, 5, &t));
    CHECK(tag_is(&t, "Jablotron", jb, 5));

    const uint8_t pac[] = {'C', 'A', 'F', 'E', '0', '1', '2', 'f'};
    const uint8_t pac_data[] = {0xCA, 0xFE, 0x01, 0x2F};
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_PAC_SCAN, pac, 8, &t));
    CHECK(tag_is(&t, "PAC/Stanley", pac_data, 4));
    const uint8_t pac_bad[] = {'C', 'A', 'F', 'E', '0', '1', '2', 'x'};
    CHECK(!cp0_lf_from_chameleon(CHAMELEON_CMD_PAC_SCAN, pac_bad, 8, &t));
}

static void test_emulate_payloads(void) {
    Cp0LfTag t = {.protocol = "H10301", .data = {123, 0x11, 0xD7}, .size = 3};
    uint8_t p[16];
    uint16_t cmd = 0;
    CHECK(cp0_lf_to_chameleon_emu(&t, &cmd, p, sizeof(p)) == 13);
    const uint8_t hid[13] = {1, 0, 0, 0, 123, 0, 0, 0, 0x11, 0xD7, 0, 0, 0};
    CHECK(cmd == CHAMELEON_CMD_HIDPROX_SET_EMU_ID && memcmp(p, hid, 13) == 0);
    /* and back: what the Chameleon emulates is what it would read */
    Cp0LfTag back;
    CHECK(cp0_lf_from_chameleon(CHAMELEON_CMD_HIDPROX_SCAN, p, 13, &back));
    CHECK(tag_is(&back, "H10301", t.data, 3));

    Cp0LfTag io = {.protocol = "IoProxXSF", .data = {0x65, 0x01, 0x12, 0x34}, .size = 4};
    CHECK(cp0_lf_to_chameleon_emu(&io, &cmd, p, sizeof(p)) == 4);
    CHECK(cmd == CHAMELEON_CMD_IOPROX_COMPOSE_ID && p[0] == 0x01 && p[1] == 0x65 && p[2] == 0x12);

    Cp0LfTag pac = {.protocol = "PAC/Stanley", .data = {0xCA, 0xFE, 0x01, 0x2F}, .size = 4};
    CHECK(cp0_lf_to_chameleon_emu(&pac, &cmd, p, sizeof(p)) == 8);
    CHECK(cmd == CHAMELEON_CMD_PAC_SET_EMU_ID && memcmp(p, "CAFE012F", 8) == 0);

    Cp0LfTag em = {.protocol = "EM4100", .data = {1, 2, 3, 4, 5}, .size = 5};
    CHECK(cp0_lf_to_chameleon_emu(&em, &cmd, p, sizeof(p)) == 5);
    CHECK(cmd == CHAMELEON_CMD_EM410X_SET_EMU_ID && memcmp(p, em.data, 5) == 0);

    Cp0LfTag indala = {.protocol = "Indala26", .size = 4};
    CHECK(cp0_lf_to_chameleon_emu(&indala, &cmd, p, sizeof(p)) == 0);
    CHECK(cp0_lf_chameleon_tag_type("Indala26") == 0);
    CHECK(cp0_lf_chameleon_tag_type("EM4100") == CHAMELEON_TAG_EM410X);
}

static void test_frames(void) {
    /* GET_APP_VERSION as the Chameleon CLI builds it */
    uint8_t f[32];
    size_t n = cp0_lf_chameleon_frame(CHAMELEON_CMD_GET_APP_VERSION, NULL, 0, f, sizeof(f));
    const uint8_t want[] = {0x11, 0xEF, 0x03, 0xE8, 0x00, 0x00, 0x00, 0x00, 0x15, 0x00};
    CHECK(n == sizeof(want) && memcmp(f, want, n) == 0);

    /* a reply: noise, then EM410X_SCAN status 0x40 with 7 bytes */
    uint8_t data[] = {0x00, 103, 1, 2, 3, 4, 5};
    uint8_t buf[64] = {0xAA, 0xBB};
    n = cp0_lf_chameleon_frame(CHAMELEON_CMD_EM410X_SCAN, data, sizeof(data), buf + 2, sizeof(buf) - 2);
    buf[2 + 4] = 0x00; /* status 0x0040: patch it in and fix LRC2 / LRC3 */
    buf[2 + 5] = 0x40;
    uint8_t sum = 0;
    for(int i = 0; i < 8; i++) sum += buf[2 + i];
    buf[2 + 8] = (uint8_t)(0x100 - sum);
    sum = 0;
    for(size_t i = 0; i < n - 1; i++) sum += buf[2 + i];
    buf[2 + n - 1] = (uint8_t)(0x100 - sum);

    Cp0LfChameleonReply r;
    CHECK(cp0_lf_chameleon_parse(buf, 2 + n, &r) == -2);
    CHECK(cp0_lf_chameleon_parse(buf + 2, 5, &r) == 0); /* incomplete */
    CHECK(cp0_lf_chameleon_parse(buf + 2, n, &r) == (int)n);
    CHECK(r.cmd == CHAMELEON_CMD_EM410X_SCAN && r.status == 0x40 && r.size == sizeof(data));
    CHECK(memcmp(r.data, data, sizeof(data)) == 0);
    buf[2 + n - 1] ^= 1; /* bad data LRC */
    CHECK(cp0_lf_chameleon_parse(buf + 2, n, &r) < 0);
}

static void test_uart(void) {
    Cp0LfTag t;
    /* 0x1A 0x2B 0x3C 0x4D 0x5E, XOR = 0x4E... computed below */
    uint8_t x = 0x1A ^ 0x2B ^ 0x3C ^ 0x4D ^ 0x5E;
    char frame[32];
    snprintf(frame, sizeof(frame), "\x02" "1A2B3C4D5E%02X\x03", x);
    const uint8_t want[] = {0x1A, 0x2B, 0x3C, 0x4D, 0x5E};
    CHECK(cp0_lf_from_uart_frame((const uint8_t*)frame, 14, &t));
    CHECK(tag_is(&t, "EM4100", want, 5));
    /* ID-12LA: CR LF before ETX */
    snprintf(frame, sizeof(frame), "\x02" "1A2B3C4D5E%02X\r\n\x03", x);
    CHECK(cp0_lf_from_uart_frame((const uint8_t*)frame, 16, &t));
    /* bad checksum */
    snprintf(frame, sizeof(frame), "\x02" "1A2B3C4D5E%02X\x03", (uint8_t)(x ^ 1));
    CHECK(!cp0_lf_from_uart_frame((const uint8_t*)frame, 14, &t));
    /* short */
    CHECK(!cp0_lf_from_uart_frame((const uint8_t*)"\x02" "1A2B\x03", 6, &t));
}

/* Edges of 8N1 bytes at 9600 baud, with timestamp jitter, back to bytes. */
static size_t edges_of(const uint8_t* bytes, size_t n, uint64_t t, uint64_t gap_ns, uint64_t* et, uint8_t* el, unsigned* seed) {
    const uint64_t bit = 1000000000ull / 9600;
    size_t m = 0;
    uint8_t level = 1;
    for(size_t i = 0; i < n; i++) {
        uint8_t bits[10];
        bits[0] = 0;
        for(int b = 0; b < 8; b++) bits[1 + b] = (bytes[i] >> b) & 1;
        bits[9] = 1;
        for(int b = 0; b < 10; b++) {
            if(bits[b] != level) {
                level = bits[b];
                *seed = *seed * 1103515245u + 12345u;
                int64_t jitter = (int64_t)((*seed >> 8) % 40001) - 20000; /* +-20 us */
                et[m] = t + (uint64_t)b * bit + (uint64_t)jitter;
                el[m++] = level;
            }
        }
        t += 10 * bit + gap_ns;
    }
    return m;
}

static void test_softuart(void) {
    const uint8_t frame[] = {0x02, '1', '2', '0', '0', '3', 'F', '7', 'A', '1', 'B', '2', '6', 0x03};
    static uint64_t et[400];
    static uint8_t el[400];
    unsigned seed = 1;
    for(int round = 0; round < 50; round++) {
        size_t m = edges_of(frame, sizeof(frame), 5000000, round % 3 ? 0 : 300000, et, el, &seed);
        Cp0LfSoftUart s;
        cp0_lf_softuart_init(&s, 9600, 1);
        uint8_t out[32];
        size_t n = 0;
        for(size_t i = 0; i < m; i++) n += cp0_lf_softuart_edge(&s, et[i], el[i], out + n, sizeof(out) - n);
        n += cp0_lf_softuart_flush(&s, et[m - 1] + 5000000, out + n, sizeof(out) - n);
        CHECK(n == sizeof(frame) && memcmp(out, frame, n) == 0);
    }
    /* a missed edge loses that byte only */
    size_t m = edges_of(frame, 3, 1000000, 0, et, el, &seed);
    Cp0LfSoftUart s;
    cp0_lf_softuart_init(&s, 9600, 1);
    uint8_t out[8];
    size_t n = 0;
    for(size_t i = 0; i < m; i++) {
        if(i == 2) continue; /* drop an edge inside byte 0 */
        n += cp0_lf_softuart_edge(&s, et[i], el[i], out + n, sizeof(out) - n);
    }
    n += cp0_lf_softuart_flush(&s, et[m - 1] + 5000000, out + n, sizeof(out) - n);
    CHECK(n >= 1 && out[n - 1] == '2');
    CHECK(n <= 2);
    /* a short glitch is not a byte */
    cp0_lf_softuart_init(&s, 9600, 1);
    n = cp0_lf_softuart_edge(&s, 1000, 0, out, sizeof(out));
    n += cp0_lf_softuart_edge(&s, 5000, 1, out, sizeof(out));
    n += cp0_lf_softuart_flush(&s, 10000000, out, sizeof(out));
    CHECK(n == 0);
}

int main(void) {
    test_scans();
    test_emulate_payloads();
    test_frames();
    test_uart();
    test_softuart();
    if(failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("lf_map: all checks passed\n");
    return 0;
}
