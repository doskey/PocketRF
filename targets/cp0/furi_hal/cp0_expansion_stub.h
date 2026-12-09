/* Minimal stand-in for the Flipper "expansion" service.
 *
 * The real expansion_start service (applications/services/expansion) drives the
 * EXT-UART module auto-detect handshake on real hardware. PocketRF does not
 * build it, so its RECORD_EXPANSION and expansion_* API are missing and any app
 * that frees the UART through them (e.g. [WiFi] Scanner) fails to load. The
 * CardputerZero has no detachable module and WiFi apps reach the built-in WiFi
 * through the in-process virtual board, so this stub just satisfies the API:
 * it registers the record and makes expansion_enable/disable no-ops. */
#pragma once

void cp0_expansion_stub_init(void); /* create RECORD_EXPANSION at startup */
