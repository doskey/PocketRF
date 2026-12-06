/* CardputerZero additions to the NFC HAL. */
#pragma once

#include <furi_hal_nfc.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Read the ST25R3916 interrupt status directly, whatever the IRQ pin shows.
 *
 * The NFC worker calls this when a transfer got no chip event for far longer
 * than its frame wait time. It logs the chip state once (pin, interrupt bits,
 * masks, operation control) and returns the events found, so the caller can
 * carry on if the chip did finish but its interrupt never reached us.
 *
 * @return events latched in the chip, 0 if none
 */
FuriHalNfcEvent furi_hal_nfc_poller_recover_events(void);

/** Restore the chip after it lost its settings in a poller session.
 *
 * Redoes the register setup of furi_hal_nfc_init(), the current poller mode
 * and the field. Called from the NFC worker thread only.
 */
FuriHalNfcError furi_hal_nfc_poller_restore(void);

/** Fire the FWT and block-TX timers whose deadline has passed.
 *
 * The Cp0Irq hook normally does this. A thread waiting for NFC events calls it
 * too, so that an expiry never depends on that hook alone.
 */
void furi_hal_nfc_timers_poll(void);

/** Enter or leave listener mode for the event waits.
 *
 * In listener mode, while a reader is around, event waits watch the IRQ pin
 * directly instead of waiting for the 1 ms IRQ poll, and display flushes are
 * deferred, so that answers reach the reader within its frame wait time.
 */
void furi_hal_nfc_event_set_listener(bool listener);

/** Enter or leave poller mode for the event waits.
 *
 * In poller mode, after each TX command the event waits watch the IRQ pin
 * directly until the frame is answered or its wait time is over, instead of
 * waiting for the 1 ms IRQ poll.
 */
void furi_hal_nfc_event_set_poller(bool poller);

/** Note that a poller frame has just been handed to the chip. */
void furi_hal_nfc_event_poller_tx(void);

/* signal_reader on CardputerZero (app_compat/nfc_transparent.c): the ISO15693
 * listener's view of the reader's pulses on the ST25R3916 IRQ pin. */

/** Read the edges queued for the running signal reader and hand on the
 * samples that are due. Called by the thread that waits for its data. */
void cp0_signal_reader_poll(void);

/** Stop the pin watcher and give the pin back (to the NFC IRQ input). */
void cp0_signal_reader_release_line(void);

/** True while the running signal reader is inside a frame. */
bool cp0_signal_reader_busy(void);

/** Drop the edges queued so far (they came while the pin meant something
 *  else, e.g. while the chip was out of transparent mode). */
void cp0_signal_reader_discard(void);

typedef struct {
    uint32_t edges; /* pin changes handed to a running reader */
    uint32_t missed_edges; /* lost because the queue was full */
    uint32_t frames_started;
    uint64_t last_edge_ns; /* CLOCK_MONOTONIC; 0: none yet */
} Cp0SignalReaderStats;
/** Counters of the signal reader; the listener clears them per session. */
extern Cp0SignalReaderStats cp0_signal_reader_stats;

#ifdef __cplusplus
}
#endif
