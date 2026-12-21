#include "furi_hal_nfc_chameleon.h"
#include "furi_hal_nfc_i.h"
#include "furi_hal_nfc_tech_i.h"

#include <signal_reader/parsers/iso15693/iso15693_parser.h>

#include <furi_hal_resources.h>
#include <cp0_nfc.h>
#include <cp0_platform.h>
#include <cp0_spi.h>
#include <furi_hal_spi.h>

#include <string.h>

#define FURI_HAL_NFC_ISO15693_MAX_FRAME_SIZE         (1024U)
#define FURI_HAL_NFC_ISO15693_POLLER_MAX_BUFFER_SIZE (64)
#define FURI_HAL_NFC_ISO15693_BIT_LEN                (4)

#define FURI_HAL_NFC_ISO15693_RESP_SOF_SIZE    (5)
#define FURI_HAL_NFC_ISO15693_RESP_EOF_SIZE    (5)
#define FURI_HAL_NFC_ISO15693_RESP_SOF_MASK    (0x1FU)
#define FURI_HAL_NFC_ISO15693_RESP_SOF_PATTERN (0x17U)
#define FURI_HAL_NFC_ISO15693_RESP_EOF_PATTERN (0x1DU)

#define FURI_HAL_NFC_ISO15693_RESP_PATTERN_MASK (0x03U)
#define FURI_HAL_NFC_ISO15693_RESP_PATTERN_0    (0x01U)
#define FURI_HAL_NFC_ISO15693_RESP_PATTERN_1    (0x02U)

// Derived experimentally
#define FURI_HAL_NFC_ISO15693_POLLER_FWT_COMP_FC   (-1300)
/* CardputerZero: the listener times its answer itself from the command's
 * last edge (see furi_hal_nfc_iso15693_listener_tx_transparent), so the
 * block-TX wait in nfc_listener_tx() is switched off: a compensation not
 * below the 4320 fc FDT keeps that timer from starting. */
#define FURI_HAL_NFC_ISO15693_LISTENER_FDT_COMP_FC (4320)

#define BITS_IN_BYTE (8U)

#define TAG "FuriHalIso15693"

typedef struct {
    Iso15693Parser* parser;
} FuriHalNfcIso15693Listener;

typedef struct {
    // 4 bits per data bit on transmit
    uint8_t fifo_buf[FURI_HAL_NFC_ISO15693_POLLER_MAX_BUFFER_SIZE * FURI_HAL_NFC_ISO15693_BIT_LEN];
    size_t fifo_buf_bits;
    uint8_t frame_buf[FURI_HAL_NFC_ISO15693_POLLER_MAX_BUFFER_SIZE * FURI_HAL_NFC_ISO15693_BIT_LEN];
    size_t frame_buf_bits;
} FuriHalNfcIso15693Poller;

static FuriHalNfcIso15693Listener* furi_hal_nfc_iso15693_listener = NULL;
static FuriHalNfcIso15693Poller* furi_hal_nfc_iso15693_poller = NULL;

static FuriHalNfcIso15693Listener* furi_hal_nfc_iso15693_listener_alloc(void) {
    FuriHalNfcIso15693Listener* instance = malloc(sizeof(FuriHalNfcIso15693Listener));

    instance->parser =
        iso15693_parser_alloc(&gpio_nfc_irq_rfid_pull, FURI_HAL_NFC_ISO15693_MAX_FRAME_SIZE);

    return instance;
}

static void furi_hal_nfc_iso15693_listener_free(FuriHalNfcIso15693Listener* instance) {
    furi_check(instance);

    iso15693_parser_free(instance->parser);

    free(instance);
}

static FuriHalNfcIso15693Poller* furi_hal_nfc_iso15693_poller_alloc(void) {
    FuriHalNfcIso15693Poller* instance = malloc(sizeof(FuriHalNfcIso15693Poller));

    return instance;
}

static void furi_hal_nfc_iso15693_poller_free(FuriHalNfcIso15693Poller* instance) {
    furi_check(instance);

    free(instance);
}

