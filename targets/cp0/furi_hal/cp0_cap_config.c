/* Cap pin configuration: defaults, int/cap.conf parsing, checks and the
 * configuration of this run. See cp0_cap_config.h.
 *
 * cap.conf is FlipperFormat-style text ("Key: value" lines) so it can be read
 * before the Storage service runs and edited by hand:
 *
 *   Filetype: PocketRF Cap Config
 *   Version: 1
 *   Profile: custom              official_cc1101 | custom | none
 *   Logic_3v3: true
 *   Ext_5v: false
 *   Power_pin: none              G<n> | none
 *   Power_active_high: true
 *   Subghz: true
 *   Subghz_cs: G7
 *   Subghz_gdo0: G15
 *   Antenna_switch: none         none | official | custom
 *   Antenna_sw0: none
 *   Antenna_sw1: none            G<n> | GDO2 | none
 *   Antenna_315: 0               SW0 level + 2 * SW1 level
 *   Antenna_433: 0
 *   Antenna_868: 0
 *   Nfc: false
 *   Nfc_irq: G23
 *   Ibutton_pin: none
 *   State: unverified            written by PocketRF: unverified | probed | failed
 *
 * Anything unknown or out of range makes the whole file count as missing:
 * nothing is powered and the user is asked again.
 */
#include <cp0_cap_config.h>
#include <cp0_platform.h>

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define CAP_FILETYPE "PocketRF Cap Config"
#define CAP_VERSION  1

const int8_t cp0_cap_selectable_lines[] = {7, 14, 15, 22, 23, 26};
const size_t cp0_cap_selectable_lines_count =
    sizeof(cp0_cap_selectable_lines) / sizeof(cp0_cap_selectable_lines[0]);

void cp0_cap_config_defaults(Cp0CapConfig* c, Cp0CapProfile profile) {
    memset(c, 0, sizeof(*c));
    c->profile = profile;
    c->logic_3v3 = false;
    c->power_pin = CP0_CAP_PIN_NONE;
    c->power_active_high = true;
    c->subghz_cs = CP0_CAP_PIN_NONE;
    c->subghz_gdo0 = CP0_CAP_PIN_NONE;
    c->antenna = Cp0CapAntennaNone;
    c->ant_sw0 = CP0_CAP_PIN_NONE;
    c->ant_sw1 = CP0_CAP_PIN_NONE;
    c->nfc_irq = CP0_CAP_PIN_NONE;
    c->other_cs = CP0_CAP_PIN_NONE;
    c->ibutton = CP0_CAP_PIN_NONE;
    c->lf_uart_rx = CP0_CAP_PIN_NONE;
    c->state = Cp0CapStateUnverified;

    switch(profile) {
    case Cp0CapProfileOfficial:
        /* CardputerZero Cap CC1101 (+ ST25R3916): what PocketRF always did */
        c->logic_3v3 = true;
        c->ext_5v = true;
        c->power_pin = 26;
        c->subghz = true;
        c->subghz_cs = CP0_CAP_SUBGHZ_KERNEL_CS_LINE;
        c->subghz_gdo0 = 15;
        c->antenna = Cp0CapAntennaOfficial;
        c->ant_sw0 = 14;
        c->ant_sw1 = CP0_CAP_PIN_GDO2;
        c->ant_band[Cp0CapBand315] = 2; /* SW0 0, SW1 1 */
        c->ant_band[Cp0CapBand433] = 1; /* SW0 1, SW1 0 */
        c->ant_band[Cp0CapBand868] = 3; /* SW0 1, SW1 1 */
        c->nfc = true;
        c->nfc_irq = 23;
        c->state = Cp0CapStateProbed;
        break;
    case Cp0CapProfileCustom:
        /* a common DIY CC1101 wiring; nothing is powered before it is saved */
        c->subghz = true;
        c->subghz_cs = CP0_CAP_SUBGHZ_KERNEL_CS_LINE;
        c->subghz_gdo0 = 15;
        c->nfc_irq = 23;
        break;
    case Cp0CapProfileNone:
        c->ibutton = 22; /* DIY 1-Wire probe on EXT pin 5, as before */
        c->state = Cp0CapStateProbed;
        break;
    case Cp0CapProfileUnset:
        break;
    }
}

