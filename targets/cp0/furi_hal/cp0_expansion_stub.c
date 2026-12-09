#include "cp0_expansion_stub.h"

#include <furi.h>

#define RECORD_EXPANSION "expansion"

/* The real expansion service (upstream/applications/services/expansion) is
 * compiled in: it provides expansion_enable/disable/... and normally creates
 * RECORD_EXPANSION in its on-system-start hook. This is only a safety net: if
 * that startup is ever not registered, create the record with a dummy so a
 * WiFi app's furi_record_open(RECORD_EXPANSION) does not block forever. It runs
 * after flipper_init() (i.e. after on-system-start hooks), so the guard keeps
 * us from double-creating the record. */
static int cp0_expansion_dummy;

void cp0_expansion_stub_init(void) {
    if(!furi_record_exists(RECORD_EXPANSION)) {
        furi_record_create(RECORD_EXPANSION, &cp0_expansion_dummy);
    }
}
