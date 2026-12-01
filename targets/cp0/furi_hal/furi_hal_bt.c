/* Bluetooth LE on CardputerZero: the f7 furi_hal_bt logic, with the STM32WB
 * radio core replaced by BlueZ (targets/cp0/ble/cp0_bluez.c). BlueZ owns
 * bonding keys and the controller, so the key storage buffer, the NVM
 * semaphore and the radio test commands are no-ops here. */
#include <furi.h>
#include <furi_hal_bt.h>
#include <furi_hal_power.h>
#include <furi_ble/profile_interface.h>
#include <gap.h>
#include <extra_beacon.h>
#include <ble_glue.h>
#include <services/battery_service.h>
#include <cp0_bluez.h>

#define TAG "FuriHalBt"

typedef struct {
    FuriMutex* core2_mtx;
    FuriHalBtStack stack;
} FuriHalBt;

static FuriHalBt furi_hal_bt = {
    .core2_mtx = NULL,
    .stack = FuriHalBtStackUnknown,
};

static FuriHalBleProfileBase* current_profile = NULL;
static GapConfig current_config = {0};

/* bt_keys_storage saves this to /int/.bt.keys; BlueZ keeps its own bonds. */
static uint8_t cp0_bt_key_storage[256];

void furi_hal_bt_init(void) {
    if(!furi_hal_bt.core2_mtx) {
        furi_hal_bt.core2_mtx = furi_mutex_alloc(FuriMutexTypeNormal);
        furi_check(furi_hal_bt.core2_mtx);
    }
}

void furi_hal_bt_lock_core2(void) {
    furi_check(furi_hal_bt.core2_mtx);
    furi_check(furi_mutex_acquire(furi_hal_bt.core2_mtx, FuriWaitForever) == FuriStatusOk);
}

void furi_hal_bt_unlock_core2(void) {
    furi_check(furi_hal_bt.core2_mtx);
    furi_check(furi_mutex_release(furi_hal_bt.core2_mtx) == FuriStatusOk);
}

bool furi_hal_bt_start_radio_stack(void) {
    furi_hal_bt_lock_core2();
    bool res = cp0_bluez_start();
    furi_hal_bt.stack = res ? FuriHalBtStackFull : FuriHalBtStackUnknown;
    furi_hal_bt_unlock_core2();
    gap_extra_beacon_init();
    if(!res) FURI_LOG_W(TAG, "BlueZ not available, Bluetooth disabled");
    return res;
}

FuriHalBtStack furi_hal_bt_get_radio_stack(void) {
    return furi_hal_bt.stack;
}

bool furi_hal_bt_is_gatt_gap_supported(void) {
    return furi_hal_bt.stack == FuriHalBtStackLight || furi_hal_bt.stack == FuriHalBtStackFull;
}

bool furi_hal_bt_is_testing_supported(void) {
    /* BlueZ does not expose the radio test modes over D-Bus */
    return false;
}

bool furi_hal_bt_check_profile_type(
    FuriHalBleProfileBase* profile,
    const FuriHalBleProfileTemplate* profile_template) {
    if(!profile || !profile_template) return false;
    return profile->config == profile_template;
}

FuriHalBleProfileBase* furi_hal_bt_start_app(
    const FuriHalBleProfileTemplate* profile_template,
    FuriHalBleProfileParams params,
    const GapRootSecurityKeys* root_keys,
    GapEventCallback event_cb,
    void* context) {
    furi_check(event_cb);
    furi_check(profile_template);
    furi_check(root_keys);
    furi_check(current_profile == NULL);

    do {
        if(!cp0_bluez_is_ready()) {
            FURI_LOG_E(TAG, "Can't start BLE App - radio stack did not start");
            break;
        }
        if(!furi_hal_bt_is_gatt_gap_supported()) {
            FURI_LOG_E(TAG, "Can't start Ble App - unsupported radio stack");
            break;
        }
        profile_template->get_gap_config(&current_config, params);
        if(!gap_init(&current_config, root_keys, event_cb, context)) {
            gap_thread_stop();
            FURI_LOG_E(TAG, "Failed to init GAP");
            break;
        }
        current_profile = profile_template->start(params);
    } while(false);

    return current_profile;
}

