/* DRM output for the fbdev backend.
 *
 * The CardputerZero LCD (panel-mipi-dbi on spi0.0) shares SPI0 with the Cap's
 * CC1101. While a frame is sent to the panel the bus traffic raises the
 * CC1101's RSSI by 30-40 dB, which the Frequency Analyzer reports as a signal.
 * Through /dev/fb0 the kernel flushes frames from a worker at times we cannot
 * see. Here we become DRM master, show our own dumb buffer and flush damaged
 * rows ourselves (DIRTYFB runs the SPI transfer synchronously), from a plain
 * pthread so the furi scheduler never waits on it. The radio brackets RSSI
 * reads with cp0_display_quiet_begin/end: no flush runs then, and the last one
 * ended at least CP0_DRM_QUIET_US earlier.
 *
 * A radio chip's SPI transaction spans several spidev messages with its chip
 * select held in between (cs_change). A flush sent in that gap clocks pixels
 * into the selected chip: the ST25R3916 lost its oscillator setting and
 * transmit commands that way. So flushes and radio transactions exclude each
 * other (cp0_display_bus_begin/end): a transaction counts itself in bus_users
 * while its chip is selected, a flush waits for none, and transactions that
 * start while a flush is waiting let it go first.
 *
 * The radio comes first. A frame goes out in bands of CP0_DRM_BAND_ROWS rows
 * (about 1.5 ms of SPI each), and before each band the flush waits until no
 * chip wants the bus and the last transaction ended CP0_DRM_RADIO_GAP_US ago.
 * So a transaction waits at most for the band in progress, not for a whole
 * frame (about 17 ms). While card emulation holds the display (a reader is
 * talking to us and expects each answer within a few milliseconds), no band
 * is sent at all: the rows wait, the newest frame wins, and they go out once
 * the reader has gone. An emulation that lasts as long as its screen (the
 * ISO15693 listener) releases the hold now and then for one flush, using
 * cp0_display_busy() and cp0_display_flushes(). The hold is checked again
 * after the bus gate closes, so no band starts once a holder has set it and
 * selected its chip.
 *
 * On exit the saved CRTC (the fbdev console, i.e. the launcher's picture) is
 * put back. Any failure leaves the caller on plain fbdev. POCKETRF_DRM=0
 * disables this path.
 */
#include "cp0_drm.h"
#include "cp0_io.h"
#include <cp0_platform.h>
#include <furi.h>

#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define TAG "Cp0Drm"

#define CP0_DRM_MIN_FRAME_US  33000u /* at most ~30 flushes per second */
#define CP0_DRM_QUIET_US      2000u /* RSSI settles this long after a flush */
#define CP0_DRM_BUS_WAIT_US   1000000u /* give up waiting for the other side after this */
#define CP0_DRM_BAND_ROWS     16u /* rows per DIRTYFB call */
#define CP0_DRM_RADIO_GAP_US  500u /* bus idle this long before a band */
#define CP0_DRM_RADIO_SPIN_US 3000u /* a waiting task polls the gate this long */

static struct {
    int fd;
    uint32_t crtc_id;
    uint32_t connector_id;
    struct drm_mode_modeinfo mode;
    struct drm_mode_crtc saved;
    bool saved_valid;
    uint32_t fb_id;
    uint32_t handle;
    uint32_t pitch;
    uint64_t size;
    uint8_t* map;
    unsigned width, height;

    pthread_t thread;
    bool thread_started;
    pthread_mutex_t frame_lock; /* staged frame */
    pthread_cond_t frame_cond;
    uint16_t* staged;
    uint16_t* shown;
    bool frame_pending;
    bool stop;

