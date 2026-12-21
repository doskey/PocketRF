#include "furi_hal_nfc_chameleon.h"
#include "furi_hal_nfc_i.h"
#include "furi_hal_nfc_tech_i.h"

#include <furi.h>
#include <furi_hal_resources.h>

#include <digital_signal/presets/nfc/iso14443_3a_signal.h>
#include <cp0_spi.h>
#include <cp0_nfc.h>

#include <string.h>

#define TAG "FuriHalIso14443a"

// Prevent FDT timer from starting
#define FURI_HAL_NFC_ISO14443A_LISTENER_FDT_COMP_FC (INT32_MAX)

static Iso14443_3aSignal* iso14443_3a_signal = NULL;

static FuriHalNfcError furi_hal_nfc_iso14443a_common_init(const FuriHalSpiBusHandle* handle) {
    // Common NFC-A settings, 106 kbps

    // 1st stage zero = 600kHz, 3rd stage zero = 200 kHz
    st25r3916_write_reg(handle, ST25R3916_REG_RX_CONF1, ST25R3916_REG_RX_CONF1_z600k);
    // AGC enabled, ratio 3:1, squelch after TX
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_RX_CONF2,
        ST25R3916_REG_RX_CONF2_agc6_3 | ST25R3916_REG_RX_CONF2_agc_m |
            ST25R3916_REG_RX_CONF2_agc_en | ST25R3916_REG_RX_CONF2_sqm_dyn);
    // HF operation, full gain on AM and PM channels
    st25r3916_write_reg(handle, ST25R3916_REG_RX_CONF3, 0x00);
    // No gain reduction on AM and PM channels
    st25r3916_write_reg(handle, ST25R3916_REG_RX_CONF4, 0x00);
    // Correlator config
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_CORR_CONF1,
        ST25R3916_REG_CORR_CONF1_corr_s0 | ST25R3916_REG_CORR_CONF1_corr_s4 |
            ST25R3916_REG_CORR_CONF1_corr_s6);
    // Sleep mode disable, 424kHz mode off
    st25r3916_write_reg(handle, ST25R3916_REG_CORR_CONF2, 0x00);

    return FuriHalNfcErrorNone;
}

static FuriHalNfcError furi_hal_nfc_iso14443a_poller_init(const FuriHalSpiBusHandle* handle) {
    // Enable ISO14443A mode, OOK modulation
    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_MODE,
        ST25R3916_REG_MODE_om_mask | ST25R3916_REG_MODE_tr_am,
        ST25R3916_REG_MODE_om_iso14443a | ST25R3916_REG_MODE_tr_am_ook);

    // Overshoot protection - is this necessary here?
    st25r3916_change_reg_bits(handle, ST25R3916_REG_OVERSHOOT_CONF1, 0xff, 0x40);
    st25r3916_change_reg_bits(handle, ST25R3916_REG_OVERSHOOT_CONF2, 0xff, 0x03);
    st25r3916_change_reg_bits(handle, ST25R3916_REG_UNDERSHOOT_CONF1, 0xff, 0x40);
    st25r3916_change_reg_bits(handle, ST25R3916_REG_UNDERSHOOT_CONF2, 0xff, 0x03);

    return furi_hal_nfc_iso14443a_common_init(handle);
}

static FuriHalNfcError furi_hal_nfc_iso14443a_poller_deinit(const FuriHalSpiBusHandle* handle) {
    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_ISO14443A_NFC,
        (ST25R3916_REG_ISO14443A_NFC_no_tx_par | ST25R3916_REG_ISO14443A_NFC_no_rx_par),
        (ST25R3916_REG_ISO14443A_NFC_no_tx_par_off | ST25R3916_REG_ISO14443A_NFC_no_rx_par_off));

    return FuriHalNfcErrorNone;
}