void furi_hal_bt_reinit(void) {
    furi_hal_bt_lock_core2();
    FURI_LOG_I(TAG, "Disconnect and stop advertising");
    furi_hal_bt_stop_advertising();

    if(current_profile) {
        FURI_LOG_I(TAG, "Stop current profile services");
        current_profile->config->stop(current_profile);
        current_profile = NULL;
    }

    gap_thread_stop();
    cp0_bluez_reset();
    cp0_bluez_clear_gatt();
    furi_hal_bt_unlock_core2();
    furi_hal_bt_start_radio_stack();
}

FuriHalBleProfileBase* furi_hal_bt_change_app(
    const FuriHalBleProfileTemplate* profile_template,
    FuriHalBleProfileParams profile_params,
    const GapRootSecurityKeys* root_keys,
    GapEventCallback event_cb,
    void* context) {
    furi_hal_bt_reinit();
    return furi_hal_bt_start_app(profile_template, profile_params, root_keys, event_cb, context);
}

bool furi_hal_bt_is_active(void) {
    return gap_get_state() > GapStateIdle;
}

void furi_hal_bt_start_advertising(void) {
    if(gap_get_state() == GapStateIdle) gap_start_advertising();
}

void furi_hal_bt_stop_advertising(void) {
    if(furi_hal_bt_is_active()) {
        gap_stop_advertising();
        for(int i = 0; i < 500 && furi_hal_bt_is_active(); i++) {
            furi_delay_tick(1);
        }
    }
}

void furi_hal_bt_update_battery_level(uint8_t battery_level) {
    ble_svc_battery_state_update(&battery_level, NULL);
}

void furi_hal_bt_update_power_state(bool charging) {
    ble_svc_battery_state_update(NULL, &charging);
}

void furi_hal_bt_get_key_storage_buff(uint8_t** key_buff_addr, uint16_t* key_buff_size) {
    *key_buff_addr = cp0_bt_key_storage;
    *key_buff_size = sizeof(cp0_bt_key_storage);
}

void furi_hal_bt_set_key_storage_change_callback(
    BleGlueKeyStorageChangedCallback callback,
    void* context) {
    furi_check(callback);
    UNUSED(context);
}

void furi_hal_bt_nvm_sram_sem_acquire(void) {
}

void furi_hal_bt_nvm_sram_sem_release(void) {
}

bool furi_hal_bt_clear_white_list(void) {
    /* Bonds live in BlueZ (bluetoothctl remove <addr>). Same return
     * convention as f7: false means success. */
    return false;
}

void furi_hal_bt_dump_state(FuriString* buffer) {
    furi_check(buffer);
    if(furi_hal_bt_is_alive()) {
        furi_string_cat_printf(buffer, "BlueZ ready, MTU %u", cp0_bluez_mtu());
    } else {
        furi_string_cat_printf(buffer, "BLE not ready");
    }
}

bool furi_hal_bt_is_alive(void) {
    return cp0_bluez_is_ready();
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

void furi_hal_bt_start_packet_rx(uint8_t channel, uint8_t datarate) {
    UNUSED(channel);
    UNUSED(datarate);
}

uint16_t furi_hal_bt_stop_packet_test(void) {
    return 0;
}

void furi_hal_bt_start_rx(uint8_t channel) {
    UNUSED(channel);
}

float furi_hal_bt_get_rssi(void) {
    return -127.0f;
}

uint32_t furi_hal_bt_get_transmitted_packets(void) {
    return 0;
}

void furi_hal_bt_stop_rx(void) {
}

bool furi_hal_bt_ensure_c2_mode(BleGlueC2Mode mode) {
    UNUSED(mode);
    return cp0_bluez_is_ready();
}

bool furi_hal_bt_extra_beacon_set_data(const uint8_t* data, uint8_t len) {
    return gap_extra_beacon_set_data(data, len);
}

uint8_t furi_hal_bt_extra_beacon_get_data(uint8_t* data) {
    return gap_extra_beacon_get_data(data);
}

bool furi_hal_bt_extra_beacon_set_config(const GapExtraBeaconConfig* config) {
    return gap_extra_beacon_set_config(config);
}

const GapExtraBeaconConfig* furi_hal_bt_extra_beacon_get_config(void) {
    return gap_extra_beacon_get_config();
}

bool furi_hal_bt_extra_beacon_start(void) {
    return gap_extra_beacon_start();
}

bool furi_hal_bt_extra_beacon_stop(void) {
    return gap_extra_beacon_stop();
}

bool furi_hal_bt_extra_beacon_is_active(void) {
    return gap_extra_beacon_get_state() == GapExtraBeaconStateStarted;
}
