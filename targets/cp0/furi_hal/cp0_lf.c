/* 125 kHz RFID through an external reader: see cp0_lf.h.
 *
 * The Chameleon is a TTY, the UART reader a GPIO line's edge events; both are
 * opened non-blocking: furi tasks share one kernel thread, so a task must
 * never block in read(); it polls and yields with furi_delay_ms instead. */
#include <cp0_lf.h>
#include <cp0_lf_chameleon.h>
#include <cp0_chameleon.h>
#include <cp0_cap_config.h>
#include <furi.h>

#include <asm/termbits.h>
#include <dirent.h>
#include <linux/gpio.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define TAG "Cp0Lf"

#define CHAMELEON_REPLY_TIMEOUT_MS 3000
#define CHAMELEON_MIN_MAJOR        2
#define CHAMELEON_MIN_MINOR        2
#define UART_BAUD                  9600

static struct {
    Cp0LfReader reader;
    char tty[64]; /* Chameleon: /dev/ttyACMn */
    int fd;
    bool reader_mode_set;
    bool emulating;
    int8_t mode_at_open; /* 1 reader, 0 tag, -1 unknown: given back on release */
    uint8_t rx[CHAMELEON_MAX_DATA + 16];
    size_t rx_len;
    uint8_t version_major, version_minor;
} lf = {.fd = -1, .mode_at_open = -1};

/* ---- TTY ---- */

static int tty_open(const char* path, uint32_t baud) {
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if(fd < 0) {
        FURI_LOG_W(TAG, "%s: %s", path, strerror(errno));
        return -1;
    }
    struct termios2 tio;
    if(ioctl(fd, TCGETS2, &tio) == 0) {
        tio.c_iflag = 0;
        tio.c_oflag = 0;
        tio.c_lflag = 0;
        tio.c_cflag = CS8 | CREAD | CLOCAL | BOTHER;
        tio.c_ispeed = tio.c_ospeed = baud;
        tio.c_cc[VMIN] = 0;
        tio.c_cc[VTIME] = 0;
        ioctl(fd, TCSETS2, &tio);
    }
    ioctl(fd, TCFLSH, TCIOFLUSH);
    return fd;
}

static void tty_close(void) {
    if(lf.fd >= 0) close(lf.fd);
    lf.fd = -1;
    lf.rx_len = 0;
}

/* ---- detection ---- */

static bool read_hex_file(const char* path, unsigned* out) {
    FILE* f = fopen(path, "r");
    if(!f) return false;
    bool ok = fscanf(f, "%x", out) == 1;
    fclose(f);
    return ok;
}

/* /sys/class/tty/ttyACMn/device is the CDC interface; its parent is the USB device. */
static bool find_chameleon(char* tty, size_t tty_size) {
    /* tests: a fake Chameleon on a pseudo terminal */
    const char* forced = getenv("POCKETRF_CHAMELEON_TTY");
    if(forced) {
        snprintf(tty, tty_size, "%s", forced);
        return access(forced, F_OK) == 0;
    }
    DIR* dir = opendir("/sys/class/tty");
    if(!dir) return false;
    bool found = false;
    struct dirent* e;
    while(!found && (e = readdir(dir))) {
        if(strncmp(e->d_name, "ttyACM", 6) != 0) continue;
        char path[160];
        unsigned vid = 0, pid = 0;
        snprintf(path, sizeof(path), "/sys/class/tty/%s/device/../idVendor", e->d_name);
        if(!read_hex_file(path, &vid)) continue;
        snprintf(path, sizeof(path), "/sys/class/tty/%s/device/../idProduct", e->d_name);
        if(!read_hex_file(path, &pid)) continue;
        if(vid == CHAMELEON_USB_VID && pid == CHAMELEON_USB_PID) {
            snprintf(tty, tty_size, "/dev/%s", e->d_name);
            found = true;
        }
    }
    closedir(dir);
    return found;
}

/* ---- Chameleon protocol ---- */