static FuriHalNfcError furi_hal_nfc_iso15693_common_init(const FuriHalSpiBusHandle* handle) {
    // Common NFC-V settings, 26.48 kbps

    // 1st stage zero = 12 kHz, 3rd stage zero = 80 kHz, low-pass = 600 kHz
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_RX_CONF1,
        ST25R3916_REG_RX_CONF1_z12k | ST25R3916_REG_RX_CONF1_h80 |
            ST25R3916_REG_RX_CONF1_lp_600khz);

    // Enable AGC
    // AGC Ratio 6
    // AGC algorithm with RESET (recommended for ISO15693)
    // AGC operation during complete receive period
    // Squelch automatic activation on TX end
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_RX_CONF2,
        ST25R3916_REG_RX_CONF2_agc6_3 | ST25R3916_REG_RX_CONF2_agc_m |
            ST25R3916_REG_RX_CONF2_agc_en | ST25R3916_REG_RX_CONF2_sqm_dyn);

    // HF operation, full gain on AM and PM channels
    st25r3916_write_reg(handle, ST25R3916_REG_RX_CONF3, 0x00);
    // No gain reduction on AM and PM channels
    st25r3916_write_reg(handle, ST25R3916_REG_RX_CONF4, 0x00);

    // Collision detection level 53%
    // AM & PM summation before digitizing on
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_CORR_CONF1,
        ST25R3916_REG_CORR_CONF1_corr_s0 | ST25R3916_REG_CORR_CONF1_corr_s1 |
            ST25R3916_REG_CORR_CONF1_corr_s4);
    // 424 kHz subcarrier stream mode on
    st25r3916_write_reg(handle, ST25R3916_REG_CORR_CONF2, ST25R3916_REG_CORR_CONF2_corr_s8);
    return FuriHalNfcErrorNone;
}

static FuriHalNfcError furi_hal_nfc_iso15693_poller_init(const FuriHalSpiBusHandle* handle) {
    furi_check(furi_hal_nfc_iso15693_poller == NULL);

    furi_hal_nfc_iso15693_poller = furi_hal_nfc_iso15693_poller_alloc();

    // Enable Subcarrier Stream mode, OOK modulation
    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_MODE,
        ST25R3916_REG_MODE_om_mask | ST25R3916_REG_MODE_tr_am,
        ST25R3916_REG_MODE_om_subcarrier_stream | ST25R3916_REG_MODE_tr_am_ook);

    // Subcarrier 424 kHz mode
    // 8 sub-carrier pulses in report period
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_STREAM_MODE,
        ST25R3916_REG_STREAM_MODE_scf_sc424 | ST25R3916_REG_STREAM_MODE_stx_106 |
            ST25R3916_REG_STREAM_MODE_scp_8pulses);

    // Use regulator AM, resistive AM disabled
    st25r3916_clear_reg_bits(
        handle,
        ST25R3916_REG_AUX_MOD,
        ST25R3916_REG_AUX_MOD_dis_reg_am | ST25R3916_REG_AUX_MOD_res_am);

    return furi_hal_nfc_iso15693_common_init(handle);
}

static FuriHalNfcError furi_hal_nfc_iso15693_poller_deinit(const FuriHalSpiBusHandle* handle) {
    UNUSED(handle);
    furi_check(furi_hal_nfc_iso15693_poller);

    furi_hal_nfc_iso15693_poller_free(furi_hal_nfc_iso15693_poller);
    furi_hal_nfc_iso15693_poller = NULL;

    return FuriHalNfcErrorNone;
}

static void iso15693_3_poller_encode_frame(
    const uint8_t* tx_data,
    size_t tx_bits,
    uint8_t* frame_buf,
    size_t frame_buf_size,
    size_t* frame_buf_bits) {
    static const uint8_t bit_patterns_1_out_of_4[] = {0x02, 0x08, 0x20, 0x80};
    size_t frame_buf_size_calc = (tx_bits / 2) + 2;
    furi_check(frame_buf_size >= frame_buf_size_calc);

    // Add SOF 1 out of 4
    frame_buf[0] = 0x21;

    size_t byte_pos = 1;
    for(size_t i = 0; i < tx_bits / BITS_IN_BYTE; ++i) {
        for(size_t j = 0; j < BITS_IN_BYTE; j += (BITS_IN_BYTE) / 4) {
            const uint8_t bit_pair = (tx_data[i] >> j) & 0x03;
            frame_buf[byte_pos++] = bit_patterns_1_out_of_4[bit_pair];
        }
    }
    // Add EOF
    frame_buf[byte_pos++] = 0x04;
    *frame_buf_bits = byte_pos * BITS_IN_BYTE;
}

