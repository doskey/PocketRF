/* NFC events for CardputerZero.
 *
 * Same as the STM32 version, except that every wait is cut into short slices.
 * On the Flipper the ST25R3916 IRQ line is a real EXTI interrupt. Here it is a
 * GPIO edge that the Cp0Irq task polls, and an edge can go missing: a line
 * requested while the IRQ output is already high has no rising edge, and a
 * timer deadline is only fired by the Cp0Irq hook. At the end of each slice
 * the waiting thread checks the IRQ pin and the protocol timers itself, so a
 * pending interrupt or an expired timer is never left waiting forever.
 *
 * In listener mode that 1 ms poll is too slow: a reader waits only a few
 * milliseconds for each answer (the Flipper reading a MIFARE Classic card:
 * 60000/fc, about 4.4 ms), and the answer needs several SPI transfers on top.
 * So while a reader is around (any chip event in the last second, until its
 * field has been gone for a while) the display defers its flushes, which
 * would hold SPI0 for milliseconds, and the waiting thread watches the IRQ
 * pin itself for FURI_HAL_NFC_EVENT_SPIN_US after each event, when the
 * reader's next command is due. It does so at its own priority (the NFC
 * worker runs at Highest): watching at a low priority let any other ready
 * task run first, and some answers then went out 16-19 ms late, so the
 * Flipper skipped those blocks. After that window it blocks until Cp0Irq
 * signals the edge (it polls the pin every 1 ms tick), so other tasks run in
 * the gaps and the flag wakes the worker ahead of them.
 * Readers switch their field off and on between attempts (the Flipper does
 * after every failed block read), so field-off only shortens the window.
 *
 * In poller mode the same 1 ms poll would add up to a millisecond to every
 * chip event of every frame: reads get slower, and the time between two
 * frames varies by about that much. The MIFARE Classic nested attack relies
 * on that time being steady (the card's nonce generator takes a step every
 * 9.4 us, and the attack predicts the next nonce from the gap). So after each
 * TX command the worker watches the IRQ pin until the frame is answered or
 * FURI_HAL_NFC_EVENT_POLLER_SPIN_US has passed (enough for the usual frame
 * wait times), then blocks as before. After FURI_HAL_NFC_EVENT_POLLER_FAIR_US
 * of watching without blocking it blocks for a tick, so that the GUI and the
 * other tasks still get to run during a long read. */
#include <furi_hal_nfc_i.h>
#include <furi_hal_resources.h>
#include <cp0_nfc.h>
#include "furi_hal_nfc_chameleon.h"
#include <cp0_platform.h>

#define TAG "FuriHalNfcEvent"

#define FURI_HAL_NFC_EVENT_SLICE_MS (10U)

/* In listener mode, count the reader as around (display held, fast waits)
 * this long after the last chip event, and this long after its field went
 * off. */
#define FURI_HAL_NFC_EVENT_ACTIVE_US (1000000U)
#define FURI_HAL_NFC_EVENT_FIELD_OFF_US (300000U)
/* Watch the IRQ pin this long after a wait starts or a chip event, the
 * reader's next command being due (the Flipper sends it within about 1 ms of
 * our answer). */
#define FURI_HAL_NFC_EVENT_SPIN_US (3000U)
/* Poller mode: watch the IRQ pin this long after a TX command, and block for
 * a tick after this much watching in a row. */
#define FURI_HAL_NFC_EVENT_POLLER_SPIN_US (6000U)
#define FURI_HAL_NFC_EVENT_POLLER_FAIR_US (20000U)

FuriHalNfcEventInternal* furi_hal_nfc_event = NULL;

static uint32_t furi_hal_nfc_event_missed_edges = 0;

static struct {
    bool listener; /* listener mode: watch the pin while a reader is around */
    bool held; /* display flushes deferred */
    uint64_t active_until_us;
    uint64_t last_event_us; /* last chip interrupt */
} furi_hal_nfc_event_fast;

static struct {
    bool active; /* poller mode */
    uint64_t tx_us; /* last TX command */
    uint64_t watched_us; /* pin watching since the worker last blocked */
} furi_hal_nfc_event_poller;

static void furi_hal_nfc_event_hold_display(bool hold) {
    if(furi_hal_nfc_event_fast.held == hold) return;
    furi_hal_nfc_event_fast.held = hold;
    cp0_display_hold(hold);
}

static bool furi_hal_nfc_event_fast_active(void) {
    const bool active = furi_hal_nfc_event_fast.listener &&
                        cp0_time_us() < furi_hal_nfc_event_fast.active_until_us;
    furi_hal_nfc_event_hold_display(active);
    return active;
}

