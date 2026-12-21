/* NFC poller through a Chameleon Ultra on USB.
 *
 * Without the Cap's ST25R3916 (no Cap, or a third-party Cap without NFC) the
 * NFC app can still read 13.56 MHz cards with a Chameleon Ultra: its reader
 * (an RC522) speaks ISO14443A only, so this backend serves ISO14443A in
 * poller mode and reports "no card" for the other technologies.
 *
 * Each frame is one HF14A_RAW command: the Chameleon sends the bits, waits
 * for the answer and returns it, so a transfer is over when the TX call
 * returns. The protocol timers of the chip version have nothing to time:
 * wait_event hands out the events of the transfer just done (TX end, then
 * either RX end or FWT expiry), and the block-TX timer expires at once.
 *
 * The RC522 cannot send frames with chosen parity bits, so the Crypto1
 * frames of MIFARE Classic go through the Chameleon's own commands instead
 * (mf_classic_poller_i.c, CardputerZero patch). Listener mode does nothing
 * here: emulation is the Chameleon's own (cp0_nfc_chameleon_emu.c). */
#include "furi_hal_nfc_i.h"
#include "furi_hal_nfc_chameleon.h"

#include <cp0_chameleon.h>
#include <cp0_lf_chameleon.h>
#include <cp0_nfc.h>
#include <furi.h>
#include <string.h>

#define TAG "FuriHalNfcCu"

extern FuriHalNfcEventInternal* furi_hal_nfc_event; /* furi_hal_nfc_event.c */

#define CU_STATUS_HF_TAG_OK 0x00

/* frame wait: REQA/WUPA and anticollision answer within 100 us; the rest get
 * the time an ISO14443-4 card may take before it asks for more (WTX) */
#define CU_SHORT_TIMEOUT_MS 5
#define CU_FRAME_TIMEOUT_MS 60

bool furi_hal_nfc_cu_enabled = false;

static struct {
    FuriHalNfcMode mode;
    FuriHalNfcTech tech;
    bool configured;
    FuriHalNfcEvent pending;
    uint8_t rx[CP0_NFC_CU_FRAME_MAX + 8];
    size_t rx_bits;
} cu;

void furi_hal_nfc_cu_enable(void) {
    furi_hal_nfc_cu_enabled = true;
    FURI_LOG_I(TAG, "No NFC chip: ISO14443A through a Chameleon Ultra, if one is plugged in");
}

bool furi_hal_nfc_is_chameleon(void) {
    return furi_hal_nfc_cu_enabled;
}

