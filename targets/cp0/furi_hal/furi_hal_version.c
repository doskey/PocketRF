#include <strings.h>
#include <string.h>
#include <cp0_platform.h>
/* Device identity for CardputerZero. There is no OTP: the device name comes
 * from $POCKETRF_NAME or the hostname, the UID from /etc/machine-id. */
#include <furi_hal_version.h>
#include <furi.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static char version_name[FURI_HAL_VERSION_ARRAY_NAME_LENGTH];
static char version_device_name[FURI_HAL_VERSION_DEVICE_NAME_LENGTH];
static char version_ble_name[FURI_HAL_VERSION_DEVICE_NAME_LENGTH + 1];
static uint8_t version_uid[8];
static uint8_t version_ble_mac[6];

static void version_load_uid(void) {
    FILE* f = fopen("/etc/machine-id", "r");
    char hex[64] = {0};
    if(f) {
        if(!fgets(hex, sizeof(hex), f)) hex[0] = '\0';
        fclose(f);
    }
    for(size_t i = 0; i < sizeof(version_uid); i++) {
        unsigned int byte = 0;
        if(sscanf(hex + i * 2, "%2x", &byte) != 1) byte = 0xA5 ^ (uint8_t)i;
        version_uid[i] = (uint8_t)byte;
    }
    /* Locally administered unicast MAC derived from the UID. */
    for(size_t i = 0; i < sizeof(version_ble_mac); i++) {
        version_ble_mac[i] = version_uid[i + 2];
    }
    version_ble_mac[5] = (version_ble_mac[5] | 0x02) & 0xFE;
}

static void version_apply_name(const char* name) {
    char host[64] = {0};
    if(!name || !name[0]) name = getenv("POCKETRF_NAME");
    if(!name || !name[0]) {
        if(gethostname(host, sizeof(host) - 1) != 0) strcpy(host, "Zero");
        name = host;
    }
    memset(version_name, 0, sizeof(version_name));
    size_t n = 0;
    for(const char* p = name; *p && n < FURI_HAL_VERSION_NAME_LENGTH; p++) {
        if(isalnum((unsigned char)*p)) version_name[n++] = *p;
    }
    if(n == 0) strcpy(version_name, "Zero");
    snprintf(version_device_name, sizeof(version_device_name), "xPocketRF %s", version_name);
    snprintf(version_ble_name, sizeof(version_ble_name), "PocketRF %s", version_name);
}

void furi_hal_version_init(void) {
    version_apply_name(NULL);
    version_load_uid();
}

/* Unleashed's name changer: NULL goes back to $POCKETRF_NAME / hostname. */
void furi_hal_version_set_name(const char* name) {
    version_apply_name(name);
}

bool furi_hal_version_do_i_belong_here(void) {
    return true;
}

const char* furi_hal_version_get_model_name(void) {
    return "M5Stack CardputerZero";
}

const char* furi_hal_version_get_model_code(void) {
    return "CP0";
}

const char* furi_hal_version_get_fcc_id(void) {
    return "";
}

const char* furi_hal_version_get_ic_id(void) {
    return "";
}

const char* furi_hal_version_get_mic_id(void) {
    return "";
}

const char* furi_hal_version_get_srrc_id(void) {
    return "";
}

const char* furi_hal_version_get_ncc_id(void) {
    return "";
}

FuriHalVersionOtpVersion furi_hal_version_get_otp_version(void) {
    return FuriHalVersionOtpVersion2;
}

uint8_t furi_hal_version_get_hw_version(void) {
    return 1;
}

uint8_t furi_hal_version_get_hw_target(void) {
    return 7; /* apps check for target 7 to enable f7 features */
}

uint8_t furi_hal_version_get_hw_body(void) {
    return 0;
}

FuriHalVersionColor furi_hal_version_get_hw_color(void) {
    return FuriHalVersionColorTransparent;
}

uint8_t furi_hal_version_get_hw_connect(void) {
    return 0;
}

/* The Flipper stores its radio region in OTP at the factory. Here the owner
 * sets it: $POCKETRF_REGION or the first word of <data root>/region, one of
 * EU, US, JP (EuRu / UsCaAu / Jp band plans). Unset means "Unknown", which
 * upstream treats as a development unit. */
FuriHalVersionRegion furi_hal_version_get_hw_region(void) {
    static int cached = -1;
    if(cached < 0) {
        char value[16] = {0};
        const char* env = getenv("POCKETRF_REGION");
        if(env) {
            snprintf(value, sizeof(value), "%s", env);
        } else {
            char path[600];
            cp0_data_path(path, sizeof(path), "region");
            FILE* f = fopen(path, "r");
            if(f) {
                if(fscanf(f, "%15s", value) != 1) value[0] = 0;
                fclose(f);
            }
        }
        cached = FuriHalVersionRegionUnknown;
        if(!strcasecmp(value, "EU") || !strcasecmp(value, "RU")) cached = FuriHalVersionRegionEuRu;
        if(!strcasecmp(value, "US") || !strcasecmp(value, "CA") || !strcasecmp(value, "AU"))
            cached = FuriHalVersionRegionUsCaAu;
        if(!strcasecmp(value, "JP")) cached = FuriHalVersionRegionJp;
    }
    return (FuriHalVersionRegion)cached;
}

const char* furi_hal_version_get_hw_region_name(void) {
    switch(furi_hal_version_get_hw_region()) {
    case FuriHalVersionRegionEuRu:
        return "R01";
    case FuriHalVersionRegionUsCaAu:
        return "R02";
    case FuriHalVersionRegionJp:
        return "R03";
    default:
        return "R00";
    }
}

/* No OTP on the CardputerZero: the region it would hold is the configured one. */
const char* furi_hal_version_get_hw_region_name_otp(void) {
    return furi_hal_version_get_hw_region_name();
}

FuriHalVersionDisplay furi_hal_version_get_hw_display(void) {
    return FuriHalVersionDisplayUnknown;
}

uint32_t furi_hal_version_get_hw_timestamp(void) {
    return 0;
}

const char* furi_hal_version_get_name_ptr(void) {
    return version_name;
}

const char* furi_hal_version_get_device_name_ptr(void) {
    return version_device_name + 1;
}

const char* furi_hal_version_get_ble_local_device_name_ptr(void) {
    return version_ble_name;
}

const uint8_t* furi_hal_version_get_ble_mac(void) {
    return version_ble_mac;
}

const struct Version* furi_hal_version_get_firmware_version(void) {
    return version_get();
}

size_t furi_hal_version_uid_size(void) {
    return sizeof(version_uid);
}

const uint8_t* furi_hal_version_uid(void) {
    return version_uid;
}
