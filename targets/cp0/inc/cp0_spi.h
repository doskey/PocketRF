/* CardputerZero additions to the SPI HAL (spidev on SPI0). */
#pragma once

#include <furi_hal_spi_types.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Shortest stream that cp0_spi_tx_unselected() clocks out without gaps.
 *
 * The BCM2835 SPI controller idles one clock after every byte when the CPU
 * feeds it (polled and interrupt mode). Only DMA runs the clock without gaps,
 * and the kernel driver uses DMA from 96 bytes on. The length must also be a
 * multiple of 4: the bytes past the last whole word go out by CPU first.
 */
#define CP0_SPI_GAPLESS_MIN_SIZE (96U)
#define CP0_SPI_GAPLESS_ALIGN    (4U)

/** Largest stream cp0_spi_tx_unselected() takes (one spidev message). */
#define CP0_SPI_UNSELECTED_MAX_SIZE (4096U)

/** Hold SPI0 SCLK high as a GPIO output (true), or give it back to SPI0.
 *
 * For a session in ST25R3916 transparent mode, where SCLK enables the chip's
 * receiver. No SPI0 transfer may run while it is held except
 * cp0_spi_stream() on a cp0_spi_no_cs() handle (the panel is held off with
 * cp0_display_hold()).
 *
 * @return false without /dev/gpiomem
 */
bool cp0_spi_sclk_hold(bool hold);

/** The BCM2835 GPIO registers through /dev/gpiomem, or NULL without them. */
volatile uint32_t* cp0_gpio_regs(void);

/** Leave the handle's chip unselected for every transfer (true), or back to
 * normal. For a whole ST25R3916 transparent-mode session, where SCLK is held
 * (cp0_spi_sclk_hold) and only cp0_spi_stream() runs on the handle. */
bool cp0_spi_no_cs(const FuriHalSpiBusHandle* handle, bool on);

/** Clock one stream out on MOSI at `speed_hz` in a cp0_spi_no_cs() session:
 * one spidev message, nothing before or after it. */
bool cp0_spi_stream(
    const FuriHalSpiBusHandle* handle,
    const uint8_t* stream,
    size_t size,
    uint32_t speed_hz);

/** Clock a bit stream out on MOSI while the handle's chip is not selected.
 *
 * Sends `before` with the chip selected, then `stream` at `speed_hz` with its
 * chip select left high, then `after` with the chip selected again. The
 * shared bus is held for the whole sequence, so no panel flush or other
 * transfer puts its data on MOSI in between, and it runs in a critical
 * section, so no task switch delays `after`. `after` is sent even when an
 * earlier step failed.
 *
 * This is how the ST25R3916 transparent mode works: after its Transparent
 * mode command, and while its chip select stays high, the chip takes MOSI as
 * the modulator input; selecting it again ends the mode.
 *
 * In that mode the chip also reads SCLK, and only modulates while it is
 * high. The SPI controller would pull it low in the middle of every bit, so
 * the pin is held high for the stream: it is switched to a GPIO output
 * through /dev/gpiomem and given back to SPI0 right after. The controller
 * still shifts MOSI out meanwhile. Without /dev/gpiomem SCLK toggles as
 * usual, which halves every modulation pulse (about one frame in nine then
 * fails at the reader); that is logged once.
 *
 * The caller holds the handle (furi_hal_spi_acquire) and has no transaction
 * open on it. Make `stream` at least CP0_SPI_GAPLESS_MIN_SIZE bytes and a
 * multiple of CP0_SPI_GAPLESS_ALIGN when its timing matters.
 *
 * @return true when all three parts were sent
 */
bool cp0_spi_tx_unselected(
    const FuriHalSpiBusHandle* handle,
    uint8_t before,
    const uint8_t* stream,
    size_t size,
    uint32_t speed_hz,
    uint8_t after);

#ifdef __cplusplus
}
#endif