static FuriHalNfcError iso15693_3_poller_decode_frame(
    const uint8_t* buf,
    size_t buf_bits,
    uint8_t* buf_decoded,
    size_t buf_decoded_size,
    size_t* buf_decoded_bits) {
    FuriHalNfcError ret = FuriHalNfcErrorDataFormat;
    size_t bit_pos = 0;
    memset(buf_decoded, 0, buf_decoded_size);

    do {
        if(buf_bits == 0) break;
        // Check SOF
        if((buf[0] & FURI_HAL_NFC_ISO15693_RESP_SOF_MASK) !=
           FURI_HAL_NFC_ISO15693_RESP_SOF_PATTERN)
            break;

        if(buf_bits == BITS_IN_BYTE) {
            ret = FuriHalNfcErrorIncompleteFrame;
            break;
        }

        // 2 response bits = 1 data bit
        for(uint32_t i = FURI_HAL_NFC_ISO15693_RESP_SOF_SIZE;
            i < buf_bits - FURI_HAL_NFC_ISO15693_RESP_SOF_SIZE;
            i += BITS_IN_BYTE / 4) {
            const size_t byte_index = i / BITS_IN_BYTE;
            const size_t bit_offset = i % BITS_IN_BYTE;
            const uint8_t resp_byte = (buf[byte_index] >> bit_offset) |
                                      (buf[byte_index + 1] << (BITS_IN_BYTE - bit_offset));

            // Check EOF
            if(resp_byte == FURI_HAL_NFC_ISO15693_RESP_EOF_PATTERN) {
                ret = FuriHalNfcErrorNone;
                break;
            }

            const uint8_t bit_pattern = resp_byte & FURI_HAL_NFC_ISO15693_RESP_PATTERN_MASK;

            if(bit_pattern == FURI_HAL_NFC_ISO15693_RESP_PATTERN_0) {
                bit_pos++;
            } else if(bit_pattern == FURI_HAL_NFC_ISO15693_RESP_PATTERN_1) {
                buf_decoded[bit_pos / BITS_IN_BYTE] |= 1 << (bit_pos % BITS_IN_BYTE);
                bit_pos++;
            } else {
                break;
            }
            if(bit_pos / BITS_IN_BYTE > buf_decoded_size) {
                break;
            }
        }

    } while(false);

    if(ret == FuriHalNfcErrorNone) {
        *buf_decoded_bits = bit_pos;
    }

    return ret;
}

static FuriHalNfcError furi_hal_nfc_iso15693_poller_tx(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* tx_data,
    size_t tx_bits) {
    FuriHalNfcIso15693Poller* instance = furi_hal_nfc_iso15693_poller;
    iso15693_3_poller_encode_frame(
        tx_data,
        tx_bits,
        instance->frame_buf,
        sizeof(instance->frame_buf),
        &instance->frame_buf_bits);
    return furi_hal_nfc_poller_tx_common(handle, instance->frame_buf, instance->frame_buf_bits);
}

static FuriHalNfcError furi_hal_nfc_iso15693_poller_rx(
    const FuriHalSpiBusHandle* handle,
    uint8_t* rx_data,
    size_t rx_data_size,
    size_t* rx_bits) {
    FuriHalNfcError error = FuriHalNfcErrorNone;
    FuriHalNfcIso15693Poller* instance = furi_hal_nfc_iso15693_poller;

    do {
        error = furi_hal_nfc_common_fifo_rx(
            handle, instance->fifo_buf, sizeof(instance->fifo_buf), &instance->fifo_buf_bits);
        if(error != FuriHalNfcErrorNone) break;

        error = iso15693_3_poller_decode_frame(
            instance->fifo_buf,
            instance->fifo_buf_bits,
            instance->frame_buf,
            sizeof(instance->frame_buf),
            &instance->frame_buf_bits);
        if(error != FuriHalNfcErrorNone) break;

        if(rx_data_size < instance->frame_buf_bits / BITS_IN_BYTE) {
            error = FuriHalNfcErrorBufferOverflow;
            break;
        }

        memcpy(rx_data, instance->frame_buf, instance->frame_buf_bits / BITS_IN_BYTE);
        *rx_bits = instance->frame_buf_bits;
    } while(false);

    return error;
}

