/* 13.56 MHz emulation by a Chameleon (Ultra or Lite).
 *
 * The C0 has no NFC front end of its own here, so "Emulate" in the NFC app
 * loads the card into the Chameleon's slot 8 and lets the Chameleon answer
 * readers (tag mode) until the app stops. Slot 8 is then given back as it
 * was, like the 125 kHz emulation does (cp0_lf.c).
 *
 * The Chameleon keeps its slots in flash and writes the active slot's data
 * back to flash when the active slot changes (only if the data changed).
 * Setting a slot's tag type reloads that slot's data from flash. So the
 * slot is restored by setting its old type again (its own data comes back
 * unchanged) before another slot is made active, and nothing PocketRF
 * loaded ever reaches the flash. */
#include <cp0_nfc.h>
#include <cp0_chameleon.h>
#include <cp0_lf_chameleon.h>
#include <cp0_lf.h>
#include <furi.h>
#include <string.h>

#define TAG "Cp0NfcEmu"

#define CU_CMD_SET_SLOT_ENABLE             1006
#define CU_CMD_MF1_WRITE_EMU_BLOCK_DATA    4000
#define CU_CMD_HF14A_SET_ANTI_COLL_DATA    4001
#define CU_CMD_MF1_SET_DETECTION_ENABLE    4004
#define CU_CMD_MF1_GET_DETECTION_COUNT     4005
#define CU_CMD_MF1_GET_DETECTION_LOG       4006
#define CU_CMD_MF1_SET_GEN1A_MODE          4011
#define CU_CMD_MF1_SET_GEN2_MODE           4013
#define CU_CMD_MF1_SET_WRITE_MODE          4017
#define CU_CMD_MF0_NTAG_WRITE_EMU_PAGE     4022
#define CU_CMD_MF0_NTAG_SET_VERSION_DATA   4024
#define CU_CMD_MF0_NTAG_SET_SIGNATURE_DATA 4026

#define CU_SENSE_HF 2
#define CU_TIMEOUT_MS 3000

#define CU_MF1_CHUNK_BLOCKS 32
#define CU_MF0_CHUNK_PAGES  64

static struct {
    bool emulating;
    bool valid;
    int8_t active_slot;
    uint16_t hf_type;
    bool hf_enabled;
} saved = {.active_slot = -1};

static bool cmd_ok(uint16_t cmd, const uint8_t* data, size_t size) {
    uint16_t status = 0;
    size_t n = 0;
    if(!cp0_chameleon_cmd(cmd, data, (uint16_t)size, &status, NULL, &n, CU_TIMEOUT_MS)) {
        FURI_LOG_W(TAG, "cmd %u: no reply", cmd);
        return false;
    }
    if(status != CHAMELEON_STATUS_SUCCESS) {
        FURI_LOG_W(TAG, "cmd %u: status 0x%02X", cmd, status);
        return false;
    }
    return true;
}

static bool cmd_get(uint16_t cmd, uint8_t* out, size_t* size) {
    uint16_t status = 0;
    return cp0_chameleon_cmd(cmd, NULL, 0, &status, out, size, CU_TIMEOUT_MS) &&
           status == CHAMELEON_STATUS_SUCCESS;
}

static void slot_save(void) {
    const uint8_t slot = CHAMELEON_EMU_SLOT;
    uint8_t buf[40];
    size_t n = sizeof(buf);
    memset(&saved, 0, sizeof(saved));
    saved.active_slot = -1;
    if(cmd_get(CHAMELEON_CMD_GET_ACTIVE_SLOT, buf, &n) && n >= 1) {
        saved.active_slot = (int8_t)buf[0];
    }
    n = sizeof(buf);
    if(!cmd_get(CHAMELEON_CMD_GET_SLOT_INFO, buf, &n) || n < 32) return;
    saved.hf_type = (uint16_t)((buf[slot * 4] << 8) | buf[slot * 4 + 1]);
    n = sizeof(buf);
    if(!cmd_get(CHAMELEON_CMD_GET_ENABLED_SLOTS, buf, &n) || n < 16) return;
    saved.hf_enabled = buf[slot * 2] != 0;
    saved.valid = true;
}