    pthread_mutex_t rf_lock; /* held during a flush, or by the radio */
    uint64_t last_flush_end_us;
    int bus_users; /* radio chips selected right now */
    int radio_waiting; /* radio transactions waiting for the bus */
    uint64_t last_radio_end_us; /* when the last radio transaction ended */
    bool flush_waiting; /* a flush waits for bus_users to reach 0 */
    bool flushing;
    bool hold; /* card emulation in progress: defer flushes */
    bool sending; /* the flush thread has taken a frame or rows it has not sent yet */
    uint32_t flushes; /* staged rows all sent, counted */
} drm = {.fd = -1};

static uint64_t now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)ts.tv_nsec / 1000u;
}

static int drm_ioctl(unsigned long request, void* arg) {
    int ret;
    do {
        ret = ioctl(drm.fd, request, arg);
    } while(ret < 0 && (errno == EINTR || errno == EAGAIN));
    return ret;
}

static bool drm_pick_output(void) {
    struct drm_mode_card_res res;
    memset(&res, 0, sizeof(res));
    if(drm_ioctl(DRM_IOCTL_MODE_GETRESOURCES, &res) < 0) return false;
    if(!res.count_connectors || !res.count_crtcs) return false;
    uint32_t* connectors = calloc(res.count_connectors, sizeof(uint32_t));
    uint32_t* crtcs = calloc(res.count_crtcs, sizeof(uint32_t));
    uint32_t* encoders = calloc(res.count_encoders ? res.count_encoders : 1, sizeof(uint32_t));
    struct drm_mode_card_res res2 = res;
    res2.connector_id_ptr = (uintptr_t)connectors;
    res2.crtc_id_ptr = (uintptr_t)crtcs;
    res2.encoder_id_ptr = (uintptr_t)encoders;
    res2.fb_id_ptr = 0;
    res2.count_fbs = 0;
    bool found = false;
    if(drm_ioctl(DRM_IOCTL_MODE_GETRESOURCES, &res2) == 0) {
        for(uint32_t i = 0; i < res2.count_connectors && !found; i++) {
            struct drm_mode_get_connector conn;
            memset(&conn, 0, sizeof(conn));
            conn.connector_id = connectors[i];
            if(drm_ioctl(DRM_IOCTL_MODE_GETCONNECTOR, &conn) < 0) continue;
            if(conn.connection != 1 || conn.count_modes == 0) continue;
            struct drm_mode_modeinfo* modes = calloc(conn.count_modes, sizeof(*modes));
            uint32_t* conn_encoders =
                calloc(conn.count_encoders ? conn.count_encoders : 1, sizeof(uint32_t));
            struct drm_mode_get_connector conn2;
            memset(&conn2, 0, sizeof(conn2));
            conn2.connector_id = connectors[i];
            conn2.count_modes = conn.count_modes;
            conn2.modes_ptr = (uintptr_t)modes;
            conn2.count_encoders = conn.count_encoders;
            conn2.encoders_ptr = (uintptr_t)conn_encoders;
            if(drm_ioctl(DRM_IOCTL_MODE_GETCONNECTOR, &conn2) == 0 && conn2.count_modes) {
                drm.mode = modes[0];
                for(uint32_t m = 0; m < conn2.count_modes; m++) {
                    if(modes[m].type & DRM_MODE_TYPE_PREFERRED) {
                        drm.mode = modes[m];
                        break;
                    }
                }
                uint32_t encoder_id = conn2.encoder_id ? conn2.encoder_id :
                                                         (conn2.count_encoders ? conn_encoders[0] : 0);
                struct drm_mode_get_encoder enc;
                memset(&enc, 0, sizeof(enc));
                enc.encoder_id = encoder_id;
                if(encoder_id && drm_ioctl(DRM_IOCTL_MODE_GETENCODER, &enc) == 0) {
                    uint32_t crtc = enc.crtc_id;
                    for(uint32_t c = 0; !crtc && c < res2.count_crtcs; c++) {
                        if(enc.possible_crtcs & (1u << c)) crtc = crtcs[c];
                    }
                    if(crtc) {
                        drm.crtc_id = crtc;
                        drm.connector_id = connectors[i];
                        found = true;
                    }
                }
            }
            free(modes);
            free(conn_encoders);
        }
    }
    free(connectors);
    free(crtcs);
    free(encoders);
    return found;
}

