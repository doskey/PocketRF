/* CardputerZero pin map for Flipper's named GPIOs.
 *
 * EXT 2.54-14P header (BCM GPIO numbers), mapped onto Flipper's external
 * connector roles so apps keep working:
 *   Flipper PA7 (MOSI)  -> G10  EXT pin 9     Flipper PC1 (SDA) -> G2   EXT pin 8
 *   Flipper PA6 (MISO)  -> G9   EXT pin 11    Flipper PC0 (SCL) -> G3   EXT pin 10
 *   Flipper PB3 (SCK)   -> G11  EXT pin 7     Flipper TX        -> G14  EXT pin 12
 *   Flipper PA4 (CS)    -> G7   EXT pin 13    Flipper RX        -> G15  EXT pin 14
 *   Flipper PB2         -> G22  EXT pin 5     Flipper PC3       -> G26  EXT pin 1
 * The Cap's signals are role pins (CAP below): the lines behind them come from
 * the Cap configuration (Settings > Cap pins, cp0_cap_config.h). The official
 * CC1101 Cap uses G15 (GDO0), G14 (RF_SW0), G26 (Cap power), G22 (NFC CS) and
 * G23 (NFC IRQ); while a Cap uses a line, the EXT pin entries below cannot
 * drive it.
 */
#include <furi_hal_resources.h>
#include <cp0_gpio.h>
#include <cp0_cap_config.h>
#include <furi.h>
#include <string.h>
#include <strings.h>

#define SOC(line)    {.port = &cp0_gpio_chip_soc, .pin = (line)}
#define BUTTON(key)  {.port = &cp0_gpio_chip_buttons, .pin = (key)}
#define ABSENT       {.port = &cp0_gpio_chip_absent, .pin = 0}
#define SPI_CS(dev)  {.port = &cp0_gpio_chip_spi_cs, .pin = (dev)}
#define CAP(role)    {.port = &cp0_gpio_chip_cap, .pin = (role)}

const GpioPin gpio_swdio = ABSENT;
const GpioPin gpio_swclk = ABSENT;

const GpioPin gpio_vibro = ABSENT;
const GpioPin gpio_ibutton = CAP(Cp0CapRoleIbutton); /* DIY 1-Wire probe, G22 without a Cap */

const GpioPin gpio_cc1101_g0 = CAP(Cp0CapRoleGdo0);
const GpioPin gpio_rf_sw_0 = CAP(Cp0CapRoleAntSw0);

/* SPI chip selects belong to the kernel spidev devices (furi_hal_spi_config.c) */
const GpioPin gpio_subghz_cs = SPI_CS(0);
const GpioPin gpio_display_cs = ABSENT;
const GpioPin gpio_display_rst_n = ABSENT;
const GpioPin gpio_display_di = ABSENT;
const GpioPin gpio_sdcard_cs = ABSENT;
const GpioPin gpio_sdcard_cd = ABSENT;
const GpioPin gpio_nfc_cs = SPI_CS(1);

const GpioPin gpio_button_up = BUTTON(InputKeyUp);
const GpioPin gpio_button_down = BUTTON(InputKeyDown);
const GpioPin gpio_button_right = BUTTON(InputKeyRight);
const GpioPin gpio_button_left = BUTTON(InputKeyLeft);
const GpioPin gpio_button_ok = BUTTON(InputKeyOk);
const GpioPin gpio_button_back = BUTTON(InputKeyBack);

const GpioPin gpio_spi_d_miso = ABSENT;
const GpioPin gpio_spi_d_mosi = ABSENT;
const GpioPin gpio_spi_d_sck = ABSENT;
/* SPI0 data lines stay with the kernel driver; reading MISO gives "ready". */
const GpioPin gpio_spi_r_miso = ABSENT;
const GpioPin gpio_spi_r_mosi = ABSENT;
const GpioPin gpio_spi_r_sck = ABSENT;

const GpioPin gpio_ext_pc0 = SOC(3);
const GpioPin gpio_ext_pc1 = SOC(2);
const GpioPin gpio_ext_pc3 = SOC(26);
const GpioPin gpio_ext_pb2 = SOC(22);
const GpioPin gpio_ext_pb3 = SOC(11);
const GpioPin gpio_ext_pa4 = SOC(7);
const GpioPin gpio_ext_pa6 = SOC(9);
const GpioPin gpio_ext_pa7 = SOC(10);