static bool chameleon_send(uint16_t cmd, const uint8_t* data, uint16_t size) {
    static uint8_t frame[CHAMELEON_MAX_DATA + 16];
    size_t n = cp0_lf_chameleon_frame(cmd, data, size, frame, sizeof(frame));
    if(!n || lf.fd < 0) return false;
    size_t off = 0;
    uint32_t start = furi_get_tick();
    while(off < n) {
        ssize_t w = write(lf.fd, frame + off, n - off);
        if(w > 0) {
            off += (size_t)w;
        } else if(w < 0 && errno != EAGAIN && errno != EINTR) {
            FURI_LOG_W(TAG, "write: %s", strerror(errno));
            return false;
        } else {
            if(furi_get_tick() - start > 500) return false;
            furi_delay_ms(1);
        }
    }
    return true;
}

/* Wait for the reply to cmd. Out-of-band frames (other commands) are skipped. */
static bool chameleon_wait(
    uint16_t cmd,
    uint16_t* status,
    uint8_t* out,
    size_t* out_size,
    uint32_t timeout_ms,
    Cp0LfStopCheck stop,
    void* context) {
    uint32_t start = furi_get_tick();
    while(true) {
        while(lf.rx_len) {
            Cp0LfChameleonReply reply;
            int used = cp0_lf_chameleon_parse(lf.rx, lf.rx_len, &reply);
            if(used == 0) break;
            size_t drop = (size_t)(used < 0 ? -used : used);
            bool match = used > 0 && reply.cmd == cmd;
            if(match) {
                *status = reply.status;
                if(out && out_size) {
                    size_t n = reply.size < *out_size ? reply.size : *out_size;
                    memcpy(out, reply.data, n);
                    *out_size = n;
                }
            }
            memmove(lf.rx, lf.rx + drop, lf.rx_len - drop);
            lf.rx_len -= drop;
            if(match) return true;
        }
        if(lf.fd < 0) return false;
        ssize_t r = read(lf.fd, lf.rx + lf.rx_len, sizeof(lf.rx) - lf.rx_len);
        if(r > 0) {
            lf.rx_len += (size_t)r;
            continue;
        }
        /* VMIN = VTIME = 0: no data reads as 0; unplugging gives EIO / ENODEV */
        if(r < 0 && errno != EAGAIN && errno != EINTR) {
            FURI_LOG_W(TAG, "Chameleon gone: %s", strerror(errno));
            tty_close();
            lf.reader = Cp0LfReaderNone;
            return false;
        }
        if(furi_get_tick() - start > timeout_ms) return false;
        /* A scan already sent still answers; the caller drains it next time. */
        if(stop && stop(context)) return false;
        furi_delay_ms(2);
    }
}

static bool chameleon_cmd(
    uint16_t cmd,
    const uint8_t* data,
    uint16_t size,
    uint16_t* status,
    uint8_t* out,
    size_t* out_size) {
    if(!chameleon_send(cmd, data, size)) return false;
    return chameleon_wait(cmd, status, out, out_size, CHAMELEON_REPLY_TIMEOUT_MS, NULL, NULL);
}

static bool chameleon_cmd_ok(uint16_t cmd, const uint8_t* data, uint16_t size) {
    uint16_t status = 0;
    if(!chameleon_cmd(cmd, data, size, &status, NULL, NULL)) return false;
    if(status != CHAMELEON_STATUS_SUCCESS) {
        FURI_LOG_W(TAG, "cmd %u: status 0x%02X", cmd, status);
        return false;
    }
    return true;
}

