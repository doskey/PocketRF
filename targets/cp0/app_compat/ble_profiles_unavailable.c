/* BLE profiles (serial for the mobile app, HID for remotes) - BlueZ later
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <profiles/serial_profile.h>

bool ble_profile_serial_tx(FuriHalBleProfileBase* profile, uint8_t* data, uint16_t size) {
    UNUSED(profile);
    UNUSED(data);
    UNUSED(size);
    return false;
}

void ble_profile_serial_set_rpc_active(FuriHalBleProfileBase* profile, bool active) {
    UNUSED(profile);
    UNUSED(active);
}

void ble_profile_serial_notify_buffer_is_empty(FuriHalBleProfileBase* profile) {
    UNUSED(profile);
}

void ble_profile_serial_set_event_callback(FuriHalBleProfileBase* profile, uint16_t buff_size, FuriHalBtSerialCallback callback, void* context) {
    UNUSED(profile);
    UNUSED(buff_size);
    UNUSED(callback);
    UNUSED(context);
}

#include <extra_profiles/hid_profile.h>


bool ble_profile_hid_kb_press(FuriHalBleProfileBase* profile, uint16_t button) {
    UNUSED(profile);
    UNUSED(button);
    return false;
}

bool ble_profile_hid_kb_release(FuriHalBleProfileBase* profile, uint16_t button) {
    UNUSED(profile);
    UNUSED(button);
    return false;
}

bool ble_profile_hid_kb_release_all(FuriHalBleProfileBase* profile) {
    UNUSED(profile);
    return false;
}

bool ble_profile_hid_consumer_key_press(FuriHalBleProfileBase* profile, uint16_t button) {
    UNUSED(profile);
    UNUSED(button);
    return false;
}

bool ble_profile_hid_consumer_key_release(FuriHalBleProfileBase* profile, uint16_t button) {
    UNUSED(profile);
    UNUSED(button);
    return false;
}

bool ble_profile_hid_consumer_key_release_all(FuriHalBleProfileBase* profile) {
    UNUSED(profile);
    return false;
}

bool ble_profile_hid_mouse_move(FuriHalBleProfileBase* profile, int8_t dx, int8_t dy) {
    UNUSED(profile);
    UNUSED(dx);
    UNUSED(dy);
    return false;
}

bool ble_profile_hid_mouse_press(FuriHalBleProfileBase* profile, uint8_t button) {
    UNUSED(profile);
    UNUSED(button);
    return false;
}

bool ble_profile_hid_mouse_release(FuriHalBleProfileBase* profile, uint8_t button) {
    UNUSED(profile);
    UNUSED(button);
    return false;
}

bool ble_profile_hid_mouse_release_all(FuriHalBleProfileBase* profile) {
    UNUSED(profile);
    return false;
}

bool ble_profile_hid_mouse_scroll(FuriHalBleProfileBase* profile, int8_t delta) {
    UNUSED(profile);
    UNUSED(delta);
    return false;
}

#include <ble_glue.h>


void ble_glue_init(void) {
}

bool ble_glue_start(void) {
    return false;
}

void ble_glue_stop(void) {
}

bool ble_glue_is_alive(void) {
    return false;
}

bool ble_glue_wait_for_c2_start(int32_t timeout_ms) {
    UNUSED(timeout_ms);
    return false;
}

BleGlueStatus ble_glue_get_c2_status(void) {
    return (BleGlueStatus)0;
}

const BleGlueC2Info* ble_glue_get_c2_info(void) {
    return NULL;
}

bool ble_glue_is_radio_stack_ready(void) {
    return false;
}

void ble_glue_set_key_storage_changed_callback(BleGlueKeyStorageChangedCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

bool ble_glue_reinit_c2(void) {
    return false;
}

BleGlueCommandResult ble_glue_force_c2_mode(BleGlueC2Mode mode) {
    UNUSED(mode);
    return (BleGlueCommandResult)0;
}

BleGlueCommandResult ble_glue_fus_stack_delete(void) {
    return (BleGlueCommandResult)0;
}

BleGlueCommandResult ble_glue_fus_stack_install(uint32_t src_addr, uint32_t dst_addr) {
    UNUSED(src_addr);
    UNUSED(dst_addr);
    return (BleGlueCommandResult)0;
}

BleGlueCommandResult ble_glue_fus_get_status(void) {
    return (BleGlueCommandResult)0;
}

BleGlueCommandResult ble_glue_fus_wait_operation(void) {
    return (BleGlueCommandResult)0;
}

const BleGlueHardfaultInfo* ble_glue_get_hardfault_info(void) {
    return NULL;
}


/* Profile templates: never started while furi_hal_bt reports no radio. */
static const FuriHalBleProfileTemplate cp0_ble_profile_unavailable = {0};
const FuriHalBleProfileTemplate* const ble_profile_serial = &cp0_ble_profile_unavailable;
const FuriHalBleProfileTemplate* ble_profile_hid = &cp0_ble_profile_unavailable;

/* bt_cli.c talks to the STM32WB radio core directly; nothing to register yet. */
void bt_on_system_start(void) {
}
