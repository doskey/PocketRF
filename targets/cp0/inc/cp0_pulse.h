#pragma once
/* Timed pulse output on an SoC GPIO, the CardputerZero stand-in for Flipper's
 * "timer + DMA" signal generation (Sub-GHz async TX, IR TX, iButton emulation).
 *
 * A realtime pthread plays a ring of {level, duration} entries on the line.
 * The ring is refilled from furi context: once at start, then from the IRQ
 * thread every tick, like DMA half-transfer interrupts on the Flipper. */
#include <furi_hal_gpio.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t duration_us;
    bool level;
    bool mark; /**< report through the mark callback once this entry has been played */
} Cp0Pulse;

/** Called in furi context (IRQ thread) once per played entry with `mark` set. */
typedef void (*Cp0PulseMarkCallback)(void* context);

/** Fill up to `max` entries. Set *end when the stream is over (entries written
 *  in the same call are still played). Runs in furi context. */
typedef size_t (*Cp0PulseRefill)(void* context, Cp0Pulse* buffer, size_t max, bool* end);

typedef struct Cp0PulseTx Cp0PulseTx;

/** Start playing on `pin`, which must already be an output.
 *  carrier_hz > 0 modulates high periods with a square carrier (IR). */
Cp0PulseTx* cp0_pulse_tx_start(
    const GpioPin* pin,
    uint32_t carrier_hz,
    float duty_cycle,
    bool idle_level,
    Cp0PulseRefill refill,
    void* context);

/** Set the mark callback (call right after start). */
void cp0_pulse_tx_set_mark_callback(Cp0PulseTx* tx, Cp0PulseMarkCallback callback, void* context);

/** True once the whole stream has been played. */
bool cp0_pulse_tx_is_done(Cp0PulseTx* tx);

/** Number of underruns seen so far (ring ran dry before the stream ended). */
uint32_t cp0_pulse_tx_underruns(Cp0PulseTx* tx);

/** Stop (if still running), join the thread and free. Leaves the idle level. */
void cp0_pulse_tx_stop(Cp0PulseTx* tx);

#ifdef __cplusplus
}
#endif
