/* The BCM2837 has no ADC, so analog reads return 0 V. The GPIO app's ADC
 * view and JS "analog" pins see a constant 0. */
#include <furi_hal_adc.h>
#include <furi.h>

struct FuriHalAdcHandle {
    FuriMutex* mutex;
};

static FuriHalAdcHandle adc_handle;

void furi_hal_adc_init(void) {
    adc_handle.mutex = furi_mutex_alloc(FuriMutexTypeNormal);
}

FuriHalAdcHandle* furi_hal_adc_acquire(void) {
    furi_check(furi_mutex_acquire(adc_handle.mutex, FuriWaitForever) == FuriStatusOk);
    return &adc_handle;
}

void furi_hal_adc_release(FuriHalAdcHandle* handle) {
    furi_check(handle == &adc_handle);
    furi_check(furi_mutex_release(adc_handle.mutex) == FuriStatusOk);
}

void furi_hal_adc_configure(FuriHalAdcHandle* handle) {
    UNUSED(handle);
}

void furi_hal_adc_configure_ex(
    FuriHalAdcHandle* handle,
    FuriHalAdcScale scale,
    FuriHalAdcClock clock,
    FuriHalAdcOversample oversample,
    FuriHalAdcSamplingTime sampling_time) {
    UNUSED(handle);
    UNUSED(scale);
    UNUSED(clock);
    UNUSED(oversample);
    UNUSED(sampling_time);
}

uint16_t furi_hal_adc_read(FuriHalAdcHandle* handle, FuriHalAdcChannel channel) {
    UNUSED(handle);
    UNUSED(channel);
    return 0;
}

float furi_hal_adc_convert_to_voltage(FuriHalAdcHandle* handle, uint16_t value) {
    UNUSED(handle);
    return value * 2.5f / 4095.f * 1000.f; /* mV, as upstream with 2.048/2.5 V ref */
}

float furi_hal_adc_convert_vref(FuriHalAdcHandle* handle, uint16_t value) {
    UNUSED(handle);
    UNUSED(value);
    return 2500.f;
}

float furi_hal_adc_convert_temp(FuriHalAdcHandle* handle, uint16_t value) {
    UNUSED(handle);
    UNUSED(value);
    return 25.f;
}

float furi_hal_adc_convert_vbat(FuriHalAdcHandle* handle, uint16_t value) {
    UNUSED(handle);
    UNUSED(value);
    return 3300.f;
}
