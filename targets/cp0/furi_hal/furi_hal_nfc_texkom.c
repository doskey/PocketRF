/* Texkom (Unleashed): Russian intercom keys read and emulated with a
 * software-timed 13.56 MHz scheme on the Flipper's STM32 timers. That is
 * not ported to the CardputerZero yet. The technology is declared so the
 * NFC stack can select it, but every operation fails cleanly, so scanning
 * simply never detects a Texkom key and emulation reports an error.
 *
 * Waits still go through the common event code. The NFC worker waits there
 * for its guard-time timer before every poll, and for the abort request that
 * Back sends to an emulation; a stub that only slept never delivered either,
 * so the worker spun forever and Back on the Read screen hung the app. */
#include "furi_hal_nfc_i.h"
#include "furi_hal_nfc_tech_i.h"

#include <furi.h>

#define TAG "FuriHalNfcTexkom"

static FuriHalNfcError furi_hal_nfc_texkom_unsupported(const FuriHalSpiBusHandle* handle) {
    UNUSED(handle);
    return FuriHalNfcErrorCommunication;
}

static FuriHalNfcError furi_hal_nfc_texkom_deinit(const FuriHalSpiBusHandle* handle) {
    UNUSED(handle);
    return FuriHalNfcErrorNone;
}

/* Only an abort means anything to an emulation that cannot run. */
static FuriHalNfcEvent furi_hal_nfc_texkom_listener_wait_event(uint32_t timeout_ms) {
    FuriHalNfcEvent event = furi_hal_nfc_wait_event_common(timeout_ms);
    if(event & FuriHalNfcEventAbortRequest) return FuriHalNfcEventAbortRequest;
    return FuriHalNfcEventTimeout;
}

static FuriHalNfcError furi_hal_nfc_texkom_tx(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* tx_data,
    size_t tx_bits) {
    UNUSED(handle);
    UNUSED(tx_data);
    UNUSED(tx_bits);
    return FuriHalNfcErrorCommunication;
}

static FuriHalNfcError furi_hal_nfc_texkom_rx(
    const FuriHalSpiBusHandle* handle,
    uint8_t* rx_data,
    size_t rx_data_size,
    size_t* rx_bits) {
    UNUSED(handle);
    UNUSED(rx_data);
    UNUSED(rx_data_size);
    if(rx_bits) *rx_bits = 0;
    return FuriHalNfcErrorCommunication;
}

const FuriHalNfcTechBase furi_hal_nfc_texkom = {
    .poller =
        {
            .compensation = {.fdt = 0, .fwt = 0},
            .init = furi_hal_nfc_texkom_unsupported,
            .deinit = furi_hal_nfc_texkom_deinit,
            .wait_event = furi_hal_nfc_wait_event_common,
            .tx = furi_hal_nfc_texkom_tx,
            .rx = furi_hal_nfc_texkom_rx,
        },
    .listener =
        {
            .compensation = {.fdt = 0},
            .init = furi_hal_nfc_texkom_unsupported,
            .deinit = furi_hal_nfc_texkom_deinit,
            .wait_event = furi_hal_nfc_texkom_listener_wait_event,
            .tx = furi_hal_nfc_texkom_tx,
            .rx = furi_hal_nfc_texkom_rx,
            .sleep = furi_hal_nfc_texkom_deinit,
            .idle = furi_hal_nfc_texkom_deinit,
        },
};