/* Listener. As on the Flipper, the ST25R3916 stays in transparent mode for
 * the whole session: the chip demodulates the reader's pulses onto its IRQ
 * pin, where signal_reader (app_compat/nfc_transparent.c) picks them up, and
 * modulates the field with MOSI while its chip select stays high. The chip
 * also needs SCLK high in that mode, so SCLK is held high as a GPIO output
 * (cp0_spi_sclk_hold) and the panel, which shares SPI0, is held off
 * (cp0_display_hold) except in short display windows (see wait_event).
 *
 * An answer is rendered for SPI at fc/8 (one SPI bit = 8/fc) and clocked out
 * on MOSI as one spidev message; SPI_NO_CS is set on the device for the
 * session, so the kernel never selects the chip. */
#define CP0_ISO15693_SPI_HZ (13560000U / 8U)

/* The stream is started this long after the last edge of the reader's
 * command (the end of its EOF pause). spidev starts clocking 17-60 us after
 * the call, so the first pulse comes 307-350 us after that edge, around the
 * nominal 4352/fc (321 us) after the EOF, which ends 9.4 us after the edge.
 * In the 2026-12-06 tests the Z0 accepted Inventory answers only from this
 * setting on (calls at +140, +190 and +240 us were ignored); Read Single
 * Block answers it took at all four. */
#define CP0_ISO15693_ANSWER_CALL_US (290U)

/* Display windows: when the screen has a frame waiting and the reader has
 * been quiet for a while, leave transparent mode for one panel flush (a few
 * milliseconds) and come back. A command sent meanwhile is missed and the
 * reader sends it again. Windows are spaced out because the emulate screen
 * blinks its LED square about 20 times a second, and kept out of a reader's
 * exchange with the card unless the screen has waited long. */
#define CP0_ISO15693_WINDOW_QUIET_US        (50000U) /* reader silent this long */
#define CP0_ISO15693_WINDOW_AFTER_ANSWER_US (300000U) /* and no answer since */
#define CP0_ISO15693_WINDOW_FORCE_US        (1000000U) /* screen waiting this long ... */
#define CP0_ISO15693_WINDOW_GAP_US          (5000U) /* ... goes out in a gap this long */
#define CP0_ISO15693_WINDOW_EVERY_US        (100000U) /* at most this often */
#define CP0_ISO15693_WINDOW_MAX_MS          (40U) /* a window lasts at most this long */

static uint8_t cp0_iso15693_wave[CP0_SPI_UNSELECTED_MAX_SIZE];

/* Listener session state (the NFC worker only). */
static struct {
    uint32_t frames, answers, late, failed, too_long;
    uint32_t windows, windows_forced;
    uint64_t window_total_us, window_max_us;
    uint64_t display_waiting_since_us; /* 0: nothing waiting */
    uint64_t window_last_us; /* last window's start; 0: none yet */
    uint64_t answer_last_us; /* last answer's end; 0: none yet */
} cp0_iso15693;

/* Into transparent mode. The panel is held first: the command then waits
 * for a band already on its way, and no band starts after it. */
static bool cp0_iso15693_transparent_enter(const FuriHalSpiBusHandle* handle) {
    cp0_display_hold(true);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_TRANSPARENT_MODE);
    furi_hal_spi_bus_handle_deinit(handle);
    const bool sclk = cp0_spi_sclk_hold(true);
    const bool no_cs = cp0_spi_no_cs(handle, true);
    return sclk && no_cs;
}

