#pragma once
/* CardputerZero GPIO extras: timestamped edge capture and pthread-safe line
 * access, used by the radio, infrared and iButton backends. */
#include <furi_hal_gpio.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Edge capture with kernel timestamps (stand-in for timer input capture).
 *  The callback runs in the IRQ thread with the level of the period that just
 *  ended and its length. `timeout_us` > 0 also reports a quiet line once, as
 *  (current level, elapsed) with `timeout` set. */
typedef void (*Cp0GpioCaptureCallback)(void* context, bool level, uint32_t duration_us, bool timeout);
bool cp0_gpio_capture_start(
    const GpioPin* pin,
    int pull,
    uint32_t timeout_us,
    Cp0GpioCaptureCallback callback,
    void* context);
void cp0_gpio_capture_stop(const GpioPin* pin);
void cp0_gpio_capture_set_timeout(const GpioPin* pin, uint32_t timeout_us);
/** Glitch filter like a timer input filter: a level must hold `filter_us`
 *  to count, and shorter pulses vanish with both their edges. 0 turns it off
 *  (the default after cp0_gpio_capture_start). */
void cp0_gpio_capture_set_filter(const GpioPin* pin, uint32_t filter_us);

/** SoC line behind a pin (Cap roles resolved through the Cap configuration),
 *  or -1 when there is none. */
int cp0_gpio_soc_line(const GpioPin* pin);

/** Line request fd of an SoC pin set up by furi_hal_gpio_init (or -1). */
int cp0_gpio_line_fd(const GpioPin* pin);
/** Set a line by fd. Safe from plain pthreads. */
void cp0_gpio_line_set(int fd, bool state);
/** Read a line by fd. Safe from plain pthreads. */
bool cp0_gpio_line_get(int fd);

#ifdef __cplusplus
}
#endif
