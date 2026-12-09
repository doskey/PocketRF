/* I2C over Linux i2c-dev.
 *
 * Flipper passes 8-bit (shifted) addresses; i2c-dev wants 7-bit ones.
 * Split transactions (EndPause / EndAwaitRestart followed by Resume / Restart)
 * are collected and issued as one I2C_RDWR so the bus sees the same
 * start/restart/stop sequence as on the Flipper.
 *
 * Buses: "external" is $POCKETRF_I2C_EXTERNAL and has no default: on the C0
 * the only I2C on the EXT pins is i2c-1, the internal bus of the keyboard,
 * battery gauge and RTC, and apps probing or writing it (I2C scanners, sensor
 * apps) can hang it or upset those chips. "power" has no device here (battery
 * data comes from sysfs). */
#include <furi_hal_i2c.h>
#include <furi_hal_i2c_config.h>
#include <furi.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TAG "FuriHalI2c"

#define CP0_I2C_PENDING_MAX 512

struct Cp0I2cDev {
    const char* env;
    const char* default_path;
    int fd; /* -2 not opened yet, -1 unavailable */
    FuriMutex* mutex;
    uint16_t pending_addr;
    size_t pending_len;
    bool pending;
    uint8_t pending_buf[CP0_I2C_PENDING_MAX];
};

static I2C_TypeDef cp0_i2c_external = {
    .env = "POCKETRF_I2C_EXTERNAL", .default_path = NULL, .fd = -2};
static I2C_TypeDef cp0_i2c_power = {.env = "POCKETRF_I2C_POWER", .default_path = NULL, .fd = -2};

static void cp0_i2c_bus_event(FuriHalI2cBus* bus, FuriHalI2cBusEvent event) {
    I2C_TypeDef* dev = bus->i2c;
    if(event == FuriHalI2cBusEventInit) {
        dev->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    } else if(event == FuriHalI2cBusEventDeinit) {
        furi_mutex_free(dev->mutex);
        dev->mutex = NULL;
    } else if(event == FuriHalI2cBusEventLock) {
        furi_check(furi_mutex_acquire(dev->mutex, FuriWaitForever) == FuriStatusOk);
    } else if(event == FuriHalI2cBusEventUnlock) {
        furi_check(furi_mutex_release(dev->mutex) == FuriStatusOk);
    }
}

FuriHalI2cBus furi_hal_i2c_bus_power = {.i2c = &cp0_i2c_power, .callback = cp0_i2c_bus_event};
FuriHalI2cBus furi_hal_i2c_bus_external = {
    .i2c = &cp0_i2c_external,
    .callback = cp0_i2c_bus_event};

static void cp0_i2c_handle_event(const FuriHalI2cBusHandle* handle, FuriHalI2cBusHandleEvent event) {
    UNUSED(handle);
    UNUSED(event);
}

const FuriHalI2cBusHandle furi_hal_i2c_handle_power = {
    .bus = &furi_hal_i2c_bus_power,
    .callback = cp0_i2c_handle_event};
const FuriHalI2cBusHandle furi_hal_i2c_handle_external = {
    .bus = &furi_hal_i2c_bus_external,
    .callback = cp0_i2c_handle_event};

static int cp0_i2c_fd(I2C_TypeDef* dev) {
    if(dev->fd == -2) {
        const char* path = getenv(dev->env);
        if(!path) path = dev->default_path;
        dev->fd = path ? open(path, O_RDWR | O_CLOEXEC) : -1;
        if(path && dev->fd < 0) FURI_LOG_W(TAG, "%s: %s", path, strerror(errno));
    }
    return dev->fd;
}

void furi_hal_i2c_init_early(void) {
    furi_hal_i2c_bus_power.callback(&furi_hal_i2c_bus_power, FuriHalI2cBusEventInit);
}

void furi_hal_i2c_deinit_early(void) {
    furi_hal_i2c_bus_power.callback(&furi_hal_i2c_bus_power, FuriHalI2cBusEventDeinit);
}

void furi_hal_i2c_init(void) {
    furi_hal_i2c_bus_external.callback(&furi_hal_i2c_bus_external, FuriHalI2cBusEventInit);
}

