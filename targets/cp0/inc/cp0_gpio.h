#pragma once
/* CardputerZero GPIO model behind Flipper's GpioPin {port, pin}.
 *
 *  - Cp0GpioKindSoc:     BCM2837 GPIO line `pin` on /dev/gpiochip0 (EXT header, Cap lines)
 *  - Cp0GpioKindButton:  virtual Flipper button `pin` (InputKey), driven by the keyboard
 *  - Cp0GpioKindAbsent:  a Flipper-only signal with no counterpart (reads 0, writes ignored)
 *  - Cp0GpioKindSpiCs:   chip select of spidev device `pin` (see furi_hal_spi.c); the
 *                        kernel drives the real CS line, writes open/close a transaction
 *  - Cp0GpioKindCapRole: Cap signal `pin` (Cp0CapRole); resolves to the SoC line the
 *                        Cap configuration gives it (cp0_cap_config.h), absent if none.
 *                        SoC lines that the Cap uses can only be reached this way.
 */
#include <cp0_stm32_shim.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    Cp0GpioKindAbsent,
    Cp0GpioKindSoc,
    Cp0GpioKindButton,
    Cp0GpioKindSpiCs,
    Cp0GpioKindCapRole,
} Cp0GpioKind;

struct Cp0GpioChip {
    Cp0GpioKind kind;
    const char* name;
};

extern GPIO_TypeDef cp0_gpio_chip_absent;
extern GPIO_TypeDef cp0_gpio_chip_soc;
extern GPIO_TypeDef cp0_gpio_chip_buttons;
extern GPIO_TypeDef cp0_gpio_chip_spi_cs;
extern GPIO_TypeDef cp0_gpio_chip_cap;

/** Chip select change of spidev device `index`, implemented by furi_hal_spi.c. */
void cp0_spi_cs_write(uint16_t index, bool state);

/** Called by the keyboard backend (from a furi thread) when a button changes. */
void cp0_gpio_button_set(uint8_t button, bool pressed);

/** Deliver pending SoC GPIO edge interrupts. Call periodically from a furi thread. */
void cp0_gpio_poll(void);



#ifdef __cplusplus
}
#endif
