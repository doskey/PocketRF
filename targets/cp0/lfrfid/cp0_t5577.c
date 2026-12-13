/* T5577 tools (lib/lfrfid/tools/t5577.h) on the CardputerZero.
 *
 * Replaces upstream t5577.c, which cuts write frames into the Flipper's own
 * 125 kHz carrier and decodes the tag's answer from its comparator. The C0
 * has neither, so writes go to the external reader (Chameleon Ultra, LF
 * T55xx write) and everything that needs to hear the tag reports that it
 * heard nothing: detect finds no configuration, block reads return no bits
 * and verification says it cannot decide. Apps built on these calls (T5577
 * writers in the app packs) can write; their read-back steps fail cleanly.
 */
#include <tools/t5577.h>

#include <cp0_lf.h>
#include <furi.h>
#include <string.h>

#define TAG "T5577"

static const T5577Timing t5577_timing[T5577DownlinkModeMax] = {
    [T5577DownlinkFixedBitLength] = {.start_gap = 30, .write_gap = 18, .write_0 = 24, .write_1 = 56},
    [T5577DownlinkLongLeadingReference] =
        {.start_gap = 30, .write_gap = 18, .write_0 = 24, .write_1 = 56},
    [T5577DownlinkLeadingZero] = {.start_gap = 30, .write_gap = 18, .write_0 = 18, .write_1 = 40},
    [T5577Downlink1Of4] =
        {.start_gap = 30, .write_gap = 18, .write_0 = 18, .write_1 = 34, .write_2 = 50, .write_3 = 66},
};

const T5577Timing* t5577_timing_default(T5577DownlinkMode mode) {
    furi_check(mode < T5577DownlinkModeMax);
    return &t5577_timing[mode];
}

/* The reader raises its own field for each command. */
void t5577_field_start(void) {
}

void t5577_field_stop(void) {
}

void t5577_field_reset(void) {
}

static bool reader_ready(void) {
    if(cp0_lf_reader() == Cp0LfReaderNone) cp0_lf_detect();
    if(cp0_lf_caps() & Cp0LfCanWriteT5577) return true;
    FURI_LOG_W(TAG, "no reader that can write T5577 (%s)", cp0_lf_reader_name(cp0_lf_reader()));
    return false;
}

void t5577_send(const T5577Frame* frame) {
    furi_check(frame);
    /* Only a fixed-bit-length write has an equivalent on the reader. Reset and
     * read frames only make sense with the Flipper's capture after them. */
    if(frame->command != T5577CommandWrite || frame->downlink != T5577DownlinkFixedBitLength) {
        FURI_LOG_D(TAG, "frame %d (downlink %d) not sent: no 125 kHz coil", frame->command, frame->downlink);
        return;
    }
    if(frame->lock) {
        FURI_LOG_W(TAG, "locking writes are not sent");
        return;
    }
    if(!reader_ready()) return;
    if(!cp0_lf_t5577_write(frame->page, frame->block, frame->data, frame->with_pass, frame->password)) {
        FURI_LOG_W(TAG, "write page %u block %u failed", frame->page, frame->block);
    }
}

static void t5577_write_blocks(LFRFIDT5577* data, uint8_t page, uint8_t mask, bool with_pass, uint32_t password) {
    if(!reader_ready()) return;
    const size_t blocks = t5577_page_blocks(page);
    for(size_t i = 0; i < blocks; i++) {
        if(!(mask & (1u << i))) continue;
        if(!cp0_lf_t5577_write(page, (uint8_t)i, data->block[i], with_pass, password)) {
            FURI_LOG_W(TAG, "write page %u block %u failed", page, (unsigned)i);
        }
    }
}

static uint8_t t5577_mask_from_count(uint32_t blocks_to_write) {
    if(blocks_to_write >= LFRFID_T5577_BLOCKS_IN_PAGE_0) return 0xFF;
    return (uint8_t)((1u << blocks_to_write) - 1);
}

void t5577_write(LFRFIDT5577* data) {
    t5577_write_blocks(data, 0, t5577_mask_from_count(data->blocks_to_write), false, 0);
}

void t5577_write_with_pass(LFRFIDT5577* data, uint32_t password) {
    t5577_write_blocks(data, 0, t5577_mask_from_count(data->blocks_to_write), true, password);
}

void t5577_write_with_mask(LFRFIDT5577* data, uint8_t page, bool with_pass, uint32_t password) {
    t5577_write_blocks(data, page, data->mask, with_pass, password);
}

T5577ReadClock t5577_read_clock_from_config(uint32_t block0) {
    if(t5577_config_modulation(block0) != LFRFID_T5577_MODULATION_MANCHESTER) {
        return T5577ReadClockUnsupported;
    }
    switch(t5577_config_bitrate(block0)) {
    case LFRFID_T5577_BITRATE_RF_16:
        return T5577ReadClock16;
    case LFRFID_T5577_BITRATE_RF_32:
        return T5577ReadClock32;
    case LFRFID_T5577_BITRATE_RF_64:
        return T5577ReadClock64;
    default:
        return T5577ReadClockUnsupported;
    }
}

/* ---- reading the tag back: not possible without the coil ---- */

size_t t5577_block_read_bits(
    const T5577ReadRequest* request,
    uint8_t* bits,
    size_t max_bits,
    T5577ReadMark* mark) {
    UNUSED(request);
    if(bits && max_bits) memset(bits, 0, (max_bits + 7) / 8);
    if(mark) memset(mark, 0, sizeof(*mark));
    return 0;
}

static void config_none(T5577Config* config) {
    memset(config, 0, sizeof(*config));
    config->clock = T5577ReadClockUnsupported;
}

bool t5577_detect(T5577Config* config) {
    furi_check(config);
    config_none(config);
    return false;
}

bool t5577_detect_with_pass(T5577Config* config, uint32_t password) {
    UNUSED(password);
    return t5577_detect(config);
}

bool t5577_block_value(const T5577Config* config, uint8_t page, uint8_t block, uint32_t* value) {
    UNUSED(config);
    UNUSED(page);
    UNUSED(block);
    if(value) *value = 0;
    return false;
}

T5577BlockResult t5577_block_holds(const T5577ReadRequest* request, uint32_t expected) {
    UNUSED(request);
    UNUSED(expected);
    return T5577BlockCannotVerify;
}
