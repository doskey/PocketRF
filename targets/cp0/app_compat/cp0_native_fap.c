/* Loader for app pack apps built as native shared objects. See
 * cp0_native_fap.h for the file format. */
#include <cp0_native_fap.h>
#include <cp0_platform.h>

bool cp0_coil_app(const char* path);
int32_t cp0_coil_app_notice(void* p);

#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TAG "NativeFap"

#ifndef POCKETRF_FAP_ABI
#error "POCKETRF_FAP_ABI must be defined by the build"
#endif
#ifndef POCKETRF_FAP_DIR
#define POCKETRF_FAP_DIR "/usr/lib/pocketrf/fap"
#endif

#if defined(__aarch64__)
#define CP0_ELF_MACHINE EM_AARCH64
#elif defined(__x86_64__)
#define CP0_ELF_MACHINE EM_X86_64
#else
#error "unsupported host"
#endif

char cp0_sd_root[1024];

bool cp0_native_fap_host_path(const char* path, char* out, size_t out_size) {
    if(!path || !path[0]) return false;
    if(strncmp(path, "/ext/", 5) == 0 || strcmp(path, "/ext") == 0) {
        if(!cp0_sd_root[0]) return false;
        snprintf(out, out_size, "%s%s", cp0_sd_root, path + 4);
    } else if(strncmp(path, "/any/", 5) == 0) {
        if(!cp0_sd_root[0]) return false;
        snprintf(out, out_size, "%s%s", cp0_sd_root, path + 4);
    } else {
        snprintf(out, out_size, "%s", path);
    }
    return true;
}

static bool read_at(int fd, off_t offset, void* buf, size_t size) {
    return pread(fd, buf, size, offset) == (ssize_t)size;
}

/* The manifest from the ".fapmeta" section of a native ELF64 file. A 32-bit
 * ARM file (a real Flipper .fap) or any other machine is a target mismatch. */
static FlipperApplicationPreloadStatus
    native_fap_read_meta(const char* host_path, FlipperApplicationManifest* manifest) {
    int fd = open(host_path, O_RDONLY | O_CLOEXEC);
    if(fd < 0) return FlipperApplicationPreloadStatusInvalidFile;
    FlipperApplicationPreloadStatus status = FlipperApplicationPreloadStatusInvalidFile;
    do {
        unsigned char ident[EI_NIDENT];
        if(!read_at(fd, 0, ident, sizeof(ident))) break;
        if(memcmp(ident, ELFMAG, SELFMAG) != 0) break;
        if(ident[EI_CLASS] != ELFCLASS64) {
            status = FlipperApplicationPreloadStatusTargetMismatch;
            break;
        }
        Elf64_Ehdr eh;
        if(!read_at(fd, 0, &eh, sizeof(eh))) break;
        if(eh.e_machine != CP0_ELF_MACHINE || eh.e_type != ET_DYN) {
            status = FlipperApplicationPreloadStatusTargetMismatch;
            break;
        }
        if(eh.e_shentsize != sizeof(Elf64_Shdr) || eh.e_shstrndx >= eh.e_shnum) break;
        Elf64_Shdr strtab;
        if(!read_at(
               fd, eh.e_shoff + (off_t)eh.e_shstrndx * sizeof(Elf64_Shdr), &strtab, sizeof(strtab)))
            break;
        status = FlipperApplicationPreloadStatusInvalidManifest;
        for(unsigned i = 0; i < eh.e_shnum; i++) {
            Elf64_Shdr sh;
            char name[16] = {0};
            if(!read_at(fd, eh.e_shoff + (off_t)i * sizeof(sh), &sh, sizeof(sh))) break;
            if(sh.sh_name >= strtab.sh_size) continue;
            if(!read_at(fd, strtab.sh_offset + sh.sh_name, name, sizeof(name) - 1)) continue;
            if(strcmp(name, ".fapmeta") != 0) continue;
            if(sh.sh_size < sizeof(*manifest)) break;
            if(!read_at(fd, sh.sh_offset, manifest, sizeof(*manifest))) break;
            status = FlipperApplicationPreloadStatusSuccess;
            break;
        }
    } while(0);
    close(fd);
    if(status != FlipperApplicationPreloadStatusSuccess) return status;

    if(manifest->base.manifest_magic != FAP_MANIFEST_MAGIC ||
       manifest->base.manifest_version != FAP_MANIFEST_SUPPORTED_VERSION) {
        return FlipperApplicationPreloadStatusInvalidManifest;
    }
    manifest->name[sizeof(manifest->name) - 1] = '\0';
    if(manifest->base.api_version.major < POCKETRF_API_MAJOR) {
        return FlipperApplicationPreloadStatusApiTooOld;
    }
    if(manifest->base.api_version.major > POCKETRF_API_MAJOR ||
       (manifest->base.api_version.major == POCKETRF_API_MAJOR &&
        manifest->base.api_version.minor > POCKETRF_API_MINOR)) {
        return FlipperApplicationPreloadStatusApiTooNew;
    }
    return FlipperApplicationPreloadStatusSuccess;
}

FlipperApplicationPreloadStatus
    cp0_native_fap_read_manifest(const char* path, FlipperApplicationManifest* manifest) {
    char host[1024];
    memset(manifest, 0, sizeof(*manifest));
    if(!cp0_native_fap_host_path(path, host, sizeof(host))) {
        return FlipperApplicationPreloadStatusInvalidFile;
    }
    return native_fap_read_meta(host, manifest);
}