/* Out of it: SPI0 back to normal; selecting the chip ends the mode. */
static void cp0_iso15693_transparent_leave(const FuriHalSpiBusHandle* handle) {
    cp0_spi_no_cs(handle, false);
    cp0_spi_sclk_hold(false);
    furi_hal_spi_bus_handle_init(handle);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_UNMASK_RECEIVE_DATA);
}

static void
    furi_hal_nfc_iso15693_listener_transparent_mode_enter(const FuriHalSpiBusHandle* handle) {
    memset(&cp0_iso15693, 0, sizeof(cp0_iso15693));
    memset(&cp0_signal_reader_stats, 0, sizeof(cp0_signal_reader_stats));
    furi_hal_nfc_deinit_gpio_isr(); /* the signal reader takes the IRQ pin */
    if(!cp0_iso15693_transparent_enter(handle)) {
        FURI_LOG_E(TAG, "Transparent mode needs /dev/gpiomem and SPI_NO_CS: emulation stays silent");
    }
}

static void
    furi_hal_nfc_iso15693_listener_transparent_mode_exit(const FuriHalSpiBusHandle* handle) {
    // Configure gpio back to SPI and exit transparent mode
    cp0_spi_no_cs(handle, false);
    cp0_spi_sclk_hold(false);
    cp0_signal_reader_release_line(); /* the IRQ input wants the pin back */
    furi_hal_nfc_init_gpio_isr();
    furi_hal_spi_bus_handle_init(handle);

    st25r3916_direct_cmd(handle, ST25R3916_CMD_UNMASK_RECEIVE_DATA);
    cp0_display_hold(false);

    FURI_LOG_I(
        TAG,
        "Listener session: %lu frames, %lu answers (%lu late, %lu failed, %lu too long), "
        "%lu edges (%lu lost), %lu display windows (%lu forced) for %lu ms, longest %lu ms",
        (unsigned long)cp0_iso15693.frames,
        (unsigned long)cp0_iso15693.answers,
        (unsigned long)cp0_iso15693.late,
        (unsigned long)cp0_iso15693.failed,
        (unsigned long)cp0_iso15693.too_long,
        (unsigned long)cp0_signal_reader_stats.edges,
        (unsigned long)cp0_signal_reader_stats.missed_edges,
        (unsigned long)cp0_iso15693.windows,
        (unsigned long)cp0_iso15693.windows_forced,
        (unsigned long)(cp0_iso15693.window_total_us / 1000),
        (unsigned long)(cp0_iso15693.window_max_us / 1000));
}

static FuriHalNfcError furi_hal_nfc_iso15693_listener_init(const FuriHalSpiBusHandle* handle) {
    furi_check(furi_hal_nfc_iso15693_listener == NULL);

    furi_hal_nfc_iso15693_listener = furi_hal_nfc_iso15693_listener_alloc();

    // Set default operation mode
    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_MODE,
        ST25R3916_REG_MODE_om_mask | ST25R3916_REG_MODE_tr_am,
        ST25R3916_REG_MODE_om_targ_nfca | ST25R3916_REG_MODE_tr_am_ook);

    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_OP_CONTROL,
        ST25R3916_REG_OP_CONTROL_rx_en,
        ST25R3916_REG_OP_CONTROL_rx_en);

    // Enable passive target mode
    st25r3916_change_reg_bits(
        handle, ST25R3916_REG_MODE, ST25R3916_REG_MODE_targ, ST25R3916_REG_MODE_targ_targ);

    FuriHalNfcError error = furi_hal_nfc_iso15693_common_init(handle);

    furi_hal_nfc_iso15693_listener_transparent_mode_enter(handle);

    return error;
}

static FuriHalNfcError furi_hal_nfc_iso15693_listener_deinit(const FuriHalSpiBusHandle* handle) {
    furi_check(furi_hal_nfc_iso15693_listener);

    furi_hal_nfc_iso15693_listener_transparent_mode_exit(handle);

    furi_hal_nfc_iso15693_listener_free(furi_hal_nfc_iso15693_listener);
    furi_hal_nfc_iso15693_listener = NULL;

    return FuriHalNfcErrorNone;
}