static void slot_restore(void) {
    if(!saved.valid) return;
    const uint8_t slot = CHAMELEON_EMU_SLOT;
    if(saved.hf_type) {
        /* reloads the slot's own data from flash */
        const uint8_t type[3] = {slot, (uint8_t)(saved.hf_type >> 8), (uint8_t)saved.hf_type};
        cmd_ok(CHAMELEON_CMD_SET_SLOT_TAG_TYPE, type, sizeof(type));
        const uint8_t enable[3] = {slot, CU_SENSE_HF, saved.hf_enabled};
        cmd_ok(CU_CMD_SET_SLOT_ENABLE, enable, sizeof(enable));
    } else {
        const uint8_t del[2] = {slot, CU_SENSE_HF};
        cmd_ok(CHAMELEON_CMD_DELETE_SLOT_SENSE, del, sizeof(del));
    }
    if(saved.active_slot >= 0 && saved.active_slot != slot) {
        const uint8_t active = (uint8_t)saved.active_slot;
        cmd_ok(CHAMELEON_CMD_SET_ACTIVE_SLOT, &active, 1);
    }
    saved.valid = false;
}

static bool load_mf1(const Cp0NfcCuEmu* card) {
    bool ok = true;
    /* a plain card: no magic backdoors, writes kept in RAM only */
    const uint8_t off = 0;
    ok = ok && cmd_ok(CU_CMD_MF1_SET_GEN1A_MODE, &off, 1);
    ok = ok && cmd_ok(CU_CMD_MF1_SET_GEN2_MODE, &off, 1);
    ok = ok && cmd_ok(CU_CMD_MF1_SET_WRITE_MODE, &off, 1);
    uint8_t chunk[1 + CU_MF1_CHUNK_BLOCKS * 16];
    for(size_t b = 0; ok && b < card->block_count; b += CU_MF1_CHUNK_BLOCKS) {
        size_t count = card->block_count - b;
        if(count > CU_MF1_CHUNK_BLOCKS) count = CU_MF1_CHUNK_BLOCKS;
        chunk[0] = (uint8_t)b;
        memcpy(&chunk[1], &card->data[b * 16], count * 16);
        ok = cmd_ok(CU_CMD_MF1_WRITE_EMU_BLOCK_DATA, chunk, 1 + count * 16);
    }
    return ok;
}

static bool load_mf0(const Cp0NfcCuEmu* card) {
    bool ok = true;
    uint8_t chunk[2 + CU_MF0_CHUNK_PAGES * 4];
    for(size_t p = 0; ok && p < card->page_count; p += CU_MF0_CHUNK_PAGES) {
        size_t count = card->page_count - p;
        if(count > CU_MF0_CHUNK_PAGES) count = CU_MF0_CHUNK_PAGES;
        chunk[0] = (uint8_t)p;
        chunk[1] = (uint8_t)count;
        memcpy(&chunk[2], &card->data[p * 4], count * 4);
        ok = cmd_ok(CU_CMD_MF0_NTAG_WRITE_EMU_PAGE, chunk, 2 + count * 4);
    }
    /* the original Ultralight and Ultralight C have neither */
    if(ok && card->version) cmd_ok(CU_CMD_MF0_NTAG_SET_VERSION_DATA, card->version, 8);
    if(ok && card->signature) cmd_ok(CU_CMD_MF0_NTAG_SET_SIGNATURE_DATA, card->signature, 32);
    return ok;
}