void furi_hal_i2c_acquire(const FuriHalI2cBusHandle* handle) {
    furi_check(handle);
    handle->bus->callback(handle->bus, FuriHalI2cBusEventLock);
    furi_check(handle->bus->current_handle == NULL);
    handle->bus->current_handle = handle;
    handle->bus->callback(handle->bus, FuriHalI2cBusEventActivate);
    handle->callback(handle, FuriHalI2cBusHandleEventActivate);
}

void furi_hal_i2c_release(const FuriHalI2cBusHandle* handle) {
    furi_check(handle);
    furi_check(handle->bus->current_handle == handle);
    handle->bus->i2c->pending = false;
    handle->callback(handle, FuriHalI2cBusHandleEventDeactivate);
    handle->bus->callback(handle->bus, FuriHalI2cBusEventDeactivate);
    handle->bus->current_handle = NULL;
    handle->bus->callback(handle->bus, FuriHalI2cBusEventUnlock);
}

static bool cp0_i2c_rdwr(I2C_TypeDef* dev, struct i2c_msg* msgs, size_t count) {
    int fd = cp0_i2c_fd(dev);
    if(fd < 0) return false;
    struct i2c_rdwr_ioctl_data data = {.msgs = msgs, .nmsgs = count};
    return ioctl(fd, I2C_RDWR, &data) == (int)count;
}

static uint16_t cp0_i2c_flags(bool ten_bit) {
    return ten_bit ? I2C_M_TEN : 0;
}

static uint16_t cp0_i2c_addr(uint16_t address, bool ten_bit) {
    return ten_bit ? address : (address >> 1);
}

bool furi_hal_i2c_tx_ext(
    const FuriHalI2cBusHandle* handle,
    uint16_t address,
    bool ten_bit,
    const uint8_t* data,
    size_t size,
    FuriHalI2cBegin begin,
    FuriHalI2cEnd end,
    uint32_t timeout) {
    furi_check(handle);
    furi_check(handle->bus->current_handle == handle);
    UNUSED(timeout);
    I2C_TypeDef* dev = handle->bus->i2c;
    uint16_t addr = cp0_i2c_addr(address, ten_bit);

    if(begin != FuriHalI2cBeginResume || !dev->pending) {
        dev->pending = false;
        dev->pending_len = 0;
        dev->pending_addr = addr;
    }
    if(dev->pending_len + size > CP0_I2C_PENDING_MAX) {
        dev->pending = false;
        return false;
    }
    memcpy(dev->pending_buf + dev->pending_len, data, size);
    dev->pending_len += size;
    dev->pending = true;

    if(end != FuriHalI2cEndStop) return true; /* rest follows in the next call */

    struct i2c_msg msg = {
        .addr = dev->pending_addr,
        .flags = cp0_i2c_flags(ten_bit),
        .len = dev->pending_len,
        .buf = dev->pending_buf};
    dev->pending = false;
    return cp0_i2c_rdwr(dev, &msg, 1);
}

bool furi_hal_i2c_rx_ext(
    const FuriHalI2cBusHandle* handle,
    uint16_t address,
    bool ten_bit,
    uint8_t* data,
    size_t size,
    FuriHalI2cBegin begin,
    FuriHalI2cEnd end,
    uint32_t timeout) {
    furi_check(handle);
    furi_check(handle->bus->current_handle == handle);
    UNUSED(timeout);
    UNUSED(end);
    I2C_TypeDef* dev = handle->bus->i2c;
    uint16_t addr = cp0_i2c_addr(address, ten_bit);
    struct i2c_msg msgs[2];
    size_t count = 0;
    if(dev->pending && begin != FuriHalI2cBeginStart) {
        msgs[count++] = (struct i2c_msg){
            .addr = dev->pending_addr,
            .flags = cp0_i2c_flags(ten_bit),
            .len = dev->pending_len,
            .buf = dev->pending_buf};
    }
    dev->pending = false;
    msgs[count++] = (struct i2c_msg){
        .addr = addr, .flags = cp0_i2c_flags(ten_bit) | I2C_M_RD, .len = size, .buf = data};
    return cp0_i2c_rdwr(dev, msgs, count);
}