static FuriHalNfcError furi_hal_nfc_iso14443a_listener_init(const FuriHalSpiBusHandle* handle) {
    furi_check(iso14443_3a_signal == NULL);
    iso14443_3a_signal = iso14443_3a_signal_alloc(&gpio_spi_r_mosi);

    st25r3916_write_reg(
        handle,
        ST25R3916_REG_OP_CONTROL,
        ST25R3916_REG_OP_CONTROL_en | ST25R3916_REG_OP_CONTROL_rx_en |
            ST25R3916_REG_OP_CONTROL_en_fd_auto_efd);
    st25r3916_write_reg(
        handle, ST25R3916_REG_MODE, ST25R3916_REG_MODE_targ_targ | ST25R3916_REG_MODE_om0);
    st25r3916_write_reg(
        handle,
        ST25R3916_REG_PASSIVE_TARGET,
        ST25R3916_REG_PASSIVE_TARGET_fdel_2 | ST25R3916_REG_PASSIVE_TARGET_fdel_0 |
            ST25R3916_REG_PASSIVE_TARGET_d_ac_ap2p | ST25R3916_REG_PASSIVE_TARGET_d_212_424_1r);

    st25r3916_write_reg(handle, ST25R3916_REG_MASK_RX_TIMER, 0x02);

    st25r3916_direct_cmd(handle, ST25R3916_CMD_STOP);
    uint32_t interrupts =
        (ST25R3916_IRQ_MASK_FWL | ST25R3916_IRQ_MASK_TXE | ST25R3916_IRQ_MASK_RXS |
         ST25R3916_IRQ_MASK_RXE | ST25R3916_IRQ_MASK_PAR | ST25R3916_IRQ_MASK_CRC |
         ST25R3916_IRQ_MASK_ERR1 | ST25R3916_IRQ_MASK_ERR2 | ST25R3916_IRQ_MASK_NRE |
         ST25R3916_IRQ_MASK_EON | ST25R3916_IRQ_MASK_EOF | ST25R3916_IRQ_MASK_WU_A_X |
         ST25R3916_IRQ_MASK_WU_A);
    // Clear interrupts
    st25r3916_get_irq(handle);
    // Enable interrupts
    st25r3916_mask_irq(handle, ~interrupts);
    // Enable auto collision resolution
    st25r3916_clear_reg_bits(
        handle, ST25R3916_REG_PASSIVE_TARGET, ST25R3916_REG_PASSIVE_TARGET_d_106_ac_a);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_GOTO_SENSE);

    return furi_hal_nfc_iso14443a_common_init(handle);
}

static FuriHalNfcError furi_hal_nfc_iso14443a_listener_deinit(const FuriHalSpiBusHandle* handle) {
    UNUSED(handle);

    if(iso14443_3a_signal) {
        iso14443_3a_signal_free(iso14443_3a_signal);
        iso14443_3a_signal = NULL;
    }

    return FuriHalNfcErrorNone;
}

static FuriHalNfcEvent furi_hal_nfc_iso14443_3a_listener_wait_event(uint32_t timeout_ms) {
    FuriHalNfcEvent event = furi_hal_nfc_wait_event_common(timeout_ms);
    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;

    if(event & FuriHalNfcEventListenerActive) {
        st25r3916_set_reg_bits(
            handle, ST25R3916_REG_PASSIVE_TARGET, ST25R3916_REG_PASSIVE_TARGET_d_106_ac_a);
    }

    return event;
}

FuriHalNfcError furi_hal_nfc_iso14443a_poller_trx_short_frame(FuriHalNfcaShortFrame frame) {
    if(furi_hal_nfc_cu_enabled) return furi_hal_nfc_cu_short_frame(frame);
    FuriHalNfcError error = FuriHalNfcErrorNone;

    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;

    // Disable crc check
    st25r3916_set_reg_bits(handle, ST25R3916_REG_AUX, ST25R3916_REG_AUX_no_crc_rx);
    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_ISO14443A_NFC,
        (ST25R3916_REG_ISO14443A_NFC_no_tx_par | ST25R3916_REG_ISO14443A_NFC_no_rx_par),
        (ST25R3916_REG_ISO14443A_NFC_no_tx_par_off | ST25R3916_REG_ISO14443A_NFC_no_rx_par_off));

    st25r3916_write_reg(handle, ST25R3916_REG_NUM_TX_BYTES2, 0);
    uint32_t interrupts =
        (ST25R3916_IRQ_MASK_FWL | ST25R3916_IRQ_MASK_TXE | ST25R3916_IRQ_MASK_RXS |
         ST25R3916_IRQ_MASK_RXE | ST25R3916_IRQ_MASK_PAR | ST25R3916_IRQ_MASK_CRC |
         ST25R3916_IRQ_MASK_ERR1 | ST25R3916_IRQ_MASK_ERR2 | ST25R3916_IRQ_MASK_NRE);
    // Clear interrupts
    st25r3916_get_irq(handle);
    // Enable interrupts
    st25r3916_mask_irq(handle, ~interrupts);
    if(frame == FuriHalNfcaShortFrameAllReq) {
        st25r3916_direct_cmd(handle, ST25R3916_CMD_TRANSMIT_REQA);
    } else {
        st25r3916_direct_cmd(handle, ST25R3916_CMD_TRANSMIT_WUPA);
    }
    furi_hal_nfc_event_poller_tx();

    return error;
}

