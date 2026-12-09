/* Serial on Linux TTYs.
 *   USART  (Flipper pins 13/14)  -> $POCKETRF_UART_USART, default /dev/serial0
 *                                   (the Grove / EXT UART of the CardputerZero)
 *   LPUART (Flipper pins 15/16)  -> $POCKETRF_UART_LPUART, default none
 * Received bytes are collected by a polled hook (see cp0_irq_hook_add) and
 * handed to the async / "DMA" callbacks exactly like the Flipper's ISRs. */
#include <furi_hal_serial.h>
#include <furi_hal_serial_control.h>
#include <furi_hal_serial_types_i.h>
#include <furi_hal_resources.h>
#include <cp0_platform.h>
#include <cp0_wifi_board.h>
#include <furi.h>

#include <asm/termbits.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TAG "FuriHalSerial"

#define CP0_SERIAL_RING 4096

typedef struct {
    const char* env;
    const char* default_path;
    int fd;
    uint32_t baud;
    struct termios2 tio;
    FuriHalSerialAsyncRxCallback async_cb;
    FuriHalSerialDmaRxCallback dma_cb;
    void* cb_ctx;
    bool hook;
    uint8_t ring[CP0_SERIAL_RING];
    size_t head, tail; /* written by the hook, read by the app */
    bool rx_enabled, tx_enabled;
    bool virt; /* routed to the in-process virtual WiFi board, not a TTY */
} Cp0Serial;

static Cp0Serial serial[FuriHalSerialIdMax] = {
    [FuriHalSerialIdUsart] = {.env = "POCKETRF_UART_USART", .default_path = "/dev/serial0", .fd = -1},
    [FuriHalSerialIdLpuart] = {.env = "POCKETRF_UART_LPUART", .default_path = NULL, .fd = -1},
};

static size_t ring_count(Cp0Serial* s) {
    return (s->head - s->tail) % CP0_SERIAL_RING;
}

static void serial_apply(Cp0Serial* s) {
    if(s->fd < 0) return;
    s->tio.c_cflag &= ~CBAUD;
    s->tio.c_cflag |= BOTHER;
    s->tio.c_ispeed = s->tio.c_ospeed = s->baud;
    ioctl(s->fd, TCSETS2, &s->tio);
}

static void serial_hook(void* context);

void furi_hal_serial_init(FuriHalSerialHandle* handle, uint32_t baud) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];

    /* A foreground WiFi app on the USART talks to the in-process virtual board
     * (built-in WiFi) instead of a real TTY. */
    s->virt = (handle->id == FuriHalSerialIdUsart) && cp0_wifi_board_active();
    if(s->virt) {
        s->fd = -1;
        s->baud = baud;
        s->head = s->tail = 0;
        s->rx_enabled = s->tx_enabled = true;
        cp0_wifi_board_attach();
        return;
    }

    const char* path = getenv(s->env);
    if(!path) path = s->default_path;
    s->fd = path ? open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC) : -1;
    if(path && s->fd < 0) FURI_LOG_W(TAG, "%s: %s", path, strerror(errno));
    if(s->fd >= 0) {
        ioctl(s->fd, TCGETS2, &s->tio);
        s->tio.c_iflag = 0;
        s->tio.c_oflag = 0;
        s->tio.c_lflag = 0;
        s->tio.c_cflag = CS8 | CREAD | CLOCAL;
        s->tio.c_cc[VMIN] = 0;
        s->tio.c_cc[VTIME] = 0;
    }
    s->baud = baud;
    s->head = s->tail = 0;
    s->rx_enabled = s->tx_enabled = true;
    serial_apply(s);
}

void furi_hal_serial_deinit(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    if(s->hook) {
        cp0_irq_hook_remove(serial_hook, handle);
        s->hook = false;
    }
    s->async_cb = NULL;
    s->dma_cb = NULL;
    if(s->virt) {
        cp0_wifi_board_detach();
        s->virt = false;
    }
    if(s->fd >= 0) close(s->fd);
    s->fd = -1;
}

void furi_hal_serial_suspend(FuriHalSerialHandle* handle) {
    UNUSED(handle);
}

void furi_hal_serial_resume(FuriHalSerialHandle* handle) {
    UNUSED(handle);
}

bool furi_hal_serial_is_baud_rate_supported(FuriHalSerialHandle* handle, uint32_t baud) {
    UNUSED(handle);
    return baud >= 300 && baud <= 4000000;
}

