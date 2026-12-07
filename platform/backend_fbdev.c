/* Device backend: /dev/fb0 for the picture, evdev for the keyboard. */
#include "cp0_io.h"
#include "cp0_keyboard_io.h"
#include <linux/input.h>
#include "cp0_drm.h"
#include <furi.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define TAG "Cp0Fbdev"
#define MAX_KEYBOARDS 4

static struct {
    int fb_fd;
    uint8_t* fb;
    size_t fb_size;
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    int kbd_fd[MAX_KEYBOARDS];
    size_t kbd_count;
    bool kbd_builtin[MAX_KEYBOARDS]; /* the CardputerZero keyboard (tca8418) */
    bool bgr;
    uint8_t* saved;
    uint16_t* last; /* last frame written, to skip unchanged rows */
    bool last_valid;
    bool drm;
} fbdev = {.fb_fd = -1};

static bool fbdev_is_keyboard(int fd) {
    unsigned long bits[(KEY_MAX + 1) / (8 * sizeof(unsigned long)) + 1];
    memset(bits, 0, sizeof(bits));
    if(ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) return false;
    const size_t bpl = 8 * sizeof(unsigned long);
    return (bits[KEY_ENTER / bpl] >> (KEY_ENTER % bpl)) & 1;
}

static bool fbdev_has_key(int fd, int code) {
    unsigned long bits[(KEY_MAX + 1) / (8 * sizeof(unsigned long)) + 1];
    memset(bits, 0, sizeof(bits));
    if(ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) return false;
    const size_t bpl = 8 * sizeof(unsigned long);
    return (bits[code / bpl] >> (code % bpl)) & 1;
}

/* Take the keyboard exclusively while we run, so the launcher (which keeps
 * its own handle) does not act on our keys. Released when the fd closes. */
static void fbdev_add_keyboard(int fd) {
    if(fbdev.kbd_count >= MAX_KEYBOARDS) {
        close(fd);
        return;
    }
    if(ioctl(fd, EVIOCGRAB, (void*)1) != 0) {
        /* someone else grabbed it: still read what we get */
    }
    /* The built-in keyboard (tca8418) has no '-' key: its Sym layer sends
     * symbols as borrowed codes. A full keyboard has KEY_MINUS. */
    char name[64] = {0};
    ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
    bool builtin = strstr(name, "tca8418") != NULL || !fbdev_has_key(fd, KEY_MINUS);
    FURI_LOG_I("Cp0Fbdev", "keyboard \"%s\"%s", name, builtin ? " (built-in, Sym layer)" : "");
    fbdev.kbd_builtin[fbdev.kbd_count] = builtin;
    fbdev.kbd_fd[fbdev.kbd_count] = fd;
    fbdev.kbd_count++;
}

