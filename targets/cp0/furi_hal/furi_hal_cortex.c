/* Cortex-M timing helpers mapped onto CLOCK_MONOTONIC. */
#include <furi_hal_cortex.h>
#include <cp0_platform.h>
#include <core/common_defines.h>

/* Timers count in "instructions": we use 1 tick = 1 us so value/1 == us. */
#define CP0_TICKS_PER_US 1u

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
        .start = (uint32_t)cp0_time_us(),
        .value = timeout_us * CP0_TICKS_PER_US,
    };
    return timer;
}

bool furi_hal_cortex_timer_is_expired(FuriHalCortexTimer cortex_timer) {
    return ((uint32_t)cp0_time_us() - cortex_timer.start) >= cortex_timer.value;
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