const GpioPin gpio_nfc_irq_rfid_pull = CAP(Cp0CapRoleNfcIrq);
const GpioPin gpio_rfid_carrier_out = ABSENT;
const GpioPin gpio_rfid_data_in = ABSENT;
const GpioPin gpio_rfid_carrier = ABSENT;

const GpioPin gpio_infrared_rx = SOC(13);
const GpioPin gpio_infrared_tx = SOC(12);

const GpioPin gpio_usart_tx = SOC(14);
const GpioPin gpio_usart_rx = SOC(15);

const GpioPin gpio_i2c_power_sda = ABSENT;
const GpioPin gpio_i2c_power_scl = ABSENT;

const GpioPin gpio_speaker = ABSENT;

const GpioPin gpio_periph_power = ABSENT;

const GpioPin gpio_usb_dm = ABSENT;
const GpioPin gpio_usb_dp = ABSENT;

const InputPin input_pins[] = {
    {.gpio = &gpio_button_up, .key = InputKeyUp, .inverted = false, .name = "Up"},
    {.gpio = &gpio_button_down, .key = InputKeyDown, .inverted = false, .name = "Down"},
    {.gpio = &gpio_button_right, .key = InputKeyRight, .inverted = false, .name = "Right"},
    {.gpio = &gpio_button_left, .key = InputKeyLeft, .inverted = false, .name = "Left"},
    {.gpio = &gpio_button_ok, .key = InputKeyOk, .inverted = false, .name = "OK"},
    {.gpio = &gpio_button_back, .key = InputKeyBack, .inverted = false, .name = "Back"},
};

const size_t input_pins_count = COUNT_OF(input_pins);

/* `number` is the CardputerZero EXT header pin number. */
const GpioPinRecord gpio_pins[] = {
    {.pin = &gpio_ext_pc3, .name = "G26", .channel = FuriHalAdcChannelNone, .number = 1, .debug = false},
    {.pin = &gpio_ext_pb2, .name = "G22", .channel = FuriHalAdcChannelNone, .number = 5, .debug = false},
    {.pin = &gpio_ext_pb3, .name = "G11", .channel = FuriHalAdcChannelNone, .number = 7, .debug = false},
    {.pin = &gpio_ext_pc1, .name = "G2", .channel = FuriHalAdcChannelNone, .number = 8, .debug = false},
    {.pin = &gpio_ext_pa7, .name = "G10", .channel = FuriHalAdcChannelNone, .number = 9, .debug = false},
    {.pin = &gpio_ext_pc0, .name = "G3", .channel = FuriHalAdcChannelNone, .number = 10, .debug = false},
    {.pin = &gpio_ext_pa6, .name = "G9", .channel = FuriHalAdcChannelNone, .number = 11, .debug = false},
    {.pin = &gpio_usart_tx, .name = "G14", .channel = FuriHalAdcChannelNone, .number = 12, .debug = true},
    {.pin = &gpio_ext_pa4, .name = "G7", .channel = FuriHalAdcChannelNone, .number = 13, .debug = false},
    {.pin = &gpio_usart_rx, .name = "G15", .channel = FuriHalAdcChannelNone, .number = 14, .debug = true},
};

const size_t gpio_pins_count = COUNT_OF(gpio_pins);

void furi_hal_resources_init_early(void) {
}

void furi_hal_resources_deinit_early(void) {
}

void furi_hal_resources_init(void) {
}

int32_t furi_hal_resources_get_ext_pin_number(const GpioPin* gpio) {
    for(size_t i = 0; i < gpio_pins_count; i++) {
        if(gpio_pins[i].pin->port == gpio->port && gpio_pins[i].pin->pin == gpio->pin) {
            return gpio_pins[i].number;
        }
    }
    return -1;
}

const GpioPinRecord* furi_hal_resources_pin_by_name(const char* name) {
    for(size_t i = 0; i < gpio_pins_count; i++) {
        if(strcasecmp(name, gpio_pins[i].name) == 0) return &gpio_pins[i];
    }
    return NULL;
}

const GpioPinRecord* furi_hal_resources_pin_by_number(uint8_t number) {
    for(size_t i = 0; i < gpio_pins_count; i++) {
        if(gpio_pins[i].number == number) return &gpio_pins[i];
    }
    return NULL;
}