FuriHalNfcError furi_hal_nfc_cu_is_hal_ready(void) {
    /* a Lite has no reader but emulates */
    return cp0_chameleon_acquire() ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_cu_acquire(void) {
    if(furi_mutex_acquire(furi_hal_nfc.mutex, 100) != FuriStatusOk) return FuriHalNfcErrorBusy;
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_cu_release(void) {
    furi_check(furi_mutex_release(furi_hal_nfc.mutex) == FuriStatusOk);
    return FuriHalNfcErrorNone;
}

void furi_hal_nfc_cu_field_off(void) {
    uint16_t status = 0;
    size_t n = 0;
    cp0_nfc_cu_raw(0, 0, NULL, 0, &status, NULL, &n);
}

FuriHalNfcError furi_hal_nfc_cu_field_on(void) {
    if(!cp0_chameleon_reader_acquire()) return FuriHalNfcErrorCommunication;
    uint16_t status = 0;
    size_t n = 0;
    if(!cp0_nfc_cu_raw(CP0_NFC_CU_RAW_ACTIVATE_FIELD | CP0_NFC_CU_RAW_KEEP_FIELD, 0, NULL, 0, &status, NULL, &n)) {
        return FuriHalNfcErrorCommunication;
    }
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_cu_set_mode(FuriHalNfcMode mode, FuriHalNfcTech tech) {
    cu.mode = mode;
    cu.tech = tech;
    cu.configured = true;
    cu.pending = 0;
    furi_hal_nfc.mode = mode;
    furi_hal_nfc.tech = tech;
    if(mode == FuriHalNfcModePoller && tech == FuriHalNfcTechIso14443a) {
        return FuriHalNfcErrorNone;
    }
    return FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_cu_reset_mode(void) {
    cu.configured = false;
    cu.pending = 0;
    return FuriHalNfcErrorNone;
}

static bool cu_serves(void) {
    return cu.configured && cu.mode == FuriHalNfcModePoller && cu.tech == FuriHalNfcTechIso14443a;
}

static void crc_a(const uint8_t* data, size_t size, uint8_t* out) {
    uint16_t crc = 0x6363;
    for(size_t i = 0; i < size; i++) {
        uint8_t b = data[i] ^ (uint8_t)crc;
        b ^= (uint8_t)(b << 4);
        crc = (uint16_t)((crc >> 8) ^ ((uint16_t)b << 8) ^ ((uint16_t)b << 3) ^ (b >> 4));
    }
    out[0] = (uint8_t)crc;
    out[1] = (uint8_t)(crc >> 8);
}

/* One frame out, its answer in cu.rx. */
static FuriHalNfcError cu_transfer(const uint8_t* tx_data, size_t tx_bits, uint16_t timeout_ms) {
    cu.rx_bits = 0;
    if(!cu_serves()) {
        cu.pending |= FuriHalNfcEventTxEnd | FuriHalNfcEventTimerFwtExpired;
        return FuriHalNfcErrorNone;
    }

    uint8_t frame[CP0_NFC_CU_FRAME_MAX];
    size_t bytes = (tx_bits + 7) / 8;
    if(bytes > sizeof(frame)) {
        FURI_LOG_W(TAG, "Frame of %u bytes is too long for the Chameleon", (unsigned)bytes);
        return FuriHalNfcErrorBufferOverflow;
    }
    memcpy(frame, tx_data, bytes);
    /* RATS: the RC522 FIFO holds 64 bytes, so ask the card for frames of at
     * most 64 bytes (FSDI 5) instead of the 256 the Flipper takes. */
    if(tx_bits == 32 && frame[0] == 0xE0 && (frame[1] >> 4) > 5) {
        frame[1] = (uint8_t)((5 << 4) | (frame[1] & 0x0F));
        crc_a(frame, 2, &frame[2]);
    }

    uint16_t status = 0;
    size_t n = sizeof(cu.rx);
    /* HLTA is never answered: don't wait for the frame wait time */
    if(tx_bits == 32 && frame[0] == 0x50 && frame[1] == 0x00) {
        n = 0;
        cp0_nfc_cu_raw(CP0_NFC_CU_RAW_ACTIVATE_FIELD | CP0_NFC_CU_RAW_KEEP_FIELD, 0, frame, tx_bits, &status, NULL, &n);
        cu.pending |= FuriHalNfcEventTxEnd | FuriHalNfcEventTimerFwtExpired;
        return FuriHalNfcErrorNone;
    }
    if(!cp0_nfc_cu_raw(
           CP0_NFC_CU_RAW_ACTIVATE_FIELD | CP0_NFC_CU_RAW_WAIT_RESPONSE | CP0_NFC_CU_RAW_KEEP_FIELD,
           timeout_ms,
           frame,
           tx_bits,
           &status,
           cu.rx,
           &n)) {
        FURI_LOG_W(TAG, "Chameleon does not answer");
        cu.pending |= FuriHalNfcEventTxEnd | FuriHalNfcEventTimerFwtExpired;
        return FuriHalNfcErrorNone;
    }
    if(status != CU_STATUS_HF_TAG_OK || n == 0) {
        cu.pending |= FuriHalNfcEventTxEnd | FuriHalNfcEventTimerFwtExpired;
        return FuriHalNfcErrorNone;
    }
    /* The Chameleon reports whole bytes. The only frames shorter than a byte
     * are 4-bit ACK/NAK answers (MIFARE Ultralight, Classic). */
    cu.rx_bits = (n == 1) ? 4 : n * 8;
    if(n == 1) cu.rx[0] &= 0x0F;
    cu.pending |= FuriHalNfcEventTxEnd | FuriHalNfcEventRxStart | FuriHalNfcEventRxEnd;
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_cu_poller_tx(const uint8_t* tx_data, size_t tx_bits) {
    /* anticollision (SEL + NVB) answers as fast as REQA */
    const bool sdd = tx_bits == 16 && (tx_data[0] & 0xF8) == 0x90 && tx_data[1] == 0x20;
    return cu_transfer(tx_data, tx_bits, sdd ? CU_SHORT_TIMEOUT_MS : CU_FRAME_TIMEOUT_MS);
}

FuriHalNfcError furi_hal_nfc_cu_short_frame(FuriHalNfcaShortFrame frame) {
    const uint8_t cmd = (frame == FuriHalNfcaShortFrameAllReq) ? 0x52 : 0x26;
    return cu_transfer(&cmd, 7, CU_SHORT_TIMEOUT_MS);
}

FuriHalNfcError furi_hal_nfc_cu_poller_rx(uint8_t* rx_data, size_t rx_data_size, size_t* rx_bits) {
    size_t bytes = (cu.rx_bits + 7) / 8;
    if(bytes > rx_data_size) return FuriHalNfcErrorBufferOverflow;
    memcpy(rx_data, cu.rx, bytes);
    *rx_bits = cu.rx_bits;
    return FuriHalNfcErrorNone;
}

void furi_hal_nfc_cu_block_tx_start(void) {
    cu.pending |= FuriHalNfcEventTimerBlockTxExpired;
}

FuriHalNfcEvent furi_hal_nfc_cu_wait_event(uint32_t timeout_ms) {
    if(cu.pending) {
        FuriHalNfcEvent event = cu.pending;
        cu.pending = 0;
        return event;
    }
    /* Nothing will happen on its own; only an abort (nfc_stop) can arrive. */
    const uint32_t slice = (timeout_ms > 20) ? 20 : timeout_ms;
    uint32_t flags = 0;
    if(furi_hal_nfc_event && furi_hal_nfc_event->thread == furi_thread_get_current_id()) {
        flags = furi_thread_flags_wait(FuriHalNfcEventInternalTypeAbort, FuriFlagWaitAny, slice);
    } else {
        furi_delay_ms(slice);
    }
    if(!(flags & FuriFlagError) && (flags & FuriHalNfcEventInternalTypeAbort)) {
        return FuriHalNfcEventAbortRequest;
    }
    return FuriHalNfcEventTimeout;
}
