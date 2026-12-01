/* STM32WB radio-core glue (ble_glue.h) on CardputerZero.
 * There is no second core: BlueZ (targets/cp0/ble/cp0_bluez.c) is the radio
 * stack, so FUS/C2 commands are no-ops and "alive" means BlueZ is ready. */
#include <furi.h>
#include <cp0_bluez.h>
#include <ble_glue.h>


void ble_glue_init(void) {
}

bool ble_glue_start(void) {
    return false;
}

void ble_glue_stop(void) {
}

bool ble_glue_is_alive(void) {
    return cp0_bluez_is_ready();
}

bool ble_glue_wait_for_c2_start(int32_t timeout_ms) {
    UNUSED(timeout_ms);
    return true;
}

BleGlueStatus ble_glue_get_c2_status(void) {
    return (BleGlueStatus)0;
}

/* Shown on the About / debug screens: report a running "full" stack. */
static BleGlueC2Info cp0_c2_info = {
    .mode = BleGlueC2ModeStack,
    .StackType = 0x01, /* INFO_STACK_TYPE_BLE_FULL */
    .VersionMajor = 1,
    .FusVersionMajor = 1,
    .StackTypeString = "BlueZ",
};

const BleGlueC2Info* ble_glue_get_c2_info(void) {
    return &cp0_c2_info;
}

bool ble_glue_is_radio_stack_ready(void) {
    return cp0_bluez_is_ready();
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


/* bt_cli.c talks to the STM32WB radio core directly; nothing to register. */
void bt_on_system_start(void) {
}
