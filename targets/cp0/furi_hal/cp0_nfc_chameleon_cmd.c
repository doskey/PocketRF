/* Chameleon Ultra 13.56 MHz reader commands (see cp0_nfc.h): raw ISO14443A
 * frames, and MIFARE Classic operations with the Chameleon's own Crypto1. */
#include <cp0_nfc.h>
#include <cp0_chameleon.h>
#include <string.h>

#define CU_CMD_HF14A_RAW 2010
#define CU_STATUS_HF_TAG_OK 0x00
#define CU_USB_MARGIN_MS 500

/* HF14A_RAW: options, timeout ms (BE), bit count (BE), data */
bool cp0_nfc_cu_raw(
    uint8_t options,
    uint16_t timeout_ms,
    const uint8_t* data,
    size_t bits,
    uint16_t* status,
    uint8_t* out,
    size_t* out_size) {
    uint8_t payload[5 + CP0_NFC_CU_FRAME_MAX];
    size_t bytes = (bits + 7) / 8;
    if(bytes > CP0_NFC_CU_FRAME_MAX) return false;
    payload[0] = options;
    payload[1] = (uint8_t)(timeout_ms >> 8);
    payload[2] = (uint8_t)timeout_ms;
    payload[3] = (uint8_t)(bits >> 8);
    payload[4] = (uint8_t)bits;
    if(bytes) memcpy(&payload[5], data, bytes);
    return cp0_chameleon_cmd(
        CU_CMD_HF14A_RAW,
        payload,
        (uint16_t)(5 + bytes),
        status,
        out,
        out_size,
        timeout_ms + CU_USB_MARGIN_MS);
}

/* ---- MIFARE Classic through the Chameleon's own Crypto1 ---- */

#define CU_CMD_MF1_AUTH_ONE_KEY_BLOCK    2007
#define CU_CMD_MF1_READ_ONE_BLOCK        2008
#define CU_CMD_MF1_WRITE_ONE_BLOCK       2009
#define CU_CMD_MF1_MANIPULATE_VALUE_BLOCK 2011

#define CU_STATUS_HF_TAG_NO  0x01
#define CU_STATUS_MF_ERR_AUTH 0x06

#define CU_MF1_TIMEOUT_MS 1000

static Cp0NfcCuResult cu_mf1_status(bool replied, uint16_t status) {
    if(!replied) return Cp0NfcCuError;
    switch(status) {
    case CU_STATUS_HF_TAG_OK:
        return Cp0NfcCuOk;
    case CU_STATUS_HF_TAG_NO:
        return Cp0NfcCuNoTag;
    case CU_STATUS_MF_ERR_AUTH:
        return Cp0NfcCuAuthFailed;
    default:
        return Cp0NfcCuError;
    }
}

static size_t cu_mf1_head(uint8_t* p, uint8_t block, bool key_b, const uint8_t key[6]) {
    p[0] = key_b ? 0x61 : 0x60;
    p[1] = block;
    memcpy(&p[2], key, 6);
    return 8;
}

Cp0NfcCuResult cp0_nfc_cu_mf1_auth(uint8_t block, bool key_b, const uint8_t key[6]) {
    uint8_t p[8];
    uint16_t status = 0;
    size_t n = 0;
    bool replied = cp0_chameleon_cmd(
        CU_CMD_MF1_AUTH_ONE_KEY_BLOCK,
        p,
        (uint16_t)cu_mf1_head(p, block, key_b, key),
        &status,
        NULL,
        &n,
        CU_MF1_TIMEOUT_MS);
    return cu_mf1_status(replied, status);
}

Cp0NfcCuResult
    cp0_nfc_cu_mf1_read(uint8_t block, bool key_b, const uint8_t key[6], uint8_t data[16]) {
    uint8_t p[8];
    uint16_t status = 0;
    size_t n = 16;
    bool replied = cp0_chameleon_cmd(
        CU_CMD_MF1_READ_ONE_BLOCK,
        p,
        (uint16_t)cu_mf1_head(p, block, key_b, key),
        &status,
        data,
        &n,
        CU_MF1_TIMEOUT_MS);
    Cp0NfcCuResult result = cu_mf1_status(replied, status);
    if(result == Cp0NfcCuOk && n != 16) result = Cp0NfcCuError;
    return result;
}

Cp0NfcCuResult
    cp0_nfc_cu_mf1_write(uint8_t block, bool key_b, const uint8_t key[6], const uint8_t data[16]) {
    uint8_t p[24];
    cu_mf1_head(p, block, key_b, key);
    memcpy(&p[8], data, 16);
    uint16_t status = 0;
    size_t n = 0;
    bool replied = cp0_chameleon_cmd(
        CU_CMD_MF1_WRITE_ONE_BLOCK, p, sizeof(p), &status, NULL, &n, CU_MF1_TIMEOUT_MS);
    return cu_mf1_status(replied, status);
}

Cp0NfcCuResult cp0_nfc_cu_mf1_value(
    uint8_t src_block,
    bool src_key_b,
    const uint8_t src_key[6],
    uint8_t operation,
    int32_t operand,
    uint8_t dst_block,
    bool dst_key_b,
    const uint8_t dst_key[6]) {
    uint8_t p[21];
    cu_mf1_head(p, src_block, src_key_b, src_key);
    p[8] = operation;
    const uint32_t u = (uint32_t)operand;
    p[9] = (uint8_t)(u >> 24);
    p[10] = (uint8_t)(u >> 16);
    p[11] = (uint8_t)(u >> 8);
    p[12] = (uint8_t)u;
    cu_mf1_head(&p[13], dst_block, dst_key_b, dst_key);
    uint16_t status = 0;
    size_t n = 0;
    bool replied = cp0_chameleon_cmd(
        CU_CMD_MF1_MANIPULATE_VALUE_BLOCK, p, sizeof(p), &status, NULL, &n, CU_MF1_TIMEOUT_MS);
    return cu_mf1_status(replied, status);
}