void furi_hal_serial_set_br(FuriHalSerialHandle* handle, uint32_t baud) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    serial[handle->id].baud = baud;
    serial_apply(&serial[handle->id]);
}

void furi_hal_serial_configure_framing(
    FuriHalSerialHandle* handle,
    FuriHalSerialDataBits data_bits,
    FuriHalSerialParity parity,
    FuriHalSerialStopBits stop_bits) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    tcflag_t c = s->tio.c_cflag & ~(CSIZE | PARENB | PARODD | CSTOPB);
    switch(data_bits) {
    case FuriHalSerialDataBits6:
        c |= CS6;
        break;
    case FuriHalSerialDataBits7:
        c |= CS7;
        break;
    default:
        c |= CS8; /* 9 data bits are not available on Linux TTYs */
        break;
    }
    if(parity == FuriHalSerialParityEven) c |= PARENB;
    if(parity == FuriHalSerialParityOdd) c |= PARENB | PARODD;
    if(stop_bits == FuriHalSerialStopBits1_5 || stop_bits == FuriHalSerialStopBits2) c |= CSTOPB;
    s->tio.c_cflag = c;
    serial_apply(s);
}

void furi_hal_serial_tx(FuriHalSerialHandle* handle, const uint8_t* buffer, size_t buffer_size) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    if(s->virt) {
        if(s->tx_enabled) cp0_wifi_board_tx(buffer, buffer_size);
        return;
    }
    if(s->fd < 0 || !s->tx_enabled) return;
    size_t done = 0;
    while(done < buffer_size) {
        ssize_t n = write(s->fd, buffer + done, buffer_size - done);
        if(n > 0) {
            done += n;
        } else if(n < 0 && (errno == EAGAIN || errno == EINTR)) {
            furi_delay_tick(1);
        } else {
            break;
        }
    }
}

void furi_hal_serial_tx_wait_complete(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    if(s->fd < 0) return;
    /* tcdrain blocks the whole scheduler; poll the output queue instead */
    for(int i = 0; i < 1000; i++) {
        int pending = 0;
        if(ioctl(s->fd, TIOCOUTQ, &pending) != 0 || pending == 0) break;
        furi_delay_tick(1);
    }
}

static void serial_hook(void* context) {
    FuriHalSerialHandle* handle = context;
    Cp0Serial* s = &serial[handle->id];
    if(!s->rx_enabled) return;
    if(!s->virt && s->fd < 0) return;
    uint8_t buf[256];
    bool got = false;
    for(;;) {
        size_t space = CP0_SERIAL_RING - 1 - ring_count(s);
        if(!space) break;
        ssize_t n = s->virt ? (ssize_t)cp0_wifi_board_rx(buf, MIN(space, sizeof(buf))) :
                              read(s->fd, buf, MIN(space, sizeof(buf)));
        if(n <= 0) break;
        for(ssize_t i = 0; i < n; i++) {
            s->ring[s->head] = buf[i];
            s->head = (s->head + 1) % CP0_SERIAL_RING;
        }
        got = true;
    }
    if(s->async_cb) {
        while(ring_count(s) && s->async_cb) s->async_cb(handle, FuriHalSerialRxEventData, s->cb_ctx);
    } else if(s->dma_cb && got) {
        s->dma_cb(handle, FuriHalSerialRxEventData, ring_count(s), s->cb_ctx);
        s->dma_cb(handle, FuriHalSerialRxEventIdle, ring_count(s), s->cb_ctx);
    }
}

static void serial_hook_start(FuriHalSerialHandle* handle) {
    Cp0Serial* s = &serial[handle->id];
    if(!s->hook) {
        cp0_irq_hook_add(serial_hook, handle);
        s->hook = true;
    }
}

void furi_hal_serial_async_rx_start(
    FuriHalSerialHandle* handle,
    FuriHalSerialAsyncRxCallback callback,
    void* context,
    bool report_errors) {
    UNUSED(report_errors);
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    furi_check(callback);
    s->dma_cb = NULL;
    s->cb_ctx = context;
    s->async_cb = callback;
    serial_hook_start(handle);
}

void furi_hal_serial_async_rx_stop(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    serial[handle->id].async_cb = NULL;
}

bool furi_hal_serial_async_rx_available(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    return ring_count(&serial[handle->id]) > 0;
}