void furi_hal_nfc_event_set_listener(bool listener) {
    furi_hal_nfc_event_fast.listener = listener;
    furi_hal_nfc_event_fast.active_until_us = 0;
    furi_hal_nfc_event_fast_active();
}

/* Called with the status of each chip interrupt. */
static void furi_hal_nfc_event_fast_update(uint32_t irq) {
    if(!furi_hal_nfc_event_fast.listener || irq == 0) return;
    furi_hal_nfc_event_fast.last_event_us = cp0_time_us();
    /* A reader that resets its field quickly can latch field-off and
     * field-on together: the field is back then. */
    if((irq & ST25R3916_IRQ_MASK_EOF) && !(irq & ST25R3916_IRQ_MASK_EON)) {
        furi_hal_nfc_event_fast.active_until_us = cp0_time_us() + FURI_HAL_NFC_EVENT_FIELD_OFF_US;
    } else {
        furi_hal_nfc_event_fast.active_until_us = cp0_time_us() + FURI_HAL_NFC_EVENT_ACTIVE_US;
    }
}

void furi_hal_nfc_event_init(void) {
    furi_hal_nfc_event = malloc(sizeof(FuriHalNfcEventInternal));
}

void furi_hal_nfc_event_set_poller(bool poller) {
    furi_hal_nfc_event_poller.active = poller;
    furi_hal_nfc_event_poller.tx_us = 0;
    furi_hal_nfc_event_poller.watched_us = 0;
}

