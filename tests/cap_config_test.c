/* Host test of the Cap pin configuration: presets, checks, file round trip
 * and rejection of broken files (targets/cp0/furi_hal/cp0_cap_config.c). */
#include <cp0_cap_config.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define CHECK(cond)                                                     \
    do {                                                                \
        if(!(cond)) {                                                   \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++;                                                 \
        }                                                               \
    } while(0)

/* cp0_cap_config.c only needs the data root for cp0_cap_config_path() */
static char data_root[256];
void cp0_data_path(char* out, size_t out_size, const char* relative) {
    snprintf(out, out_size, "%s/%s", data_root, relative);
}

static void write_file(const char* path, const char* text) {
    FILE* f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static void test_presets(void) {
    Cp0CapConfig c;
    cp0_cap_config_defaults(&c, Cp0CapProfileOfficial);
    CHECK(c.power_pin == 26 && c.power_active_high && c.ext_5v);
    CHECK(c.subghz_cs == 7 && c.subghz_gdo0 == 15);
    CHECK(c.antenna == Cp0CapAntennaOfficial && c.ant_sw0 == 14 && c.ant_sw1 == CP0_CAP_PIN_GDO2);
    CHECK(c.nfc && c.nfc_irq == 23);
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    uint64_t lines = cp0_cap_config_lines(&c);
    CHECK(lines == ((1ull << 7) | (1ull << 14) | (1ull << 15) | (1ull << 22) | (1ull << 23) | (1ull << 26)));

    cp0_cap_config_defaults(&c, Cp0CapProfileUnset);
    CHECK(cp0_cap_config_lines(&c) == 0);
    cp0_cap_config_defaults(&c, Cp0CapProfileNone);
    CHECK(cp0_cap_config_lines(&c) == 0); /* iButton is not a Cap line */
    CHECK(c.ibutton == 22);

    /* a new third-party configuration powers nothing and is not 3.3 V-confirmed */
    cp0_cap_config_defaults(&c, Cp0CapProfileCustom);
    CHECK(!c.ext_5v && c.power_pin == CP0_CAP_PIN_NONE && !c.nfc);
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorLogicLevel);
}

static void test_checks(void) {
    Cp0CapConfig c;
    cp0_cap_config_defaults(&c, Cp0CapProfileCustom);
    c.logic_3v3 = true;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);

    c.power_pin = 15; /* GDO0 already */
    Cp0CapCheck r = cp0_cap_config_check(&c);
    CHECK(r.error == Cp0CapErrorPinUsedTwice && r.pin == 15);

    c.power_pin = 3; /* internal I2C */
    r = cp0_cap_config_check(&c);
    CHECK(r.error == Cp0CapErrorPinNotAllowed && r.pin == 3);
    c.power_pin = 2;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorPinNotAllowed);
    c.power_pin = 11; /* SPI clock */
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorPinNotAllowed);
    c.power_pin = 7; /* kernel chip select: only as the CC1101 CS */
    c.subghz_cs = 14;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorPinNotAllowed);
    c.power_pin = 26;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);

    c.nfc = true; /* G22 becomes the NFC CS */
    c.nfc_irq = 22;
    r = cp0_cap_config_check(&c);
    CHECK(r.error == Cp0CapErrorNfcCsTaken && r.pin == 22);
    c.nfc_irq = 23;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    c.nfc_irq = CP0_CAP_PIN_NONE;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNfcIrq);
    c.nfc_irq = 23;

    c.antenna = Cp0CapAntennaCustom;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorAntennaPins);
    c.ant_sw1 = CP0_CAP_PIN_GDO2;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    c.ant_sw0 = CP0_CAP_PIN_GDO2; /* GDO2 only for SW1 */
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorPinNotAllowed);
    c.ant_sw0 = 14; /* the soft chip select */
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorPinUsedTwice);
    c.subghz_cs = 7;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);

    c.subghz_gdo0 = CP0_CAP_PIN_NONE;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorSubghzPins);
    /* Sub-GHz off: its lines no longer count */
    c.subghz = false;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    CHECK(!(cp0_cap_config_lines(&c) & (1ull << 14)));
}

