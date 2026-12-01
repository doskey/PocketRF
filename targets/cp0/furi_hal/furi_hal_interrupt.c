/* No hardware interrupts in user space. Code that registers timer/DMA ISRs is
 * reworked per subsystem (Sub-GHz, NFC, ...) to use Linux threads instead. */
#include <furi_hal_interrupt.h>
#include <core/common_defines.h>

void furi_hal_interrupt_init(void) {
}

void furi_hal_interrupt_set_isr(FuriHalInterruptId index, FuriHalInterruptISR isr, void* context) {
    UNUSED(index);
    UNUSED(isr);
    UNUSED(context);
}

void furi_hal_interrupt_set_isr_ex(
    FuriHalInterruptId index,
    FuriHalInterruptPriority priority,
    FuriHalInterruptISR isr,
    void* context) {
    UNUSED(index);
    UNUSED(priority);
    UNUSED(isr);
    UNUSED(context);
}

const char* furi_hal_interrupt_get_name(uint8_t exception_number) {
    UNUSED(exception_number);
    return NULL;
}

uint32_t furi_hal_interrupt_get_time_in_isr_total(void) {
    return 0;
}
