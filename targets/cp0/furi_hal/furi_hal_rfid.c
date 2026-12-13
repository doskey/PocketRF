/* 125 kHz RFID: CardputerZero has no 125 kHz front end. The timer/comparator
 * calls below stay inert (iButton uses the comparator API; app-pack tools that
 * drive the coil directly find nothing). The 125 kHz RFID app goes through an
 * external reader instead: the reader calls at the end, and the worker modes
 * in targets/cp0/lfrfid. */
#include <furi.h>
#include <furi_hal_rfid.h>
#include <cp0_lf.h>

void furi_hal_rfid_init(void) {
}

void furi_hal_rfid_pins_reset(void) {
}

void furi_hal_rfid_pin_pull_release(void) {
}

void furi_hal_rfid_pin_pull_pulldown(void) {
}

void furi_hal_rfid_tim_read_start(float freq, float duty_cycle) {
    UNUSED(freq);
    UNUSED(duty_cycle);
}

void furi_hal_rfid_tim_read_pause(void) {
}

void furi_hal_rfid_tim_read_continue(void) {
}

void furi_hal_rfid_tim_read_stop(void) {
}

void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_rfid_tim_read_capture_stop(void) {
}

void furi_hal_rfid_tim_emulate_dma_start(uint32_t* duration, uint32_t* pulse, size_t length, FuriHalRfidDMACallback callback, void* context) {
    UNUSED(duration);
    UNUSED(pulse);
    UNUSED(length);
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_rfid_tim_emulate_dma_stop(void) {
}

void furi_hal_rfid_set_read_period(uint32_t period) {
    UNUSED(period);
}

void furi_hal_rfid_set_read_pulse(uint32_t pulse) {
    UNUSED(pulse);
}

void furi_hal_rfid_comp_start(void) {
}

void furi_hal_rfid_comp_stop(void) {
}

void furi_hal_rfid_comp_set_callback(FuriHalRfidCompCallback callback, void* context) {
    UNUSED(callback);
    UNUSED(context);
}

void furi_hal_rfid_field_detect_start(void) {
}

void furi_hal_rfid_field_detect_stop(void) {
}

bool furi_hal_rfid_field_is_present(uint32_t* frequency) {
    UNUSED(frequency);
    return false;
}


bool furi_hal_rfid_reader_detect(void) {
    return cp0_lf_detect() != Cp0LfReaderNone;
}

const char* furi_hal_rfid_reader_name(void) {
    return cp0_lf_reader_name(cp0_lf_reader());
}

uint32_t furi_hal_rfid_reader_caps(void) {
    uint32_t caps = cp0_lf_caps();
    uint32_t out = 0;
    if(caps & Cp0LfCanRead) out |= FuriHalRfidReaderCanRead;
    if(caps & Cp0LfCanEmulate) out |= FuriHalRfidReaderCanEmulate;
    if(caps & Cp0LfCanWriteT5577) out |= FuriHalRfidReaderCanWrite;
    return out;
}

bool furi_hal_rfid_reader_can_read(const char* protocol_name) {
    return cp0_lf_can_read_protocol(protocol_name);
}

bool furi_hal_rfid_reader_can_emulate(const char* protocol_name) {
    return cp0_lf_can_emulate_protocol(protocol_name);
}

void furi_hal_rfid_reader_release(void) {
    cp0_lf_release();
}