static bool chameleon_open(void) {
    if(lf.fd >= 0) return true;
    lf.fd = tty_open(lf.tty, 115200);
    if(lf.fd < 0) return false;
    lf.reader_mode_set = false;

    uint8_t buf[8];
    size_t n = sizeof(buf);
    uint16_t status = 0;
    if(!chameleon_cmd(CHAMELEON_CMD_GET_APP_VERSION, NULL, 0, &status, buf, &n) ||
       status != CHAMELEON_STATUS_SUCCESS || n < 2) {
        FURI_LOG_W(TAG, "%s does not answer as a Chameleon", lf.tty);
        tty_close();
        return false;
    }
    lf.version_major = buf[0];
    lf.version_minor = buf[1];

    n = sizeof(buf);
    if(chameleon_cmd(CHAMELEON_CMD_GET_DEVICE_MODEL, NULL, 0, &status, buf, &n) &&
       status == CHAMELEON_STATUS_SUCCESS && n >= 1) {
        lf.reader = buf[0] == CHAMELEON_MODEL_LITE ? Cp0LfReaderChameleonLite :
                                                     Cp0LfReaderChameleonUltra;
    }
    n = sizeof(buf);
    lf.mode_at_open = -1;
    if(chameleon_cmd(CHAMELEON_CMD_GET_DEVICE_MODE, NULL, 0, &status, buf, &n) &&
       status == CHAMELEON_STATUS_SUCCESS && n >= 1) {
        lf.mode_at_open = buf[0] ? 1 : 0;
    }
    FURI_LOG_I(
        TAG,
        "%s on %s, firmware %u.%u",
        cp0_lf_reader_name(lf.reader),
        lf.tty,
        lf.version_major,
        lf.version_minor);
    return true;
}

static bool chameleon_firmware_ok(void) {
    return lf.version_major > CHAMELEON_MIN_MAJOR ||
           (lf.version_major == CHAMELEON_MIN_MAJOR && lf.version_minor >= CHAMELEON_MIN_MINOR);
}

static bool chameleon_reader_mode(void) {
    if(lf.reader_mode_set) return true;
    const uint8_t reader = 1;
    if(!chameleon_cmd_ok(CHAMELEON_CMD_CHANGE_DEVICE_MODE, &reader, 1)) return false;
    lf.reader_mode_set = true;
    return true;
}

/* ---- public ---- */

static bool uart_configured(void) {
    /* cap.conf as loaded at start: changes apply after a restart, like the Cap's */
    return cp0_cap_lf_uart_enabled();
}

Cp0LfReader cp0_lf_detect(void) {
    if(lf.emulating) return lf.reader;
    char tty[sizeof(lf.tty)];
    if(find_chameleon(tty, sizeof(tty))) {
        if(lf.fd < 0 || strcmp(tty, lf.tty) != 0) {
            tty_close();
            snprintf(lf.tty, sizeof(lf.tty), "%s", tty);
            lf.reader = Cp0LfReaderChameleonUltra;
            if(!chameleon_open()) lf.reader = Cp0LfReaderNone;
        }
        if(lf.reader != Cp0LfReaderNone) return lf.reader;
    } else if(lf.reader == Cp0LfReaderChameleonUltra || lf.reader == Cp0LfReaderChameleonLite) {
        tty_close();
        lf.reader = Cp0LfReaderNone;
    }
    if(uart_configured()) {
        if(lf.reader != Cp0LfReaderUart) tty_close();
        lf.reader = Cp0LfReaderUart;
    } else {
        lf.reader = Cp0LfReaderNone;
    }
    return lf.reader;
}

Cp0LfReader cp0_lf_reader(void) {
    return lf.reader;
}

const char* cp0_lf_reader_name(Cp0LfReader reader) {
    switch(reader) {
    case Cp0LfReaderChameleonUltra:
        return "Chameleon Ultra";
    case Cp0LfReaderChameleonLite:
        return "Chameleon Lite";
    case Cp0LfReaderUart:
        return "UART reader";
    default:
        return "None";
    }
}

uint32_t cp0_lf_caps(void) {
    switch(lf.reader) {
    case Cp0LfReaderChameleonUltra:
        return chameleon_firmware_ok() ? Cp0LfCanRead | Cp0LfCanEmulate | Cp0LfCanWriteT5577 :
                                         Cp0LfCanRead | Cp0LfCanEmulate;
    case Cp0LfReaderChameleonLite:
        return Cp0LfCanEmulate; /* no reader hardware */
    case Cp0LfReaderUart:
        return Cp0LfCanRead;
    default:
        return 0;
    }
}

