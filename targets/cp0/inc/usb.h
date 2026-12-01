#pragma once
/* libusb_stm32's usb.h minus the STM32 driver selection: on CardputerZero the
 * USB device side is Linux configfs gadget (see furi_hal_usb.c), we only need
 * the descriptor types used by Flipper's USB interface definitions. */
#include <stdint.h>
#include <stdbool.h>
#include <usbd_core.h>
#include <usb_std.h>