void cp0_cap_config_nrf24_cc1101(Cp0CapConfig* c) {
    cp0_cap_config_defaults(c, Cp0CapProfileCustom);
    c->logic_3v3 = true; /* both chips are 3.3 V parts behind the board's regulator */
    c->ext_5v = true; /* the board takes 5 V from the EXT 5V OUT pin */
    c->subghz = true;
    c->subghz_cs = 15; /* EXT pin 14 (Adv G15) */
    c->subghz_gdo0 = 14; /* EXT pin 12 (Adv G13) */
    c->antenna = Cp0CapAntennaNone; /* one 433 MHz antenna, no switch */
    c->nfc = false;
    c->nfc_irq = CP0_CAP_PIN_NONE;
    c->other_cs = 23; /* nRF24 CSN, EXT pin 3 (Adv G4) */
}

/* EXT 2.54-14P header: BCM line -> pin (pins 2, 4, 6 are 5 V in, GND, 5 V out). */
int cp0_cap_ext_pin(int8_t line) {
    static const int8_t lines[] = {26, -1, 23, -1, 22, -1, 11, 2, 10, 3, 9, 14, 7, 15};
    if(line < 0) return 0;
    for(size_t i = 0; i < sizeof(lines); i++) {
        if(lines[i] == line) return (int)i + 1;
    }
    return 0;
}

const char* cp0_cap_pin_name(int8_t pin) {
    static const char* const names[] = {
        "G0",  "G1",  "G2",  "G3",  "G4",  "G5",  "G6",  "G7",  "G8",  "G9",
        "G10", "G11", "G12", "G13", "G14", "G15", "G16", "G17", "G18", "G19",
        "G20", "G21", "G22", "G23", "G24", "G25", "G26", "G27"};
    if(pin == CP0_CAP_PIN_GDO2) return "GDO2";
    if(pin >= 0 && (size_t)pin < sizeof(names) / sizeof(names[0])) return names[pin];
    return "None";
}

bool cp0_cap_pin_parse(const char* text, int8_t* pin) {
    if(strcasecmp(text, "none") == 0) {
        *pin = CP0_CAP_PIN_NONE;
        return true;
    }
    if(strcasecmp(text, "gdo2") == 0) {
        *pin = CP0_CAP_PIN_GDO2;
        return true;
    }
    if((text[0] == 'G' || text[0] == 'g') && isdigit((unsigned char)text[1])) {
        char* end = NULL;
        long n = strtol(text + 1, &end, 10);
        if(*end == '\0' && n >= 0 && n <= 27) {
            *pin = (int8_t)n;
            return true;
        }
    }
    return false;
}

static bool line_selectable(int8_t line) {
    for(size_t i = 0; i < cp0_cap_selectable_lines_count; i++) {
        if(cp0_cap_selectable_lines[i] == line) return true;
    }
    return false;
}

bool cp0_cap_line_allowed(Cp0CapRole role, int8_t line) {
    if(line == CP0_CAP_PIN_NONE) return true;
    if(line == CP0_CAP_PIN_GDO2) return role == Cp0CapRoleAntSw1;
    if(!line_selectable(line)) return false;
    /* G7 is the kernel's chip select of spidev0.1: only that chip select */
    if(line == CP0_CAP_SUBGHZ_KERNEL_CS_LINE) return role == Cp0CapRoleSubghzCs;
    return true;
}

static int8_t config_role(const Cp0CapConfig* c, Cp0CapRole role) {
    switch(role) {
    case Cp0CapRoleGdo0:
        return c->subghz ? c->subghz_gdo0 : CP0_CAP_PIN_NONE;
    case Cp0CapRoleAntSw0:
        return c->subghz && c->antenna != Cp0CapAntennaNone ? c->ant_sw0 : CP0_CAP_PIN_NONE;
    case Cp0CapRoleAntSw1:
        return c->subghz && c->antenna != Cp0CapAntennaNone ? c->ant_sw1 : CP0_CAP_PIN_NONE;
    case Cp0CapRoleNfcIrq:
        return c->nfc ? c->nfc_irq : CP0_CAP_PIN_NONE;
    case Cp0CapRoleIbutton:
        return c->ibutton;
    case Cp0CapRolePower:
        return c->power_pin;
    case Cp0CapRoleSubghzCs:
        return c->subghz ? c->subghz_cs : CP0_CAP_PIN_NONE;
    case Cp0CapRoleOtherCs:
        return c->other_cs;
    default:
        return CP0_CAP_PIN_NONE;
    }
}