bool cp0_lf_can_read_protocol(const char* protocol) {
    if(!(cp0_lf_caps() & Cp0LfCanRead)) return false;
    if(lf.reader == Cp0LfReaderUart) return strcmp(protocol, "EM4100") == 0;
    return cp0_lf_chameleon_tag_type(protocol) != 0 || strcmp(protocol, "EM4100/32") == 0 ||
           strcmp(protocol, "EM4100/16") == 0;
}

bool cp0_lf_can_emulate_protocol(const char* protocol) {
    if(!(cp0_lf_caps() & Cp0LfCanEmulate)) return false;
    return cp0_lf_chameleon_tag_type(protocol) != 0;
}

static const struct {
    uint16_t cmd;
    bool ask;
} chameleon_scans[] = {
    {CHAMELEON_CMD_EM410X_SCAN, true},
    {CHAMELEON_CMD_HIDPROX_SCAN, false},
    {CHAMELEON_CMD_IOPROX_SCAN, false},
    {CHAMELEON_CMD_VIKING_SCAN, true},
    {CHAMELEON_CMD_JABLOTRON_SCAN, true},
    {CHAMELEON_CMD_PAC_SCAN, true},
};

static Cp0LfResult chameleon_read(
    Cp0LfReadSet set,
    Cp0LfTag* out,
    uint32_t timeout_ms,
    Cp0LfStopCheck stop,
    void* context) {
    if(!chameleon_reader_mode()) return Cp0LfError;
    uint32_t start = furi_get_tick();
    static uint8_t reply[64];
    while(true) {
        for(size_t i = 0; i < COUNT_OF(chameleon_scans); i++) {
            if(set == Cp0LfReadAsk && !chameleon_scans[i].ask) continue;
            if(stop && stop(context)) return Cp0LfStopped;
            const uint16_t cmd = chameleon_scans[i].cmd;
            const uint8_t hint = 0; /* HID: any format */
            if(!chameleon_send(cmd, &hint, cmd == CHAMELEON_CMD_HIDPROX_SCAN ? 1 : 0)) {
                return Cp0LfError;
            }
            uint16_t status = 0;
            size_t n = sizeof(reply);
            if(!chameleon_wait(cmd, &status, reply, &n, CHAMELEON_REPLY_TIMEOUT_MS, NULL, NULL)) {
                return lf.fd < 0 ? Cp0LfError : Cp0LfNoTag;
            }
            if(status == CHAMELEON_STATUS_DEVICE_MODE_ERR) {
                lf.reader_mode_set = false;
                if(!chameleon_reader_mode()) return Cp0LfError;
                continue;
            }
            if(status == CHAMELEON_STATUS_LF_TAG_OK) {
                if(cp0_lf_from_chameleon(cmd, reply, n, out)) return Cp0LfOk;
                FURI_LOG_I(TAG, "tag from scan %u has no Flipper protocol here", cmd);
            }
        }
        if(furi_get_tick() - start > timeout_ms) return Cp0LfNoTag;
    }
}

/* ---- UART reader ----
 *
 * The reader's TX may be on any EXT line (Settings > Cap Pins), so its bytes
 * are rebuilt from the line's edges: a gpiochip input request with both edge
 * events (kernel timestamps) and the pull-up, which keeps an unplugged line
 * quiet. PocketRF only listens: the line is never driven. POCKETRF_LF_UART
 * names a TTY to read instead (tests, a USB serial adapter). */

