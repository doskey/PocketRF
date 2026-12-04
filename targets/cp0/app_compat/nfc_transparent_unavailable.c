/* digital_sequence and signal_reader drive the ST25R3916 "transparent mode"
 * pins with STM32 timers and DMA at 1/13.56 MHz resolution. Upstream uses
 * them for NFC emulation with custom framing: MIFARE Classic custom parity
 * and the ISO15693/SLIX listeners. Linux userspace cannot time that. MIFARE
 * Classic frames are sent with the chip's own framing instead (see
 * furi_hal_nfc_iso14443a_listener_tx_custom_parity), so these stand-ins are
 * left to the ISO15693 listener, which stays silent. */
#include <digital_signal/digital_sequence.h>
#include <signal_reader/signal_reader.h>
#include <furi.h>

#define TAG "NfcTransparent"

struct DigitalSequence {
    uint32_t unused;
};

struct SignalReader {
    uint32_t unused;
};

static void transparent_warn(void) {
    static bool warned = false;
    if(!warned) {
        warned = true;
        FURI_LOG_W(TAG, "NFC transparent mode is not available on CardputerZero");
    }
}

DigitalSequence* digital_sequence_alloc(uint32_t size, const GpioPin* gpio) {
    UNUSED(size);
    UNUSED(gpio);
    return malloc(sizeof(DigitalSequence));
}

void digital_sequence_free(DigitalSequence* sequence) {
    free(sequence);
}

void digital_sequence_register_signal(
    DigitalSequence* sequence,
    uint8_t signal_index,
    const DigitalSignal* signal) {
    UNUSED(sequence);
    UNUSED(signal_index);
    UNUSED(signal);
}

void digital_sequence_add_signal(DigitalSequence* sequence, uint8_t signal_index) {
    UNUSED(sequence);
    UNUSED(signal_index);
}

void digital_sequence_transmit(DigitalSequence* sequence) {
    UNUSED(sequence);
    transparent_warn();
}

void digital_sequence_clear(DigitalSequence* sequence) {
    UNUSED(sequence);
}

SignalReader* signal_reader_alloc(const GpioPin* gpio_pin, uint32_t size) {
    UNUSED(gpio_pin);
    UNUSED(size);
    return malloc(sizeof(SignalReader));
}

void signal_reader_free(SignalReader* instance) {
    free(instance);
}

void signal_reader_set_pull(SignalReader* instance, GpioPull pull) {
    UNUSED(instance);
    UNUSED(pull);
}

void signal_reader_set_polarity(SignalReader* instance, SignalReaderPolarity polarity) {
    UNUSED(instance);
    UNUSED(polarity);
}

void signal_reader_set_sample_rate(
    SignalReader* instance,
    SignalReaderTimeUnit time_unit,
    uint32_t time) {
    UNUSED(instance);
    UNUSED(time_unit);
    UNUSED(time);
}

void signal_reader_set_trigger(SignalReader* instance, SignalReaderTrigger trigger) {
    UNUSED(instance);
    UNUSED(trigger);
}

void signal_reader_start(SignalReader* instance, SignalReaderCallback callback, void* context) {
    UNUSED(instance);
    UNUSED(callback);
    UNUSED(context);
    transparent_warn();
}

void signal_reader_stop(SignalReader* instance) {
    UNUSED(instance);
}