static uint64_t cap_lines(const Cp0CapConfig* c);

Cp0CapCheck cp0_cap_config_check(const Cp0CapConfig* c) {
    Cp0CapCheck r = {.error = Cp0CapErrorNone, .pin = CP0_CAP_PIN_NONE};
    /* the 125 kHz reader may take any selectable line, also one of the Cap's:
     * PocketRF only listens on it (the settings app warns about a shared line) */
    if(c->lf_uart_rx != CP0_CAP_PIN_NONE && !line_selectable(c->lf_uart_rx)) {
        r.error = Cp0CapErrorPinNotAllowed;
        r.pin = c->lf_uart_rx;
        return r;
    }
    if(c->profile != Cp0CapProfileCustom) return r; /* presets are fixed */
    if(!c->logic_3v3) {
        r.error = Cp0CapErrorLogicLevel;
        return r;
    }
    if(c->subghz && (c->subghz_cs < 0 || c->subghz_gdo0 < 0)) {
        r.error = Cp0CapErrorSubghzPins;
        return r;
    }
    if(c->nfc && c->nfc_irq < 0) {
        r.error = Cp0CapErrorNfcIrq;
        return r;
    }
    if(c->subghz && c->antenna == Cp0CapAntennaCustom && c->ant_sw0 < 0 &&
       c->ant_sw1 == CP0_CAP_PIN_NONE) {
        r.error = Cp0CapErrorAntennaPins;
        return r;
    }
    uint64_t used = 0;
    if(c->nfc) used |= 1ull << CP0_CAP_NFC_CS_LINE;
    for(int role = 0; role < Cp0CapRoleCount; role++) {
        int8_t line = config_role(c, (Cp0CapRole)role);
        if(line == CP0_CAP_PIN_NONE) continue;
        if(!cp0_cap_line_allowed((Cp0CapRole)role, line)) {
            r.error = Cp0CapErrorPinNotAllowed;
            r.pin = line;
            return r;
        }
        if(line == CP0_CAP_PIN_GDO2) {
            if(!c->subghz) {
                r.error = Cp0CapErrorGdo2NeedsSubghz;
                return r;
            }
            continue;
        }
        if(c->nfc && line == CP0_CAP_NFC_CS_LINE) {
            r.error = Cp0CapErrorNfcCsTaken;
            r.pin = line;
            return r;
        }
        if(used & (1ull << line)) {
            r.error = Cp0CapErrorPinUsedTwice;
            r.pin = line;
            return r;
        }
        used |= 1ull << line;
    }
    return r;
}

/* Lines of the Cap itself (whatever the profile says, Unset = none). */
static uint64_t cap_lines(const Cp0CapConfig* c) {
    uint64_t used = 0;
    if(c->profile == Cp0CapProfileUnset) return 0;
    if(c->nfc) used |= 1ull << CP0_CAP_NFC_CS_LINE;
    for(int role = 0; role < Cp0CapRoleCount; role++) {
        int8_t line = config_role(c, (Cp0CapRole)role);
        /* iButton is a user probe, not part of the Cap: other apps may share it */
        if(line >= 0 && role != Cp0CapRoleIbutton) used |= 1ull << line;
    }
    return used;
}

bool cp0_cap_config_lf_overlaps(const Cp0CapConfig* c) {
    if(c->lf_uart_rx < 0) return false;
    return ((cap_lines(c) >> c->lf_uart_rx) & 1u) || c->ibutton == c->lf_uart_rx;
}

