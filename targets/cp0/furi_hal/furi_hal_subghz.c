/* Sub-GHz (CC1101 on the CC1101 Cap) for CardputerZero.
 *
 * Register access, presets, power-on self test and RF path switching are the
 * STM32 code unchanged (CC1101 over spidev; on the official Cap GDO0 = G15,
 * RF_SW0 = G14, RF_SW1 through GDO2; other Caps take their lines and antenna
 * switch from the Cap configuration). Async modes replace TIM2 and DMA:
 *  - RX: G15 edges are captured with kernel timestamps (cp0_gpio_capture).
 *  - TX: a realtime pthread plays the durations on G15 (cp0_pulse), refilled
 *    from the IRQ thread the way the DMA half-transfer interrupt refills it.
 */
#include <furi_hal_subghz.h>
#include <lib/subghz/devices/cc1101_configs.h>
#include <furi_hal_region.h>
#include <furi_hal_version.h>
#include <furi_hal_rtc.h>
#include <furi_hal_spi.h>
#include <furi_hal_cortex.h>
#include <furi_hal_interrupt.h>
#include <furi_hal_resources.h>
#include <furi_hal_bus.h>

#include <cp0_gpio_ext.h>
#include <cp0_cap_config.h>
#include <cp0_cap.h>
#include <cp0_gpio.h>
#include <cp0_platform.h>
#include <cp0_pulse.h>

#include <furi.h>
#include <cc1101.h>
#include <stdio.h>

#define TAG "FuriHalSubGhz"

#define FURI_HAL_SUBGHZ_CAPTURE_FILTER_US (16u)

/** SubGhz state */
typedef enum {
    SubGhzStateInit, /**< Init pending */
    SubGhzStateBroken, /**< Chip power-on self test failed */
    SubGhzStateIdle, /**< Idle, energy save mode */

    SubGhzStateAsyncRx, /**< Async RX started */

    SubGhzStateAsyncTx, /**< Async TX started, pulse player is on */

} SubGhzState;

/** SubGhz regulation, receive transmission on the current frequency for the
 * region */
typedef enum {
    SubGhzRegulationOnlyRx, /**only Rx*/
    SubGhzRegulationTxRx, /**TxRx*/
} SubGhzRegulation;

typedef struct {
    volatile SubGhzState state;
    volatile SubGhzRegulation regulation;
    const GpioPin* async_mirror_pin;
} FuriHalSubGhz;

volatile FuriHalSubGhz furi_hal_subghz = {
    .state = SubGhzStateInit,
    .regulation = SubGhzRegulationTxRx,
    .async_mirror_pin = NULL,
};

/* Isolate follows the tuned band, see furi_hal_subghz_set_path() */
static volatile bool furi_hal_subghz_isolate_follow = false;
static FuriHalSubGhzPath furi_hal_subghz_isolate_band = FuriHalSubGhzPathIsolate;
static void furi_hal_subghz_isolate_follow_frequency(void);
static void furi_hal_subghz_switches_init(void);

/* Antenna switch line 1 when it is a C0 line rather than GDO2 */
static const GpioPin cp0_subghz_rf_sw_1 = {.port = &cp0_gpio_chip_cap, .pin = Cp0CapRoleAntSw1};

/* Unleashed additions: rolling-code counter step, "dangerous" frequency
 * switch and the external-module amplifier flag. */
static int32_t cp0_subghz_rolling_counter_mult = 1;
static bool cp0_subghz_ext_leds_and_amp = true;
static bool cp0_subghz_dangerous_frequency = false;

int32_t furi_hal_subghz_get_rolling_counter_mult(void) {
    return cp0_subghz_rolling_counter_mult;
}

void furi_hal_subghz_set_rolling_counter_mult(int32_t mult) {
    cp0_subghz_rolling_counter_mult = mult;
}

void furi_hal_subghz_set_dangerous_frequency(bool state_i) {
    cp0_subghz_dangerous_frequency = state_i;
}

void furi_hal_subghz_set_ext_leds_and_amp(bool enabled) {
    cp0_subghz_ext_leds_and_amp = enabled;
}

bool furi_hal_subghz_get_ext_leds_and_amp(void) {
    return cp0_subghz_ext_leds_and_amp;
}

/* PocketRF has no region lock (see furi_hal_region.c): TX is allowed on
 * every frequency the CC1101 tunes to, with or without the "dangerous"
 * setting. */