bool cp0_nfc_cu_emulate_start(const Cp0NfcCuEmu* card) {
    if(saved.emulating) cp0_nfc_cu_emulate_stop();
    if(!card->tag_type || card->uid_len == 0 || card->uid_len > 10) return false;
    if(!cp0_chameleon_acquire()) {
        FURI_LOG_W(TAG, "No Chameleon");
        return false;
    }

    slot_save();
    saved.emulating = true;

    const uint8_t slot = CHAMELEON_EMU_SLOT;
    const uint8_t type[3] = {slot, (uint8_t)(card->tag_type >> 8), (uint8_t)card->tag_type};
    bool ok = cmd_ok(CHAMELEON_CMD_SET_ACTIVE_SLOT, &slot, 1) &&
              cmd_ok(CHAMELEON_CMD_SET_SLOT_TAG_TYPE, type, sizeof(type));
    if(ok) ok = card->is_mf1 ? load_mf1(card) : load_mf0(card);
    /* log the reader's auth attempts (MFKey32); harmless for plain Emulate */
    if(ok && card->is_mf1) {
        const uint8_t on = 1;
        cmd_ok(CU_CMD_MF1_SET_DETECTION_ENABLE, &on, 1);
    }
    if(ok) {
        uint8_t anticoll[1 + 10 + 2 + 1 + 1];
        size_t n = 0;
        anticoll[n++] = card->uid_len;
        memcpy(&anticoll[n], card->uid, card->uid_len);
        n += card->uid_len;
        anticoll[n++] = card->atqa[0];
        anticoll[n++] = card->atqa[1];
        anticoll[n++] = card->sak;
        anticoll[n++] = 0; /* no ATS */
        ok = cmd_ok(CU_CMD_HF14A_SET_ANTI_COLL_DATA, anticoll, n);
    }
    const uint8_t enable[3] = {slot, CU_SENSE_HF, 1};
    ok = ok && cmd_ok(CU_CMD_SET_SLOT_ENABLE, enable, sizeof(enable));
    const uint8_t tag_mode = 0;
    ok = ok && cmd_ok(CHAMELEON_CMD_CHANGE_DEVICE_MODE, &tag_mode, 1);
    cp0_chameleon_forget_reader_mode();
    if(!ok) {
        FURI_LOG_W(TAG, "Chameleon refused the card (type %u)", card->tag_type);
        cp0_nfc_cu_emulate_stop();
        return false;
    }
    FURI_LOG_I(TAG, "Emulating type %u from slot %u", card->tag_type, slot + 1);
    return true;
}

void cp0_nfc_cu_emulate_stop(void) {
    if(!saved.emulating) return;
    saved.emulating = false;
    /* reader mode first, so an Ultra stops answering readers (a Lite has
     * no reader mode and keeps emulating its own active slot) */
    if(!cp0_chameleon_is_lite()) {
        const uint8_t reader = 1;
        cmd_ok(CHAMELEON_CMD_CHANGE_DEVICE_MODE, &reader, 1);
    }
    slot_restore();
}

bool cp0_nfc_cu_emulating(void) {
    return saved.emulating;
}

void cp0_nfc_cu_release(void) {
    cp0_nfc_cu_emulate_stop();
    cp0_lf_release();
}

/* ---- MFKey32: the reader's logged auth attempts ----
 *
 * While the Chameleon emulates a Classic card it records each reader
 * authentication (block, key type, UID, nt, nr, ar). cp0_nfc_cu_detection_poll
 * hands the new ones to the caller, which feeds the mfkey32 solver. */

uint32_t cp0_nfc_cu_detection_count(void) {
    uint8_t buf[8];
    size_t n = sizeof(buf);
    uint16_t status = 0;
    if(!cp0_chameleon_cmd(CU_CMD_MF1_GET_DETECTION_COUNT, NULL, 0, &status, buf, &n, CU_TIMEOUT_MS) ||
       status != CHAMELEON_STATUS_SUCCESS || n < 4) {
        return 0;
    }
    return ((uint32_t)buf[0] << 24) | ((uint32_t)buf[1] << 16) | ((uint32_t)buf[2] << 8) | buf[3];
}

size_t cp0_nfc_cu_detection_poll(
    uint32_t from_index,
    Cp0NfcCuAuthLog* out,
    size_t out_max) {
    if(out_max == 0) return 0;
    uint8_t idx[4] = {
        (uint8_t)(from_index >> 24),
        (uint8_t)(from_index >> 16),
        (uint8_t)(from_index >> 8),
        (uint8_t)from_index};
    /* each log entry is 18 bytes: block, bitfield, uid[4], nt[4], nr[4], ar[4] */
    uint8_t buf[18 * 16];
    size_t n = sizeof(buf);
    uint16_t status = 0;
    if(!cp0_chameleon_cmd(
           CU_CMD_MF1_GET_DETECTION_LOG, idx, sizeof(idx), &status, buf, &n, CU_TIMEOUT_MS) ||
       status != CHAMELEON_STATUS_SUCCESS) {
        return 0;
    }
    size_t count = 0;
    for(size_t off = 0; off + 18 <= n && count < out_max; off += 18) {
        const uint8_t* e = &buf[off];
        Cp0NfcCuAuthLog* log = &out[count++];
        log->block = e[0];
        log->key_b = (e[1] & 0x01) != 0;
        log->is_nested = (e[1] & 0x02) != 0;
        memcpy(log->uid, &e[2], 4);
        memcpy(log->nt, &e[6], 4);
        memcpy(log->nr, &e[10], 4);
        memcpy(log->ar, &e[14], 4);
    }
    return count;
}