static bool drm_create_buffer(void) {
    drm.width = drm.mode.hdisplay;
    drm.height = drm.mode.vdisplay;
    struct drm_mode_create_dumb create;
    memset(&create, 0, sizeof(create));
    create.width = drm.width;
    create.height = drm.height;
    create.bpp = 16;
    if(drm_ioctl(DRM_IOCTL_MODE_CREATE_DUMB, &create) < 0) return false;
    drm.handle = create.handle;
    drm.pitch = create.pitch;
    drm.size = create.size;

    struct drm_mode_fb_cmd2 fb;
    memset(&fb, 0, sizeof(fb));
    fb.width = drm.width;
    fb.height = drm.height;
    fb.pixel_format = DRM_FORMAT_RGB565;
    fb.handles[0] = drm.handle;
    fb.pitches[0] = drm.pitch;
    if(drm_ioctl(DRM_IOCTL_MODE_ADDFB2, &fb) < 0) return false;
    drm.fb_id = fb.fb_id;

    struct drm_mode_map_dumb map;
    memset(&map, 0, sizeof(map));
    map.handle = drm.handle;
    if(drm_ioctl(DRM_IOCTL_MODE_MAP_DUMB, &map) < 0) return false;
    void* p = mmap(NULL, drm.size, PROT_READ | PROT_WRITE, MAP_SHARED, drm.fd, map.offset);
    if(p == MAP_FAILED) return false;
    drm.map = p;
    memset(drm.map, 0, drm.size);
    return true;
}

static void drm_release_buffer(void) {
    if(drm.map) munmap(drm.map, drm.size);
    drm.map = NULL;
    if(drm.fb_id) {
        uint32_t id = drm.fb_id;
        drm_ioctl(DRM_IOCTL_MODE_RMFB, &id);
        drm.fb_id = 0;
    }
    if(drm.handle) {
        struct drm_mode_destroy_dumb d = {.handle = drm.handle};
        drm_ioctl(DRM_IOCTL_MODE_DESTROY_DUMB, &d);
        drm.handle = 0;
    }
}

/* Flush side of the bus gate (see the top of the file). Sequentially
 * consistent: a radio user increments bus_users before it checks flushing,
 * and a flush sets flushing before it checks bus_users, so one of the two
 * always sees the other. */
static void drm_bus_gate_close(void) {
    const uint64_t start = now_us();
    __atomic_store_n(&drm.flush_waiting, true, __ATOMIC_SEQ_CST);
    for(;;) {
        while(__atomic_load_n(&drm.bus_users, __ATOMIC_SEQ_CST) > 0 &&
              now_us() - start < CP0_DRM_BUS_WAIT_US) {
            cp0_sleep_us(100);
        }
        __atomic_store_n(&drm.flushing, true, __ATOMIC_SEQ_CST);
        if(__atomic_load_n(&drm.bus_users, __ATOMIC_SEQ_CST) == 0) break;
        if(now_us() - start >= CP0_DRM_BUS_WAIT_US) {
            static bool reported;
            if(!reported) FURI_LOG_W(TAG, "SPI chip select held over 1 s, flushing anyway");
            reported = true;
            break;
        }
        __atomic_store_n(&drm.flushing, false, __ATOMIC_SEQ_CST);
    }
}

static void drm_bus_gate_open(void) {
    __atomic_store_n(&drm.flushing, false, __ATOMIC_SEQ_CST);
    __atomic_store_n(&drm.flush_waiting, false, __ATOMIC_SEQ_CST);
}

