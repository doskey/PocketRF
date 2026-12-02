/* NFC events for CardputerZero.
 *
 * Same as the STM32 version, except that every wait is cut into short slices.
 * On the Flipper the ST25R3916 IRQ line is a real EXTI interrupt. Here it is a
 * GPIO edge that the Cp0Irq task polls, and an edge can go missing: a line
 * requested while the IRQ output is already high has no rising edge, and a
 * timer deadline is only fired by the Cp0Irq hook. At the end of each slice
 * the waiting thread checks the IRQ pin and the protocol timers itself, so a
 * pending interrupt or an expired timer is never left waiting forever. */
#include <furi_hal_nfc_i.h>
#include <furi_hal_resources.h>
#include <cp0_nfc.h>

#define TAG "FuriHalNfcEvent"

#define FURI_HAL_NFC_EVENT_SLICE_MS (10U)

FuriHalNfcEventInternal* furi_hal_nfc_event = NULL;

static uint32_t furi_hal_nfc_event_missed_edges = 0;

void furi_hal_nfc_event_init(void) {
    furi_hal_nfc_event = malloc(sizeof(FuriHalNfcEventInternal));
}

FuriHalNfcError furi_hal_nfc_event_start(void) {
    furi_check(furi_hal_nfc_event);

    furi_hal_nfc_event->thread = furi_thread_get_current_id();
    furi_thread_flags_clear(FURI_HAL_NFC_EVENT_INTERNAL_ALL);

    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_event_stop(void) {
    furi_check(furi_hal_nfc_event);

    furi_hal_nfc_event->thread = NULL;

    return FuriHalNfcErrorNone;
}

void furi_hal_nfc_event_set(FuriHalNfcEventInternalType event) {
    furi_check(furi_hal_nfc_event);

    if(furi_hal_nfc_event->thread) {
        furi_thread_flags_set(furi_hal_nfc_event->thread, event);
    }
}

FuriHalNfcError furi_hal_nfc_abort(void) {
    furi_hal_nfc_event_set(FuriHalNfcEventInternalTypeAbort);
    return FuriHalNfcErrorNone;
}

static bool furi_hal_nfc_event_irq_pin_high(void) {
    return furi_hal_gpio_read(&gpio_nfc_irq_rfid_pull);
}

/* Wait for any of `flags`. Returns the flags taken, or 0 on timeout.
 * An IRQ found by looking at the pin is returned as FuriHalNfcEventInternalTypeIrq. */
static uint32_t furi_hal_nfc_event_wait_flags(uint32_t flags, uint32_t timeout_ms) {
    const bool forever = timeout_ms == FURI_HAL_NFC_EVENT_WAIT_FOREVER;
    const uint32_t start = furi_get_tick();

    for(;;) {
        uint32_t slice = FURI_HAL_NFC_EVENT_SLICE_MS;
        if(!forever) {
            const uint32_t elapsed = furi_get_tick() - start;
            slice = elapsed >= timeout_ms ? 0 : MIN(slice, timeout_ms - elapsed);
        }

        uint32_t got = furi_thread_flags_wait(flags, FuriFlagWaitAny, slice);
        if(!(got & FuriFlagError)) return got;

        /* Nothing was signalled in this slice. Fire timers whose deadline has
         * passed (they set our own flags), then look at the IRQ pin. */
        furi_hal_nfc_timers_poll();
        got = furi_thread_flags_wait(flags, FuriFlagWaitAny, 0);
        if(got & FuriFlagError) got = 0;
        if((flags & FuriHalNfcEventInternalTypeIrq) && furi_hal_nfc_event_irq_pin_high() &&
           !(got & FuriHalNfcEventInternalTypeIrq)) {
            furi_hal_nfc_event_missed_edges++;
            FURI_LOG_D(TAG, "IRQ pending without an edge (%u)", (unsigned)furi_hal_nfc_event_missed_edges);
            got |= FuriHalNfcEventInternalTypeIrq;
        }
        if(got) return got;
        if(slice == 0) return 0;
    }
}

static FuriHalNfcEvent furi_hal_nfc_event_from_irq(uint32_t irq) {
    FuriHalNfcEvent event = 0;
    if(irq & ST25R3916_IRQ_MASK_OSC) {
        event |= FuriHalNfcEventOscOn;
    }
    if(irq & ST25R3916_IRQ_MASK_TXE) {
        event |= FuriHalNfcEventTxEnd;
    }
    if(irq & ST25R3916_IRQ_MASK_RXS) {
        event |= FuriHalNfcEventRxStart;
    }
    if(irq & ST25R3916_IRQ_MASK_RXE) {
        event |= FuriHalNfcEventRxEnd;
    }
    if(irq & ST25R3916_IRQ_MASK_COL) {
        event |= FuriHalNfcEventCollision;
    }
    if(irq & ST25R3916_IRQ_MASK_EON) {
        event |= FuriHalNfcEventFieldOn;
    }
    if(irq & ST25R3916_IRQ_MASK_EOF) {
        event |= FuriHalNfcEventFieldOff;
    }
    if(irq & ST25R3916_IRQ_MASK_WU_A) {
        event |= FuriHalNfcEventListenerActive;
    }
    if(irq & ST25R3916_IRQ_MASK_WU_A_X) {
        event |= FuriHalNfcEventListenerActive;
    }
    if(irq & ST25R3916_IRQ_MASK_WU_F) {
        event |= FuriHalNfcEventListenerActive;
    }
    return event;
}

FuriHalNfcEvent furi_hal_nfc_wait_event_common(uint32_t timeout_ms) {
    furi_check(furi_hal_nfc_event);
    furi_check(furi_hal_nfc_event->thread);

    FuriHalNfcEvent event = 0;
    uint32_t event_flag = furi_hal_nfc_event_wait_flags(FURI_HAL_NFC_EVENT_INTERNAL_ALL, timeout_ms);
    if(event_flag) {
        if(event_flag & FuriHalNfcEventInternalTypeIrq) {
            furi_thread_flags_clear(FuriHalNfcEventInternalTypeIrq);
            const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;
            uint32_t irq = furi_hal_nfc_get_irq(handle);
            event |= furi_hal_nfc_event_from_irq(irq);
        }
        if(event_flag & FuriHalNfcEventInternalTypeTimerFwtExpired) {
            event |= FuriHalNfcEventTimerFwtExpired;
            furi_thread_flags_clear(FuriHalNfcEventInternalTypeTimerFwtExpired);
        }
        if(event_flag & FuriHalNfcEventInternalTypeTimerBlockTxExpired) {
            event |= FuriHalNfcEventTimerBlockTxExpired;
            furi_thread_flags_clear(FuriHalNfcEventInternalTypeTimerBlockTxExpired);
        }
        if(event_flag & FuriHalNfcEventInternalTypeAbort) {
            event |= FuriHalNfcEventAbortRequest;
            furi_thread_flags_clear(FuriHalNfcEventInternalTypeAbort);
        }
    } else {
        event = FuriHalNfcEventTimeout;
    }

    return event;
}

bool furi_hal_nfc_event_wait_for_specific_irq(
    const FuriHalSpiBusHandle* handle,
    uint32_t mask,
    uint32_t timeout_ms) {
    furi_check(furi_hal_nfc_event);
    furi_check(furi_hal_nfc_event->thread);

    bool irq_received = false;
    uint32_t event_flag =
        furi_hal_nfc_event_wait_flags(FuriHalNfcEventInternalTypeIrq, timeout_ms);
    if(event_flag == FuriHalNfcEventInternalTypeIrq) {
        uint32_t irq = furi_hal_nfc_get_irq(handle);
        irq_received = ((irq & mask) == mask);
        furi_thread_flags_clear(FuriHalNfcEventInternalTypeIrq);
    }

    return irq_received;
}

FuriHalNfcEvent furi_hal_nfc_poller_recover_events(void) {
    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;

    const bool pin = furi_hal_nfc_event_irq_pin_high();
    uint8_t mask[4] = {0};
    st25r3916_read_burst_regs(handle, ST25R3916_REG_IRQ_MASK_MAIN, mask, sizeof(mask));
    uint8_t op_control = 0;
    st25r3916_read_reg(handle, ST25R3916_REG_OP_CONTROL, &op_control);
    uint8_t aux_display = 0;
    st25r3916_read_reg(handle, ST25R3916_REG_AUX_DISPLAY, &aux_display);
    uint8_t chip_id = 0, io_conf2 = 0, mode = 0, regulator = 0, ant_tune_a = 0;
    st25r3916_read_reg(handle, ST25R3916_REG_IC_IDENTITY, &chip_id);
    st25r3916_read_reg(handle, ST25R3916_REG_IO_CONF2, &io_conf2);
    st25r3916_read_reg(handle, ST25R3916_REG_MODE, &mode);
    st25r3916_read_reg(handle, ST25R3916_REG_REGULATOR_CONTROL, &regulator);
    st25r3916_read_reg(handle, ST25R3916_REG_ANT_TUNE_A, &ant_tune_a);
    const uint32_t irq = st25r3916_get_irq(handle);

    FURI_LOG_W(
        TAG,
        "No chip event: IRQ pin %u, irq %08X, mask %02X%02X%02X%02X, op %02X, aux %02X, "
        "id %02X, io2 %02X, mode %02X, reg %02X, ant %02X, missed edges %u",
        (unsigned)pin,
        (unsigned)irq,
        mask[3],
        mask[2],
        mask[1],
        mask[0],
        op_control,
        aux_display,
        chip_id,
        io_conf2,
        mode,
        regulator,
        ant_tune_a,
        (unsigned)furi_hal_nfc_event_missed_edges);

    /* With the oscillator off nothing is sent, so every later transfer would
     * stall the same way. Seen after a protocol switch: the chip had lost the
     * settings made at init and by set_mode. */
    if(!(op_control & ST25R3916_REG_OP_CONTROL_en) ||
       !(aux_display & ST25R3916_REG_AUX_DISPLAY_osc_ok)) {
        furi_hal_nfc_poller_restore();
        return 0;
    }

    return furi_hal_nfc_event_from_irq(irq);
}