FuriHalNfcError furi_hal_nfc_iso14443a_tx_sdd_frame(const uint8_t* tx_data, size_t tx_bits) {
    FuriHalNfcError error = FuriHalNfcErrorNone;
    // No anticollision is supported in this version of library
    error = furi_hal_nfc_poller_tx(tx_data, tx_bits);

    return error;
}

FuriHalNfcError
    furi_hal_nfc_iso14443a_rx_sdd_frame(uint8_t* rx_data, size_t rx_data_size, size_t* rx_bits) {
    FuriHalNfcError error = FuriHalNfcErrorNone;
    UNUSED(rx_data);
    UNUSED(rx_bits);
    UNUSED(rx_data_size);

    error = furi_hal_nfc_poller_rx(rx_data, rx_data_size, rx_bits);
    // No anticollision is supported in this version of library

    return error;
}

FuriHalNfcError
    furi_hal_nfc_iso14443a_poller_tx_custom_parity(const uint8_t* tx_data, size_t tx_bits) {
    if(furi_hal_nfc_cu_enabled) return FuriHalNfcErrorCommunication;
    furi_check(tx_data);

    FuriHalNfcError err = FuriHalNfcErrorNone;
    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;

    // Prepare tx
    st25r3916_direct_cmd(handle, ST25R3916_CMD_CLEAR_FIFO);
    st25r3916_clear_reg_bits(
        handle, ST25R3916_REG_TIMER_EMV_CONTROL, ST25R3916_REG_TIMER_EMV_CONTROL_nrt_emv);
    st25r3916_change_reg_bits(
        handle,
        ST25R3916_REG_ISO14443A_NFC,
        (ST25R3916_REG_ISO14443A_NFC_no_tx_par | ST25R3916_REG_ISO14443A_NFC_no_rx_par),
        (ST25R3916_REG_ISO14443A_NFC_no_tx_par | ST25R3916_REG_ISO14443A_NFC_no_rx_par));
    uint32_t interrupts =
        (ST25R3916_IRQ_MASK_FWL | ST25R3916_IRQ_MASK_TXE | ST25R3916_IRQ_MASK_RXS |
         ST25R3916_IRQ_MASK_RXE | ST25R3916_IRQ_MASK_PAR | ST25R3916_IRQ_MASK_CRC |
         ST25R3916_IRQ_MASK_ERR1 | ST25R3916_IRQ_MASK_ERR2 | ST25R3916_IRQ_MASK_NRE);
    // Clear interrupts
    st25r3916_get_irq(handle);
    // Enable interrupts
    st25r3916_mask_irq(handle, ~interrupts);

    st25r3916_write_fifo(handle, tx_data, tx_bits);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_TRANSMIT_WITHOUT_CRC);
    furi_hal_nfc_event_poller_tx();
    return err;
}

FuriHalNfcError furi_hal_nfc_iso14443a_listener_set_col_res_data(
    uint8_t* uid,
    uint8_t uid_len,
    uint8_t* atqa,
    uint8_t sak) {
    if(furi_hal_nfc_cu_enabled) return FuriHalNfcErrorCommunication;

    furi_check(uid);
    furi_check(atqa);

    FuriHalNfcError error = FuriHalNfcErrorNone;

    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;

    // Set 4 or 7 bytes UID
    if(uid_len == 4) {
        st25r3916_change_reg_bits(
            handle,
            ST25R3916_REG_AUX,
            ST25R3916_REG_AUX_nfc_id_mask,
            ST25R3916_REG_AUX_nfc_id_4bytes);
    } else {
        st25r3916_change_reg_bits(
            handle,
            ST25R3916_REG_AUX,
            ST25R3916_REG_AUX_nfc_id_mask,
            ST25R3916_REG_AUX_nfc_id_7bytes);
    }
    // Write PT Memory
    uint8_t pt_memory[15] = {};
    memcpy(pt_memory, uid, uid_len);
    pt_memory[10] = atqa[0];
    pt_memory[11] = atqa[1];
    if(uid_len == 4) {
        pt_memory[12] = sak & ~0x04;
    } else {
        pt_memory[12] = 0x04;
    }
    pt_memory[13] = sak & ~0x04;
    pt_memory[14] = sak & ~0x04;

    st25r3916_write_pta_mem(handle, pt_memory, sizeof(pt_memory));

    return error;
}

