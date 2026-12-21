/* NFC app "Emulate" with a Chameleon as the front end: the Flipper card data
 * -> the Chameleon's slot (cp0_nfc_chameleon_emu.c). Called by nfc_listener
 * (CardputerZero patch) when the HAL runs on a Chameleon. */
#include <cp0_nfc.h>
#include <nfc/nfc_device.h>
#include <nfc/protocols/nfc_protocol.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a.h>
#include <nfc/protocols/mf_classic/mf_classic.h>
#include <nfc/protocols/mf_ultralight/mf_ultralight.h>
#include <furi.h>
#include <string.h>

#define TAG "Cp0NfcCuListener"

static uint16_t mf1_type(MfClassicType type, size_t* blocks) {
    switch(type) {
    case MfClassicTypeMini:
        *blocks = 20;
        return 1000;
    case MfClassicType1k:
        *blocks = 64;
        return 1001;
    case MfClassicType2k:
        *blocks = 128;
        return 1002;
    case MfClassicType4k:
        *blocks = 256;
        return 1003;
    default:
        return 0;
    }
}

/* Chameleon type and its page count; has_version: it answers GET_VERSION */
static uint16_t mf0_type(MfUltralightType type, size_t* pages, bool* has_version) {
    *has_version = true;
    switch(type) {
    case MfUltralightTypeOrigin:
        *has_version = false;
        *pages = 16;
        return 1103;
    case MfUltralightTypeMfulC:
        *has_version = false;
        *pages = 48;
        return 1104;
    case MfUltralightTypeUL11:
        *pages = 20;
        return 1105;
    case MfUltralightTypeUL21:
        *pages = 41;
        return 1106;
    case MfUltralightTypeNTAG203: /* 42 pages, no GET_VERSION: the nearest NTAG */
        *has_version = false;
        *pages = 45;
        return 1100;
    case MfUltralightTypeNTAG213:
        *pages = 45;
        return 1100;
    case MfUltralightTypeNTAG215:
        *pages = 135;
        return 1101;
    case MfUltralightTypeNTAG216:
        *pages = 231;
        return 1102;
    case MfUltralightTypeNTAG210:
        *pages = 20;
        return 1107;
    case MfUltralightTypeNTAG212:
        *pages = 41;
        return 1108;
    default:
        return 0;
    }
}

static void copy_anticoll(Cp0NfcCuEmu* card, const Iso14443_3aData* base) {
    card->uid_len = base->uid_len > sizeof(card->uid) ? sizeof(card->uid) : base->uid_len;
    memcpy(card->uid, base->uid, card->uid_len);
    card->atqa[0] = base->atqa[0];
    card->atqa[1] = base->atqa[1];
    card->sak = base->sak;
}

bool cp0_nfc_cu_listener_start(int protocol, const void* data, const void* base_data) {
    Cp0NfcCuEmu card = {0};
    static uint8_t blank[64 * 16];
    static uint8_t pages[231 * 4];

    if(protocol == NfcProtocolMfClassic) {
        const MfClassicData* mfc = data;
        card.tag_type = mf1_type(mfc->type, &card.block_count);
        card.is_mf1 = true;
        card.data = mfc->block[0].data;
        copy_anticoll(&card, mfc->iso14443_3a_data);
    } else if(protocol == NfcProtocolMfUltralight) {
        const MfUltralightData* mfu = data;
        size_t capacity = 0;
        bool has_version = false;
        card.tag_type = mf0_type(mfu->type, &capacity, &has_version);
        memset(pages, 0, sizeof(pages));
        size_t n = mfu->pages_total < capacity ? mfu->pages_total : capacity;
        memcpy(pages, mfu->page[0].data, n * 4);
        card.data = pages;
        card.page_count = capacity;
        if(has_version) {
            card.version = (const uint8_t*)&mfu->version;
            card.signature = mfu->signature.data;
        }
        copy_anticoll(&card, mfu->iso14443_3a_data);
    } else if(base_data) {
        /* any other ISO14443A card: its UID, as Emulate UID does */
        card.tag_type = 1001;
        card.is_mf1 = true;
        memset(blank, 0, sizeof(blank));
        card.data = blank;
        card.block_count = 64;
        copy_anticoll(&card, base_data);
    }
    if(!card.tag_type) {
        FURI_LOG_W(TAG, "The Chameleon cannot emulate %s", nfc_device_get_protocol_name(protocol));
        return false;
    }
    return cp0_nfc_cu_emulate_start(&card);
}