static void fbdev_open_keyboards(void) {
    const char* env[] = {getenv("POCKETRF_KEYBOARD"), getenv("APPLAUNCH_LINUX_KEYBOARD_DEVICE")};
    for(size_t i = 0; i < COUNT_OF(env); i++) {
        if(!env[i]) continue;
        int fd = open(env[i], O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if(fd >= 0) {
            fbdev_add_keyboard(fd);
            return;
        }
    }
    int fd = open("/dev/input/by-path/platform-3f804000.i2c-event", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if(fd >= 0) {
        fbdev_add_keyboard(fd);
        return;
    }
    for(int i = 0; i < 32 && fbdev.kbd_count < MAX_KEYBOARDS; i++) {
        char path[32];
        snprintf(path, sizeof(path), "/dev/input/event%d", i);
        fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if(fd < 0) continue;
        if(fbdev_is_keyboard(fd)) {
            fbdev_add_keyboard(fd);
        } else {
            close(fd);
        }
    }
}

static bool fbdev_init(void) {
    const char* path = getenv("POCKETRF_FBDEV");
    if(!path) path = "/dev/fb0";
    fbdev.fb_fd = open(path, O_RDWR | O_CLOEXEC);
    if(fbdev.fb_fd < 0) return false;
    if(ioctl(fbdev.fb_fd, FBIOGET_VSCREENINFO, &fbdev.var) < 0 ||
       ioctl(fbdev.fb_fd, FBIOGET_FSCREENINFO, &fbdev.fix) < 0 ||
       (fbdev.var.bits_per_pixel != 16 && fbdev.var.bits_per_pixel != 32)) {
        close(fbdev.fb_fd);
        fbdev.fb_fd = -1;
        return false;
    }
    /* Some panels expose BGR565: red in the low bits. */
    fbdev.bgr = fbdev.var.bits_per_pixel == 16 && fbdev.var.red.offset == 0 &&
                fbdev.var.blue.offset == 11;
    fbdev.fb_size = (size_t)fbdev.fix.line_length * fbdev.var.yres_virtual;
    fbdev.fb = mmap(NULL, fbdev.fb_size, PROT_READ | PROT_WRITE, MAP_SHARED, fbdev.fb_fd, 0);
    if(fbdev.fb == MAP_FAILED) {
        close(fbdev.fb_fd);
        fbdev.fb_fd = -1;
        return false;
    }
    /* Keep what was on screen (the launcher) and put it back on exit, in case
     * whoever is underneath does not repaint after we quit. */
    fbdev.saved = malloc(fbdev.fb_size);
    if(fbdev.saved) memcpy(fbdev.saved, fbdev.fb, fbdev.fb_size);
    fbdev_open_keyboards();
    fbdev.drm = cp0_drm_open(path);
    if(!fbdev.drm) fbdev.last = calloc(CP0_LCD_WIDTH * CP0_LCD_HEIGHT, sizeof(uint16_t));
    FURI_LOG_I(
        TAG,
        "%ux%u %ubpp%s, %zu keyboard(s)",
        fbdev.var.xres,
        fbdev.var.yres,
        fbdev.var.bits_per_pixel,
        fbdev.bgr ? " BGR" : "",
        fbdev.kbd_count);
    return true;
}

static void fbdev_deinit(void) {
    if(fbdev.drm) {
        /* fb0 was never touched: the console comes back as it was */
        cp0_drm_close();
        fbdev.drm = false;
    } else if(fbdev.fb && fbdev.fb != MAP_FAILED) {
        if(fbdev.saved) {
            memcpy(fbdev.fb, fbdev.saved, fbdev.fb_size);
        } else {
            memset(fbdev.fb, 0, fbdev.fb_size);
        }
    }
    if(fbdev.fb && fbdev.fb != MAP_FAILED) munmap(fbdev.fb, fbdev.fb_size);
    fbdev.fb = NULL;
    free(fbdev.saved);
    fbdev.saved = NULL;
    free(fbdev.last);
    fbdev.last = NULL;
    fbdev.last_valid = false;
    if(fbdev.fb_fd >= 0) close(fbdev.fb_fd);
    fbdev.fb_fd = -1;
    for(size_t i = 0; i < fbdev.kbd_count; i++) close(fbdev.kbd_fd[i]);
    fbdev.kbd_count = 0;
}

static void fbdev_present(const uint16_t* rgb565) {
    if(fbdev.drm) {
        cp0_drm_present(rgb565);
        return;
    }
    if(!fbdev.fb) return;
    unsigned w = fbdev.var.xres < CP0_LCD_WIDTH ? fbdev.var.xres : CP0_LCD_WIDTH;
    unsigned h = fbdev.var.yres < CP0_LCD_HEIGHT ? fbdev.var.yres : CP0_LCD_HEIGHT;
    unsigned ox = (fbdev.var.xres - w) / 2;
    unsigned oy = (fbdev.var.yres - h) / 2;
    uint8_t* base = fbdev.fb + (size_t)fbdev.var.yoffset * fbdev.fix.line_length;
    for(unsigned y = 0; y < h; y++) {
        const uint16_t* src = rgb565 + y * CP0_LCD_WIDTH;
        /* Unchanged rows are not written: every written page is sent to the
         * panel over the SPI bus the CC1101 shares. */
        if(fbdev.last) {
            uint16_t* old = fbdev.last + y * CP0_LCD_WIDTH;
            if(fbdev.last_valid && memcmp(old, src, w * 2) == 0) continue;
            memcpy(old, src, w * 2);
        }
        uint8_t* dst = base + (size_t)(oy + y) * fbdev.fix.line_length;
        if(fbdev.var.bits_per_pixel == 16 && !fbdev.bgr) {
            memcpy(dst + ox * 2, src, w * 2);
        } else if(fbdev.var.bits_per_pixel == 16) {
            uint16_t* d16 = (uint16_t*)dst + ox;
            for(unsigned x = 0; x < w; x++) {
                uint16_t c = src[x];
                d16[x] = (uint16_t)((c & 0x1F) << 11 | (c & 0x07E0) | c >> 11);
            }
        } else {
            uint32_t* d32 = (uint32_t*)dst + ox;
            for(unsigned x = 0; x < w; x++) {
                uint16_t c = src[x];
                uint32_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
                r = r << 3 | r >> 2;
                g = g << 2 | g >> 4;
                b = b << 3 | b >> 2;
                d32[x] = (fbdev.var.transp.length ? 0xFFu << fbdev.var.transp.offset : 0) |
                         r << fbdev.var.red.offset | g << fbdev.var.green.offset |
                         b << fbdev.var.blue.offset;
            }
        }
    }
    fbdev.last_valid = fbdev.last != NULL;
}

static void fbdev_poll(void) {
    for(size_t i = 0; i < fbdev.kbd_count; i++) {
        struct input_event ev[32];
        ssize_t n;
        while((n = read(fbdev.kbd_fd[i], ev, sizeof(ev))) > 0) {
            for(ssize_t e = 0; e < n / (ssize_t)sizeof(ev[0]); e++) {
                if(ev[e].type == EV_KEY)
                    cp0_kbd_key(ev[e].code, ev[e].value, fbdev.kbd_builtin[i]);
            }
        }
    }
}

const Cp0IoBackend cp0_io_backend_fbdev = {
    .name = "fbdev",
    .init = fbdev_init,
    .deinit = fbdev_deinit,
    .present = fbdev_present,
    .poll = fbdev_poll,
};
