/* Infrared (IR LED G12 / receiver G13)
 * Placeholder: this subsystem is not wired to CardputerZero hardware yet, so
 * every call reports "not available" (false / 0 / NULL) and apps show their
 * normal "no device" paths. Replaced module by module in later phases. */
#include <furi.h>
#include <furi_hal_infrared.h>

void furi_hal_infrared_async_rx_start(void) {
}

void furi_hal_infrared_async_rx_stop(void) {
}

void furi_hal_infrared_async_rx_set_timeout(uint32_t timeout_us) {
    UNUSED(timeout_us);
}

void furi_hal_infrared_async_rx_set_capture_isr_callback(FuriHalInfraredRxCaptureCallback callback, void* ctx) {
    UNUSED(callback);
    UNUSED(ctx);
}

void furi_hal_infrared_async_rx_set_timeout_isr_callback(FuriHalInfraredRxTimeoutCallback callback, void* ctx) {
    UNUSED(callback);
    UNUSED(ctx);
}

bool furi_hal_infrared_is_busy(void) {
    return false;
}

void furi_hal_infrared_async_tx_set_data_isr_callback(FuriHalInfraredTxGetDataISRCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_infrared_async_tx_start(uint32_t freq, float duty_cycle) {
    UNUSED(freq);
    UNUSED(duty_cycle);
}

void furi_hal_infrared_async_tx_stop(void) {
}

void furi_hal_infrared_async_tx_wait_termination(void) {
}

void furi_hal_infrared_async_tx_set_signal_sent_isr_callback(FuriHalInfraredTxSignalSentISRCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

FuriHalInfraredTxPin furi_hal_infrared_detect_tx_output(void) {
    return (FuriHalInfraredTxPin)0;
}

void furi_hal_infrared_set_tx_output(FuriHalInfraredTxPin tx_pin) {
    UNUSED(tx_pin);
}