/* A frame that never reports TX end: show what the chip did. */
static void furi_hal_nfc_listener_tx_timeout_dump(
    const FuriHalSpiBusHandle* handle,
    size_t tx_bits,
    uint32_t seen) {
    uint8_t op = 0, aux = 0, fifo1 = 0, fifo2 = 0, pta = 0, iso = 0;
    st25r3916_read_reg(handle, ST25R3916_REG_OP_CONTROL, &op);
    st25r3916_read_reg(handle, ST25R3916_REG_AUX_DISPLAY, &aux);
    st25r3916_read_reg(handle, ST25R3916_REG_FIFO_STATUS1, &fifo1);
    st25r3916_read_reg(handle, ST25R3916_REG_FIFO_STATUS2, &fifo2);
    st25r3916_read_reg(handle, ST25R3916_REG_PASSIVE_TARGET_STATUS, &pta);
    st25r3916_read_reg(handle, ST25R3916_REG_ISO14443A_NFC, &iso);
    FURI_LOG_W(
        TAG,
        "Listener TX end missing: %u bits, irq seen %08X, op %02X, aux %02X, fifo1 %02X, "
        "fifo2 %02X, pta %02X, iso %02X",
        (unsigned)tx_bits,
        (unsigned)seen,
        op,
        aux,
        fifo1,
        fifo2,
        pta,
        iso);
}

FuriHalNfcError furi_hal_nfc_iso4443a_listener_tx(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* tx_data,
    size_t tx_bits) {
    FuriHalNfcError error = FuriHalNfcErrorNone;

    do {
        error = furi_hal_nfc_common_fifo_tx(handle, tx_data, tx_bits);
        if(error != FuriHalNfcErrorNone) break;

        /* Wait for the transmit to finish, accumulating every chip interrupt
         * so a TXE latched with another one is not lost (the IRQ edge can also
         * reach us a tick late, so a leftover flag from the frame just received
         * must not end the wait early). */
        uint32_t seen = 0;
        if(!furi_hal_nfc_event_wait_tx_end(handle, 10, &seen)) {
            furi_hal_nfc_listener_tx_timeout_dump(handle, tx_bits, seen);
            error = FuriHalNfcErrorCommunicationTimeout;
            break;
        }

    } while(false);

    return error;
}

/* Frames with custom parity (MIFARE Classic once encrypted). Like the Flipper,
 * the CardputerZero sends them in the chip's transparent mode: MOSI drives
 * the load modulator directly, and the whole ISO14443A waveform is clocked
 * out of SPI. In card mode the chip's own framing cannot send them: with
 * parity generation off, a frame whose last byte is partial (9 bits per byte,
 * so any frame of 1 to 7 bytes, such as the 4-byte encrypted aT) underflows
 * the FIFO and never finishes.
 *
 * The waveform is the one of lib/digital_signal/presets/nfc/iso14443_3a_signal.c
 * in slots of 8/fc: a bit takes 16 slots (128/fc), a 1 carries the subcarrier
 * (fc/16) in its first half and a 0 in its second half, and the frame starts
 * with a 1 (SOF). SPI0 runs from the 400 MHz core clock, so asking for fc/8
 * gives divider 236, 1.69492 MHz, 50 ppm slow. The stream is padded at the
 * front to the length the controller sends without gaps; the padding only
 * delays the answer by up to 0.5 ms, well inside the reader's frame wait time
 * (Flipper: 60000/fc, about 4.4 ms).
 *
 * Frames shorter than a byte (4-bit ACK/NAK) carry no parity. They go the
 * same way, as on the Flipper: from the FIFO with parity generation off, the
 * chip now and then never finished one either (FIFO underflow, no interrupt),
 * and the 10 ms TX-end wait that follows made the next answers late. */
#define FURI_HAL_NFC_ISO14443A_SLOT_HZ (13560000U / 8U)
#define FURI_HAL_NFC_ISO14443A_EOF_BYTES (2U)

static uint8_t furi_hal_nfc_iso14443a_wave[CP0_SPI_UNSELECTED_MAX_SIZE];

/* Render the frame into furi_hal_nfc_iso14443a_wave, 0 if it does not fit.
 * Whole bytes are sent with their parity bits, a frame under 8 bits without. */