static void test_file(void) {
    char path[512];
    snprintf(path, sizeof(path), "%s/cap.conf", data_root);

    Cp0CapConfig c, back;
    cp0_cap_config_defaults(&c, Cp0CapProfileCustom);
    c.logic_3v3 = true;
    c.power_pin = 26;
    c.power_active_high = false;
    c.subghz_cs = 14;
    c.antenna = Cp0CapAntennaCustom;
    c.ant_sw0 = 23;
    c.ant_sw1 = CP0_CAP_PIN_GDO2;
    c.ant_band[Cp0CapBand315] = 2;
    c.ant_band[Cp0CapBand433] = 1;
    c.ant_band[Cp0CapBand868] = 3;
    c.ibutton = 22;
    CHECK(cp0_cap_config_save_file(&c, path));
    CHECK(cp0_cap_config_load_file(&back, path));
    CHECK(memcmp(&c, &back, sizeof(c)) == 0);

    /* presets keep their fixed pins whatever the file says */
    write_file(
        path,
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: official_cc1101\n"
        "Power_pin: G14\nState: failed\n");
    CHECK(cp0_cap_config_load_file(&back, path));
    CHECK(back.profile == Cp0CapProfileOfficial && back.power_pin == 26 && back.state == Cp0CapStateFailed);

    /* anything broken counts as no configuration: nothing gets powered */
    const char* const broken[] = {
        "Filetype: PocketRF Cap Config\nVersion: 2\nProfile: none\n",
        "Filetype: Something else\nVersion: 1\nProfile: none\n",
        "Filetype: PocketRF Cap Config\nVersion: 1\n",
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: custom\nLogic_3v3: true\nPower_pin: G3\n",
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: custom\nLogic_3v3: maybe\n",
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: custom\nLogic_3v3: true\nUnknown: 1\n",
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: custom\nLogic_3v3: false\n",
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: custom\nLogic_3v3: true\nAntenna_315: 4\n",
    };
    for(size_t i = 0; i < sizeof(broken) / sizeof(broken[0]); i++) {
        write_file(path, broken[i]);
        bool loaded = cp0_cap_config_load_file(&back, path);
        CHECK(!loaded);
        if(loaded) fprintf(stderr, "  accepted broken file %zu\n", i);
        CHECK(back.profile == Cp0CapProfileUnset);
    }
    unlink(path);
    CHECK(!cp0_cap_config_load_file(&back, path));
}

static void test_active(void) {
    char path[512];
    snprintf(path, sizeof(path), "%s/int", data_root);
    mkdir(path, 0755);
    unsetenv("POCKETRF_CAP_PROFILE");
    cp0_cap_config_load_active(); /* no file */
    CHECK(cp0_cap_active()->profile == Cp0CapProfileUnset);
    CHECK(!cp0_cap_subghz_enabled() && !cp0_cap_nfc_enabled());
    CHECK(cp0_cap_role_line(Cp0CapRoleGdo0) == -1);
    CHECK(!cp0_cap_line_claimed(26));

    setenv("POCKETRF_CAP_PROFILE", "official", 1);
    cp0_cap_config_load_active();
    CHECK(cp0_cap_subghz_enabled() && cp0_cap_nfc_enabled());
    CHECK(cp0_cap_role_line(Cp0CapRoleGdo0) == 15);
    CHECK(cp0_cap_role_line(Cp0CapRoleAntSw1) == -1); /* GDO2, not a line */
    CHECK(cp0_cap_line_claimed(26) && cp0_cap_line_claimed(22) && !cp0_cap_line_claimed(2));
    cp0_cap_disable_subghz();
    CHECK(!cp0_cap_subghz_enabled() && cp0_cap_role_line(Cp0CapRoleGdo0) == -1);
    CHECK(cp0_cap_line_claimed(15)); /* still the Cap's: nothing else may drive it */
    unsetenv("POCKETRF_CAP_PROFILE");
}

/* 125 kHz UART reader: any selectable line, kept with every profile, may
 * share a line with the Cap (the app warns), never an internal line */
