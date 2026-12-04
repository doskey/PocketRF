/* BlueZ backend for the Flipper BLE stack (targets/cp0/ble/cp0_bluez.c) */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool cp0_bluez_start(void);
bool cp0_bluez_is_ready(void);
void cp0_bluez_reset(void);
uint16_t cp0_bluez_mtu(void);
void cp0_bluez_clear_gatt(void);

#ifdef __cplusplus
}
#endif