static Cp0LfSoftUart soft;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static int uart_gpio_open(int line) {
    const char* path = getenv("POCKETRF_GPIOCHIP");
    int chip = open(path ? path : "/dev/gpiochip0", O_RDWR | O_CLOEXEC);
    if(chip < 0) {
        FURI_LOG_W(TAG, "gpiochip: %s", strerror(errno));
        return -1;
    }
    struct gpio_v2_line_request req;
    memset(&req, 0, sizeof(req));
    req.offsets[0] = (unsigned)line;
    req.num_lines = 1;
    strncpy(req.consumer, "pocketrf-lf-reader", sizeof(req.consumer) - 1);
    req.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING |
                       GPIO_V2_LINE_FLAG_EDGE_FALLING | GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
    req.event_buffer_size = 1024; /* a 14-byte frame is up to ~140 edges */
    int ret = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &req);
    int err = errno;
    close(chip);
    if(ret != 0) {
        FURI_LOG_W(TAG, "G%d: %s", line, strerror(err));
        return -1;
    }
    fcntl(req.fd, F_SETFL, fcntl(req.fd, F_GETFL) | O_NONBLOCK);
    struct gpio_v2_line_values values = {.mask = 1};
    uint8_t level = 1;
    if(ioctl(req.fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) == 0) level = values.bits & 1;
    cp0_lf_softuart_init(&soft, UART_BAUD, level);
    FURI_LOG_I(TAG, "UART reader on G%d", line);
    return req.fd;
}

/* New bytes into lf.rx: from the TTY, or decoded from the line's edges. */
static void uart_receive(bool gpio) {
    size_t room = sizeof(lf.rx) - lf.rx_len;
    if(room == 0) return;
    if(!gpio) {
        ssize_t r = read(lf.fd, lf.rx + lf.rx_len, room);
        if(r > 0) lf.rx_len += (size_t)r;
        return;
    }
    struct gpio_v2_line_event ev[64];
    while(true) {
        ssize_t r = read(lf.fd, ev, sizeof(ev));
        if(r <= 0) break;
        for(size_t i = 0; i < (size_t)r / sizeof(ev[0]); i++) {
            uint8_t level = ev[i].id == GPIO_V2_LINE_EVENT_RISING_EDGE ? 1 : 0;
            room = sizeof(lf.rx) - lf.rx_len;
            lf.rx_len += cp0_lf_softuart_edge(&soft, ev[i].timestamp_ns, level, lf.rx + lf.rx_len, room);
        }
        if((size_t)r < sizeof(ev)) break;
    }
    /* an edge less than 2 ms old may still be on its way from the kernel */
    room = sizeof(lf.rx) - lf.rx_len;
    lf.rx_len += cp0_lf_softuart_flush(&soft, now_ns() - 2000000ull, lf.rx + lf.rx_len, room);
}

static Cp0LfResult uart_read(Cp0LfTag* out, uint32_t timeout_ms, Cp0LfStopCheck stop, void* context) {
    const char* path = getenv("POCKETRF_LF_UART");
    bool gpio = !path;
    if(lf.fd < 0) {
        lf.rx_len = 0;
        lf.fd = gpio ? uart_gpio_open(cp0_cap_lf_uart_line()) : tty_open(path, UART_BAUD);
        if(lf.fd < 0) return Cp0LfError;
    }
    uint32_t start = furi_get_tick();
    while(true) {
        uart_receive(gpio);
        /* frames: 0x02 ... 0x03 (14 or 16 bytes) */
        size_t s = 0;
        while(s < lf.rx_len && lf.rx[s] != 0x02) s++;
        if(s) {
            memmove(lf.rx, lf.rx + s, lf.rx_len - s);
            lf.rx_len -= s;
        }
        for(size_t e = 1; e < lf.rx_len; e++) {
            if(lf.rx[e] != 0x03) continue;
            bool ok = cp0_lf_from_uart_frame(lf.rx, e + 1, out);
            memmove(lf.rx, lf.rx + e + 1, lf.rx_len - e - 1);
            lf.rx_len -= e + 1;
            if(ok) return Cp0LfOk;
            break;
        }
        if(lf.rx_len > 32) lf.rx_len = 0; /* noise without frame ends */
        if(stop && stop(context)) return Cp0LfStopped;
        if(furi_get_tick() - start > timeout_ms) return Cp0LfNoTag;
        furi_delay_ms(gpio ? 2 : 10);
    }
}

