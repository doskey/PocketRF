/* USB CDC ACM ports on gadget ttyGS devices.
 *
 * The device side of Linux ACM cannot see the host's DTR/RTS or line coding,
 * so a port counts as connected (DTR|RTS) while the host has configured the
 * gadget, and the line coding stays at its default. */
#include <furi_hal_usb_cdc.h>
#include <cp0_platform.h>
#include <furi.h>
#include "cp0_usb.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define TAG "FuriHalUsbCdc"

#define CDC_PORTS   2
#define CDC_RX_SIZE 2048

typedef struct {
    bool enabled;
    size_t function;
    int fd;
    bool connected;
    CdcCallbacks* callbacks;
    void* context;
    struct usb_cdc_line_coding line_coding;
    uint8_t rx[CDC_RX_SIZE];
    volatile size_t rx_head;
    volatile size_t rx_tail;
    volatile bool tx_done_pending;
} CdcPort;

static CdcPort cdc_ports[CDC_PORTS];
static bool cdc_hooked = false;
static uint32_t cdc_poll_divider = 0;

static void cdc_close(CdcPort* port) {
    if(port->fd >= 0) close(port->fd);
    port->fd = -1;
}

static void cdc_set_connected(CdcPort* port, bool connected) {
    if(port->connected == connected) return;
    port->connected = connected;
    if(port->callbacks) {
        if(port->callbacks->state_callback)
            port->callbacks->state_callback(
                port->context, connected ? CdcStateConnected : CdcStateDisconnected);
        if(port->callbacks->ctrl_line_callback)
            port->callbacks->ctrl_line_callback(
                port->context, connected ? (CdcCtrlLineDTR | CdcCtrlLineRTS) : 0);
    }
}

static void cdc_try_open(CdcPort* port) {
    const char* dev = cp0_gadget_function_device(port->function);
    if(!dev) return;
    int fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) return;
    struct termios tio;
    if(tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        tcsetattr(fd, TCSANOW, &tio);
    }
    port->fd = fd;
}

static void cdc_hook(void* context) {
    UNUSED(context);
    bool check_state = (cdc_poll_divider++ % 50) == 0; /* sysfs state every 50 ms */
    static bool configured = false;
    if(check_state) configured = cp0_gadget_configured();
    for(size_t i = 0; i < CDC_PORTS; i++) {
        CdcPort* port = &cdc_ports[i];
        if(!port->enabled) continue;
        if(port->tx_done_pending) {
            port->tx_done_pending = false;
            if(port->callbacks && port->callbacks->tx_ep_callback)
                port->callbacks->tx_ep_callback(port->context);
        }
        if(check_state) {
            if(configured && port->fd < 0) cdc_try_open(port);
            if(!configured) cdc_close(port);
            cdc_set_connected(port, configured && port->fd >= 0);
        }
        if(port->fd < 0) continue;
        bool got = false;
        for(;;) {
            size_t head = port->rx_head;
            size_t next = (head + 1) % CDC_RX_SIZE;
            if(next == port->rx_tail) break; /* full: leave the rest in the tty */
            size_t space = port->rx_tail > head ? port->rx_tail - head - 1 :
                                                  CDC_RX_SIZE - head - (port->rx_tail == 0 ? 1 : 0);
            ssize_t n = read(port->fd, &port->rx[head], space);
            if(n <= 0) break;
            port->rx_head = (head + (size_t)n) % CDC_RX_SIZE;
            got = true;
        }
        if(got && port->callbacks && port->callbacks->rx_ep_callback)
            port->callbacks->rx_ep_callback(port->context);
    }
}

void cp0_usb_cdc_describe(Cp0GadgetConfig* config, uint8_t ports) {
    for(uint8_t i = 0; i < ports && config->function_count < CP0_GADGET_MAX_FUNCTIONS; i++) {
        config->functions[config->function_count++].kind = Cp0GadgetFunctionAcm;
    }
}

void cp0_usb_cdc_start(size_t first_function, uint8_t ports) {
    for(size_t i = 0; i < CDC_PORTS; i++) {
        CdcPort* port = &cdc_ports[i];
        port->enabled = i < ports;
        port->function = first_function + i;
        port->fd = -1;
        port->connected = false;
        port->rx_head = port->rx_tail = 0;
        port->tx_done_pending = false;
        port->line_coding = (struct usb_cdc_line_coding){
            .dwDTERate = 115200,
            .bCharFormat = USB_CDC_1_STOP_BITS,
            .bParityType = USB_CDC_NO_PARITY,
            .bDataBits = 8,
        };
    }
    if(!cdc_hooked) {
        cp0_irq_hook_add(cdc_hook, NULL);
        cdc_hooked = true;
    }
}

void cp0_usb_cdc_stop(void) {
    if(cdc_hooked) {
        cp0_irq_hook_remove(cdc_hook, NULL);
        cdc_hooked = false;
    }
    for(size_t i = 0; i < CDC_PORTS; i++) {
        CdcPort* port = &cdc_ports[i];
        if(!port->enabled) continue;
        cdc_set_connected(port, false);
        cdc_close(port);
        port->enabled = false;
    }
}

void furi_hal_cdc_set_callbacks(uint8_t if_num, CdcCallbacks* cb, void* context) {
    furi_check(if_num < CDC_PORTS);
    CdcPort* port = &cdc_ports[if_num];
    if(port->callbacks && port->callbacks->state_callback && port->connected)
        port->callbacks->state_callback(port->context, CdcStateDisconnected);
    port->context = context;
    port->callbacks = cb;
    if(cb && port->connected) {
        if(cb->state_callback) cb->state_callback(context, CdcStateConnected);
        if(cb->ctrl_line_callback)
            cb->ctrl_line_callback(context, CdcCtrlLineDTR | CdcCtrlLineRTS);
    }
}

struct usb_cdc_line_coding* furi_hal_cdc_get_port_settings(uint8_t if_num) {
    furi_check(if_num < CDC_PORTS);
    return &cdc_ports[if_num].line_coding;
}

uint8_t furi_hal_cdc_get_ctrl_line_state(uint8_t if_num) {
    furi_check(if_num < CDC_PORTS);
    return cdc_ports[if_num].connected ? (CdcCtrlLineDTR | CdcCtrlLineRTS) : 0;
}

void furi_hal_cdc_send(uint8_t if_num, uint8_t* buf, uint16_t len) {
    furi_check(if_num < CDC_PORTS);
    CdcPort* port = &cdc_ports[if_num];
    if(port->fd >= 0) {
        size_t sent = 0;
        for(int tries = 0; sent < len && tries < 50; tries++) {
            ssize_t n = write(port->fd, buf + sent, len - sent);
            if(n > 0) {
                sent += (size_t)n;
            } else if(n < 0 && errno != EAGAIN) {
                break;
            } else {
                furi_delay_tick(1);
            }
        }
    }
    port->tx_done_pending = true;
}

int32_t furi_hal_cdc_receive(uint8_t if_num, uint8_t* buf, uint16_t max_len) {
    furi_check(if_num < CDC_PORTS);
    CdcPort* port = &cdc_ports[if_num];
    int32_t count = 0;
    while(count < max_len && port->rx_tail != port->rx_head) {
        buf[count++] = port->rx[port->rx_tail];
        port->rx_tail = (port->rx_tail + 1) % CDC_RX_SIZE;
    }
    return count;
}
