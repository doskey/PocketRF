#include "cp0_expansion_stub.h"

#include <furi.h>
#include <furi_hal_serial_types.h>

#define RECORD_EXPANSION "expansion"

/* Opaque to callers; the real service's layout is irrelevant to the stub. */
typedef struct Expansion Expansion;
static int cp0_expansion_dummy;

void cp0_expansion_stub_init(void) {
    furi_record_create(RECORD_EXPANSION, &cp0_expansion_dummy);
}

/* --- public expansion API, as no-ops (signatures match expansion.h) --- */

void expansion_enable(Expansion* instance) {
    UNUSED(instance);
}

void expansion_disable(Expansion* instance) {
    UNUSED(instance);
}

bool expansion_is_connected(Expansion* instance) {
    UNUSED(instance);
    return false;
}

void expansion_set_listen_serial(Expansion* instance, FuriHalSerialId serial_id) {
    UNUSED(instance);
    UNUSED(serial_id);
}
