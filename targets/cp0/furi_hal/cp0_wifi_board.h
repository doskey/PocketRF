/* Virtual WiFi "board" for the CardputerZero.
 *
 * Flipper Zero WiFi apps talk to an ESP32/ESP8266 companion board over the
 * EXT UART (pins 13/14). The CardputerZero has no such board, but it does have
 * a built-in WiFi chip (BCM43439 via brcmfmac). This module emulates the board
 * firmwares those apps expect and backs them with the Linux WiFi stack
 * (nl80211 through `iw` / `nmcli`), so the apps run unmodified: when a known
 * WiFi app is the foreground app, furi_hal_serial routes the USART to this
 * module instead of a real TTY.
 *
 * The CardputerZero port runs every furi task on a single OS thread, so the
 * backend never blocks: sub-processes are run with a non-blocking pipe and
 * furi_delay_ms() yields between polls (see cp0_wifi_proc.c). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    Cp0WifiProtoNone = 0,
    Cp0WifiProtoWfsm, /* [WiFi] Scanner (FlipperZeroWiFiModule, WFSM_0.1) */
    Cp0WifiProtoWifiMap, /* WIFI Mapping (passive UART text dump) */
    Cp0WifiProtoIfttt, /* IFTTT Btn (config + "send" -> HTTP webhook)  */
    Cp0WifiProtoMarauder, /* [ESP32] WiFi Marauder (CLI terminal) */
    Cp0WifiProtoPwn, /* Flipagotchi / Pwnpal (pwnagotchi display; keep-alive) */
    Cp0WifiProtoEvilPortal, /* Evil Portal (open AP + captive portal) */
    Cp0WifiProtoSshRunner, /* SSH Runner (framed UART link emulated over built-in WiFi + ssh) */
} Cp0WifiProto;

/* Loader hook: called before an app thread starts, with the app's (English)
 * manifest name. Selects the matching board protocol, or none. */
void cp0_wifi_board_select_by_app(const char* app_name);

/* True while a virtual board is selected for the foreground app. */
bool cp0_wifi_board_active(void);

/* furi_hal_serial glue (USART only, when a board is active). */
void cp0_wifi_board_attach(void); /* on furi_hal_serial_init  */
void cp0_wifi_board_detach(void); /* on furi_hal_serial_deinit */
void cp0_wifi_board_tx(const uint8_t* data, size_t len); /* app  -> board */
bool cp0_wifi_board_rx_available(void);
size_t cp0_wifi_board_rx(uint8_t* out, size_t max); /* board -> app */
