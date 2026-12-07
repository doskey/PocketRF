/* See cp0_usb_gadget.h. Layout under /sys/kernel/config/usb_gadget/pocketrf:
 *   idVendor, idProduct, strings/0x409/{manufacturer,product,serialnumber}
 *   functions/acm.usbN | hid.usbN, configs/c.1 -> links, UDC */
#include <cp0_usb_gadget.h>
#include <cp0_platform.h>
#include <furi.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAG "Cp0Gadget"

#define GADGET_ROOT "/sys/kernel/config/usb_gadget"
#define GADGET_NAME "pocketrf"
#define GADGET_DIR  GADGET_ROOT "/" GADGET_NAME

static struct {
    bool active;
    char udc[64];
    char previous_owner[128]; /* gadget dir that had our UDC before */
    size_t function_count;
    char function_names[CP0_GADGET_MAX_FUNCTIONS][32];
    char function_devices[CP0_GADGET_MAX_FUNCTIONS][32];
} gadget;

static bool gadget_write(const char* relative, const char* value) {
    char path[256];
    snprintf(path, sizeof(path), GADGET_DIR "/%s", relative);
    if(!cp0_write_file(path, value)) {
        FURI_LOG_E(TAG, "write %s: %s", path, strerror(errno));
        return false;
    }
    return true;
}

static bool gadget_write_bin(const char* relative, const uint8_t* data, size_t size) {
    char path[256];
    snprintf(path, sizeof(path), GADGET_DIR "/%s", relative);
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if(fd < 0) return false;
    bool ok = write(fd, data, size) == (ssize_t)size;
    close(fd);
    return ok;
}

static bool gadget_mkdir(const char* relative) {
    char path[256];
    snprintf(path, sizeof(path), GADGET_DIR "%s%s", relative[0] ? "/" : "", relative);
    if(mkdir(path, 0755) != 0 && errno != EEXIST) {
        FURI_LOG_E(TAG, "mkdir %s: %s", path, strerror(errno));
        return false;
    }
    return true;
}

static bool gadget_find_udc(char* out, size_t size) {
    const char* env = getenv("POCKETRF_USB_UDC");
    if(env && env[0]) {
        snprintf(out, size, "%s", env);
        return true;
    }
    DIR* dir = opendir("/sys/class/udc");
    if(!dir) return false;
    struct dirent* entry;
    bool found = false;
    while((entry = readdir(dir))) {
        if(entry->d_name[0] == '.') continue;
        snprintf(out, size, "%s", entry->d_name);
        found = true;
        break;
    }
    closedir(dir);
    return found;
}

/* Find another gadget bound to `udc`, unbind it and remember it. */
static void gadget_take_udc(const char* udc) {
    gadget.previous_owner[0] = '\0';
    DIR* dir = opendir(GADGET_ROOT);
    if(!dir) return;
    struct dirent* entry;
    while((entry = readdir(dir))) {
        if(entry->d_name[0] == '.' || strcmp(entry->d_name, GADGET_NAME) == 0) continue;
        char path[256], value[64];
        snprintf(path, sizeof(path), GADGET_ROOT "/%s/UDC", entry->d_name);
        if(cp0_read_file(path, value, sizeof(value)) && strcmp(value, udc) == 0) {
            FURI_LOG_I(TAG, "borrowing %s from gadget %s", udc, entry->d_name);
            snprintf(gadget.previous_owner, sizeof(gadget.previous_owner), "%s", path);
            cp0_write_file(path, "\n");
        }
    }
    closedir(dir);
}

static void gadget_return_udc(void) {
    if(gadget.previous_owner[0]) {
        FURI_LOG_I(TAG, "returning %s", gadget.udc);
        cp0_write_file(gadget.previous_owner, gadget.udc);
        gadget.previous_owner[0] = '\0';
    }
}

static void gadget_remove_tree(void) {
    char path[256];
    /* config links, then strings, functions, gadget (configfs needs this order) */
    for(size_t i = 0; i < CP0_GADGET_MAX_FUNCTIONS; i++) {
        snprintf(path, sizeof(path), GADGET_DIR "/configs/c.1/f%u", (unsigned)i);
        unlink(path);
    }
    rmdir(GADGET_DIR "/configs/c.1/strings/0x409");
    rmdir(GADGET_DIR "/configs/c.1");
    DIR* dir = opendir(GADGET_DIR "/functions");
    if(dir) {
        struct dirent* entry;
        while((entry = readdir(dir))) {
            if(entry->d_name[0] == '.') continue;
            snprintf(path, sizeof(path), GADGET_DIR "/functions/%s", entry->d_name);
            rmdir(path);
        }
        closedir(dir);
    }
    rmdir(GADGET_DIR "/strings/0x409");
    rmdir(GADGET_DIR);
}

static void gadget_resolve_devices(void) {
    for(size_t i = 0; i < gadget.function_count; i++) {
        char path[256], value[32];
        gadget.function_devices[i][0] = '\0';
        if(strncmp(gadget.function_names[i], "hid.", 4) == 0) {
            snprintf(path, sizeof(path), GADGET_DIR "/functions/%s/dev", gadget.function_names[i]);
            unsigned major = 0, minor = 0;
            if(cp0_read_file(path, value, sizeof(value)) && sscanf(value, "%u:%u", &major, &minor) == 2) {
                snprintf(gadget.function_devices[i], sizeof(gadget.function_devices[i]), "/dev/hidg%u", minor);
            }
        } else {
            snprintf(path, sizeof(path), GADGET_DIR "/functions/%s/port_num", gadget.function_names[i]);
            unsigned port = 0;
            if(cp0_read_file(path, value, sizeof(value)) && sscanf(value, "%u", &port) == 1) {
                snprintf(gadget.function_devices[i], sizeof(gadget.function_devices[i]), "/dev/ttyGS%u", port);
            }
        }
    }
}

