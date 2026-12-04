/* Cortex-M timing helpers mapped onto CLOCK_MONOTONIC. */
#include <furi_hal_cortex.h>
#include <cp0_platform.h>
#include <cp0_stm32_shim.h>
#include <core/common_defines.h>

#include <time.h>

/* Timers count in "instructions". Like the Flipper's 64 MHz core, one tick is
 * 1/64 us, so DWT->CYCCNT style code keeps its arithmetic (and wraps at the
 * same 67 s period). */
#define CP0_TICKS_PER_US 64u

uint32_t cp0_cycle_count(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t ns = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    return (uint32_t)(ns * CP0_TICKS_PER_US / 1000u);
}

Cp0Dwt cp0_dwt_state;

void furi_hal_cortex_init_early(void) {
}

void furi_hal_cortex_delay_us(uint32_t microseconds) {
    cp0_busy_wait_us(microseconds);
}

uint32_t furi_hal_cortex_instructions_per_microsecond(void) {
    return CP0_TICKS_PER_US;
}

FuriHalCortexTimer furi_hal_cortex_timer_get(uint32_t timeout_us) {
    FuriHalCortexTimer timer = {
        .start = cp0_cycle_count(),
        .value = timeout_us * CP0_TICKS_PER_US,
    };
    return timer;
}

bool furi_hal_cortex_timer_is_expired(FuriHalCortexTimer cortex_timer) {
    return (cp0_cycle_count() - cortex_timer.start) >= cortex_timer.value;
}

void furi_hal_cortex_timer_wait(FuriHalCortexTimer cortex_timer) {
    while(!furi_hal_cortex_timer_is_expired(cortex_timer)) {
    }
}

void furi_hal_cortex_comp_enable(
    FuriHalCortexComp comp,
    FuriHalCortexCompFunction function,
    uint32_t value,
    uint32_t mask,
    FuriHalCortexCompSize size) {
    UNUSED(comp);
    UNUSED(function);
    UNUSED(value);
    UNUSED(mask);
    UNUSED(size);
}

void furi_hal_cortex_comp_reset(FuriHalCortexComp comp) {
    UNUSED(comp);
}