void furi_hal_nfc_event_poller_tx(void) {
    if(furi_hal_nfc_event_poller.active) furi_hal_nfc_event_poller.tx_us = cp0_time_us();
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
    furi_hal_nfc_event_set_listener(false);
    /* Poller mode stays on: a poller resets the field (low power mode, which
     * ends up here) in the middle of a session. set_mode/reset_mode end it. */
    furi_hal_nfc_event_poller.tx_us = 0;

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

/* Take any of `flags` that are set, without waiting; an IRQ pending on the
 * pin counts as FuriHalNfcEventInternalTypeIrq. Expired timers are fired
 * first, so their flags are seen. */
static uint32_t furi_hal_nfc_event_take_flags(uint32_t flags, bool count_missed) {
    furi_hal_nfc_timers_poll();
    uint32_t got = furi_thread_flags_wait(flags, FuriFlagWaitAny, 0);
    if(got & FuriFlagError) got = 0;
    if((flags & FuriHalNfcEventInternalTypeIrq) && !(got & FuriHalNfcEventInternalTypeIrq) &&
       furi_hal_nfc_event_irq_pin_high()) {
        if(count_missed) {
            furi_hal_nfc_event_missed_edges++;
            FURI_LOG_D(
                TAG, "IRQ pending without an edge (%u)", (unsigned)furi_hal_nfc_event_missed_edges);
        }
        got |= FuriHalNfcEventInternalTypeIrq;
    }
    return got;
}

/* Listener with a reader around: until something is pending, the time is up
 * or the reader has gone, watch the pin while the reader's next command is
 * due, and otherwise wait for Cp0Irq a tick at a time (see the top of the
 * file). Returns the flags taken, or 0. */
static uint32_t furi_hal_nfc_event_spin_flags(
    uint32_t flags,
    bool forever,
    uint64_t start_us,
    uint64_t deadline_us) {
    for(;;) {
        uint32_t got = furi_hal_nfc_event_take_flags(flags, false);
        if(got) return got;
        const uint64_t now = cp0_time_us();
        if(!forever && now >= deadline_us) return 0;
        if(now >= furi_hal_nfc_event_fast.active_until_us) return 0;
        const uint64_t since = MAX(start_us, furi_hal_nfc_event_fast.last_event_us);
        if(now - since < FURI_HAL_NFC_EVENT_SPIN_US) continue;
        got = furi_thread_flags_wait(flags, FuriFlagWaitAny, 1);
        if(!(got & FuriFlagError)) return got;
    }
}

static bool furi_hal_nfc_event_poller_watching(uint64_t now) {
    return furi_hal_nfc_event_poller.active && furi_hal_nfc_event_poller.tx_us &&
           now - furi_hal_nfc_event_poller.tx_us < FURI_HAL_NFC_EVENT_POLLER_SPIN_US;
}

/* Poller mode, a frame in flight: watch the pin and the timers until
 * something is pending, the time is up or the frame's window has passed (see
 * the top of the file). Returns the flags taken, or 0. */
static uint32_t
    furi_hal_nfc_event_poller_spin_flags(uint32_t flags, bool forever, uint64_t deadline_us) {
    uint64_t last = cp0_time_us();
    for(;;) {
        uint32_t got = furi_hal_nfc_event_take_flags(flags, false);
        const uint64_t now = cp0_time_us();
        furi_hal_nfc_event_poller.watched_us += now - last;
        last = now;
        if(got) return got;
        if(!forever && now >= deadline_us) return 0;
        if(!furi_hal_nfc_event_poller_watching(now)) return 0;
        if(furi_hal_nfc_event_poller.watched_us >= FURI_HAL_NFC_EVENT_POLLER_FAIR_US) {
            furi_hal_nfc_event_poller.watched_us = 0;
            got = furi_thread_flags_wait(flags, FuriFlagWaitAny, 1);
            last = cp0_time_us();
            if(!(got & FuriFlagError)) return got;
        }
    }
}

/* Wait for any of `flags`. Returns the flags taken, or 0 on timeout.
 * An IRQ found by looking at the pin is returned as FuriHalNfcEventInternalTypeIrq. */
static uint32_t furi_hal_nfc_event_wait_flags(uint32_t flags, uint32_t timeout_ms) {
    const bool forever = timeout_ms == FURI_HAL_NFC_EVENT_WAIT_FOREVER;
    const uint32_t start = furi_get_tick();
    const uint64_t start_us = cp0_time_us();
    const uint64_t deadline_us = start_us + (uint64_t)timeout_ms * 1000U;

    for(;;) {
        if(furi_hal_nfc_event_poller_watching(cp0_time_us())) {
            uint32_t got = furi_hal_nfc_event_poller_spin_flags(flags, forever, deadline_us);
            if(got) return got;
            if(!forever && cp0_time_us() >= deadline_us) return 0;
            continue; /* the frame's window has passed: back to sliced waits */
        }

        if(furi_hal_nfc_event_fast_active()) {
            uint32_t got = furi_hal_nfc_event_spin_flags(flags, forever, start_us, deadline_us);
            if(got) return got;
            if(!forever && cp0_time_us() >= deadline_us) return 0;
            continue; /* the reader went away: back to sliced waits */
        }

        uint32_t slice = FURI_HAL_NFC_EVENT_SLICE_MS;
        if(!forever) {
            const uint32_t elapsed = furi_get_tick() - start;
            slice = elapsed >= timeout_ms ? 0 : MIN(slice, timeout_ms - elapsed);
        }

        furi_hal_nfc_event_poller.watched_us = 0;
        uint32_t got = furi_thread_flags_wait(flags, FuriFlagWaitAny, slice);
        if(!(got & FuriFlagError)) return got;

        /* Nothing was signalled in this slice. Fire timers whose deadline has
         * passed (they set our own flags), then look at the IRQ pin. */
        got = furi_hal_nfc_event_take_flags(flags, true);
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
            furi_hal_nfc_event_fast_update(irq);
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

bool furi_hal_nfc_event_wait_tx_end(
    const FuriHalSpiBusHandle* handle,
    uint32_t timeout_ms,
    uint32_t* seen_out) {
    furi_check(furi_hal_nfc_event);
    furi_check(furi_hal_nfc_event->thread);

    /* Accumulate every interrupt the chip raises while the frame goes out, so
     * a TXE latched together with another interrupt is never lost by the
     * read-and-clear of furi_hal_nfc_get_irq. */
    uint32_t seen = 0;
    const uint32_t start = furi_get_tick();
    for(;;) {
        const uint32_t elapsed = furi_get_tick() - start;
        if(elapsed >= timeout_ms) break;
        uint32_t flag =
            furi_hal_nfc_event_wait_flags(FuriHalNfcEventInternalTypeIrq, timeout_ms - elapsed);
        if(!(flag & FuriHalNfcEventInternalTypeIrq)) break; /* timeout */
        furi_thread_flags_clear(FuriHalNfcEventInternalTypeIrq);
        seen |= furi_hal_nfc_get_irq(handle);
        if(seen & ST25R3916_IRQ_MASK_TXE) break;
    }
    if(!(seen & ST25R3916_IRQ_MASK_TXE)) seen |= furi_hal_nfc_get_irq(handle);
    if(seen_out) *seen_out = seen;
    return (seen & ST25R3916_IRQ_MASK_TXE) != 0;
}

FuriHalNfcEvent furi_hal_nfc_poller_recover_events(void) {
    if(furi_hal_nfc_cu_enabled) return 0;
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