static void drm_bus_wait(uint64_t start) {
    if(cp0_port_is_task) {
        /* A band ends within a couple of milliseconds and the flush then lets
         * us go first: poll for it rather than sleep a whole tick. A task must
         * not sleep in the kernel (the scheduler would stall), so after that
         * give up the CPU a tick at a time. */
        if(now_us() - start < CP0_DRM_RADIO_SPIN_US) return;
        furi_delay_tick(1);
    } else {
        cp0_sleep_us(100);
    }
}

/* Radio side: called when a chip's CS goes low, before the first message. */
static void drm_bus_begin(void) {
    const uint64_t start = now_us();
    bool waiting = false;
    for(;;) {
        while((__atomic_load_n(&drm.flushing, __ATOMIC_SEQ_CST) ||
               __atomic_load_n(&drm.flush_waiting, __ATOMIC_SEQ_CST)) &&
              now_us() - start < CP0_DRM_BUS_WAIT_US) {
            if(!waiting) {
                waiting = true;
                __atomic_add_fetch(&drm.radio_waiting, 1, __ATOMIC_SEQ_CST);
            }
            drm_bus_wait(start);
        }
        __atomic_add_fetch(&drm.bus_users, 1, __ATOMIC_SEQ_CST);
        if(!__atomic_load_n(&drm.flushing, __ATOMIC_SEQ_CST)) break;
        if(now_us() - start >= CP0_DRM_BUS_WAIT_US) break;
        __atomic_sub_fetch(&drm.bus_users, 1, __ATOMIC_SEQ_CST);
    }
    if(waiting) __atomic_sub_fetch(&drm.radio_waiting, 1, __ATOMIC_SEQ_CST);
}

/* Radio side: called after the message that releases CS. */
static void drm_bus_end(void) {
    __atomic_store_n(&drm.last_radio_end_us, now_us(), __ATOMIC_SEQ_CST);
    int users = __atomic_load_n(&drm.bus_users, __ATOMIC_SEQ_CST);
    while(users > 0 && !__atomic_compare_exchange_n(
                           &drm.bus_users, &users, users - 1, false, __ATOMIC_SEQ_CST,
                           __ATOMIC_SEQ_CST)) {
    }
}

/* Sequentially consistent with the bus gate: a holder stores hold before
 * its chip's CS goes low (drm_bus_begin reads flushing), and a band sets
 * flushing before it checks hold again, so a band either sees the hold or
 * is waited for. */
static bool drm_held(void) {
    return __atomic_load_n(&drm.hold, __ATOMIC_SEQ_CST) &&
           !__atomic_load_n(&drm.stop, __ATOMIC_SEQ_CST);
}

/* Before a band: let the radio have the bus first. Returns false while the
 * display is held; the band then waits for the next flush. */
static bool drm_band_wait(void) {
    const uint64_t start = now_us();
    for(;;) {
        if(drm_held()) return false;
        const uint64_t now = now_us();
        if(__atomic_load_n(&drm.radio_waiting, __ATOMIC_SEQ_CST) == 0 &&
           __atomic_load_n(&drm.bus_users, __ATOMIC_SEQ_CST) == 0 &&
           now - __atomic_load_n(&drm.last_radio_end_us, __ATOMIC_SEQ_CST) >=
               CP0_DRM_RADIO_GAP_US) {
            return true;
        }
        /* a radio that never pauses must not freeze the screen */
        if(now - start >= CP0_DRM_BUS_WAIT_US) return true;
        cp0_sleep_us(100);
    }
}

/* Rows copied into the scanout buffer but not sent to the panel yet
 * (flush thread only). */
static int drm_dirty_first = -1, drm_dirty_last = -1;