uint8_t furi_hal_serial_async_rx(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    if(!ring_count(s)) return 0;
    uint8_t b = s->ring[s->tail];
    s->tail = (s->tail + 1) % CP0_SERIAL_RING;
    return b;
}

void furi_hal_serial_dma_rx_start(
    FuriHalSerialHandle* handle,
    FuriHalSerialDmaRxCallback callback,
    void* context,
    bool report_errors) {
    UNUSED(report_errors);
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    Cp0Serial* s = &serial[handle->id];
    furi_check(callback);
    s->async_cb = NULL;
    s->cb_ctx = context;
    s->dma_cb = callback;
    serial_hook_start(handle);
}

void furi_hal_serial_dma_rx_stop(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    serial[handle->id].dma_cb = NULL;
}

size_t furi_hal_serial_dma_rx(FuriHalSerialHandle* handle, uint8_t* data, size_t len) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    size_t n = 0;
    while(n < len && furi_hal_serial_async_rx_available(handle))
        data[n++] = furi_hal_serial_async_rx(handle);
    return n;
}

void furi_hal_serial_enable_direction(
    FuriHalSerialHandle* handle,
    FuriHalSerialDirection direction) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    if(direction == FuriHalSerialDirectionRx) serial[handle->id].rx_enabled = true;
    if(direction == FuriHalSerialDirectionTx) serial[handle->id].tx_enabled = true;
}

void furi_hal_serial_disable_direction(
    FuriHalSerialHandle* handle,
    FuriHalSerialDirection direction) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    if(direction == FuriHalSerialDirectionRx) serial[handle->id].rx_enabled = false;
    if(direction == FuriHalSerialDirectionTx) serial[handle->id].tx_enabled = false;
}

const GpioPin*
    furi_hal_serial_get_gpio_pin(FuriHalSerialHandle* handle, FuriHalSerialDirection direction) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    if(handle->id == FuriHalSerialIdUsart)
        return direction == FuriHalSerialDirectionTx ? &gpio_usart_tx : &gpio_usart_rx;
    return NULL;
}

/* ---- serial control: ownership of the two ports ---- */

static FuriHalSerialHandle serial_handles[FuriHalSerialIdMax] = {
    {.id = FuriHalSerialIdUsart},
    {.id = FuriHalSerialIdLpuart},
};
static FuriMutex* serial_control_mutex;

void furi_hal_serial_control_init(void) {
    serial_control_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
}

void furi_hal_serial_control_deinit(void) {
    furi_mutex_free(serial_control_mutex);
}

void furi_hal_serial_control_suspend(void) {
}

void furi_hal_serial_control_resume(void) {
}

FuriHalSerialHandle* furi_hal_serial_control_acquire(FuriHalSerialId serial_id) {
    furi_check(serial_id < FuriHalSerialIdMax);
    FuriHalSerialHandle* result = NULL;
    furi_check(furi_mutex_acquire(serial_control_mutex, FuriWaitForever) == FuriStatusOk);
    if(!serial_handles[serial_id].in_use) {
        serial_handles[serial_id].in_use = true;
        result = &serial_handles[serial_id];
    }
    furi_mutex_release(serial_control_mutex);
    return result;
}

void furi_hal_serial_control_release(FuriHalSerialHandle* handle) {
    furi_check(handle && handle->id < FuriHalSerialIdMax);
    furi_check(furi_mutex_acquire(serial_control_mutex, FuriWaitForever) == FuriStatusOk);
    furi_check(handle->in_use);
    furi_hal_serial_deinit(handle);
    handle->in_use = false;
    furi_mutex_release(serial_control_mutex);
}

bool furi_hal_serial_control_is_busy(FuriHalSerialId serial_id) {
    furi_check(serial_id < FuriHalSerialIdMax);
    return serial_handles[serial_id].in_use;
}

void furi_hal_serial_control_set_logging_config(FuriHalSerialId serial_id, uint32_t baud_rate) {
    /* Logs go to stderr / the journal on Linux. */
    UNUSED(serial_id);
    UNUSED(baud_rate);
}

void furi_hal_serial_control_set_expansion_callback(
    FuriHalSerialId serial_id,
    FuriHalSerialControlExpansionCallback callback,
    void* context) {
    /* Flipper expansion modules are detected by a pulse on USART RX; the
     * CardputerZero Caps are not expansion-protocol modules. */
    UNUSED(serial_id);
    UNUSED(callback);
    UNUSED(context);
}
