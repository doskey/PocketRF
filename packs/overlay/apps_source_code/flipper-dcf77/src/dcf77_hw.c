/* PocketRF overlay: the DCF77 transmitter's hardware layer programs STM32
 * timers (LPTIM) and the Flipper's 125 kHz coil, which the CardputerZero does
 * not have. The app is installed but starts into the "no 125 kHz coil" notice
 * (targets/cp0/app_compat/cp0_coil_apps.c), so these are never called; they
 * exist only so the app links. */
#include "dcf77_hw.h"

void dcf77_hw_indicator_set(const AppFSM* app_fsm, bool status) {
    (void)app_fsm;
    (void)status;
}
void dcf77_hw_indicator_blink_preview(const AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_output_gpio_init(const AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_output_gpio_reconfigure(const AppFSM* app_fsm, uint8_t old_pin_number) {
    (void)app_fsm;
    (void)old_pin_number;
}
void dcf77_output_gpio_set(const AppFSM* app_fsm, bool status) {
    (void)app_fsm;
    (void)status;
}
void dcf77_output_gpio_deinit(const AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_debug_sync_frame(AppFSM* app_fsm) {
    (void)app_fsm;
}
bool dcf77_wait_for_next_second(DateTime* dt) {
    (void)dt;
    return false;
}
void dcf77_timing_start(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_timing_stop(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_prepare_pending_minute(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_lf_set_frequency(AppFSM* app_fsm, uint32_t freq) {
    (void)app_fsm;
    (void)freq;
}
void dcf77_lf_apply_output(const AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_lf_deinit(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_gpio_rf_apply_settings(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_gpio_rf_sync_output(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_gpio_rf_deinit(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_subghz_apply_settings(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_subghz_sync_output(AppFSM* app_fsm) {
    (void)app_fsm;
}
void dcf77_subghz_deinit(AppFSM* app_fsm) {
    (void)app_fsm;
}