/* Copy damaged rows into the scanout buffer; they are sent by drm_send_dirty. */
static void drm_stage_rows(const uint16_t* frame) {
    unsigned w = drm.width < CP0_LCD_WIDTH ? drm.width : CP0_LCD_WIDTH;
    unsigned h = drm.height < CP0_LCD_HEIGHT ? drm.height : CP0_LCD_HEIGHT;
    unsigned ox = (drm.width - w) / 2, oy = (drm.height - h) / 2;
    for(unsigned y = 0; y < h; y++) {
        const uint16_t* src = frame + y * CP0_LCD_WIDTH;
        uint16_t* old = drm.shown + y * CP0_LCD_WIDTH;
        if(memcmp(src, old, w * 2) == 0) continue;
        memcpy(old, src, w * 2);
        memcpy(drm.map + (size_t)(oy + y) * drm.pitch + ox * 2, src, w * 2);
        if(drm_dirty_first < 0 || (int)y < drm_dirty_first) drm_dirty_first = (int)y;
        if((int)y > drm_dirty_last) drm_dirty_last = (int)y;
    }
}

/* Send rows [first, last] to the panel in one DIRTYFB call. False if the
 * display was held meanwhile: nothing was sent. */
static bool drm_send_rows(unsigned first, unsigned last) {
    unsigned w = drm.width < CP0_LCD_WIDTH ? drm.width : CP0_LCD_WIDTH;
    unsigned h = drm.height < CP0_LCD_HEIGHT ? drm.height : CP0_LCD_HEIGHT;
    unsigned ox = (drm.width - w) / 2, oy = (drm.height - h) / 2;
    struct drm_clip_rect clip = {
        .x1 = ox,
        .y1 = oy + first,
        .x2 = ox + w,
        .y2 = oy + last + 1,
    };
    struct drm_mode_fb_dirty_cmd dirty;
    memset(&dirty, 0, sizeof(dirty));
    dirty.fb_id = drm.fb_id;
    dirty.num_clips = 1;
    dirty.clips_ptr = (uintptr_t)&clip;
    /* Bounded: a radio user that was stopped half way must not freeze the screen. */
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 100 * 1000000L;
    if(until.tv_nsec >= 1000000000L) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000L;
    }
    bool locked = pthread_mutex_timedlock(&drm.rf_lock, &until) == 0;
    drm_bus_gate_close();
    const bool held = drm_held();
    if(!held) {
        drm_ioctl(DRM_IOCTL_MODE_DIRTYFB, &dirty);
        __atomic_store_n(&drm.last_flush_end_us, now_us(), __ATOMIC_RELEASE);
    }
    drm_bus_gate_open();
    if(locked) pthread_mutex_unlock(&drm.rf_lock);
    return !held;
}

/* Send the staged rows band by band, the radio first (see the top of the
 * file). Stops early while the display is held; the rest stays staged. */
static void drm_send_dirty(void) {
    while(drm_dirty_first >= 0) {
        if(!drm_band_wait()) return;
        const unsigned first = (unsigned)drm_dirty_first;
        unsigned last = first + CP0_DRM_BAND_ROWS - 1;
        if(last > (unsigned)drm_dirty_last) last = (unsigned)drm_dirty_last;
        if(!drm_send_rows(first, last)) return;
        if(last == (unsigned)drm_dirty_last) {
            drm_dirty_first = drm_dirty_last = -1;
        } else {
            drm_dirty_first = (int)last + 1;
        }
    }
}

