/* 125 kHz RFID: card data between Flipper protocol layouts and external
 * readers (Chameleon Ultra wire format, UART EM4100 readers). No I/O here, so
 * the host test (tests/lf_map_test.c) covers every conversion.
 *
 * Chameleon layouts are from its firmware (RfidResearchGroup/ChameleonUltra,
 * application/src/app_cmd.c and rfid/nfctag/lf/protocols); Flipper layouts
 * from lib/lfrfid/protocols. */
#include <cp0_lf.h>
#include <cp0_lf_chameleon.h>

#include <ctype.h>
#include <string.h>

static uint32_t be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static void put_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void set_tag(Cp0LfTag* out, const char* protocol, const uint8_t* data, size_t size) {
    memset(out, 0, sizeof(*out));
    strncpy(out->protocol, protocol, sizeof(out->protocol) - 1);
    memcpy(out->data, data, size);
    out->size = size;
}

static int hex_value(uint8_t c) {
    if(c >= '0' && c <= '9') return c - '0';
    c = (uint8_t)toupper(c);
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex_bytes(const uint8_t* text, size_t bytes, uint8_t* out) {
    for(size_t i = 0; i < bytes; i++) {
        int hi = hex_value(text[2 * i]);
        int lo = hex_value(text[2 * i + 1]);
        if(hi < 0 || lo < 0) return false;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return true;
}

static bool is(const char* a, const char* b) {
    return strcmp(a, b) == 0;
}

uint16_t cp0_lf_chameleon_tag_type(const char* protocol) {
    if(is(protocol, "EM4100")) return CHAMELEON_TAG_EM410X;
    if(is(protocol, "H10301")) return CHAMELEON_TAG_HIDPROX;
    if(is(protocol, "IoProxXSF")) return CHAMELEON_TAG_IOPROX;
    if(is(protocol, "Viking")) return CHAMELEON_TAG_VIKING;
    if(is(protocol, "Jablotron")) return CHAMELEON_TAG_JABLOTRON;
    if(is(protocol, "PAC/Stanley")) return CHAMELEON_TAG_PAC;
    return 0;
}

bool cp0_lf_from_chameleon(uint16_t cmd, const uint8_t* d, size_t size, Cp0LfTag* out) {
    switch(cmd) {
    case CHAMELEON_CMD_EM410X_SCAN: {
        /* tag type (BE16) + 5 ID bytes (Electra: + 8 epilogue bytes) */
        if(size < 7) return false;
        uint16_t type = (uint16_t)((d[0] << 8) | d[1]);
        const char* name;
        switch(type) {
        case CHAMELEON_TAG_EM410X:
        case CHAMELEON_TAG_EM410X_64:
        case CHAMELEON_TAG_EM410X_ELECTRA: /* the EM4100 part; Flipper's Electra needs more */
            name = "EM4100";
            break;
        case CHAMELEON_TAG_EM410X_32:
            name = "EM4100/32";
            break;
        case CHAMELEON_TAG_EM410X_16:
            name = "EM4100/16";
            break;
        default:
            return false;
        }
        set_tag(out, name, d + 2, 5); /* both: customer/version byte, then 32-bit ID */
        return true;
    }
    case CHAMELEON_CMD_HIDPROX_SCAN: {
        /* format, FC (BE32), CN high byte, CN (BE32), issue level, OEM (BE16) */
        if(size < 13 || d[0] != CHAMELEON_HID_FORMAT_H10301) return false;
        uint32_t fc = be32(d + 1);
        uint32_t cn = be32(d + 6);
        if(d[5] || fc > 0xFF || cn > 0xFFFF) return false;
        const uint8_t h10301[3] = {(uint8_t)fc, (uint8_t)(cn >> 8), (uint8_t)cn};
        set_tag(out, "H10301", h10301, sizeof(h10301));
        return true;
    }
    case CHAMELEON_CMD_IOPROX_SCAN: {
        /* version, FC, CN (BE16), raw frame...; Flipper: FC, version, CN (BE16) */
        if(size < 4) return false;
        const uint8_t xsf[4] = {d[1], d[0], d[2], d[3]};
        set_tag(out, "IoProxXSF", xsf, sizeof(xsf));
        return true;
    }
    case CHAMELEON_CMD_VIKING_SCAN:
        /* 32-bit card ID, big-endian, in both */
        if(size < 4) return false;
        set_tag(out, "Viking", d, 4);
        return true;
    case CHAMELEON_CMD_JABLOTRON_SCAN:
        /* the 40 bits after the 16-bit header, in both */
        if(size < 5) return false;
        set_tag(out, "Jablotron", d, 5);
        return true;
    case CHAMELEON_CMD_PAC_SCAN: {
        /* eight ASCII hex characters; Flipper keeps them as four bytes */
        uint8_t cin[4];
        if(size < 8 || !hex_bytes(d, 4, cin)) return false;
        set_tag(out, "PAC/Stanley", cin, sizeof(cin));
        return true;
    }
    default:
        return false;
    }
}

size_t cp0_lf_to_chameleon_emu(
    const Cp0LfTag* tag,
    uint16_t* cmd,
    uint8_t* p,
    size_t payload_size) {
    if(payload_size < 16) return 0;
    memset(p, 0, payload_size);
    const uint8_t* d = tag->data;

    if(is(tag->protocol, "EM4100") && tag->size >= 5) {
        *cmd = CHAMELEON_CMD_EM410X_SET_EMU_ID;
        memcpy(p, d, 5);
        return 5;
    }
    if(is(tag->protocol, "H10301") && tag->size >= 3) {
        *cmd = CHAMELEON_CMD_HIDPROX_SET_EMU_ID;
        p[0] = CHAMELEON_HID_FORMAT_H10301;
        put_be32(p + 1, d[0]);
        p[5] = 0;
        put_be32(p + 6, (uint32_t)((d[1] << 8) | d[2]));
        return 13; /* issue level and OEM stay 0 */
    }
    if(is(tag->protocol, "IoProxXSF") && tag->size >= 4) {
        /* the device builds the frame: compose (version, FC, CN), then set */
        *cmd = CHAMELEON_CMD_IOPROX_COMPOSE_ID;
        p[0] = d[1];
        p[1] = d[0];
        p[2] = d[2];
        p[3] = d[3];
        return 4;
    }
    if(is(tag->protocol, "Viking") && tag->size >= 4) {
        *cmd = CHAMELEON_CMD_VIKING_SET_EMU_ID;
        memcpy(p, d, 4);
        return 4;
    }
    if(is(tag->protocol, "Jablotron") && tag->size >= 5) {
        *cmd = CHAMELEON_CMD_JABLOTRON_SET_EMU_ID;
        memcpy(p, d, 5);
        return 5;
    }
    if(is(tag->protocol, "PAC/Stanley") && tag->size >= 4) {
        static const char hex[] = "0123456789ABCDEF";
        *cmd = CHAMELEON_CMD_PAC_SET_EMU_ID;
        for(size_t i = 0; i < 4; i++) {
            p[2 * i] = (uint8_t)hex[d[i] >> 4];
            p[2 * i + 1] = (uint8_t)hex[d[i] & 0xF];
        }
        return 8;
    }
    return 0;
}

bool cp0_lf_from_uart_frame(const uint8_t* f, size_t size, Cp0LfTag* out) {
    /* STX, 10 hex characters (version + 32-bit ID), 2 hex characters XOR
     * checksum, optional CR LF (ID-12LA style), ETX */
    if(size < 14 || f[0] != 0x02 || f[size - 1] != 0x03) return false;
    size_t body = size - 2;
    while(body > 12 && (f[1 + body - 1] == '\r' || f[1 + body - 1] == '\n')) body--;
    if(body != 12) return false;
    uint8_t bytes[6];
    if(!hex_bytes(f + 1, 6, bytes)) return false;
    uint8_t x = 0;
    for(size_t i = 0; i < 5; i++) x ^= bytes[i];
    if(x != bytes[5]) return false;
    set_tag(out, "EM4100", bytes, 5);
    return true;
}

/* ---- Chameleon frames: SOF 0x11, LRC1, cmd, status, len (BE16), LRC2, data, LRC3 ---- */

static uint8_t lrc(const uint8_t* p, size_t n) {
    uint8_t sum = 0;
    for(size_t i = 0; i < n; i++) sum = (uint8_t)(sum + p[i]);
    return (uint8_t)(0x100 - sum);
}

#define FRAME_HEAD 9 /* SOF, LRC1, cmd, status, len, LRC2 */

size_t cp0_lf_chameleon_frame(
    uint16_t cmd,
    const uint8_t* data,
    uint16_t size,
    uint8_t* out,
    size_t out_size) {
    size_t total = FRAME_HEAD + size + 1;
    if(out_size < total) return 0;
    out[0] = CHAMELEON_SOF;
    out[1] = lrc(out, 1);
    out[2] = (uint8_t)(cmd >> 8);
    out[3] = (uint8_t)cmd;
    out[4] = 0; /* status */
    out[5] = 0;
    out[6] = (uint8_t)(size >> 8);
    out[7] = (uint8_t)size;
    out[8] = lrc(out, 8);
    if(size) memcpy(out + FRAME_HEAD, data, size);
    out[FRAME_HEAD + size] = lrc(out, FRAME_HEAD + size);
    return total;
}

int cp0_lf_chameleon_parse(const uint8_t* buf, size_t len, Cp0LfChameleonReply* reply) {
    if(len == 0) return 0;
    if(buf[0] != CHAMELEON_SOF) {
        size_t skip = 1;
        while(skip < len && buf[skip] != CHAMELEON_SOF) skip++;
        return -(int)skip;
    }
    if(len < 2) return 0;
    if(buf[1] != lrc(buf, 1)) return -1;
    if(len < FRAME_HEAD) return 0;
    if(buf[8] != lrc(buf, 8)) return -1;
    uint16_t size = (uint16_t)((buf[6] << 8) | buf[7]);
    if(size > CHAMELEON_MAX_DATA) return -1;
    if(len < FRAME_HEAD + (size_t)size + 1) return 0;
    if(buf[FRAME_HEAD + size] != lrc(buf, FRAME_HEAD + size)) return -1;
    reply->cmd = (uint16_t)((buf[2] << 8) | buf[3]);
    reply->status = (uint16_t)((buf[4] << 8) | buf[5]);
    reply->size = size;
    reply->data = buf + FRAME_HEAD;
    return (int)(FRAME_HEAD + size + 1);
}

/* ---- software UART from edge timestamps ---- */

void cp0_lf_softuart_init(Cp0LfSoftUart* s, uint32_t baud, uint8_t level) {
    memset(s, 0, sizeof(*s));
    s->bit_ns = 1000000000ull / (baud ? baud : 9600);
    s->level = level ? 1 : 0;
}

/* Take every sample point before t with the level the line holds now. */
static size_t softuart_sample_until(Cp0LfSoftUart* s, uint64_t t, uint8_t* out, size_t cap) {
    size_t n = 0;
    while(s->in_byte) {
        uint64_t at = s->t0 + s->k * s->bit_ns + s->bit_ns / 2;
        if(at >= t) break;
        if(s->k == 0) {
            if(s->level) s->in_byte = false; /* glitch, not a start bit */
        } else if(s->k <= 8) {
            if(s->level) s->value |= (uint8_t)(1u << (s->k - 1));
        } else {
            if(s->level && n < cap) out[n++] = s->value; /* else framing error */
            s->in_byte = false;
            break;
        }
        s->k++;
    }
    return n;
}

size_t cp0_lf_softuart_edge(Cp0LfSoftUart* s, uint64_t t_ns, uint8_t level, uint8_t* out, size_t cap) {
    level = level ? 1 : 0;
    size_t n = softuart_sample_until(s, t_ns, out, cap);
    if(level == s->level) s->in_byte = false; /* an edge was missed: the byte is unknown */
    s->level = level;
    if(!s->in_byte && level == 0) {
        s->in_byte = true;
        s->t0 = t_ns;
        s->k = 0;
        s->value = 0;
    }
    return n;
}

size_t cp0_lf_softuart_flush(Cp0LfSoftUart* s, uint64_t now_ns, uint8_t* out, size_t cap) {
    return softuart_sample_until(s, now_ns, out, cap);
}