/* SOF, the bytes LSB first, and EOF, high data rate with one subcarrier, as
 * lib/digital_signal/presets/nfc/iso15693_signal.c sends them (no silence
 * before the SOF). At fc/8 the fc/32 subcarrier is 1100 in SPI bits (0xCC)
 * and 256/fc is 4 bytes. Zeros after the EOF fill up to the gapless minimum.
 * Returns the stream's length, 0 if it does not fit. */
static size_t cp0_iso15693_render(const uint8_t* data, size_t size, bool sof_only) {
    size_t n = 0;
#define CP0_ISO15693_PUT(v, cnt)                                \
    do {                                                        \
        if(n + (cnt) > sizeof(cp0_iso15693_wave)) return 0;     \
        memset(&cp0_iso15693_wave[n], (v), (cnt));              \
        n += (cnt);                                             \
    } while(0)
    CP0_ISO15693_PUT(0xCC, 12); /* SOF: 24 pulses ... */
    CP0_ISO15693_PUT(0x00, 4); /* ... and logic 1 */
    CP0_ISO15693_PUT(0xCC, 4);
    if(!sof_only) {
        for(size_t i = 0; i < size; i++) {
            for(size_t b = 0; b < BITS_IN_BYTE; b++) {
                if(data[i] & (1U << b)) {
                    CP0_ISO15693_PUT(0x00, 4);
                    CP0_ISO15693_PUT(0xCC, 4);
                } else {
                    CP0_ISO15693_PUT(0xCC, 4);
                    CP0_ISO15693_PUT(0x00, 4);
                }
            }
        }
        CP0_ISO15693_PUT(0xCC, 4); /* EOF: logic 0 ... */
        CP0_ISO15693_PUT(0x00, 4);
        CP0_ISO15693_PUT(0xCC, 12); /* ... and 24 pulses */
    }
    while(n < CP0_SPI_GAPLESS_MIN_SIZE || (n % CP0_SPI_GAPLESS_ALIGN))
        CP0_ISO15693_PUT(0x00, 1);
#undef CP0_ISO15693_PUT
    return n;
}