uint64_t cp0_cap_config_lines(const Cp0CapConfig* c) {
    uint64_t used = cap_lines(c);
    /* the 125 kHz reader's TX drives its line: no other app may drive it */
    if(c->profile != Cp0CapProfileUnset && c->lf_uart_rx >= 0) used |= 1ull << c->lf_uart_rx;
    return used;
}

/* ---- file ---- */

static const char* const profile_names[] = {
    [Cp0CapProfileUnset] = "unset",
    [Cp0CapProfileNone] = "none",
    [Cp0CapProfileOfficial] = "official_cc1101",
    [Cp0CapProfileCustom] = "custom",
};
static const char* const antenna_names[] = {
    [Cp0CapAntennaNone] = "none",
    [Cp0CapAntennaOfficial] = "official",
    [Cp0CapAntennaCustom] = "custom",
};
static const char* const state_names[] = {
    [Cp0CapStateUnverified] = "unverified",
    [Cp0CapStateProbed] = "probed",
    [Cp0CapStateFailed] = "failed",
};
static const char* const band_keys[Cp0CapBandCount] = {"Antenna_315", "Antenna_433", "Antenna_868"};

static int name_index(const char* const* names, size_t count, const char* value) {
    for(size_t i = 0; i < count; i++) {
        if(names[i] && strcasecmp(names[i], value) == 0) return (int)i;
    }
    return -1;
}

static bool parse_bool(const char* value, bool* out) {
    if(strcasecmp(value, "true") == 0) {
        *out = true;
    } else if(strcasecmp(value, "false") == 0) {
        *out = false;
    } else {
        return false;
    }
    return true;
}

static char* trim(char* s) {
    while(isspace((unsigned char)*s)) s++;
    char* end = s + strlen(s);
    while(end > s && isspace((unsigned char)end[-1])) *--end = '\0';
    return s;
}

/* One "Key: value" line; false on anything unexpected. */
static bool parse_line(Cp0CapConfig* c, const char* key, const char* value, unsigned* seen) {
    enum {
        SeenFiletype = 1u << 0,
        SeenVersion = 1u << 1,
        SeenProfile = 1u << 2,
    };
    if(strcmp(key, "Filetype") == 0) {
        *seen |= SeenFiletype;
        return strcmp(value, CAP_FILETYPE) == 0;
    }
    if(strcmp(key, "Version") == 0) {
        *seen |= SeenVersion;
        return strcmp(value, "1") == 0;
    }
    if(strcmp(key, "Profile") == 0) {
        int i = name_index(profile_names, 4, value);
        if(i <= Cp0CapProfileUnset) return false;
        c->profile = (Cp0CapProfile)i;
        *seen |= SeenProfile;
        return true;
    }
    if(strcmp(key, "Logic_3v3") == 0) return parse_bool(value, &c->logic_3v3);
    if(strcmp(key, "Ext_5v") == 0) return parse_bool(value, &c->ext_5v);
    if(strcmp(key, "Power_pin") == 0) return cp0_cap_pin_parse(value, &c->power_pin);
    if(strcmp(key, "Power_active_high") == 0) return parse_bool(value, &c->power_active_high);
    if(strcmp(key, "Subghz") == 0) return parse_bool(value, &c->subghz);
    if(strcmp(key, "Subghz_cs") == 0) return cp0_cap_pin_parse(value, &c->subghz_cs);
    if(strcmp(key, "Subghz_gdo0") == 0) return cp0_cap_pin_parse(value, &c->subghz_gdo0);
    if(strcmp(key, "Antenna_switch") == 0) {
        int i = name_index(antenna_names, 3, value);
        if(i < 0) return false;
        c->antenna = (Cp0CapAntenna)i;
        return true;
    }
    if(strcmp(key, "Antenna_sw0") == 0) return cp0_cap_pin_parse(value, &c->ant_sw0);
    if(strcmp(key, "Antenna_sw1") == 0) return cp0_cap_pin_parse(value, &c->ant_sw1);
    for(int b = 0; b < Cp0CapBandCount; b++) {
        if(strcmp(key, band_keys[b]) == 0) {
            if(strlen(value) != 1 || value[0] < '0' || value[0] > '3') return false;
            c->ant_band[b] = (uint8_t)(value[0] - '0');
            return true;
        }
    }
    if(strcmp(key, "Nfc") == 0) return parse_bool(value, &c->nfc);
    if(strcmp(key, "Nfc_irq") == 0) return cp0_cap_pin_parse(value, &c->nfc_irq);
    if(strcmp(key, "Other_cs") == 0) return cp0_cap_pin_parse(value, &c->other_cs);
    if(strcmp(key, "Ibutton_pin") == 0) return cp0_cap_pin_parse(value, &c->ibutton);
    if(strcmp(key, "Lf_uart_rx") == 0) return cp0_cap_pin_parse(value, &c->lf_uart_rx);
    if(strcmp(key, "State") == 0) {
        int i = name_index(state_names, 3, value);
        if(i < 0) return false;
        c->state = (Cp0CapState)i;
        return true;
    }
    return false;
}