Cp0LfResult cp0_lf_read(
    Cp0LfReadSet set,
    Cp0LfTag* out,
    uint32_t timeout_ms,
    Cp0LfStopCheck stop,
    void* context) {
    switch(lf.reader) {
    case Cp0LfReaderChameleonUltra:
        return chameleon_read(set, out, timeout_ms, stop, context);
    case Cp0LfReaderUart:
        return uart_read(out, timeout_ms, stop, context);
    default:
        return Cp0LfError;
    }
}

/* What slot CHAMELEON_EMU_SLOT held before: the Chameleon saves its slots to
 * flash when it sleeps, so PocketRF puts the slot back after emulating. */
static struct {
    bool valid;
    int8_t active_slot;
    uint16_t lf_type;
    bool lf_enabled;
    uint16_t set_cmd; /* 0: type has no ID PocketRF can save */
    uint8_t id[16];
    uint8_t id_size;
} saved;

static uint16_t emu_set_cmd(uint16_t tag_type) {
    switch(tag_type) {
    case CHAMELEON_TAG_EM410X:
    case CHAMELEON_TAG_EM410X_ELECTRA:
        return CHAMELEON_CMD_EM410X_SET_EMU_ID;
    case CHAMELEON_TAG_HIDPROX:
        return CHAMELEON_CMD_HIDPROX_SET_EMU_ID;
    case CHAMELEON_TAG_VIKING:
        return CHAMELEON_CMD_VIKING_SET_EMU_ID;
    case CHAMELEON_TAG_PAC:
        return CHAMELEON_CMD_PAC_SET_EMU_ID;
    case CHAMELEON_TAG_IOPROX:
        return CHAMELEON_CMD_IOPROX_SET_EMU_ID;
    case CHAMELEON_TAG_JABLOTRON:
        return CHAMELEON_CMD_JABLOTRON_SET_EMU_ID;
    case CHAMELEON_TAG_IDTECK:
        return CHAMELEON_CMD_IDTECK_SET_EMU_ID;
    case CHAMELEON_TAG_PARADOX:
        return CHAMELEON_CMD_PARADOX_SET_EMU_ID;
    default:
        return 0;
    }
}

static void slot_save(void) {
    const uint8_t slot = CHAMELEON_EMU_SLOT;
    uint8_t buf[40];
    size_t n = sizeof(buf);
    uint16_t status = 0;
    memset(&saved, 0, sizeof(saved));
    saved.active_slot = -1;
    if(chameleon_cmd(CHAMELEON_CMD_GET_ACTIVE_SLOT, NULL, 0, &status, buf, &n) &&
       status == CHAMELEON_STATUS_SUCCESS && n >= 1) {
        saved.active_slot = (int8_t)buf[0];
    }
    n = sizeof(buf);
    if(!chameleon_cmd(CHAMELEON_CMD_GET_SLOT_INFO, NULL, 0, &status, buf, &n) ||
       status != CHAMELEON_STATUS_SUCCESS || n < 32) {
        return;
    }
    saved.lf_type = (uint16_t)((buf[slot * 4 + 2] << 8) | buf[slot * 4 + 3]);
    n = sizeof(buf);
    if(!chameleon_cmd(CHAMELEON_CMD_GET_ENABLED_SLOTS, NULL, 0, &status, buf, &n) ||
       status != CHAMELEON_STATUS_SUCCESS || n < 16) {
        return;
    }
    saved.lf_enabled = buf[slot * 2 + 1] != 0;
    saved.valid = true;
    if(!saved.lf_type) return;

    /* the slot's ID (GET_EMU_ID reads the active slot) */
    saved.set_cmd = emu_set_cmd(saved.lf_type);
    if(saved.set_cmd && chameleon_cmd_ok(CHAMELEON_CMD_SET_ACTIVE_SLOT, &slot, 1)) {
        n = sizeof(buf);
        if(chameleon_cmd((uint16_t)(saved.set_cmd + 1), NULL, 0, &status, buf, &n) &&
           status == CHAMELEON_STATUS_SUCCESS) {
            const uint8_t* id = buf;
            if(saved.set_cmd == CHAMELEON_CMD_EM410X_SET_EMU_ID && n >= 2) {
                id += 2; /* EM410x replies start with the tag type */
                n -= 2;
            }
            if(n <= sizeof(saved.id)) {
                memcpy(saved.id, id, n);
                saved.id_size = (uint8_t)n;
            }
        }
    }
    if(!saved.id_size) {
        saved.set_cmd = 0;
        FURI_LOG_W(TAG, "slot %u LF type %u: its ID cannot be kept", slot + 1, saved.lf_type);
    }
}