static void* drm_thread(void* arg) {
    UNUSED(arg);
    uint16_t* frame = malloc(CP0_LCD_WIDTH * CP0_LCD_HEIGHT * sizeof(uint16_t));
    uint64_t last_start = 0;
    pthread_mutex_lock(&drm.frame_lock);
    while(!drm.stop) {
        if(!drm.frame_pending && drm_dirty_first < 0) {
            pthread_cond_wait(&drm.frame_cond, &drm.frame_lock);
            continue;
        }
        /* or else rows a held display left staged */
        bool have_frame = drm.frame_pending;
        __atomic_store_n(&drm.sending, true, __ATOMIC_SEQ_CST);
        if(have_frame) {
            memcpy(frame, drm.staged, CP0_LCD_WIDTH * CP0_LCD_HEIGHT * sizeof(uint16_t));
            __atomic_store_n(&drm.frame_pending, false, __ATOMIC_SEQ_CST);
        }
        pthread_mutex_unlock(&drm.frame_lock);

        uint64_t now = now_us();
        if(last_start && now - last_start < CP0_DRM_MIN_FRAME_US) {
            cp0_sleep_us((uint32_t)(CP0_DRM_MIN_FRAME_US - (now - last_start)));
            /* a newer frame may have arrived meanwhile: take that one */
            pthread_mutex_lock(&drm.frame_lock);
            if(drm.frame_pending) {
                memcpy(frame, drm.staged, CP0_LCD_WIDTH * CP0_LCD_HEIGHT * sizeof(uint16_t));
                drm.frame_pending = false;
                have_frame = true;
            }
            pthread_mutex_unlock(&drm.frame_lock);
        }
        /* Card emulation answers a reader within milliseconds: while it runs,
         * frames wait, however long, and the newest one goes out after. A
         * long session releases the hold for a moment when the reader is
         * quiet (cp0_display_busy), so notice that soon. */
        bool held = false;
        while(drm_held()) {
            held = true;
            cp0_sleep_us(1000u);
        }
        if(held) {
            pthread_mutex_lock(&drm.frame_lock);
            if(drm.frame_pending) {
                memcpy(frame, drm.staged, CP0_LCD_WIDTH * CP0_LCD_HEIGHT * sizeof(uint16_t));
                drm.frame_pending = false;
                have_frame = true;
            }
            pthread_mutex_unlock(&drm.frame_lock);
        }
        last_start = now_us();
        if(have_frame) drm_stage_rows(frame);
        drm_send_dirty();
        if(drm_dirty_first < 0) __atomic_add_fetch(&drm.flushes, 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&drm.sending, false, __ATOMIC_SEQ_CST);
        pthread_mutex_lock(&drm.frame_lock);
    }
    pthread_mutex_unlock(&drm.frame_lock);
    free(frame);
    return NULL;
}

static void drm_hold(bool hold) {
    __atomic_store_n(&drm.hold, hold, __ATOMIC_SEQ_CST);
}

/* A frame or rows not on the panel yet. Staged rows are only cleared once
 * sent, so a flush cut short by the hold still counts. */
static bool drm_busy(void) {
    return __atomic_load_n(&drm.frame_pending, __ATOMIC_SEQ_CST) ||
           __atomic_load_n(&drm.sending, __ATOMIC_SEQ_CST) ||
           __atomic_load_n(&drm_dirty_first, __ATOMIC_SEQ_CST) >= 0;
}

static uint32_t drm_flushes(void) {
    return __atomic_load_n(&drm.flushes, __ATOMIC_SEQ_CST);
}

/* Who holds the quiet span: a task (all tasks share one thread) or thread. */
static void* volatile drm_quiet_owner;

static void drm_quiet_begin(void) {
    if(!drm.thread_started || drm_quiet_owner == cp0_self()) return;
    /* Never block a furi task in a pthread mutex another task may hold (the
     * FreeRTOS port would keep running the blocked task): poll instead. */
    while(pthread_mutex_trylock(&drm.rf_lock) != 0) {
        if(cp0_port_is_task) {
            furi_delay_tick(1);
        } else {
            cp0_sleep_us(500);
        }
    }
    drm_quiet_owner = cp0_self();
    for(;;) {
        uint64_t since = now_us() - __atomic_load_n(&drm.last_flush_end_us, __ATOMIC_ACQUIRE);
        if(since >= CP0_DRM_QUIET_US) break;
        /* a task must not sleep in the kernel: the scheduler would stall */
        if(cp0_port_is_task) {
            furi_delay_tick(1);
        } else {
            cp0_sleep_us(CP0_DRM_QUIET_US - since);
        }
    }
}

