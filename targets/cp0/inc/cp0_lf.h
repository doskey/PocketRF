#pragma once
/* 125 kHz RFID on CardputerZero through an external reader.
 *
 * C0 has no 125 kHz front end, so the 125 kHz RFID app talks to a module:
 *  - Chameleon Ultra (or Lite) on USB (C0 in USB Host mode): reads and
 *    emulates the protocols its firmware knows, and writes any T5577 key
 *    block by block (firmware 2.2 or later).
 *  - A UART EM4100 reader (RDM6300 / Grove 125 kHz style, 9600 8N1) whose TX
 *    is wired to G15 (EXT pin 14 / Grove white). Read only. Enabled in
 *    Settings > Cap Pins; PocketRF only listens on the line, it never drives it.
 *
 * Card data is exchanged in the layout of the Flipper protocol named by
 * `protocol` (protocol_dict names such as "EM4100", "H10301"), so the app's
 * protocol dictionary renders, saves and encodes it as usual.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    Cp0LfReaderNone,
    Cp0LfReaderChameleonUltra,
    Cp0LfReaderChameleonLite,
    Cp0LfReaderUart,
} Cp0LfReader;

/** What the attached reader can do (furi_hal_rfid.h has the same bits). */
typedef enum {
    Cp0LfCanRead = 1u << 0,
    Cp0LfCanEmulate = 1u << 1,
    Cp0LfCanWriteT5577 = 1u << 2,
} Cp0LfCaps;

#define CP0_LF_DATA_MAX 16

typedef struct {
    char protocol[24]; /* Flipper protocol name */
    uint8_t data[CP0_LF_DATA_MAX]; /* Flipper protocol data layout */
    size_t size;
} Cp0LfTag;

typedef enum {
    Cp0LfReadAll, /* every protocol the reader knows */
    Cp0LfReadAsk, /* ASK/Manchester ones only (Read ASK in Extra Actions) */
} Cp0LfReadSet;

typedef enum {
    Cp0LfOk,
    Cp0LfNoTag, /* nothing (yet) */
    Cp0LfStopped, /* the stop callback asked to stop */
    Cp0LfError, /* reader gone or refused */
} Cp0LfResult;

typedef bool (*Cp0LfStopCheck)(void* context);

/** Look for a reader now (USB scan, configuration). Cheap; call before use. */
Cp0LfReader cp0_lf_detect(void);
/** Reader found by the last cp0_lf_detect(). */
Cp0LfReader cp0_lf_reader(void);
const char* cp0_lf_reader_name(Cp0LfReader reader);
uint32_t cp0_lf_caps(void);

/** Whether the reader can read / emulate this Flipper protocol. */
bool cp0_lf_can_read_protocol(const char* protocol);
bool cp0_lf_can_emulate_protocol(const char* protocol);

/** Wait for a tag until one is read, the stop check says stop, or timeout_ms passes. */
Cp0LfResult cp0_lf_read(
    Cp0LfReadSet set,
    Cp0LfTag* out,
    uint32_t timeout_ms,
    Cp0LfStopCheck stop,
    void* context);

/** Emulate until cp0_lf_emulate_stop(). False when the reader cannot. */
bool cp0_lf_emulate_start(const Cp0LfTag* tag);
void cp0_lf_emulate_stop(void);

/** Write one T5577 block (page 0). */
bool cp0_lf_t5577_write_block(uint8_t block, uint32_t data);
/** Write one T5577 block (page 0: 0..7, page 1: 0..3), with the tag's password if set. */
bool cp0_lf_t5577_write(uint8_t page, uint8_t block, uint32_t data, bool with_pass, uint32_t password);

/** Close the reader connection (app exit). */
void cp0_lf_release(void);

/* ---- protocol mapping (cp0_lf_map.c), host-testable ---- */

/** Chameleon tag type (TagSpecificType) for a Flipper protocol, 0 if none. */
uint16_t cp0_lf_chameleon_tag_type(const char* protocol);

/** Chameleon scan reply -> Flipper tag. cmd is the scan command. */
bool cp0_lf_from_chameleon(uint16_t cmd, const uint8_t* data, size_t size, Cp0LfTag* out);

/** Flipper tag -> payload of the Chameleon *_SET_EMU_ID command; 0 if none. */
size_t cp0_lf_to_chameleon_emu(
    const Cp0LfTag* tag,
    uint16_t* cmd,
    uint8_t* payload,
    size_t payload_size);

/** One frame of a UART EM4100 reader (0x02 ... 0x03) -> EM4100 tag. */
bool cp0_lf_from_uart_frame(const uint8_t* frame, size_t size, Cp0LfTag* out);

/** Software UART receiver (8N1) fed with the edges of a GPIO line.
 *
 * A UART reader may be wired to any EXT line, not only the SoC's UART RX, so
 * its bytes are rebuilt from kernel edge timestamps (gpiochip line events):
 * each bit is sampled in its middle from the level the edges leave. A missed
 * edge (two edges of the same kind) drops the byte; the reader's frame
 * checksum catches the rest. */
typedef struct {
    uint64_t bit_ns;
    uint64_t t0; /* falling edge of the start bit */
    uint8_t level; /* line level after the last edge */
    uint8_t k; /* next sample: 0 start, 1..8 data (LSB first), 9 stop */
    uint8_t value;
    bool in_byte;
} Cp0LfSoftUart;

void cp0_lf_softuart_init(Cp0LfSoftUart* s, uint32_t baud, uint8_t level);
/** An edge: the line went to `level` at `t_ns`. Returns bytes written to out. */
size_t cp0_lf_softuart_edge(Cp0LfSoftUart* s, uint64_t t_ns, uint8_t level, uint8_t* out, size_t cap);
/** No edge until `now_ns`: complete a byte whose last bits are ones. */
size_t cp0_lf_softuart_flush(Cp0LfSoftUart* s, uint64_t now_ns, uint8_t* out, size_t cap);

/** Chameleon frame helpers. */
size_t cp0_lf_chameleon_frame(
    uint16_t cmd,
    const uint8_t* data,
    uint16_t size,
    uint8_t* out,
    size_t out_size);

typedef struct {
    uint16_t cmd;
    uint16_t status;
    uint16_t size;
    const uint8_t* data;
} Cp0LfChameleonReply;

/** Parse one frame at the start of buf: >0 = bytes used, 0 = need more, <0 = drop that many. */
int cp0_lf_chameleon_parse(const uint8_t* buf, size_t len, Cp0LfChameleonReply* reply);

#ifdef __cplusplus
}
#endif
