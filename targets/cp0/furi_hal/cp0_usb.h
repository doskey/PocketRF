#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
/* Internal glue between furi_hal_usb.c and the per-interface backends. */
#include <furi_hal_usb.h>
#include <furi_hal_usb_hid.h>
#include <cp0_usb_gadget.h>

#define CP0_USB_SERIAL "pocketrf"

/* Each backend adds its functions to the gadget config, then starts after bind. */
void cp0_usb_cdc_describe(Cp0GadgetConfig* config, uint8_t ports);
void cp0_usb_cdc_start(size_t first_function, uint8_t ports);
void cp0_usb_cdc_stop(void);

void cp0_usb_hid_describe(Cp0GadgetConfig* config, const FuriHalUsbHidConfig* hid_config);
void cp0_usb_hid_start(size_t function);
void cp0_usb_hid_stop(void);

void cp0_usb_u2f_describe(Cp0GadgetConfig* config);
void cp0_usb_u2f_start(size_t function);
void cp0_usb_u2f_stop(void);