static void drm_quiet_end(void) {
    if(drm_quiet_owner != cp0_self()) return;
    drm_quiet_owner = NULL;
    pthread_mutex_unlock(&drm.rf_lock);
}

static void drm_close_all(void) {
    drm_release_buffer();
    if(drm.fd >= 0) {
        ioctl(drm.fd, DRM_IOCTL_DROP_MASTER, 0);
        close(drm.fd);
    }
    drm.fd = -1;
}

static bool drm_card_is_panel(const char* path) {
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if(fd < 0) return false;
    char name[32] = {0};
    struct drm_version v;
    memset(&v, 0, sizeof(v));
    v.name = name;
    v.name_len = sizeof(name) - 1;
    bool panel = ioctl(fd, DRM_IOCTL_VERSION, &v) == 0 && strcmp(name, "panel-mipi-dbi") == 0;
    close(fd);
    return panel;
}

/* The card that drives the same display as the framebuffer: on the
 * CardputerZero the LCD is card1 (panel-mipi-dbi on spi0.0), while card0 is
 * vc4, held by the desktop. */
static bool drm_find_card(const char* fb_path, char* out, size_t size) {
    char real[PATH_MAX], path[PATH_MAX], fb_dev[PATH_MAX], card_dev[PATH_MAX];
    const char* fb = realpath(fb_path, real) ? real : fb_path;
    const char* base = strrchr(fb, '/');
    base = base ? base + 1 : fb;
    snprintf(path, sizeof(path), "/sys/class/graphics/%s/device", base);
    bool have_fb_dev = realpath(path, fb_dev) != NULL;
    for(int i = 0; have_fb_dev && i < 16; i++) {
        snprintf(path, sizeof(path), "/sys/class/drm/card%d/device", i);
        if(!realpath(path, card_dev) || strcmp(fb_dev, card_dev) != 0) continue;
        snprintf(out, size, "/dev/dri/card%d", i);
        return true;
    }
    for(int i = 0; i < 16; i++) {
        snprintf(path, sizeof(path), "/dev/dri/card%d", i);
        if(!drm_card_is_panel(path)) continue;
        snprintf(out, size, "%s", path);
        return true;
    }
    return false;
}

bool cp0_drm_open(const char* fb_path) {
    const char* env = getenv("POCKETRF_DRM");
    if(env && strcmp(env, "0") == 0) return false;
    char card[PATH_MAX];
    const char* path = card;
    if(env && env[0] == '/') {
        path = env;
    } else if(!drm_find_card(fb_path, card, sizeof(card))) {
        FURI_LOG_W(TAG, "no DRM card for %s, using fbdev", fb_path);
        return false;
    }
    drm.fd = open(path, O_RDWR | O_CLOEXEC);
    if(drm.fd < 0) {
        FURI_LOG_W(TAG, "%s: %s, using fbdev", path, strerror(errno));
        return false;
    }
    if(ioctl(drm.fd, DRM_IOCTL_SET_MASTER, 0) < 0) {
        FURI_LOG_W(TAG, "%s: not DRM master (%s), using fbdev", path, strerror(errno));
        drm_close_all();
        return false;
    }
    if(!drm_pick_output() || !drm_create_buffer()) {
        FURI_LOG_W(TAG, "no usable output (%s), using fbdev", strerror(errno));
        drm_close_all();
        return false;
    }
    memset(&drm.saved, 0, sizeof(drm.saved));
    drm.saved.crtc_id = drm.crtc_id;
    drm.saved_valid = drm_ioctl(DRM_IOCTL_MODE_GETCRTC, &drm.saved) == 0 && drm.saved.fb_id;

    struct drm_mode_crtc set;
    memset(&set, 0, sizeof(set));
    set.crtc_id = drm.crtc_id;
    set.fb_id = drm.fb_id;
    set.set_connectors_ptr = (uintptr_t)&drm.connector_id;
    set.count_connectors = 1;
    set.mode = drm.mode;
    set.mode_valid = 1;
    if(drm_ioctl(DRM_IOCTL_MODE_SETCRTC, &set) < 0) {
        FURI_LOG_W(TAG, "SETCRTC failed (%s), using fbdev", strerror(errno));
        drm_close_all();
        return false;
    }

    size_t frame_bytes = CP0_LCD_WIDTH * CP0_LCD_HEIGHT * sizeof(uint16_t);
    drm.staged = calloc(1, frame_bytes);
    drm.shown = calloc(1, frame_bytes);
    pthread_mutex_init(&drm.frame_lock, NULL);
    pthread_cond_init(&drm.frame_cond, NULL);
    pthread_mutex_init(&drm.rf_lock, NULL);
    drm.stop = false;
    drm.frame_pending = false;
    drm_dirty_first = drm_dirty_last = -1;
    /* With every signal blocked: SIGALRM is the FreeRTOS tick and must only
     * reach task threads. */
    unsigned long tid = 0;
    drm.thread_started = cp0_pthread_start(drm_thread, NULL, false, &tid);
    drm.thread = (pthread_t)tid;
    if(!drm.thread_started) {
        cp0_drm_close();
        return false;
    }
    cp0_display_set_quiet_hooks(drm_quiet_begin, drm_quiet_end);
    cp0_display_set_bus_hooks(drm_bus_begin, drm_bus_end);
    cp0_display_set_hold_hook(drm_hold);
    cp0_display_set_busy_hooks(drm_busy, drm_flushes);
    FURI_LOG_I(
        TAG, "DRM output %s %ux%u, crtc %lu", path, drm.width, drm.height, (unsigned long)drm.crtc_id);
    return true;
}