static FuriHalNfcError furi_hal_nfc_iso15693_listener_tx_transparent(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* data,
    size_t data_size,
    bool sof_only) {
    const size_t len = cp0_iso15693_render(data, data_size, sof_only);
    if(!len) {
        cp0_iso15693.too_long++;
        return FuriHalNfcErrorBufferOverflow;
    }

    /* In a critical section, as the Flipper sends its transparent-mode
     * signals: a task switch between the wait and the call would make the
     * answer late. */
    const uint64_t call_at =
        cp0_signal_reader_stats.last_edge_ns / 1000ull + CP0_ISO15693_ANSWER_CALL_US;
    FURI_CRITICAL_ENTER();
    uint64_t now = cp0_time_us();
    if(now > call_at) cp0_iso15693.late++;
    while(now < call_at)
        now = cp0_time_us();
    const bool sent = cp0_spi_stream(handle, cp0_iso15693_wave, len, CP0_ISO15693_SPI_HZ);
    FURI_CRITICAL_EXIT();

    cp0_iso15693.answers++;
    cp0_iso15693.answer_last_us = cp0_time_us();
    if(!sent) cp0_iso15693.failed++;
    return sent ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

static void furi_hal_nfc_iso15693_parser_callback(Iso15693ParserEvent event, void* context) {
    furi_check(context);

    if(event == Iso15693ParserEventDataReceived) {
        FuriThreadId thread_id = context;
        furi_thread_flags_set(thread_id, FuriHalNfcEventInternalTypeTransparentDataReceived);
    }
}

static bool cp0_iso15693_window_due(uint64_t now) {
    if(cp0_signal_reader_busy()) return false; /* inside a frame */
    if(!cp0_display_busy()) {
        cp0_iso15693.display_waiting_since_us = 0;
        return false;
    }
    if(!cp0_iso15693.display_waiting_since_us) cp0_iso15693.display_waiting_since_us = now;
    if(cp0_iso15693.window_last_us &&
       now - cp0_iso15693.window_last_us < CP0_ISO15693_WINDOW_EVERY_US)
        return false;
    const uint64_t edge = cp0_signal_reader_stats.last_edge_ns / 1000ull;
    const uint64_t quiet = !edge ? UINT64_MAX : (now > edge ? now - edge : 0);
    const uint64_t answer = cp0_iso15693.answer_last_us;
    const uint64_t since_answer = !answer ? UINT64_MAX : (now > answer ? now - answer : 0);
    if(quiet >= CP0_ISO15693_WINDOW_QUIET_US &&
       since_answer >= CP0_ISO15693_WINDOW_AFTER_ANSWER_US)
        return true;
    if(now - cp0_iso15693.display_waiting_since_us >= CP0_ISO15693_WINDOW_FORCE_US &&
       quiet >= CP0_ISO15693_WINDOW_GAP_US) {
        cp0_iso15693.windows_forced++;
        return true;
    }
    return false;
}

static void cp0_iso15693_window(Iso15693Parser* parser, FuriThreadId thread_id) {
    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;
    const uint64_t start = cp0_time_us();
    cp0_iso15693.window_last_us = start;
    iso15693_parser_stop(parser);
    cp0_iso15693_transparent_leave(handle);

    /* One flush; frames committed meanwhile wait for the next window. */
    const uint32_t flushes = cp0_display_flushes();
    cp0_display_hold(false);
    for(uint32_t ms = 0; ms < CP0_ISO15693_WINDOW_MAX_MS && cp0_display_busy() &&
                         cp0_display_flushes() == flushes;
        ms++)
        furi_delay_ms(1);

    cp0_iso15693_transparent_enter(handle);
    furi_delay_ms(1); /* let the receiver settle */
    cp0_signal_reader_discard(); /* the pin meant something else meanwhile */
    iso15693_parser_start(parser, furi_hal_nfc_iso15693_parser_callback, thread_id);

    const uint64_t took = cp0_time_us() - start;
    cp0_iso15693.windows++;
    cp0_iso15693.window_total_us += took;
    if(took > cp0_iso15693.window_max_us) cp0_iso15693.window_max_us = took;
    cp0_iso15693.display_waiting_since_us = 0;
}

static FuriHalNfcEvent furi_hal_nfc_iso15693_wait_event(uint32_t timeout_ms) {
    FuriHalNfcEvent event = 0;
    Iso15693Parser* parser = furi_hal_nfc_iso15693_listener->parser;

    FuriThreadId thread_id = furi_thread_get_current_id();
    iso15693_parser_start(parser, furi_hal_nfc_iso15693_parser_callback, thread_id);

    /* Watch the pin's edges ourselves: the 1 ms IRQ poll would end each frame
     * up to a millisecond late. Block a tick every 20 ms so other tasks run,
     * but not inside a frame. */
    const uint32_t wanted =
        FuriHalNfcEventInternalTypeAbort | FuriHalNfcEventInternalTypeTransparentDataReceived;
    const uint64_t start_us = cp0_time_us();
    uint64_t watched_since = start_us;
    while(true) {
        cp0_signal_reader_poll();
        uint32_t flag = furi_thread_flags_wait(wanted, FuriFlagWaitAny, 0);
        if(flag & FuriFlagError) {
            const uint64_t now = cp0_time_us();
            if(timeout_ms != FURI_HAL_NFC_EVENT_WAIT_FOREVER &&
               now - start_us >= (uint64_t)timeout_ms * 1000U) {
                flag = FuriHalNfcEventInternalTypeAbort; /* as the timeout did before */
            } else if(cp0_iso15693_window_due(now)) {
                cp0_iso15693_window(parser, thread_id);
                watched_since = cp0_time_us();
                continue;
            } else if(now - watched_since >= 20000U && !cp0_signal_reader_busy()) {
                flag = furi_thread_flags_wait(wanted, FuriFlagWaitAny, 1);
                watched_since = cp0_time_us();
                if(flag & FuriFlagError) continue;
            } else {
                continue;
            }
        }
        furi_thread_flags_clear(flag);

        if(flag & FuriHalNfcEventInternalTypeAbort) {
            event = FuriHalNfcEventAbortRequest;
            break;
        }
        if(flag & FuriHalNfcEventInternalTypeTransparentDataReceived) {
            if(iso15693_parser_run(parser)) {
                cp0_iso15693.frames++;
                event = FuriHalNfcEventRxEnd;
                break;
            }
        }
    }
    iso15693_parser_stop(parser);

    return event;
}

static FuriHalNfcError furi_hal_nfc_iso15693_listener_tx(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* tx_data,
    size_t tx_bits) {
    furi_check(furi_hal_nfc_iso15693_listener);

    return furi_hal_nfc_iso15693_listener_tx_transparent(
        handle, tx_data, tx_bits / BITS_IN_BYTE, false);
}

FuriHalNfcError furi_hal_nfc_iso15693_listener_tx_sof(void) {
    if(furi_hal_nfc_cu_enabled) return FuriHalNfcErrorCommunication;

    return furi_hal_nfc_iso15693_listener_tx_transparent(
        &furi_hal_spi_bus_handle_nfc, NULL, 0, true);
}

static FuriHalNfcError furi_hal_nfc_iso15693_listener_rx(
    const FuriHalSpiBusHandle* handle,
    uint8_t* rx_data,
    size_t rx_data_size,
    size_t* rx_bits) {
    furi_check(furi_hal_nfc_iso15693_listener);
    UNUSED(handle);

    if(rx_data_size <
       iso15693_parser_get_data_size_bytes(furi_hal_nfc_iso15693_listener->parser)) {
        return FuriHalNfcErrorBufferOverflow;
    }

    iso15693_parser_get_data(
        furi_hal_nfc_iso15693_listener->parser, rx_data, rx_data_size, rx_bits);

    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_iso15693_listener_sleep(const FuriHalSpiBusHandle* handle) {
    UNUSED(handle);

    return FuriHalNfcErrorNone;
}

const FuriHalNfcTechBase furi_hal_nfc_iso15693 = {
    .poller =
        {
            .compensation =
                {
                    .fdt = FURI_HAL_NFC_POLLER_FDT_COMP_FC,
                    .fwt = FURI_HAL_NFC_ISO15693_POLLER_FWT_COMP_FC,
                },
            .init = furi_hal_nfc_iso15693_poller_init,
            .deinit = furi_hal_nfc_iso15693_poller_deinit,
            .wait_event = furi_hal_nfc_wait_event_common,
            .tx = furi_hal_nfc_iso15693_poller_tx,
            .rx = furi_hal_nfc_iso15693_poller_rx,
        },

    .listener =
        {
            .compensation =
                {
                    .fdt = FURI_HAL_NFC_ISO15693_LISTENER_FDT_COMP_FC,
                },
            .init = furi_hal_nfc_iso15693_listener_init,
            .deinit = furi_hal_nfc_iso15693_listener_deinit,
            .wait_event = furi_hal_nfc_iso15693_wait_event,
            .tx = furi_hal_nfc_iso15693_listener_tx,
            .rx = furi_hal_nfc_iso15693_listener_rx,
            .sleep = furi_hal_nfc_iso15693_listener_sleep,
            .idle = furi_hal_nfc_iso15693_listener_sleep,
        },
};

/* Unleashed: choose how the listener decodes reader commands. */
FuriHalNfcError furi_hal_nfc_iso15693_detect_mode(void) {
    if(!furi_hal_nfc_iso15693_listener) return FuriHalNfcErrorCommunication;
    iso15693_parser_detect_mode(furi_hal_nfc_iso15693_listener->parser);
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_iso15693_force_1outof4(void) {
    if(!furi_hal_nfc_iso15693_listener) return FuriHalNfcErrorCommunication;
    iso15693_parser_force_1outof4(furi_hal_nfc_iso15693_listener->parser);
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_iso15693_force_1outof256(void) {
    if(!furi_hal_nfc_iso15693_listener) return FuriHalNfcErrorCommunication;
    iso15693_parser_force_1outof256(furi_hal_nfc_iso15693_listener->parser);
    return FuriHalNfcErrorNone;
}