bool furi_hal_subghz_is_tx_allowed(uint32_t value) {
    (void)cp0_subghz_dangerous_frequency;
    /* no (checked) CC1101: never start a transmission */
    if(furi_hal_subghz.state == SubGhzStateBroken || furi_hal_subghz.state == SubGhzStateInit)
        return false;
    return furi_hal_subghz_is_frequency_valid(value) &&
           furi_hal_region_is_frequency_allowed(value);
}

void furi_hal_subghz_set_async_mirror_pin(const GpioPin* pin) {
    furi_hal_subghz.async_mirror_pin = pin;
}

const GpioPin* furi_hal_subghz_get_data_gpio(void) {
    return &gpio_cc1101_g0;
}

void furi_hal_subghz_init(void) {
    furi_check(furi_hal_subghz.state == SubGhzStateInit);
    furi_hal_subghz.state = SubGhzStateBroken;

    if(!cp0_cap_subghz_enabled()) {
        /* no CC1101 in the Cap configuration: leave its lines alone */
        FURI_LOG_I(TAG, "No CC1101 configured (Settings > Cap pins)");
        return;
    }

    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    do {
#ifdef FURI_HAL_SUBGHZ_TX_GPIO
        furi_hal_gpio_init(
            &FURI_HAL_SUBGHZ_TX_GPIO, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
#endif

#ifdef FURI_HAL_SUBGHZ_ASYNC_MIRROR_GPIO
        furi_hal_subghz_set_async_mirror_pin(&FURI_HAL_SUBGHZ_ASYNC_MIRROR_GPIO);
#endif

        // Reset
        furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
        cc1101_reset(&furi_hal_spi_bus_handle_subghz);
        cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, CC1101_IOCFG0, CC1101IocfgHighImpedance);

        /* PocketRF: the part and version registers prove a CC1101 answers on
         * SPI with this chip select; GDO0 toggling then proves the GDO0 line.
         * Only then are the antenna switch lines driven. Reading the ID first
         * tells a wrong chip select (or a busy MISO) from a wrong GDO0 line. */
        uint8_t partnumber = cc1101_get_partnumber(&furi_hal_spi_bus_handle_subghz);
        uint8_t version = cc1101_get_version(&furi_hal_spi_bus_handle_subghz);
        FURI_LOG_I(TAG, "CC1101 part 0x%02X version 0x%02X", partnumber, version);
        if(partnumber != 0x00 || version == 0x00 || version == 0xFF) {
            FURI_LOG_E(TAG, "Not a CC1101 (check chip select and MISO)");
            cp0_cap_subghz_test(Cp0CapSubghzStepId, true, partnumber, version);
            break;
        }

        // Prepare GD0 for power on self test
        furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeInput, GpioPullNo, GpioSpeedLow);

        // GD0 low
        FuriHalCortexTimer timeout = furi_hal_cortex_timer_get(10000);
        cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, CC1101_IOCFG0, CC1101IocfgHW);
        while(furi_hal_gpio_read(&gpio_cc1101_g0) != false &&
              !furi_hal_cortex_timer_is_expired(timeout))
            ;

        if(furi_hal_gpio_read(&gpio_cc1101_g0) != false) {
            FURI_LOG_E(TAG, "GDO0 did not go low");
            cp0_cap_subghz_test(Cp0CapSubghzStepGdo0Low, true, partnumber, version);
            break;
        }

        // GD0 high
        timeout = furi_hal_cortex_timer_get(10000);
        cc1101_write_reg(
            &furi_hal_spi_bus_handle_subghz, CC1101_IOCFG0, CC1101IocfgHW | CC1101_IOCFG_INV);
        while(furi_hal_gpio_read(&gpio_cc1101_g0) != true &&
              !furi_hal_cortex_timer_is_expired(timeout))
            ;

        if(furi_hal_gpio_read(&gpio_cc1101_g0) != true) {
            FURI_LOG_E(TAG, "GDO0 did not go high");
            cp0_cap_subghz_test(Cp0CapSubghzStepGdo0High, true, partnumber, version);
            break;
        }

        // Reset GD0 to floating state
        cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, CC1101_IOCFG0, CC1101IocfgHighImpedance);
        furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);


        // RF switches
        furi_hal_subghz_switches_init();

        // Go to sleep
        cc1101_shutdown(&furi_hal_spi_bus_handle_subghz);

        furi_hal_subghz.state = SubGhzStateIdle;
        cp0_cap_subghz_test(Cp0CapSubghzStepDone, true, partnumber, version);
    } while(false);

    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);

    if(furi_hal_subghz.state == SubGhzStateIdle) {
        FURI_LOG_I(TAG, "Init OK");
    } else {
        FURI_LOG_E(TAG, "Init Fail");
    }
}

