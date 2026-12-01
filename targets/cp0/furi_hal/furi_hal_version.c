/* Device identity for CardputerZero. There is no OTP: the device name comes
 * from $FILPPER_NAME or the hostname, the UID from /etc/machine-id. */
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

void furi_hal_version_init(void) {
    const char* name = getenv("FILPPER_NAME");
    char host[64] = {0};
    if(!name || !name[0]) {
        if(gethostname(host, sizeof(host) - 1) != 0) strcpy(host, "Zero");
        name = host;
    }
    size_t n = 0;
    for(const char* p = name; *p && n < FURI_HAL_VERSION_NAME_LENGTH; p++) {
        if(isalnum((unsigned char)*p)) version_name[n++] = *p;
    }
    if(n == 0) strcpy(version_name, "Zero");
    snprintf(version_device_name, sizeof(version_device_name), "xFilpper %s", version_name);
    snprintf(version_ble_name, sizeof(version_ble_name), "Filpper %s", version_name);
    version_load_uid();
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

FuriHalVersionRegion furi_hal_version_get_hw_region(void) {
    return FuriHalVersionRegionUnknown;
}

const char* furi_hal_version_get_hw_region_name(void) {
    return "R00";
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