static void test_lf_uart(void) {
    char path[512];
    snprintf(path, sizeof(path), "%s/cap_lf.conf", data_root);
    Cp0CapConfig c, back;

    cp0_cap_config_defaults(&c, Cp0CapProfileOfficial);
    CHECK(c.lf_uart_rx == CP0_CAP_PIN_NONE && !cp0_cap_config_lf_overlaps(&c));
    c.lf_uart_rx = 15; /* official GDO0 is G15: allowed, flagged as shared */
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    CHECK(cp0_cap_config_lf_overlaps(&c));
    c.lf_uart_rx = 26; /* official power pin */
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone && cp0_cap_config_lf_overlaps(&c));
    CHECK(cp0_cap_config_save_file(&c, path));
    CHECK(cp0_cap_config_load_file(&back, path));
    CHECK(back.profile == Cp0CapProfileOfficial && back.lf_uart_rx == 26);

    /* internal lines (I2C G2/G3, SPI G9-G11) are never allowed */
    const int8_t bad[] = {2, 3, 9, 10, 11, 12, 27};
    for(size_t i = 0; i < sizeof(bad); i++) {
        c.lf_uart_rx = bad[i];
        Cp0CapCheck r = cp0_cap_config_check(&c);
        CHECK(r.error == Cp0CapErrorPinNotAllowed && r.pin == bad[i]);
    }

    cp0_cap_config_defaults(&c, Cp0CapProfileNone);
    c.lf_uart_rx = 23;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone && !cp0_cap_config_lf_overlaps(&c));
    CHECK((cp0_cap_config_lines(&c) >> 23) & 1u);
    c.lf_uart_rx = 22; /* the default iButton line */
    CHECK(cp0_cap_config_lf_overlaps(&c));
    c.lf_uart_rx = 7;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    CHECK(cp0_cap_config_save_file(&c, path));
    CHECK(cp0_cap_config_load_file(&back, path));
    CHECK(back.profile == Cp0CapProfileNone && back.lf_uart_rx == 7);

    cp0_cap_config_defaults(&c, Cp0CapProfileCustom);
    c.logic_3v3 = true;
    c.lf_uart_rx = 14;
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    CHECK(cp0_cap_config_save_file(&c, path));
    CHECK(cp0_cap_config_load_file(&back, path));
    CHECK(back.lf_uart_rx == 14 && back.subghz_gdo0 == 15);

    /* a hand-edited file with an internal line is refused: nothing powered */
    FILE* f = fopen(path, "w");
    fputs(
        "Filetype: PocketRF Cap Config\nVersion: 1\nProfile: none\n"
        "Lf_uart_rx: G3\nState: probed\n",
        f);
    fclose(f);
    CHECK(!cp0_cap_config_load_file(&back, path));

    /* files from before the reader setting load with it off */
    f = fopen(path, "w");
    fputs("Filetype: PocketRF Cap Config\nVersion: 1\nProfile: none\nState: probed\n", f);
    fclose(f);
    CHECK(cp0_cap_config_load_file(&back, path) && back.lf_uart_rx == CP0_CAP_PIN_NONE);
}

/* NRF24 + CC1101 Cap made for the Cardputer-Adv EXT header */
static void test_nrf24_cc1101(void) {
    Cp0CapConfig c;
    cp0_cap_config_nrf24_cc1101(&c);
    CHECK(c.profile == Cp0CapProfileCustom && c.logic_3v3 && c.ext_5v);
    CHECK(c.subghz && c.subghz_cs == 15 && c.subghz_gdo0 == 14 && !c.nfc);
    CHECK(c.antenna == Cp0CapAntennaNone && c.power_pin == CP0_CAP_PIN_NONE);
    CHECK(c.other_cs == 23);
    CHECK(cp0_cap_config_check(&c).error == Cp0CapErrorNone);
    CHECK(cp0_cap_config_lines(&c) == ((1ull << 14) | (1ull << 15) | (1ull << 23)));

    /* the held-high chip select is a Cap line like the others */
    Cp0CapConfig d = c;
    d.other_cs = 15;
    CHECK(cp0_cap_config_check(&d).error == Cp0CapErrorPinUsedTwice);
    d.other_cs = 7; /* kernel CS of spidev0.1 */
    CHECK(cp0_cap_config_check(&d).error == Cp0CapErrorPinNotAllowed);

    char path[300];
    snprintf(path, sizeof(path), "%s/nrf24.conf", data_root);
    CHECK(cp0_cap_config_save_file(&c, path));
    Cp0CapConfig back;
    CHECK(cp0_cap_config_load_file(&back, path));
    CHECK(back.other_cs == 23 && back.subghz_cs == 15 && back.subghz_gdo0 == 14 && back.ext_5v);

    /* a preset ignores the line */
    cp0_cap_config_defaults(&d, Cp0CapProfileOfficial);
    CHECK(d.other_cs == CP0_CAP_PIN_NONE);

    CHECK(cp0_cap_ext_pin(26) == 1 && cp0_cap_ext_pin(23) == 3 && cp0_cap_ext_pin(14) == 12);
    CHECK(cp0_cap_ext_pin(15) == 14 && cp0_cap_ext_pin(7) == 13 && cp0_cap_ext_pin(5) == 0);
    CHECK(cp0_cap_ext_pin(CP0_CAP_PIN_NONE) == 0);
}

int main(void) {
    snprintf(data_root, sizeof(data_root), "/tmp/cap_config_test.%d", (int)getpid());
    mkdir(data_root, 0755);
    test_presets();
    test_checks();
    test_file();
    test_active();
    test_lf_uart();
    test_nrf24_cc1101();
    char cmd[300];
    snprintf(cmd, sizeof(cmd), "rm -rf %s", data_root);
    if(system(cmd) != 0) {
    }
    if(failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("cap_config: all checks passed\n");
    return 0;
}