bool cp0_subghz_ready(void) {
    return furi_hal_subghz.state != SubGhzStateBroken && furi_hal_subghz.state != SubGhzStateInit;
}

void furi_hal_subghz_sleep(void) {
    if(furi_hal_subghz.state == SubGhzStateBroken) return; /* no CC1101: nothing to do */
    furi_check(furi_hal_subghz.state == SubGhzStateIdle);

    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);

    cc1101_switch_to_idle(&furi_hal_spi_bus_handle_subghz);

    cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, CC1101_IOCFG0, CC1101IocfgHighImpedance);
    furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);

    cc1101_shutdown(&furi_hal_spi_bus_handle_subghz);

    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_dump_state(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    printf(
        "[furi_hal_subghz] cc1101 chip %d, version %d\r\n",
        cc1101_get_partnumber(&furi_hal_spi_bus_handle_subghz),
        cc1101_get_version(&furi_hal_spi_bus_handle_subghz));
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_load_custom_preset(const uint8_t* preset_data) {
    furi_check(preset_data);

    //load config
    furi_hal_subghz_reset();
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    uint32_t i = 0;
    uint8_t pa[8] = {0};
    while(preset_data[i]) {
        cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, preset_data[i], preset_data[i + 1]);
        i += 2;
    }
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);

    //load pa table
    memcpy(&pa[0], &preset_data[i + 2], 8);
    furi_hal_subghz_load_patable(pa);

    //show debug
    if(furi_hal_rtc_is_flag_set(FuriHalRtcFlagDebug)) {
        i = 0;
        FURI_LOG_D(TAG, "Loading custom preset");
        while(preset_data[i]) {
            FURI_LOG_D(TAG, "Reg[%lu]: %02X=%02X", i, preset_data[i], preset_data[i + 1]);
            i += 2;
        }
        for(uint8_t y = i; y < i + 10; y++) {
            FURI_LOG_D(TAG, "PA[%u]:  %02X", y, preset_data[y]);
        }
    }
}