bool cp0_gadget_start(const Cp0GadgetConfig* config) {
    furi_check(config && config->function_count <= CP0_GADGET_MAX_FUNCTIONS);
    if(gadget.active) cp0_gadget_stop();

    if(access(GADGET_ROOT, F_OK) != 0) {
        if(system("timeout 5 /sbin/modprobe libcomposite >/dev/null 2>&1") != 0 || access(GADGET_ROOT, F_OK) != 0) {
            FURI_LOG_E(TAG, "configfs gadget support unavailable (" GADGET_ROOT ")");
            return false;
        }
    }
    if(!gadget_find_udc(gadget.udc, sizeof(gadget.udc))) {
        FURI_LOG_E(TAG, "no USB device controller (is dwc2 in peripheral mode?)");
        return false;
    }

    gadget_remove_tree(); /* leftovers from a crash */
    char value[64];
    bool ok = gadget_mkdir("");
    snprintf(value, sizeof(value), "0x%04x", config->vid);
    ok = ok && gadget_write("idVendor", value);
    snprintf(value, sizeof(value), "0x%04x", config->pid);
    ok = ok && gadget_write("idProduct", value);
    ok = ok && gadget_write("bcdDevice", "0x0100");
    ok = ok && gadget_write("bcdUSB", "0x0200");
    ok = ok && gadget_mkdir("strings/0x409");
    ok = ok && gadget_write("strings/0x409/manufacturer", config->manufacturer ? config->manufacturer : "");
    ok = ok && gadget_write("strings/0x409/product", config->product ? config->product : "");
    ok = ok && gadget_write("strings/0x409/serialnumber", config->serial ? config->serial : "");
    ok = ok && gadget_mkdir("configs/c.1");
    ok = ok && gadget_write("configs/c.1/MaxPower", "100");

    size_t acm = 0, hid = 0;
    gadget.function_count = 0;
    for(size_t i = 0; ok && i < config->function_count; i++) {
        const Cp0GadgetFunction* fn = &config->functions[i];
        char* name = gadget.function_names[i];
        char rel[128];
        if(fn->kind == Cp0GadgetFunctionAcm) {
            snprintf(name, 32, "acm.usb%u", (unsigned)acm++);
            snprintf(rel, sizeof(rel), "functions/%s", name);
            ok = gadget_mkdir(rel);
        } else {
            snprintf(name, 32, "hid.usb%u", (unsigned)hid++);
            snprintf(rel, sizeof(rel), "functions/%s", name);
            ok = gadget_mkdir(rel);
            snprintf(rel, sizeof(rel), "functions/%s/protocol", name);
            snprintf(value, sizeof(value), "%u", fn->protocol);
            ok = ok && gadget_write(rel, value);
            snprintf(rel, sizeof(rel), "functions/%s/subclass", name);
            snprintf(value, sizeof(value), "%u", fn->subclass);
            ok = ok && gadget_write(rel, value);
            snprintf(rel, sizeof(rel), "functions/%s/report_length", name);
            snprintf(value, sizeof(value), "%u", fn->report_length);
            ok = ok && gadget_write(rel, value);
            snprintf(rel, sizeof(rel), "functions/%s/report_desc", name);
            ok = ok && gadget_write_bin(rel, fn->report_desc, fn->report_desc_size);
        }
        if(ok) {
            char target[256], link_path[256];
            snprintf(target, sizeof(target), GADGET_DIR "/functions/%s", name);
            snprintf(link_path, sizeof(link_path), GADGET_DIR "/configs/c.1/f%u", (unsigned)i);
            ok = symlink(target, link_path) == 0;
            if(!ok) FURI_LOG_E(TAG, "link %s: %s", name, strerror(errno));
        }
        gadget.function_count = i + 1;
    }

    if(ok) {
        gadget_take_udc(gadget.udc);
        ok = gadget_write("UDC", gadget.udc);
        if(!ok) gadget_return_udc();
    }
    if(!ok) {
        gadget_remove_tree();
        gadget.function_count = 0;
        return false;
    }
    gadget.active = true;
    gadget_resolve_devices();
    /* device nodes are created by udev asynchronously */
    for(int i = 0; i < 50; i++) {
        bool all = true;
        for(size_t f = 0; f < gadget.function_count; f++) {
            if(!gadget.function_devices[f][0] || access(gadget.function_devices[f], F_OK) != 0) all = false;
        }
        if(all) break;
        cp0_sleep_us(20000);
    }
    FURI_LOG_I(TAG, "gadget %04x:%04x on %s", config->vid, config->pid, gadget.udc);
    return true;
}

void cp0_gadget_stop(void) {
    if(!gadget.active) return;
    gadget_write("UDC", "\n");
    gadget_remove_tree();
    gadget.active = false;
    gadget.function_count = 0;
    gadget_return_udc();
}

bool cp0_gadget_active(void) {
    return gadget.active;
}

bool cp0_gadget_configured(void) {
    if(!gadget.active) return false;
    char path[128], value[32];
    snprintf(path, sizeof(path), "/sys/class/udc/%s/state", gadget.udc);
    return cp0_read_file(path, value, sizeof(value)) && strcmp(value, "configured") == 0;
}

const char* cp0_gadget_function_device(size_t index) {
    if(!gadget.active || index >= gadget.function_count || !gadget.function_devices[index][0])
        return NULL;
    return gadget.function_devices[index];
}