bool cp0_cap_config_load_file(Cp0CapConfig* config, const char* path) {
    Cp0CapConfig c;
    cp0_cap_config_defaults(&c, Cp0CapProfileUnset);
    cp0_cap_config_defaults(config, Cp0CapProfileUnset);
    FILE* f = fopen(path, "r");
    if(!f) return false;
    char line[160];
    unsigned seen = 0;
    bool ok = true;
    while(ok && fgets(line, sizeof(line), f)) {
        if(!strchr(line, '\n') && !feof(f)) {
            ok = false; /* over-long line */
            break;
        }
        char* s = trim(line);
        if(*s == '\0' || *s == '#') continue;
        char* colon = strchr(s, ':');
        if(!colon) {
            ok = false;
            break;
        }
        *colon = '\0';
        ok = parse_line(&c, trim(s), trim(colon + 1), &seen);
    }
    fclose(f);
    if(!ok || seen != 7u) return false;
    if(c.profile != Cp0CapProfileCustom) {
        /* presets are not editable: only the State, the iButton line and the
         * 125 kHz reader (not part of the Cap) count */
        Cp0CapConfig preset;
        cp0_cap_config_defaults(&preset, c.profile);
        preset.state = c.state;
        preset.ibutton = c.ibutton;
        preset.lf_uart_rx = c.lf_uart_rx;
        c = preset;
    }
    if(cp0_cap_config_check(&c).error != Cp0CapErrorNone) return false;
    if(c.ibutton >= 0 && !cp0_cap_line_allowed(Cp0CapRoleIbutton, c.ibutton)) return false;
    *config = c;
    return true;
}

bool cp0_cap_config_save_file(const Cp0CapConfig* c, const char* path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE* f = fopen(tmp, "w");
    if(!f) return false;
    fprintf(f, "Filetype: " CAP_FILETYPE "\nVersion: %d\n", CAP_VERSION);
    fprintf(f, "# official_cc1101 | custom | none. Edit with Settings > Cap pins.\n");
    fprintf(f, "Profile: %s\n", profile_names[c->profile]);
    fprintf(f, "Logic_3v3: %s\n", c->logic_3v3 ? "true" : "false");
    fprintf(f, "Ext_5v: %s\n", c->ext_5v ? "true" : "false");
    fprintf(f, "Power_pin: %s\n", cp0_cap_pin_name(c->power_pin));
    fprintf(f, "Power_active_high: %s\n", c->power_active_high ? "true" : "false");
    fprintf(f, "Subghz: %s\n", c->subghz ? "true" : "false");
    fprintf(f, "Subghz_cs: %s\n", cp0_cap_pin_name(c->subghz_cs));
    fprintf(f, "Subghz_gdo0: %s\n", cp0_cap_pin_name(c->subghz_gdo0));
    fprintf(f, "Antenna_switch: %s\n", antenna_names[c->antenna]);
    fprintf(f, "Antenna_sw0: %s\n", cp0_cap_pin_name(c->ant_sw0));
    fprintf(f, "Antenna_sw1: %s\n", cp0_cap_pin_name(c->ant_sw1));
    for(int b = 0; b < Cp0CapBandCount; b++) {
        fprintf(f, "%s: %u\n", band_keys[b], c->ant_band[b] & 3u);
    }
    fprintf(f, "Nfc: %s\n", c->nfc ? "true" : "false");
    fprintf(f, "Nfc_irq: %s\n", cp0_cap_pin_name(c->nfc_irq));
    fprintf(f, "# chip select of another SPI chip on the Cap, held high (deselected)\n");
    fprintf(f, "Other_cs: %s\n", cp0_cap_pin_name(c->other_cs));
    fprintf(f, "Ibutton_pin: %s\n", cp0_cap_pin_name(c->ibutton));
    fprintf(f, "# 125 kHz UART reader: the line its TX (3.3 V) is wired to, or None\n");
    fprintf(f, "Lf_uart_rx: %s\n", cp0_cap_pin_name(c->lf_uart_rx));
    fprintf(f, "State: %s\n", state_names[c->state]);
    bool ok = fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = (fclose(f) == 0) && ok;
    if(ok) ok = rename(tmp, path) == 0;
    if(!ok) unlink(tmp);
    return ok;
}