void furi_hal_subghz_load_registers(const uint8_t* data) {
    furi_check(data);

    furi_hal_subghz_reset();
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    uint32_t i = 0;
    while(data[i]) {
        cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, data[i], data[i + 1]);
        i += 2;
    }
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_load_patable(const uint8_t data[8]) {
    furi_check(data);

    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_set_pa_table(&furi_hal_spi_bus_handle_subghz, data);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_write_packet(const uint8_t* data, uint8_t size) {
    furi_check(data);
    furi_check(size);

    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_flush_tx(&furi_hal_spi_bus_handle_subghz);
    cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, CC1101_FIFO, size);
    cc1101_write_fifo(&furi_hal_spi_bus_handle_subghz, data, size);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_flush_rx(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_flush_rx(&furi_hal_spi_bus_handle_subghz);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_flush_tx(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_flush_tx(&furi_hal_spi_bus_handle_subghz);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

bool furi_hal_subghz_rx_pipe_not_empty(void) {
    CC1101RxBytes status[1];
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_read_reg(
        &furi_hal_spi_bus_handle_subghz, (CC1101_STATUS_RXBYTES) | CC1101_BURST, (uint8_t*)status);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    if(status->NUM_RXBYTES > 0) {
        return true;
    } else {
        return false;
    }
}

bool furi_hal_subghz_is_rx_data_crc_valid(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    uint8_t data[1];
    cc1101_read_reg(&furi_hal_spi_bus_handle_subghz, CC1101_STATUS_LQI | CC1101_BURST, data);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    if((data[0] >> 7) & 0x01) {
        return true;
    } else {
        return false;
    }
}

void furi_hal_subghz_read_packet(uint8_t* data, uint8_t* size) {
    furi_check(data);
    furi_check(size);

    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_read_fifo(&furi_hal_spi_bus_handle_subghz, data, size);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_shutdown(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    // Reset and shutdown
    cc1101_shutdown(&furi_hal_spi_bus_handle_subghz);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_reset(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    cc1101_switch_to_idle(&furi_hal_spi_bus_handle_subghz);
    cc1101_reset(&furi_hal_spi_bus_handle_subghz);
    // Warning: push pull cc1101 clock output on GD0
    cc1101_write_reg(&furi_hal_spi_bus_handle_subghz, CC1101_IOCFG0, CC1101IocfgHighImpedance);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_idle(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_switch_to_idle(&furi_hal_spi_bus_handle_subghz);
    //waiting for the chip to switch to IDLE mode
    furi_check(cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateIDLE, 10000));
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

void furi_hal_subghz_rx(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_switch_to_rx(&furi_hal_spi_bus_handle_subghz);
    //waiting for the chip to switch to Rx mode
    if(!cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateRX, 10000)) {
        /* PocketRF: apps that write CC1101 registers themselves (spectrum
         * analyser) can leave the chip in FIFO overflow or mid-calibration.
         * Recover through IDLE and a FIFO flush instead of crashing. */
        FURI_LOG_W(TAG, "CC1101 did not enter RX, recovering");
        cc1101_switch_to_idle(&furi_hal_spi_bus_handle_subghz);
        cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateIDLE, 10000);
        cc1101_flush_rx(&furi_hal_spi_bus_handle_subghz);
        cc1101_switch_to_rx(&furi_hal_spi_bus_handle_subghz);
        if(!cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateRX, 50000))
            FURI_LOG_E(TAG, "CC1101 still not in RX");
    }
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

bool furi_hal_subghz_tx(void) {
    if(furi_hal_subghz.regulation != SubGhzRegulationTxRx) return false;
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    cc1101_switch_to_tx(&furi_hal_spi_bus_handle_subghz);
    //waiting for the chip to switch to Tx mode
    bool ok = cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateTX, 10000);
    if(!ok) {
        /* PocketRF: recover as in furi_hal_subghz_rx() */
        FURI_LOG_W(TAG, "CC1101 did not enter TX, recovering");
        cc1101_switch_to_idle(&furi_hal_spi_bus_handle_subghz);
        cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateIDLE, 10000);
        cc1101_flush_tx(&furi_hal_spi_bus_handle_subghz);
        cc1101_switch_to_tx(&furi_hal_spi_bus_handle_subghz);
        ok = cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateTX, 50000);
        if(!ok) FURI_LOG_E(TAG, "CC1101 still not in TX");
    }
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    return ok;
}

float furi_hal_subghz_get_rssi(void) {
    if(furi_hal_subghz_isolate_follow) furi_hal_subghz_isolate_follow_frequency();

    /* LCD frames on the shared SPI bus raise the RSSI by tens of dB: make
     * sure none is being sent, and the last one ended a moment ago. */
    cp0_display_quiet_begin();
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    int32_t rssi_dec = cc1101_get_rssi(&furi_hal_spi_bus_handle_subghz);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    cp0_display_quiet_end();

    float rssi = rssi_dec;
    if(rssi_dec >= 128) {
        rssi = ((rssi - 256.0f) / 2.0f) - 74.0f;
    } else {
        rssi = (rssi / 2.0f) - 74.0f;
    }

    return rssi;
}

uint8_t furi_hal_subghz_get_lqi(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    uint8_t data[1];
    cc1101_read_reg(&furi_hal_spi_bus_handle_subghz, CC1101_STATUS_LQI | CC1101_BURST, data);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    return data[0] & 0x7F;
}

bool furi_hal_subghz_is_frequency_valid(uint32_t value) {
    if(!(value >= 299999755 && value <= 348000335) &&
       !(value >= 386999938 && value <= 464000000) &&
       !(value >= 778999847 && value <= 928000000)) {
        return false;
    }

    return true;
}

uint32_t furi_hal_subghz_set_frequency_and_path(uint32_t value) {
    value = furi_hal_subghz_set_frequency(value);
    if(value >= 299999755 && value <= 348000335) {
        furi_hal_subghz_set_path(FuriHalSubGhzPath315);
    } else if(value >= 386999938 && value <= 464000000) {
        furi_hal_subghz_set_path(FuriHalSubGhzPath433);
    } else if(value >= 778999847 && value <= 928000000) {
        furi_hal_subghz_set_path(FuriHalSubGhzPath868);
    } else {
        furi_crash("SubGhz: Incorrect frequency during set.");
    }
    return value;
}

uint32_t furi_hal_subghz_set_frequency(uint32_t value) {
    if(furi_hal_region_is_frequency_allowed(value)) {
        furi_hal_subghz.regulation = SubGhzRegulationTxRx;
    } else {
        furi_hal_subghz.regulation = SubGhzRegulationOnlyRx;
    }

    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    uint32_t real_frequency = cc1101_set_frequency(&furi_hal_spi_bus_handle_subghz, value);
    cc1101_calibrate(&furi_hal_spi_bus_handle_subghz);

    if(!cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateIDLE, 10000)) {
        /* PocketRF: calibration started from RX or a FIFO error state */
        FURI_LOG_W(TAG, "CC1101 calibration did not finish, recovering");
        cc1101_switch_to_idle(&furi_hal_spi_bus_handle_subghz);
        cc1101_flush_rx(&furi_hal_spi_bus_handle_subghz);
        cc1101_calibrate(&furi_hal_spi_bus_handle_subghz);
        if(!cc1101_wait_status_state(&furi_hal_spi_bus_handle_subghz, CC1101StateIDLE, 50000))
            FURI_LOG_E(TAG, "CC1101 still not idle after calibration");
    }

    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    return real_frequency;
}

