/* CardputerZero furi_hal bring-up order (mirrors targets/f7/furi_hal/furi_hal.c). */
#include <furi_hal.h>
/* No longer in Unleashed's furi_hal_region.h; still part of the CardputerZero HAL. */
void furi_hal_region_init(void);
#include <furi.h>
#include <cp0_cap.h>

#define TAG "FuriHal"

void furi_hal_init_early(void) {
    furi_hal_cortex_init_early();
    furi_hal_resources_init_early();
    furi_hal_rtc_init_early();
    furi_hal_i2c_init_early();
    furi_hal_spi_config_init_early();
}

void furi_hal_deinit_early(void) {
    furi_hal_spi_config_deinit_early();
    furi_hal_i2c_deinit_early();
    furi_hal_rtc_deinit_early();
    furi_hal_resources_deinit_early();
}

/* Each step is logged first, so a hang at start shows where it stopped
 * (the log also goes to /tmp/pocketrf.log, see platform/main.c). */
#define STEP(fn)                         \
    do {                                 \
        FURI_LOG_I(TAG, "init " #fn);    \
        fn();                            \
    } while(0)

void furi_hal_init(void) {
    STEP(furi_hal_rtc_init);
    STEP(furi_hal_interrupt_init);
    STEP(furi_hal_i2c_init);
    STEP(furi_hal_spi_config_init);
    STEP(furi_hal_spi_dma_init);
    STEP(furi_hal_random_init);
    STEP(furi_hal_crypto_init);
    STEP(furi_hal_adc_init);
    STEP(furi_hal_serial_control_init);
    STEP(furi_hal_resources_init);
    STEP(furi_hal_version_init);
    STEP(furi_hal_region_init);
    STEP(furi_hal_power_init);
    STEP(furi_hal_light_init);
    STEP(furi_hal_speaker_init);
    STEP(furi_hal_vibro_init);
    STEP(furi_hal_ibutton_init);
    STEP(furi_hal_bt_init);
    STEP(furi_hal_usb_init);
    STEP(cp0_cap_power_on);
    STEP(furi_hal_subghz_init);
    FURI_LOG_I(TAG, "init furi_hal_nfc_init");
    const bool nfc_ok = furi_hal_nfc_init() == FuriHalNfcErrorNone;
    cp0_cap_probe_finish(cp0_subghz_ready(), nfc_ok);
    FURI_LOG_I(TAG, "Init OK");
}

void furi_hal_switch(void* address) {
    UNUSED(address);
    furi_crash("furi_hal_switch is not supported");
}