FlipperApplicationPreloadStatus cp0_native_fap_load(
    Cp0NativeFap* fap,
    const char* path,
    FlipperApplicationManifest* manifest) {
    char host[1024];
    memset(fap, 0, sizeof(*fap));
    memset(manifest, 0, sizeof(*manifest));
    if(!cp0_native_fap_host_path(path, host, sizeof(host))) {
        return FlipperApplicationPreloadStatusInvalidFile;
    }
    FlipperApplicationPreloadStatus status = native_fap_read_meta(host, manifest);
    if(status != FlipperApplicationPreloadStatusSuccess) {
        FURI_LOG_E(TAG, "%s: %d", path, status);
        return status;
    }

    /* Never unloaded: an app can leave a timer or callback behind, and a
     * second start of the same file reuses the loaded copy. */
    void* handle = dlopen(host, RTLD_NOW | RTLD_LOCAL);
    if(!handle) {
        FURI_LOG_E(TAG, "dlopen %s: %s", host, dlerror());
        return FlipperApplicationPreloadStatusInvalidFile;
    }
    const char* abi = dlsym(handle, "pocketrf_fap_abi");
    if(!abi || strcmp(abi, POCKETRF_FAP_ABI) != 0) {
        FURI_LOG_E(
            TAG, "%s built for \"%s\", firmware is \"%s\"", path, abi ? abi : "?", POCKETRF_FAP_ABI);
        return FlipperApplicationPreloadStatusApiTooOld;
    }
    fap->handle = handle;
    fap->app_entry = (FuriThreadCallback)dlsym(handle, "pocketrf_fap_entry");
    fap->plugin_entry = (FlipperApplicationPluginEntryPoint)dlsym(handle, "pocketrf_fal_entry");
    if(fap->app_entry && cp0_coil_app(host)) {
        FURI_LOG_I(TAG, "%s needs the 125 kHz coil: notice instead", path);
        fap->app_entry = cp0_coil_app_notice;
    }
    if(!fap->app_entry && !fap->plugin_entry) {
        FURI_LOG_E(TAG, "%s: no entry point", path);
        fap->handle = NULL;
        return FlipperApplicationPreloadStatusInvalidFile;
    }
    return FlipperApplicationPreloadStatusSuccess;
}

size_t cp0_native_fap_stack_size(const FlipperApplicationManifest* manifest) {
    size_t size = manifest->stack_size ? manifest->stack_size : 2048;
    return size * 2;
}

/* ---- install: link the packaged files into the SD card tree ---- */

static const char* faps_src;
static size_t faps_src_len;
static const char* faps_dest;
static unsigned faps_linked;

static int faps_link_cb(const char* path, const struct stat* st, int flag, struct FTW* ftw) {
    UNUSED(st);
    UNUSED(ftw);
    char dest[1024];
    snprintf(dest, sizeof(dest), "%s%s", faps_dest, path + faps_src_len);
    if(flag == FTW_D) {
        cp0_mkdirs(dest);
        return 0;
    }
    if(flag != FTW_F) return 0;
    struct stat lst;
    if(lstat(dest, &lst) == 0) {
        if(!S_ISLNK(lst.st_mode)) return 0; /* a file of the user's own: keep it */
        char target[1024];
        ssize_t n = readlink(dest, target, sizeof(target) - 1);
        if(n > 0) {
            target[n] = '\0';
            if(strcmp(target, path) == 0) return 0;
        }
        unlink(dest);
    }
    if(symlink(path, dest) == 0) faps_linked++;
    return 0;
}

static int faps_prune_cb(const char* path, const struct stat* st, int flag, struct FTW* ftw) {
    UNUSED(st);
    UNUSED(ftw);
    if(flag != FTW_SL && flag != FTW_SLN) return 0;
    char target[1024];
    ssize_t n = readlink(path, target, sizeof(target) - 1);
    if(n <= 0) return 0;
    target[n] = '\0';
    struct stat tst;
    if(strncmp(target, faps_src, faps_src_len) == 0 && stat(target, &tst) != 0) unlink(path);
    return 0;
}

void cp0_native_faps_install(const char* sd_root) {
    snprintf(cp0_sd_root, sizeof(cp0_sd_root), "%s", sd_root);
    char src[1024];
    const char* env = getenv("POCKETRF_FAP_DIR");
    snprintf(src, sizeof(src), "%s", env && env[0] ? env : POCKETRF_FAP_DIR);
    struct stat st;
    if(stat(src, &st) != 0 || !S_ISDIR(st.st_mode)) {
        /* next to the executable, as in a build tree */
        char exe[900];
        ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
        if(n <= 0) return;
        exe[n] = '\0';
        char* slash = strrchr(exe, '/');
        if(slash) *slash = '\0';
        snprintf(src, sizeof(src), "%s/fap", exe);
        if(stat(src, &st) != 0 || !S_ISDIR(st.st_mode)) return;
    }
    faps_src = src;
    faps_src_len = strlen(src);
    faps_dest = sd_root;
    faps_linked = 0;
    nftw(src, faps_link_cb, 16, FTW_PHYS);
    char dir[1100];
    snprintf(dir, sizeof(dir), "%s/apps", sd_root);
    nftw(dir, faps_prune_cb, 16, FTW_PHYS);
    snprintf(dir, sizeof(dir), "%s/apps_data", sd_root);
    nftw(dir, faps_prune_cb, 16, FTW_PHYS);
    FURI_LOG_I(TAG, "app packs from %s: %u new links", src, faps_linked);
}