/* Antenna switch lines as the Cap configuration gives them. They are only
 * driven once the CC1101 answered (furi_hal_subghz_init). GDO2 is used as a
 * switch line on the official Cap; otherwise it is left high impedance. */
static void furi_hal_subghz_switches_init(void) {
    const Cp0CapConfig* cap = cp0_cap_active();
    const bool gdo2_switch = cap->antenna != Cp0CapAntennaNone && cap->ant_sw1 == CP0_CAP_PIN_GDO2;
    if(cap->antenna != Cp0CapAntennaNone) {
        furi_hal_gpio_write(&gpio_rf_sw_0, false);
        furi_hal_gpio_init(&gpio_rf_sw_0, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
        if(!gdo2_switch) {
            furi_hal_gpio_write(&cp0_subghz_rf_sw_1, false);
            furi_hal_gpio_init(&cp0_subghz_rf_sw_1, GpioModeOutputPushPull, GpioPullNo, GpioSpeedLow);
        }
    }
    cc1101_write_reg(
        &furi_hal_spi_bus_handle_subghz,
        CC1101_IOCFG2,
        gdo2_switch ? CC1101IocfgHW : CC1101IocfgHighImpedance);
}

/* The Cap's antenna switch is not wired like the Flipper's. RF_SW0 is G14
 * and RF_SW1 is GDO2 (IOCFG2 0x2F = low, 0x6F = high), following
 * CardputerZero/Cap-CC1101-SubG-Chat antennaSelection():
 *   < 374 MHz (315): SW0 0, SW1 1
 *   374..650 (433):  SW0 1, SW1 0
 *   > 650 (868/915): SW0 1, SW1 1
 * The Flipper's Isolate state still leaks enough for the Frequency Analyzer
 * (which scans in Isolate) to hear a remote nearby. On the Cap SW0 0, SW1 0
 * cuts the antenna off completely and the analyzer hears nothing, so Isolate
 * follows the band of the frequency the CC1101 is tuned to instead: it is
 * re-checked before each RSSI read, since the analyzer retunes the chip
 * directly. */
static void furi_hal_subghz_write_switches(bool sw0, bool sw1) {
    const Cp0CapConfig* cap = cp0_cap_active();
    if(cap->antenna == Cp0CapAntennaNone) return;
    furi_hal_gpio_write(&gpio_rf_sw_0, sw0);
    if(cap->ant_sw1 == CP0_CAP_PIN_GDO2) {
        cc1101_write_reg(
            &furi_hal_spi_bus_handle_subghz,
            CC1101_IOCFG2,
            sw1 ? (CC1101IocfgHW | CC1101_IOCFG_INV) : CC1101IocfgHW);
    } else {
        furi_hal_gpio_write(&cp0_subghz_rf_sw_1, sw1);
    }
}

static FuriHalSubGhzPath furi_hal_subghz_path_for(uint32_t frequency) {
    if(frequency < 374000000) return FuriHalSubGhzPath315;
    if(frequency < 650000000) return FuriHalSubGhzPath433;
    return FuriHalSubGhzPath868;
}

static void furi_hal_subghz_path_switches(FuriHalSubGhzPath path, bool* sw0, bool* sw1) {
    const Cp0CapConfig* cap = cp0_cap_active();
    if(cap->antenna == Cp0CapAntennaCustom) {
        Cp0CapBand band = path == FuriHalSubGhzPath315 ? Cp0CapBand315 :
                          path == FuriHalSubGhzPath433 ? Cp0CapBand433 :
                          path == FuriHalSubGhzPath868 ? Cp0CapBand868 :
                                                         Cp0CapBandCount;
        if(band == Cp0CapBandCount) furi_crash("SubGhz: Incorrect path during set.");
        *sw0 = cap->ant_band[band] & 1u;
        *sw1 = (cap->ant_band[band] >> 1) & 1u;
        return;
    }
    if(path == FuriHalSubGhzPath433) {
        *sw0 = true;
        *sw1 = false;
    } else if(path == FuriHalSubGhzPath315) {
        *sw0 = false;
        *sw1 = true;
    } else if(path == FuriHalSubGhzPath868) {
        *sw0 = true;
        *sw1 = true;
    } else {
        furi_crash("SubGhz: Incorrect path during set.");
    }
}

static uint32_t furi_hal_subghz_read_frequency(void) {
    uint8_t f2 = 0, f1 = 0, f0 = 0;
    cc1101_read_reg(&furi_hal_spi_bus_handle_subghz, CC1101_FREQ2, &f2);
    cc1101_read_reg(&furi_hal_spi_bus_handle_subghz, CC1101_FREQ1, &f1);
    cc1101_read_reg(&furi_hal_spi_bus_handle_subghz, CC1101_FREQ0, &f0);
    uint64_t word = ((uint32_t)f2 << 16) | ((uint32_t)f1 << 8) | f0;
    return (uint32_t)(word * CC1101_QUARTZ / CC1101_FDIV);
}

static void furi_hal_subghz_isolate_follow_frequency(void) {
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    FuriHalSubGhzPath path = furi_hal_subghz_path_for(furi_hal_subghz_read_frequency());
    bool changed = path != furi_hal_subghz_isolate_band;
    if(changed) {
        bool sw0, sw1;
        furi_hal_subghz_path_switches(path, &sw0, &sw1);
        furi_hal_subghz_write_switches(sw0, sw1);
        furi_hal_subghz_isolate_band = path;
    }
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
    /* the analyzer waits 2 ms after RX starts: give the new path as long */
    if(changed) furi_delay_ms(2);
}

void furi_hal_subghz_set_path(FuriHalSubGhzPath path) {
    if(path == FuriHalSubGhzPathIsolate) {
        furi_hal_subghz_isolate_follow = true;
        furi_hal_subghz_isolate_band = FuriHalSubGhzPathIsolate;
        furi_hal_subghz_isolate_follow_frequency();
        return;
    }
    furi_hal_subghz_isolate_follow = false;
    bool sw0, sw1;
    furi_hal_subghz_path_switches(path, &sw0, &sw1);
    furi_hal_spi_acquire(&furi_hal_spi_bus_handle_subghz);
    furi_hal_subghz_write_switches(sw0, sw1);
    furi_hal_spi_release(&furi_hal_spi_bus_handle_subghz);
}

volatile FuriHalSubGhzCaptureCallback furi_hal_subghz_capture_callback = NULL;
volatile void* furi_hal_subghz_capture_callback_context = NULL;

static void furi_hal_subghz_capture_edge(void* context, bool level, uint32_t duration, bool timeout) {
    UNUSED(context);
    if(timeout) return;
    FuriHalSubGhzCaptureCallback callback = furi_hal_subghz_capture_callback;
    if(!callback) return;
    if(furi_hal_subghz.async_mirror_pin != NULL)
        furi_hal_gpio_write(furi_hal_subghz.async_mirror_pin, !level);
    callback(level, duration, (void*)furi_hal_subghz_capture_callback_context);
}

void furi_hal_subghz_start_async_rx(FuriHalSubGhzCaptureCallback callback, void* context) {
    if(furi_hal_subghz.state == SubGhzStateBroken) return; /* no CC1101 */
    furi_check(furi_hal_subghz.state == SubGhzStateIdle);
    furi_check(callback);

    furi_hal_subghz.state = SubGhzStateAsyncRx;

    furi_hal_subghz_capture_callback = callback;
    furi_hal_subghz_capture_callback_context = context;

    if(furi_hal_subghz.async_mirror_pin != NULL) {
        furi_hal_gpio_write(furi_hal_subghz.async_mirror_pin, false);
        furi_hal_gpio_init(
            furi_hal_subghz.async_mirror_pin, GpioModeOutputPushPull, GpioPullNo, GpioSpeedVeryHigh);
    }

    // Switch to RX, then follow GD0 (serial data out, IOCFG0 set by the preset)
    furi_hal_subghz_rx();
    if(cp0_gpio_capture_start(&gpio_cc1101_g0, GpioPullNo, 0, furi_hal_subghz_capture_edge, NULL)) {
        /* TIM2 input filter on the Flipper: FDIV32_N8 = 16 us */
        cp0_gpio_capture_set_filter(&gpio_cc1101_g0, FURI_HAL_SUBGHZ_CAPTURE_FILTER_US);
    } else {
        FURI_LOG_E(TAG, "GD0 capture unavailable");
    }
}

void furi_hal_subghz_stop_async_rx(void) {
    if(furi_hal_subghz.state == SubGhzStateBroken) return; /* no CC1101 */
    furi_check(furi_hal_subghz.state == SubGhzStateAsyncRx);
    furi_hal_subghz.state = SubGhzStateIdle;

    // Shutdown radio
    furi_hal_subghz_idle();

    cp0_gpio_capture_stop(&gpio_cc1101_g0);
    furi_hal_subghz_capture_callback = NULL;

    if(furi_hal_subghz.async_mirror_pin != NULL) {
        furi_hal_gpio_init(
            furi_hal_subghz.async_mirror_pin, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    }

    furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
}

typedef enum {
    FuriHalSubGhzAsyncTxMiddlewareStateIdle,
    FuriHalSubGhzAsyncTxMiddlewareStateReset,
    FuriHalSubGhzAsyncTxMiddlewareStateRun,
} FuriHalSubGhzAsyncTxMiddlewareState;

typedef struct {
    FuriHalSubGhzAsyncTxMiddlewareState state;
    bool is_odd_level;
    uint32_t adder_duration;
} FuriHalSubGhzAsyncTxMiddleware;

typedef struct {
    Cp0PulseTx* player;
    FuriHalSubGhzAsyncTxCallback callback;
    void* callback_context;
    uint64_t duty_high;
    uint64_t duty_low;
    bool level; /* level of the next sample */
    FuriHalSubGhzAsyncTxMiddleware middleware;
} FuriHalSubGhzAsyncTx;

static FuriHalSubGhzAsyncTx furi_hal_subghz_async_tx = {0};

void furi_hal_subghz_async_tx_middleware_idle(FuriHalSubGhzAsyncTxMiddleware* middleware) {
    middleware->state = FuriHalSubGhzAsyncTxMiddlewareStateIdle;
    middleware->is_odd_level = false;
    middleware->adder_duration = 0;
}

static inline uint32_t furi_hal_subghz_async_tx_middleware_get_duration(
    FuriHalSubGhzAsyncTxMiddleware* middleware,
    FuriHalSubGhzAsyncTxCallback callback) {
    uint32_t ret = 0;
    bool is_level = false;

    if(middleware->state == FuriHalSubGhzAsyncTxMiddlewareStateReset) return 0;

    while(1) {
        LevelDuration ld = callback(furi_hal_subghz_async_tx.callback_context);
        if(level_duration_is_reset(ld)) {
            middleware->state = FuriHalSubGhzAsyncTxMiddlewareStateReset;
            if(!middleware->is_odd_level) {
                return 0;
            } else {
                return middleware->adder_duration;
            }
        } else if(level_duration_is_wait(ld)) {
            middleware->is_odd_level = !middleware->is_odd_level;
            ret = middleware->adder_duration + FURI_HAL_SUBGHZ_ASYNC_TX_GUARD_TIME;
            middleware->adder_duration = 0;
            return ret;
        }

        is_level = level_duration_get_level(ld);

        if(middleware->state == FuriHalSubGhzAsyncTxMiddlewareStateIdle) {
            if(is_level != middleware->is_odd_level) {
                middleware->state = FuriHalSubGhzAsyncTxMiddlewareStateRun;
                middleware->is_odd_level = is_level;
                middleware->adder_duration = 0;
            } else {
                continue;
            }
        }

        if(middleware->state == FuriHalSubGhzAsyncTxMiddlewareStateRun) {
            if(is_level == middleware->is_odd_level) {
                middleware->adder_duration += level_duration_get_duration(ld);
                continue;
            } else {
                middleware->is_odd_level = is_level;
                ret = middleware->adder_duration;
                middleware->adder_duration = level_duration_get_duration(ld);
                return ret;
            }
        }
    }
}

/* Same samples as the DMA refill: alternating durations starting high, 0 ends. */
static size_t furi_hal_subghz_async_tx_refill(void* context, Cp0Pulse* buffer, size_t max, bool* end) {
    UNUSED(context);
    size_t count = 0;
    while(count < max) {
        uint32_t duration = furi_hal_subghz_async_tx_middleware_get_duration(
            &furi_hal_subghz_async_tx.middleware, furi_hal_subghz_async_tx.callback);
        if(duration == 0) {
            *end = true;
            break;
        }
        if(duration < 2) duration = 2;
        buffer[count].duration_us = duration;
        buffer[count].level = furi_hal_subghz_async_tx.level;
        buffer[count].mark = false;
        if(furi_hal_subghz_async_tx.level) {
            furi_hal_subghz_async_tx.duty_high += duration;
        } else {
            furi_hal_subghz_async_tx.duty_low += duration;
        }
        furi_hal_subghz_async_tx.level = !furi_hal_subghz_async_tx.level;
        count++;
    }
    return count;
}

bool furi_hal_subghz_start_async_tx(FuriHalSubGhzAsyncTxCallback callback, void* context) {
    if(furi_hal_subghz.state == SubGhzStateBroken) return false; /* no CC1101 */
    furi_check(furi_hal_subghz.state == SubGhzStateIdle);
    furi_check(callback);

    //If transmission is prohibited by regional settings
    if(furi_hal_subghz.regulation != SubGhzRegulationTxRx) return false;

    furi_hal_subghz_async_tx.callback = callback;
    furi_hal_subghz_async_tx.callback_context = context;

    furi_hal_subghz.state = SubGhzStateAsyncTx;

    furi_hal_subghz_async_tx.duty_low = 0;
    furi_hal_subghz_async_tx.duty_high = 0;
    furi_hal_subghz_async_tx.level = true;

    // GD0 becomes the serial data input of the CC1101 (IOCFG0 from the preset)
    furi_hal_gpio_write(&gpio_cc1101_g0, false);
    furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeOutputPushPull, GpioPullNo, GpioSpeedVeryHigh);

    furi_hal_subghz_async_tx_middleware_idle(&furi_hal_subghz_async_tx.middleware);

#ifdef FURI_HAL_SUBGHZ_TX_GPIO
    furi_hal_gpio_write(&FURI_HAL_SUBGHZ_TX_GPIO, true);
#endif
    furi_hal_subghz_tx();

    furi_hal_subghz_async_tx.player = cp0_pulse_tx_start(
        &gpio_cc1101_g0, 0, 0.f, false, furi_hal_subghz_async_tx_refill, NULL);
    if(!furi_hal_subghz_async_tx.player) {
        FURI_LOG_E(TAG, "Async TX player failed to start");
    }

    return true;
}

bool furi_hal_subghz_is_async_tx_complete(void) {
    return (furi_hal_subghz.state == SubGhzStateAsyncTx) &&
           (!furi_hal_subghz_async_tx.player ||
            cp0_pulse_tx_is_done(furi_hal_subghz_async_tx.player));
}

void furi_hal_subghz_stop_async_tx(void) {
    if(furi_hal_subghz.state == SubGhzStateBroken) return; /* no CC1101 */
    furi_check(furi_hal_subghz.state == SubGhzStateAsyncTx);

    // Shutdown radio
    furi_hal_subghz_idle();

    cp0_pulse_tx_stop(furi_hal_subghz_async_tx.player);
    furi_hal_subghz_async_tx.player = NULL;

    // Deinitialize GPIO
    furi_hal_gpio_init(&gpio_cc1101_g0, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
#ifdef FURI_HAL_SUBGHZ_TX_GPIO
    furi_hal_gpio_write(&FURI_HAL_SUBGHZ_TX_GPIO, false);
#endif

    float duty_cycle =
        100.0f * (float)furi_hal_subghz_async_tx.duty_high /
        ((float)furi_hal_subghz_async_tx.duty_low + (float)furi_hal_subghz_async_tx.duty_high);
    FURI_LOG_D(
        TAG,
        "Async TX Radio stats: on %0.0fus, off %0.0fus, DutyCycle: %0.0f%%",
        (double)furi_hal_subghz_async_tx.duty_high,
        (double)furi_hal_subghz_async_tx.duty_low,
        (double)duty_cycle);

    furi_hal_subghz.state = SubGhzStateIdle;
}
