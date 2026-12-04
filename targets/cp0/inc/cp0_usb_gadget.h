#pragma once
/* Linux USB gadget (configfs + libcomposite) behind Flipper's USB interfaces.
 *
 * The CardputerZero's USB port may already be used by another gadget (for
 * example USB networking). FilpperApp only takes the UDC when an app selects
 * an interface that needs it, and gives it back to the previous gadget when
 * the app switches back to the default interface. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CP0_GADGET_MAX_FUNCTIONS 3

typedef enum {
    Cp0GadgetFunctionAcm,
    Cp0GadgetFunctionHid,
} Cp0GadgetFunctionKind;

typedef struct {
    Cp0GadgetFunctionKind kind;
    /* HID only */
    const uint8_t* report_desc;
    size_t report_desc_size;
    uint16_t report_length;
    uint8_t protocol;
    uint8_t subclass;
} Cp0GadgetFunction;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    const char* manufacturer;
    const char* product;
    const char* serial;
    size_t function_count;
    Cp0GadgetFunction functions[CP0_GADGET_MAX_FUNCTIONS];
} Cp0GadgetConfig;

/** Build the gadget and bind it to the UDC. Blocking (a few ms of sysfs writes). */
bool cp0_gadget_start(const Cp0GadgetConfig* config);

/** Unbind and remove the gadget, then rebind the gadget that had the UDC before. */
void cp0_gadget_stop(void);

/** True while our gadget is bound and the host has configured it. */
bool cp0_gadget_configured(void);

/** True while our gadget is bound (whether or not a host is attached). */
bool cp0_gadget_active(void);

/** Device node of function `index` (/dev/hidgN or /dev/ttyGSN), or NULL. */
const char* cp0_gadget_function_device(size_t index);

#ifdef __cplusplus
}
#endif