static void slot_restore(void) {
    if(!saved.valid) return;
    const uint8_t slot = CHAMELEON_EMU_SLOT;
    chameleon_cmd_ok(CHAMELEON_CMD_SET_ACTIVE_SLOT, &slot, 1);
    if(!saved.lf_type) {
        const uint8_t del[2] = {slot, CHAMELEON_SENSE_LF};
        chameleon_cmd_ok(CHAMELEON_CMD_DELETE_SLOT_SENSE, del, 2);
    } else {
        const uint8_t type_payload[3] = {slot, (uint8_t)(saved.lf_type >> 8), (uint8_t)saved.lf_type};
        chameleon_cmd_ok(CHAMELEON_CMD_SET_SLOT_TAG_TYPE, type_payload, 3);
        if(saved.set_cmd) chameleon_cmd_ok(saved.set_cmd, saved.id, saved.id_size);
        const uint8_t enable_payload[3] = {slot, CHAMELEON_SENSE_LF, saved.lf_enabled};
        chameleon_cmd_ok(CHAMELEON_CMD_SET_SLOT_ENABLE, enable_payload, 3);
    }
    if(saved.active_slot >= 0) {
        const uint8_t active = (uint8_t)saved.active_slot;
        chameleon_cmd_ok(CHAMELEON_CMD_SET_ACTIVE_SLOT, &active, 1);
    }
    saved.valid = false;
}

bool cp0_lf_emulate_start(const Cp0LfTag* tag) {
    if(lf.reader != Cp0LfReaderChameleonUltra && lf.reader != Cp0LfReaderChameleonLite) {
        return false;
    }
    uint16_t tag_type = cp0_lf_chameleon_tag_type(tag->protocol);
    uint16_t cmd = 0;
    uint8_t payload[16];
    size_t size = cp0_lf_to_chameleon_emu(tag, &cmd, payload, sizeof(payload));
    if(!tag_type || !size) return false;

    slot_save();

    const uint8_t slot = CHAMELEON_EMU_SLOT;
    const uint8_t type_payload[3] = {slot, (uint8_t)(tag_type >> 8), (uint8_t)tag_type};
    const uint8_t enable_payload[3] = {slot, CHAMELEON_SENSE_LF, 1};
    bool ok = chameleon_cmd_ok(CHAMELEON_CMD_SET_ACTIVE_SLOT, &slot, 1) &&
              chameleon_cmd_ok(CHAMELEON_CMD_SET_SLOT_TAG_TYPE, type_payload, 3) &&
              chameleon_cmd_ok(CHAMELEON_CMD_SET_SLOT_ENABLE, enable_payload, 3);
    if(ok && cmd == CHAMELEON_CMD_IOPROX_COMPOSE_ID) {
        /* the Chameleon builds the ioProx frame itself */
        uint8_t composed[16];
        size_t n = sizeof(composed);
        uint16_t status = 0;
        ok = chameleon_cmd(cmd, payload, (uint16_t)size, &status, composed, &n) &&
             status == CHAMELEON_STATUS_SUCCESS && n == 16;
        if(ok) {
            memcpy(payload, composed, 16);
            size = 16;
            cmd = CHAMELEON_CMD_IOPROX_SET_EMU_ID;
        }
    }
    ok = ok && chameleon_cmd_ok(cmd, payload, (uint16_t)size);
    const uint8_t tag_mode = 0;
    ok = ok && chameleon_cmd_ok(CHAMELEON_CMD_CHANGE_DEVICE_MODE, &tag_mode, 1);
    lf.reader_mode_set = false;
    lf.emulating = true;
    if(!ok) {
        FURI_LOG_W(TAG, "emulation of %s refused", tag->protocol);
        cp0_lf_emulate_stop();
    }
    return ok;
}

