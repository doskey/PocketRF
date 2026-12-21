/* CardputerZero additions to the NFC HAL. */
#pragma once

#include <furi_hal_nfc.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

/* ---- Chameleon Ultra as the NFC front end (no ST25R3916) ---- */

/** True when the NFC HAL talks to a Chameleon instead of the Cap's chip. */
bool furi_hal_nfc_is_chameleon(void);

/* HF14A_RAW options */
#define CP0_NFC_CU_RAW_ACTIVATE_FIELD (1u << 7)
#define CP0_NFC_CU_RAW_WAIT_RESPONSE  (1u << 6)
#define CP0_NFC_CU_RAW_KEEP_FIELD     (1u << 3)
/* RC522 FIFO: the longest frame the Chameleon sends or receives */
#define CP0_NFC_CU_FRAME_MAX 64

/** One HF14A_RAW command: send `bits` of data, wait up to timeout_ms for
 *  the answer (whole bytes, CRC included) into out. */
bool cp0_nfc_cu_raw(
    uint8_t options,
    uint16_t timeout_ms,
    const uint8_t* data,
    size_t bits,
    uint16_t* status,
    uint8_t* out,
    size_t* out_size);

typedef enum {
    Cp0NfcCuOk,
    Cp0NfcCuAuthFailed, /* wrong key */
    Cp0NfcCuNoTag,
    Cp0NfcCuError, /* no Chameleon, or the card refused */
} Cp0NfcCuResult;

/* MIFARE Classic: each call selects the card, authenticates with the key and
 * does the operation (the Chameleon runs Crypto1 itself). */
Cp0NfcCuResult cp0_nfc_cu_mf1_auth(uint8_t block, bool key_b, const uint8_t key[6]);
Cp0NfcCuResult
    cp0_nfc_cu_mf1_read(uint8_t block, bool key_b, const uint8_t key[6], uint8_t data[16]);
Cp0NfcCuResult
    cp0_nfc_cu_mf1_write(uint8_t block, bool key_b, const uint8_t key[6], const uint8_t data[16]);
/** operation: 0xC0 decrement, 0xC1 increment, 0xC2 restore; then transfer to dst_block. */
Cp0NfcCuResult cp0_nfc_cu_mf1_value(
    uint8_t src_block,
    bool src_key_b,
    const uint8_t src_key[6],
    uint8_t operation,
    int32_t operand,
    uint8_t dst_block,
    bool dst_key_b,
    const uint8_t dst_key[6]);

/* Emulation by the Chameleon's slot 8 (cp0_nfc_chameleon_emu.c). */
typedef struct {
    uint16_t tag_type; /* Chameleon TagSpecificType (1000.. MIFARE Classic, 1100.. NTAG/UL) */
    bool is_mf1;
    uint8_t uid[10];
    uint8_t uid_len;
    uint8_t atqa[2]; /* as sent on air */
    uint8_t sak;
    const uint8_t* data; /* MIFARE Classic: 16-byte blocks; NTAG/UL: 4-byte pages */
    size_t block_count;
    size_t page_count;
    const uint8_t* version; /* NTAG/UL GET_VERSION (8 bytes) or NULL */
    const uint8_t* signature; /* NTAG/UL READ_SIG (32 bytes) or NULL */
} Cp0NfcCuEmu;

typedef struct {
    uint8_t block;
    bool key_b;
    bool is_nested;
    uint8_t uid[4]; /* the card's cuid, big-endian */
    uint8_t nt[4];
    uint8_t nr[4];
    uint8_t ar[4];
} Cp0NfcCuAuthLog;

/** MFKey32: number of reader auth attempts the Chameleon has logged while
 *  emulating a Classic card, and the entries from `from_index` on. */
uint32_t cp0_nfc_cu_detection_count(void);
size_t cp0_nfc_cu_detection_poll(uint32_t from_index, Cp0NfcCuAuthLog* out, size_t out_max);

bool cp0_nfc_cu_emulate_start(const Cp0NfcCuEmu* card);
void cp0_nfc_cu_emulate_stop(void);
bool cp0_nfc_cu_emulating(void);
/** Flipper card data (protocol = NfcProtocol) -> emulation; base_data: its
 *  Iso14443_3aData when the card is an ISO14443A one, else NULL. */
bool cp0_nfc_cu_listener_start(int protocol, const void* data, const void* base_data);
/** NFC app exit: stop emulating, give the Chameleon back as it was. */
void cp0_nfc_cu_release(void);

#ifdef __cplusplus
}
#endif
