/* Safety net for the Flipper "expansion" service record.
 *
 * The real expansion service (applications/services/expansion) IS compiled in
 * and provides the expansion_* API and normally creates RECORD_EXPANSION in its
 * on-system-start hook, so WiFi apps that open that record load fine. This stub
 * does NOT reimplement the API; it only creates RECORD_EXPANSION as a fallback
 * (guarded by furi_record_exists) in case that startup hook is ever not
 * registered, so furi_record_open(RECORD_EXPANSION) can't block forever. Run it
 * after flipper_init() (i.e. after the real service's hook). */
#pragma once

void cp0_expansion_stub_init(void); /* create RECORD_EXPANSION if missing */