void cp0_cap_config_path(char* out, size_t out_size) {
    cp0_data_path(out, out_size, "int/cap.conf");
}

/* ---- this run ---- */

static Cp0CapConfig active;
static bool active_loaded;
static uint64_t active_lines;
static bool subghz_off, nfc_off;

void cp0_cap_config_load_active(void) {
    char path[512];
    cp0_cap_config_path(path, sizeof(path));
    if(!cp0_cap_config_load_file(&active, path)) cp0_cap_config_defaults(&active, Cp0CapProfileUnset);
    /* for tests and recovery: POCKETRF_CAP_PROFILE=none|official overrides the file */
    const char* env = getenv("POCKETRF_CAP_PROFILE");
    if(env && strcasecmp(env, "none") == 0) {
        cp0_cap_config_defaults(&active, Cp0CapProfileNone);
    } else if(env && (strcasecmp(env, "official") == 0 || strcasecmp(env, "official_cc1101") == 0)) {
        cp0_cap_config_defaults(&active, Cp0CapProfileOfficial);
    }
    active_lines = cp0_cap_config_lines(&active);
    active_loaded = true;
}

const Cp0CapConfig* cp0_cap_active(void) {
    if(!active_loaded) cp0_cap_config_load_active();
    return &active;
}

int cp0_cap_role_line(Cp0CapRole role) {
    const Cp0CapConfig* c = cp0_cap_active();
    if(role == Cp0CapRoleIbutton) return c->ibutton;
    if(c->profile == Cp0CapProfileUnset || c->profile == Cp0CapProfileNone) return -1;
    if(subghz_off && (role == Cp0CapRoleGdo0 || role == Cp0CapRoleAntSw0 ||
                      role == Cp0CapRoleAntSw1 || role == Cp0CapRoleSubghzCs))
        return -1;
    if(nfc_off && role == Cp0CapRoleNfcIrq) return -1;
    int8_t line = config_role(c, role);
    return line >= 0 ? line : -1;
}

bool cp0_cap_line_claimed(unsigned line) {
    if(!active_loaded || line >= 64) return false;
    return (active_lines >> line) & 1u;
}

bool cp0_cap_subghz_enabled(void) {
    const Cp0CapConfig* c = cp0_cap_active();
    return (c->profile == Cp0CapProfileOfficial || c->profile == Cp0CapProfileCustom) &&
           c->subghz && !subghz_off;
}

bool cp0_cap_nfc_enabled(void) {
    const Cp0CapConfig* c = cp0_cap_active();
    return (c->profile == Cp0CapProfileOfficial || c->profile == Cp0CapProfileCustom) && c->nfc &&
           !nfc_off;
}

bool cp0_cap_lf_uart_enabled(void) {
    const Cp0CapConfig* c = cp0_cap_active();
    return c->profile != Cp0CapProfileUnset && c->lf_uart_rx >= 0;
}

int cp0_cap_lf_uart_line(void) {
    return cp0_cap_lf_uart_enabled() ? cp0_cap_active()->lf_uart_rx : -1;
}

void cp0_cap_disable_subghz(void) {
    subghz_off = true;
}

void cp0_cap_disable_nfc(void) {
    nfc_off = true;
}