bool furi_hal_i2c_tx(
    const FuriHalI2cBusHandle* handle,
    uint8_t address,
    const uint8_t* data,
    size_t size,
    uint32_t timeout) {
    furi_check(timeout > 0);
    return furi_hal_i2c_tx_ext(
        handle, address, false, data, size, FuriHalI2cBeginStart, FuriHalI2cEndStop, timeout);
}

bool furi_hal_i2c_rx(
    const FuriHalI2cBusHandle* handle,
    uint8_t address,
    uint8_t* data,
    size_t size,
    uint32_t timeout) {
    furi_check(timeout > 0);
    return furi_hal_i2c_rx_ext(
        handle, address, false, data, size, FuriHalI2cBeginStart, FuriHalI2cEndStop, timeout);
}

bool furi_hal_i2c_trx(
    const FuriHalI2cBusHandle* handle,
    uint8_t address,
    const uint8_t* tx_data,
    size_t tx_size,
    uint8_t* rx_data,
    size_t rx_size,
    uint32_t timeout) {
    return furi_hal_i2c_tx_ext(
               handle,
               address,
               false,
               tx_data,
               tx_size,
               FuriHalI2cBeginStart,
               FuriHalI2cEndAwaitRestart,
               timeout) &&
           furi_hal_i2c_rx_ext(
               handle,
               address,
               false,
               rx_data,
               rx_size,
               FuriHalI2cBeginRestart,
               FuriHalI2cEndStop,
               timeout);
}

bool furi_hal_i2c_is_device_ready(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint32_t timeout) {
    furi_check(handle);
    furi_check(handle->bus->current_handle == handle);
    UNUSED(timeout);
    I2C_TypeDef* dev = handle->bus->i2c;
    /* zero-length write = address probe, like i2cdetect -q */
    struct i2c_msg msg = {.addr = i2c_addr >> 1, .flags = 0, .len = 0, .buf = NULL};
    return cp0_i2c_rdwr(dev, &msg, 1);
}

bool furi_hal_i2c_read_reg_8(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint8_t reg_addr,
    uint8_t* data,
    uint32_t timeout) {
    return furi_hal_i2c_trx(handle, i2c_addr, &reg_addr, 1, data, 1, timeout);
}

bool furi_hal_i2c_read_reg_16(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint8_t reg_addr,
    uint16_t* data,
    uint32_t timeout) {
    uint8_t reg_data[2];
    bool ret = furi_hal_i2c_trx(handle, i2c_addr, &reg_addr, 1, reg_data, 2, timeout);
    *data = (reg_data[0] << 8) | (reg_data[1]);
    return ret;
}

bool furi_hal_i2c_read_mem(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint8_t mem_addr,
    uint8_t* data,
    size_t len,
    uint32_t timeout) {
    return furi_hal_i2c_trx(handle, i2c_addr, &mem_addr, 1, data, len, timeout);
}

bool furi_hal_i2c_write_reg_8(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint8_t reg_addr,
    uint8_t data,
    uint32_t timeout) {
    const uint8_t tx_data[2] = {reg_addr, data};
    return furi_hal_i2c_tx(handle, i2c_addr, tx_data, 2, timeout);
}

bool furi_hal_i2c_write_reg_16(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint8_t reg_addr,
    uint16_t data,
    uint32_t timeout) {
    const uint8_t tx_data[3] = {reg_addr, (data >> 8) & 0xFF, data & 0xFF};
    return furi_hal_i2c_tx(handle, i2c_addr, tx_data, 3, timeout);
}

bool furi_hal_i2c_write_mem(
    const FuriHalI2cBusHandle* handle,
    uint8_t i2c_addr,
    uint8_t mem_addr,
    const uint8_t* data,
    size_t len,
    uint32_t timeout) {
    furi_check(timeout > 0);
    return furi_hal_i2c_tx_ext(
               handle,
               i2c_addr,
               false,
               &mem_addr,
               1,
               FuriHalI2cBeginStart,
               FuriHalI2cEndPause,
               timeout) &&
           furi_hal_i2c_tx_ext(
               handle,
               i2c_addr,
               false,
               data,
               len,
               FuriHalI2cBeginResume,
               FuriHalI2cEndStop,
               timeout);
}