static size_t furi_hal_nfc_iso14443a_wave_render(
    const uint8_t* tx_data,
    const uint8_t* tx_parity,
    size_t tx_bits) {
    const size_t bits_per_byte = tx_bits < 8 ? tx_bits : 9;
    const size_t bits = 1 + (tx_bits < 8 ? tx_bits : tx_bits / 8 * 9);
    const size_t used = bits * 2 + FURI_HAL_NFC_ISO14443A_EOF_BYTES;
    size_t size = MAX(used, (size_t)CP0_SPI_GAPLESS_MIN_SIZE);
    size = (size + CP0_SPI_GAPLESS_ALIGN - 1) / CP0_SPI_GAPLESS_ALIGN * CP0_SPI_GAPLESS_ALIGN;
    if(size > sizeof(furi_hal_nfc_iso14443a_wave)) return 0;

    uint8_t* out = furi_hal_nfc_iso14443a_wave;
    memset(out, 0, size);
    out += size - used;

    for(size_t i = 0; i < bits; i++) {
        bool one;
        if(i == 0) {
            one = true;
        } else {
            const size_t byte = (i - 1) / bits_per_byte;
            const size_t bit = (i - 1) % bits_per_byte;
            one = bit < 8 ? FURI_BIT(tx_data[byte], bit) : FURI_BIT(tx_parity[byte / 8], byte % 8);
        }
        *out++ = one ? 0xAA : 0x00;
        *out++ = one ? 0x00 : 0xAA;
    }
    return size;
}

FuriHalNfcError furi_hal_nfc_iso14443a_listener_tx_custom_parity(
    const uint8_t* tx_data,
    const uint8_t* tx_parity,
    size_t tx_bits) {
    if(furi_hal_nfc_cu_enabled) return FuriHalNfcErrorCommunication;

    furi_check(tx_data);
    furi_check(tx_parity);

    const FuriHalSpiBusHandle* handle = &furi_hal_spi_bus_handle_nfc;
    const size_t size = furi_hal_nfc_iso14443a_wave_render(tx_data, tx_parity, tx_bits);
    if(size == 0) {
        FURI_LOG_E(TAG, "Custom parity frame too long: %u bits", (unsigned)tx_bits);
        return FuriHalNfcErrorBufferOverflow;
    }

    // Enter transparent mode, send the waveform, then select the chip again,
    // which ends the mode, and unmask reception as the Flipper does.
    bool sent = cp0_spi_tx_unselected(
        handle,
        ST25R3916_CMD_TRANSPARENT_MODE,
        furi_hal_nfc_iso14443a_wave,
        size,
        FURI_HAL_NFC_ISO14443A_SLOT_HZ,
        ST25R3916_CMD_UNMASK_RECEIVE_DATA);

    return sent ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_iso14443_3a_listener_sleep(const FuriHalSpiBusHandle* handle) {
    // Enable auto collision resolution
    st25r3916_clear_reg_bits(
        handle, ST25R3916_REG_PASSIVE_TARGET, ST25R3916_REG_PASSIVE_TARGET_d_106_ac_a);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_STOP);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_GOTO_SLEEP);

    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_iso14443_3a_listener_idle(const FuriHalSpiBusHandle* handle) {
    // Enable auto collision resolution
    st25r3916_clear_reg_bits(
        handle, ST25R3916_REG_PASSIVE_TARGET, ST25R3916_REG_PASSIVE_TARGET_d_106_ac_a);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_STOP);
    st25r3916_direct_cmd(handle, ST25R3916_CMD_GOTO_SENSE);

    return FuriHalNfcErrorNone;
}

const FuriHalNfcTechBase furi_hal_nfc_iso14443a = {
    .poller =
        {
            .compensation =
                {
                    .fdt = FURI_HAL_NFC_POLLER_FDT_COMP_FC,
                    .fwt = FURI_HAL_NFC_POLLER_FWT_COMP_FC,
                },
            .init = furi_hal_nfc_iso14443a_poller_init,
            .deinit = furi_hal_nfc_iso14443a_poller_deinit,
            .wait_event = furi_hal_nfc_wait_event_common,
            .tx = furi_hal_nfc_poller_tx_common,
            .rx = furi_hal_nfc_common_fifo_rx,
        },

    .listener =
        {
            .compensation =
                {
                    .fdt = FURI_HAL_NFC_ISO14443A_LISTENER_FDT_COMP_FC,
                },
            .init = furi_hal_nfc_iso14443a_listener_init,
            .deinit = furi_hal_nfc_iso14443a_listener_deinit,
            .wait_event = furi_hal_nfc_iso14443_3a_listener_wait_event,
            .tx = furi_hal_nfc_iso4443a_listener_tx,
            .rx = furi_hal_nfc_common_fifo_rx,
            .sleep = furi_hal_nfc_iso14443_3a_listener_sleep,
            .idle = furi_hal_nfc_iso14443_3a_listener_idle,
        },
};