void cp0_lf_emulate_stop(void) {
    if(!lf.emulating) return;
    lf.emulating = false;
    if(lf.fd < 0) return;
    /* reader mode first, so the Ultra stops answering readers (the Lite has none) */
    if(lf.reader == Cp0LfReaderChameleonUltra) chameleon_reader_mode();
    slot_restore();
}

bool cp0_lf_t5577_write_block(uint8_t block, uint32_t data) {
    return cp0_lf_t5577_write(0, block, data, false, 0);
}

bool cp0_lf_t5577_write(uint8_t page, uint8_t block, uint32_t data, bool with_pass, uint32_t password) {
    if(!(cp0_lf_caps() & Cp0LfCanWriteT5577) || block > 7 || page > 1) return false;
    if(page == 1 && block > 3) return false;
    if(!chameleon_reader_mode()) return false;
    const uint8_t payload[11] = {
        block,
        (uint8_t)(data >> 24),
        (uint8_t)(data >> 16),
        (uint8_t)(data >> 8),
        (uint8_t)data,
        with_pass ? 1 : 0,
        (uint8_t)(password >> 24),
        (uint8_t)(password >> 16),
        (uint8_t)(password >> 8),
        (uint8_t)password,
        page,
    };
    uint16_t status = 0;
    if(!chameleon_cmd(CHAMELEON_CMD_LF_T55XX_WRITE, payload, sizeof(payload), &status, NULL, NULL)) {
        return false;
    }
    if(status != CHAMELEON_STATUS_LF_TAG_OK && status != CHAMELEON_STATUS_SUCCESS) {
        FURI_LOG_W(TAG, "T5577 block %u: status 0x%02X", block, status);
        return false;
    }
    return true;
}

void cp0_lf_release(void) {
    cp0_lf_emulate_stop();
    bool chameleon = lf.reader == Cp0LfReaderChameleonUltra ||
                     lf.reader == Cp0LfReaderChameleonLite;
    if(chameleon && lf.fd >= 0 && lf.mode_at_open == 0) {
        /* it was emulating its own slots before PocketRF used it */
        const uint8_t tag_mode = 0;
        chameleon_cmd_ok(CHAMELEON_CMD_CHANGE_DEVICE_MODE, &tag_mode, 1);
    }
    lf.reader_mode_set = false;
    tty_close();
}

/* ---- shared with 13.56 MHz (cp0_chameleon.h) ---- */

bool cp0_chameleon_reader_acquire(void) {
    if(lf.emulating) return false;
    if(cp0_lf_detect() != Cp0LfReaderChameleonUltra) return false;
    return chameleon_reader_mode();
}

bool cp0_chameleon_acquire(void) {
    if(lf.emulating) return false;
    Cp0LfReader reader = cp0_lf_detect();
    return reader == Cp0LfReaderChameleonUltra || reader == Cp0LfReaderChameleonLite;
}

bool cp0_chameleon_is_lite(void) {
    return lf.reader == Cp0LfReaderChameleonLite;
}

bool cp0_chameleon_cmd(
    uint16_t cmd,
    const uint8_t* data,
    uint16_t size,
    uint16_t* status,
    uint8_t* out,
    size_t* out_size,
    uint32_t timeout_ms) {
    if(lf.fd < 0) return false;
    if(!chameleon_send(cmd, data, size)) return false;
    return chameleon_wait(cmd, status, out, out_size, timeout_ms, NULL, NULL);
}

void cp0_chameleon_forget_reader_mode(void) {
    lf.reader_mode_set = false;
}
