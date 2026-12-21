/* Drives the Chameleon 13.56 MHz glue (cp0_nfc_chameleon_cmd.c,
 * cp0_nfc_chameleon_emu.c) against tests/nfc/fake_chameleon_hf.py on a pseudo
 * terminal: raw ISO14443A frames (an NTAG213 read the way the Flipper poller
 * does it), MIFARE Classic through the Chameleon's Crypto1, and emulation
 * from slot 8 with the slot given back. tests/nfc/run.sh checks the fake's
 * final state. */
#include <cp0_chameleon.h>
#include <cp0_lf.h>
#include <cp0_nfc.h>
#include <furi.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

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
#define CHECK(cond)                                                                  \
    do {                                                                             \
        if(!(cond)) {                                                                \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++;                                                              \
        }                                                                            \
    } while(0)

static void crc_a(const uint8_t* data, size_t size, uint8_t* out) {
    uint16_t crc = 0x6363;
    for(size_t i = 0; i < size; i++) {
        uint8_t b = data[i] ^ (uint8_t)crc;
        b ^= (uint8_t)(b << 4);
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ (b >> 4));
    }
    out[0] = (uint8_t)crc;
    out[1] = (uint8_t)(crc >> 8);
}

/* one frame as the HAL sends it; returns the answer length (0: none) */
static size_t trx(const uint8_t* tx, size_t bits, uint8_t* rx) {
    uint16_t status = 0xFF;
    size_t n = CP0_NFC_CU_FRAME_MAX;
    bool replied = cp0_nfc_cu_raw(
        CP0_NFC_CU_RAW_ACTIVATE_FIELD | CP0_NFC_CU_RAW_WAIT_RESPONSE | CP0_NFC_CU_RAW_KEEP_FIELD,
        5,
        tx,
        bits,
        &status,
        rx,
        &n);
    CHECK(replied);
    return (replied && status == 0) ? n : 0;
}

static size_t trx_crc(uint8_t* tx, size_t size, uint8_t* rx) {
    crc_a(tx, size, &tx[size]);
    return trx(tx, (size + 2) * 8, rx);
}

int main(int argc, char** argv) {
    if(argc < 2) return 2;
    setenv("POCKETRF_CHAMELEON_TTY", argv[1], 1);

    CHECK(cp0_chameleon_reader_acquire());

    /* NTAG213 read, frame by frame */
    uint8_t rx[CP0_NFC_CU_FRAME_MAX];
    const uint8_t reqa = 0x26;
    CHECK(trx(&reqa, 7, rx) == 2 && rx[0] == 0x44 && rx[1] == 0x00);
    const uint8_t sdd1[2] = {0x93, 0x20};
    CHECK(trx(sdd1, 16, rx) == 5 && rx[0] == 0x88 && rx[1] == 0x04);
    uint8_t sel1[9] = {0x93, 0x70};
    memcpy(&sel1[2], rx, 5);
    CHECK(trx_crc(sel1, 7, rx) == 3 && (rx[0] & 0x04));
    const uint8_t sdd2[2] = {0x95, 0x20};
    CHECK(trx(sdd2, 16, rx) == 5 && rx[0] == 0x33);
    uint8_t sel2[9] = {0x95, 0x70};
    memcpy(&sel2[2], rx, 5);
    CHECK(trx_crc(sel2, 7, rx) == 3 && rx[0] == 0x00);
    uint8_t get_version[3] = {0x60};
    CHECK(trx_crc(get_version, 1, rx) == 10 && rx[6] == 0x0F);
    uint8_t read4[4] = {0x30, 4};
    CHECK(trx_crc(read4, 2, rx) == 18 && rx[0] == 4 && rx[15] == 7);
    uint8_t hlta[4] = {0x50, 0x00};
    CHECK(trx_crc(hlta, 2, rx) == 0);

    /* MIFARE Classic */
    const uint8_t key[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const uint8_t wrong[6] = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5};
    CHECK(cp0_nfc_cu_mf1_auth(4, false, key) == Cp0NfcCuOk);
    CHECK(cp0_nfc_cu_mf1_auth(4, true, wrong) == Cp0NfcCuAuthFailed);
    uint8_t block[16];
    CHECK(cp0_nfc_cu_mf1_read(5, false, key, block) == Cp0NfcCuOk && block[0] == 0x50);
    const uint8_t data[16] = {
        0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
        0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    CHECK(cp0_nfc_cu_mf1_write(4, false, key, data) == Cp0NfcCuOk);
    CHECK(cp0_nfc_cu_mf1_read(4, false, key, block) == Cp0NfcCuOk && !memcmp(block, data, 16));

    /* emulation: a 1K, then an NTAG213; slot 8 given back each time */
    static uint8_t blocks[64 * 16];
    Cp0NfcCuEmu mfc = {
        .tag_type = 1001,
        .is_mf1 = true,
        .uid = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66},
        .uid_len = 7,
        .atqa = {0x44, 0x00},
        .sak = 0x08,
        .data = blocks,
        .block_count = 64,
    };
    CHECK(cp0_nfc_cu_emulate_start(&mfc));
    CHECK(cp0_nfc_cu_emulating());
    /* MFKey32: the reader's logged auth attempts (block 4, key A then B) */
    CHECK(cp0_nfc_cu_detection_count() == 2);
    Cp0NfcCuAuthLog logs[4];
    size_t got = cp0_nfc_cu_detection_poll(0, logs, 4);
    CHECK(got == 2);
    CHECK(logs[0].block == 4 && !logs[0].key_b && logs[0].nt[0] == 0x11);
    CHECK(logs[1].key_b && logs[1].ar[3] == 0xDD);
    got = cp0_nfc_cu_detection_poll(1, logs, 4);
    CHECK(got == 1 && logs[0].key_b);
    cp0_nfc_cu_emulate_stop();
    CHECK(!cp0_nfc_cu_emulating());

    static uint8_t pages[45 * 4];
    const uint8_t version[8] = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, 0x0F, 0x03};
    const uint8_t signature[32] = {0};
    Cp0NfcCuEmu ntag = {
        .tag_type = 1100,
        .uid = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66},
        .uid_len = 7,
        .atqa = {0x44, 0x00},
        .sak = 0x00,
        .data = pages,
        .page_count = 45,
        .version = version,
        .signature = signature,
    };
    CHECK(cp0_nfc_cu_emulate_start(&ntag));
    /* the reader comes back after emulation */
    cp0_nfc_cu_emulate_stop();
    CHECK(cp0_chameleon_reader_acquire());
    CHECK(trx(&reqa, 7, rx) == 2);

    cp0_nfc_cu_release();
    if(failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("nfc_chameleon: driver checks passed\n");
    return 0;
}