void cp0_drm_present(const uint16_t* rgb565) {
    if(!drm.thread_started) return;
    pthread_mutex_lock(&drm.frame_lock);
    memcpy(drm.staged, rgb565, CP0_LCD_WIDTH * CP0_LCD_HEIGHT * sizeof(uint16_t));
    drm.frame_pending = true;
    pthread_cond_signal(&drm.frame_cond);
    pthread_mutex_unlock(&drm.frame_lock);
}

/* No furi calls: also used on the crash/exit path. */
void cp0_drm_close(void) {
    if(drm.fd < 0) return;
    cp0_display_set_bus_hooks(NULL, NULL);
    cp0_display_set_hold_hook(NULL);
    cp0_display_set_busy_hooks(NULL, NULL);
    __atomic_store_n(&drm.hold, false, __ATOMIC_RELEASE);
    bool joined = true;
    if(drm.thread_started) {
        /* Bounded throughout: this also runs from a fatal signal, maybe in a
         * thread that holds frame_lock or is the flush thread itself. */
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += 1;
        bool locked = pthread_mutex_timedlock(&drm.frame_lock, &until) == 0;
        drm.stop = true;
        pthread_cond_signal(&drm.frame_cond);
        if(locked) pthread_mutex_unlock(&drm.frame_lock);
        if(!pthread_equal(pthread_self(), drm.thread)) {
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_sec += 1;
            joined = pthread_timedjoin_np(drm.thread, NULL, &until) == 0;
        } else {
            joined = false;
        }
        drm.thread_started = false;
    }
    if(drm.saved_valid) {
        struct drm_mode_crtc set = drm.saved;
        set.set_connectors_ptr = (uintptr_t)&drm.connector_id;
        set.count_connectors = 1;
        drm_ioctl(DRM_IOCTL_MODE_SETCRTC, &set);
    }
    if(!joined) {
        /* the flush thread may still touch the buffers: leave them to exit */
        ioctl(drm.fd, DRM_IOCTL_DROP_MASTER, 0);
        return;
    }
    drm_close_all();
    free(drm.staged);
    free(drm.shown);
    drm.staged = drm.shown = NULL;
}

bool cp0_drm_active(void) {
    return drm.fd >= 0;
}
