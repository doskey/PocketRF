/* Bluetooth LE (BlueZ)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_bt.h>

void furi_hal_bt_init(void) {
}

void furi_hal_bt_lock_core2(void) {
}

void furi_hal_bt_unlock_core2(void) {
}

bool furi_hal_bt_start_radio_stack(void) {
    return false;
}

FuriHalBtStack furi_hal_bt_get_radio_stack(void) {
    return (FuriHalBtStack)0;
}

bool furi_hal_bt_is_gatt_gap_supported(void) {
    return false;
}

bool furi_hal_bt_is_testing_supported(void) {
    return false;
}

bool furi_hal_bt_check_profile_type(FuriHalBleProfileBase* profile, const FuriHalBleProfileTemplate* profile_template) {
    UNUSED(profile);
    UNUSED(profile_template);
    return false;
}

FuriHalBleProfileBase* furi_hal_bt_start_app(const FuriHalBleProfileTemplate* profile_template, FuriHalBleProfileParams params, const GapRootSecurityKeys* root_keys, GapEventCallback event_cb, void* context) {
    UNUSED(profile_template);
    UNUSED(params);
    UNUSED(root_keys);
    UNUSED(event_cb);
    UNUSED(context);
    return NULL;
}

void furi_hal_bt_reinit(void) {
}

FuriHalBleProfileBase* furi_hal_bt_change_app(const FuriHalBleProfileTemplate* profile_template, FuriHalBleProfileParams profile_params, const GapRootSecurityKeys* root_keys, GapEventCallback event_cb, void* context) {
    UNUSED(profile_template);
    UNUSED(profile_params);
    UNUSED(root_keys);
    UNUSED(event_cb);
    UNUSED(context);
    return NULL;
}

void furi_hal_bt_update_battery_level(uint8_t battery_level) {
    UNUSED(battery_level);
}

void furi_hal_bt_update_power_state(bool charging) {
    UNUSED(charging);
}

bool furi_hal_bt_is_active(void) {
    return false;
}

void furi_hal_bt_start_advertising(void) {
}

void furi_hal_bt_stop_advertising(void) {
}

void furi_hal_bt_dump_state(FuriString* buffer) {
    UNUSED(buffer);
}

bool furi_hal_bt_is_alive(void) {
    return false;
}

void furi_hal_bt_get_key_storage_buff(uint8_t** key_buff_addr, uint16_t* key_buff_size) {
    UNUSED(key_buff_addr);
    UNUSED(key_buff_size);
}

void furi_hal_bt_nvm_sram_sem_acquire(void) {
}

void furi_hal_bt_nvm_sram_sem_release(void) {
}

bool furi_hal_bt_clear_white_list(void) {
    return false;
}

void furi_hal_bt_set_key_storage_change_callback(BleGlueKeyStorageChangedCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_bt_start_tone_tx(uint8_t channel, uint8_t power) {
    UNUSED(channel);
    UNUSED(power);
}

void furi_hal_bt_stop_tone_tx(void) {
}

void furi_hal_bt_start_packet_tx(uint8_t channel, uint8_t pattern, uint8_t datarate) {
    UNUSED(channel);
    UNUSED(pattern);
    UNUSED(datarate);
}

uint16_t furi_hal_bt_stop_packet_test(void) {
    return (uint16_t)0;
}

void furi_hal_bt_start_packet_rx(uint8_t channel, uint8_t datarate) {
    UNUSED(channel);
    UNUSED(datarate);
}

void furi_hal_bt_start_rx(uint8_t channel) {
    UNUSED(channel);
}

void furi_hal_bt_stop_rx(void) {
}

float furi_hal_bt_get_rssi(void) {
    return 0;
}

uint32_t furi_hal_bt_get_transmitted_packets(void) {
    return (uint32_t)0;
}

bool furi_hal_bt_ensure_c2_mode(BleGlueC2Mode mode) {
    UNUSED(mode);
    return false;
}

bool furi_hal_bt_extra_beacon_set_data(const uint8_t* data, uint8_t len) {
    UNUSED(data);
    UNUSED(len);
    return false;
}

uint8_t furi_hal_bt_extra_beacon_get_data(uint8_t* data) {
    UNUSED(data);
    return (uint8_t)0;
}

bool furi_hal_bt_extra_beacon_set_config(const GapExtraBeaconConfig* config) {
    UNUSED(config);
    return false;
}

bool furi_hal_bt_extra_beacon_start(void) {
    return false;
}

bool furi_hal_bt_extra_beacon_stop(void) {
    return false;
}

bool furi_hal_bt_extra_beacon_is_active(void) {
    return false;
}

const GapExtraBeaconConfig* furi_hal_bt_extra_beacon_get_config(void) {
    return NULL;
}

