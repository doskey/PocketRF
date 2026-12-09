/* /ext storage backed by a Linux directory instead of FatFS on an SD card.
 * Replaces upstream applications/services/storage/storages/storage_ext.c.
 *
 * Root: $POCKETRF_SD, else <data root>/sd (e.g. ~/.pocketrf/sd). /int is mapped
 * by the upstream storage service to /ext/.int as on the Flipper. */
#include <cp0_native_fap.h>
#include <furi.h>
#include <furi_hal_rtc.h>
#include <cp0_platform.h>
#include <cp0_builtin_plugins.h>

#include <storage/storage.h>
#include <storage/storages/storage_ext.h>
#include <storage/filesystem_api_internal.h>
#include <storage/storage_internal_dirname_i.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define TAG "StorageExt"

typedef struct {
    char root[512];
} PosixData;

typedef struct {
    int fd;
} PosixFile;

typedef struct {
    DIR* dir;
    char path[1024];
} PosixDir;

static FS_Error errno_to_fs(int e) {
    switch(e) {
    case 0:
        return FSE_OK;
    case ENOENT:
    case ENOTDIR:
        return FSE_NOT_EXIST;
    case EEXIST:
        return FSE_EXIST;
    case EACCES:
    case EPERM:
    case EROFS:
    case ENOTEMPTY:
    case EISDIR:
    case EBUSY:
        return FSE_DENIED;
    case ENAMETOOLONG:
    case EINVAL:
        return FSE_INVALID_NAME;
    default:
        return FSE_INTERNAL;
    }
}

/* The Z0 SD card is FAT: names are case-insensitive, and apps rely on it
 * (hangman opens "English.dict" for english.dict). When the exact path does
 * not exist, take each missing component from a case-insensitive match in
 * its directory. Components with no match stay as given (new files). */
static void fold_case(char* out, size_t root_len) {
    struct stat st;
    if(lstat(out, &st) == 0 || errno != ENOENT) return;
    char* p = out + root_len;
    while(*p == '/')
        p++;
    while(*p) {
        char* end = strchr(p, '/');
        char saved = end ? *end : '\0';
        if(end) *end = '\0';
        bool exists = lstat(out, &st) == 0;
        if(!exists) {
            char* slash = p - 1;
            *slash = '\0';
            DIR* dir = opendir(slash == out ? "/" : out);
            *slash = '/';
            bool found = false;
            if(dir) {
                struct dirent* de;
                while((de = readdir(dir))) {
                    if(strlen(de->d_name) == strlen(p) && strcasecmp(de->d_name, p) == 0) {
                        memcpy(p, de->d_name, strlen(p));
                        found = true;
                        break;
                    }
                }
                closedir(dir);
            }
            if(!found) {
                if(end) *end = saved;
                return;
            }
        }
        if(!end) return;
        *end = saved;
        p = end + 1;
    }
}

static void full_path(StorageData* storage, const char* path, char* out, size_t size) {
    PosixData* data = storage->data;
    snprintf(out, size, "%s%s", data->root, path);
    /* FatFS ends a path at the first control character, and apps pass lines
     * read from files with the newline still on (hangman). */
    for(char* c = out; *c; c++) {
        if((unsigned char)*c < 0x20) {
            *c = '\0';
            break;
        }
    }
    fold_case(out, strlen(data->root));
}

static bool set_result(File* file, int e) {
    file->internal_error_id = e;
    file->error_id = errno_to_fs(e);
    return file->error_id == FSE_OK;
}

/******************* File Functions *******************/

static bool storage_ext_file_open(
    void* ctx,
    File* file,
    const char* path,
    FS_AccessMode access_mode,
    FS_OpenMode open_mode) {
    StorageData* storage = ctx;
    char p[1024];
    full_path(storage, path, p, sizeof(p));

    int flags = O_CLOEXEC;
    if((access_mode & FSAM_READ_WRITE) == FSAM_READ_WRITE)
        flags |= O_RDWR;
    else if(access_mode & FSAM_WRITE)
        flags |= O_WRONLY;
    else
        flags |= O_RDONLY;
    if(open_mode & (FSOM_OPEN_ALWAYS | FSOM_OPEN_APPEND)) flags |= O_CREAT;
    if(open_mode & FSOM_CREATE_NEW) flags |= O_CREAT | O_EXCL;
    if(open_mode & FSOM_CREATE_ALWAYS) flags |= O_CREAT | O_TRUNC;

    PosixFile* file_data = malloc(sizeof(PosixFile));
    file_data->fd = -1;
    storage_set_storage_file_data(file, file_data, storage);

    int fd = open(p, flags, 0644);
    if(fd < 0) return set_result(file, errno);
    struct stat st;
    if(fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
        close(fd);
        return set_result(file, ENOENT); /* FatFS: FR_NO_FILE */
    }
    if(open_mode & FSOM_OPEN_APPEND) lseek(fd, 0, SEEK_END);
    file_data->fd = fd;
    return set_result(file, 0);
}

static bool storage_ext_file_close(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    int e = 0;
    if(file_data->fd >= 0 && close(file_data->fd) != 0) e = errno;
    free(file_data);
    storage_set_storage_file_data(file, NULL, storage);
    return set_result(file, e);
}

static uint16_t storage_ext_file_read(void* ctx, File* file, void* buff, uint16_t bytes_to_read) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    size_t done = 0;
    while(done < bytes_to_read) {
        ssize_t n = read(file_data->fd, (uint8_t*)buff + done, bytes_to_read - done);
        if(n < 0 && errno == EINTR) continue;
        if(n < 0) {
            set_result(file, errno);
            return done;
        }
        if(n == 0) break;
        done += n;
    }
    set_result(file, 0);
    return done;
}

static uint16_t
    storage_ext_file_write(void* ctx, File* file, const void* buff, uint16_t bytes_to_write) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    size_t done = 0;
    while(done < bytes_to_write) {
        ssize_t n = write(file_data->fd, (const uint8_t*)buff + done, bytes_to_write - done);
        if(n < 0 && errno == EINTR) continue;
        if(n <= 0) {
            set_result(file, n < 0 ? errno : ENOSPC);
            return done;
        }
        done += n;
    }
    set_result(file, 0);
    return done;
}

static bool storage_ext_file_seek(void* ctx, File* file, uint32_t offset, bool from_start) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    off_t r = lseek(file_data->fd, offset, from_start ? SEEK_SET : SEEK_CUR);
    return set_result(file, r < 0 ? errno : 0);
}

static uint64_t storage_ext_file_tell(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    off_t r = lseek(file_data->fd, 0, SEEK_CUR);
    set_result(file, r < 0 ? errno : 0);
    return r < 0 ? 0 : (uint64_t)r;
}

static bool storage_ext_file_truncate(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    off_t pos = lseek(file_data->fd, 0, SEEK_CUR);
    int r = pos < 0 ? -1 : ftruncate(file_data->fd, pos);
    return set_result(file, r < 0 ? errno : 0);
}

static uint64_t storage_ext_file_size(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    struct stat st;
    if(fstat(file_data->fd, &st) != 0) {
        set_result(file, errno);
        return 0;
    }
    set_result(file, 0);
    return (uint64_t)st.st_size;
}

static bool storage_ext_file_sync(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    return set_result(file, fsync(file_data->fd) != 0 ? errno : 0);
}

static bool storage_ext_file_eof(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixFile* file_data = storage_get_storage_file_data(file, storage);
    struct stat st;
    off_t pos = lseek(file_data->fd, 0, SEEK_CUR);
    if(pos < 0 || fstat(file_data->fd, &st) != 0) {
        set_result(file, errno);
        return true;
    }
    set_result(file, 0);
    return pos >= st.st_size;
}

/******************* Dir Functions *******************/

static bool storage_ext_dir_open(void* ctx, File* file, const char* path) {
    StorageData* storage = ctx;
    PosixDir* dir_data = malloc(sizeof(PosixDir));
    full_path(storage, path, dir_data->path, sizeof(dir_data->path));
    storage_set_storage_file_data(file, dir_data, storage);
    dir_data->dir = opendir(dir_data->path);
    return set_result(file, dir_data->dir ? 0 : errno);
}

static bool storage_ext_dir_close(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixDir* dir_data = storage_get_storage_file_data(file, storage);
    if(dir_data->dir) closedir(dir_data->dir);
    free(dir_data);
    storage_set_storage_file_data(file, NULL, storage);
    return set_result(file, 0);
}

static bool storage_ext_dir_read(
    void* ctx,
    File* file,
    FileInfo* fileinfo,
    char* name,
    uint16_t name_length) {
    StorageData* storage = ctx;
    PosixDir* dir_data = storage_get_storage_file_data(file, storage);
    struct dirent* e;
    do {
        errno = 0;
        e = readdir(dir_data->dir);
    } while(e && (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")));

    if(!e) {
        set_result(file, errno);
        if(file->error_id == FSE_OK) file->error_id = FSE_NOT_EXIST; /* end of directory */
        if(name && name_length) name[0] = '\0';
        return false;
    }

    if(fileinfo) {
        char p[1300];
        struct stat st;
        snprintf(p, sizeof(p), "%s/%s", dir_data->path, e->d_name);
        memset(fileinfo, 0, sizeof(*fileinfo));
        if(stat(p, &st) == 0) {
            fileinfo->size = S_ISDIR(st.st_mode) ? 0 : (uint64_t)st.st_size;
            if(S_ISDIR(st.st_mode)) fileinfo->flags |= FSF_DIRECTORY;
        }
    }
    if(name) snprintf(name, name_length, "%s", e->d_name);
    return set_result(file, 0);
}

static bool storage_ext_dir_rewind(void* ctx, File* file) {
    StorageData* storage = ctx;
    PosixDir* dir_data = storage_get_storage_file_data(file, storage);
    rewinddir(dir_data->dir);
    return set_result(file, 0);
}

/******************* Common FS Functions *******************/

static FS_Error storage_ext_common_stat(void* ctx, const char* path, FileInfo* fileinfo) {
    char p[1024];
    struct stat st;
    full_path(ctx, path, p, sizeof(p));
    if(stat(p, &st) != 0) return errno_to_fs(errno);
    if(fileinfo) {
        memset(fileinfo, 0, sizeof(*fileinfo));
        fileinfo->size = S_ISDIR(st.st_mode) ? 0 : (uint64_t)st.st_size;
        if(S_ISDIR(st.st_mode)) fileinfo->flags |= FSF_DIRECTORY;
    }
    return FSE_OK;
}

static FS_Error storage_ext_common_remove(void* ctx, const char* path) {
    char p[1024];
    full_path(ctx, path, p, sizeof(p));
    if(unlink(p) == 0) return FSE_OK;
    if(errno == EISDIR || errno == EPERM) {
        if(rmdir(p) == 0) return FSE_OK;
    }
    return errno_to_fs(errno);
}

static FS_Error storage_ext_common_mkdir(void* ctx, const char* path) {
    char p[1024];
    full_path(ctx, path, p, sizeof(p));
    return mkdir(p, 0755) == 0 ? FSE_OK : errno_to_fs(errno);
}

static FS_Error storage_ext_common_fs_info(
    void* ctx,
    const char* fs_path,
    uint64_t* total_space,
    uint64_t* free_space) {
    UNUSED(fs_path);
    StorageData* storage = ctx;
    PosixData* data = storage->data;
    struct statvfs vfs;
    if(statvfs(data->root, &vfs) != 0) return errno_to_fs(errno);
    if(total_space) *total_space = (uint64_t)vfs.f_blocks * vfs.f_frsize;
    if(free_space) *free_space = (uint64_t)vfs.f_bavail * vfs.f_frsize;
    return FSE_OK;
}

static bool storage_ext_common_equivalent_path(const char* path1, const char* path2) {
    return strcmp(path1, path2) == 0;
}

static const FS_Api fs_api = {
    .file =
        {
            .open = storage_ext_file_open,
            .close = storage_ext_file_close,
            .read = storage_ext_file_read,
            .write = storage_ext_file_write,
            .seek = storage_ext_file_seek,
            .tell = storage_ext_file_tell,
            .truncate = storage_ext_file_truncate,
            .size = storage_ext_file_size,
            .sync = storage_ext_file_sync,
            .eof = storage_ext_file_eof,
        },
    .dir =
        {
            .open = storage_ext_dir_open,
            .close = storage_ext_dir_close,
            .read = storage_ext_dir_read,
            .rewind = storage_ext_dir_rewind,
        },
    .common =
        {
            .stat = storage_ext_common_stat,
            .mkdir = storage_ext_common_mkdir,
            .remove = storage_ext_common_remove,
            .fs_info = storage_ext_common_fs_info,
            .equivalent_path = storage_ext_common_equivalent_path,
        },
};

/******************* Card management *******************/

static int remove_cb(const char* path, const struct stat* st, int flag, struct FTW* ftw) {
    UNUSED(st);
    UNUSED(flag);
    if(ftw->level == 0) return 0; /* keep the root itself */
    return remove(path);
}

static bool remove_tree_contents(const char* path, bool keep_root) {
    int r = nftw(path, remove_cb, 16, FTW_DEPTH | FTW_PHYS);
    if(r == 0 && !keep_root) r = rmdir(path);
    return r == 0 || errno == ENOENT;
}

FS_Error sd_mount_card(StorageData* storage, bool notify) {
    UNUSED(notify);
    PosixData* data = storage->data;
    if(!cp0_mkdirs(data->root)) {
        storage->status = StorageStatusNotAccessible;
        FURI_LOG_E(TAG, "cannot create %s", data->root);
        storage_data_timestamp(storage);
        return FSE_INTERNAL;
    }
    storage->status = StorageStatusOK;
    if(furi_hal_rtc_is_flag_set(FuriHalRtcFlagStorageFormatInternal)) {
        char p[1024];
        snprintf(p, sizeof(p), "%s/%s", data->root, STORAGE_INTERNAL_DIR_NAME);
        FURI_LOG_I(TAG, "deleting internal storage directory");
        remove_tree_contents(p, false);
        furi_hal_rtc_reset_flag(FuriHalRtcFlagStorageFormatInternal);
    }
    storage_data_timestamp(storage);
    FURI_LOG_I(TAG, "mounted %s", data->root);
    return FSE_OK;
}

FS_Error sd_unmount_card(StorageData* storage) {
    storage->status = StorageStatusNotReady;
    storage_data_timestamp(storage);
    return FSE_OK;
}

FS_Error sd_format_card(StorageData* storage) {
    PosixData* data = storage->data;
    FURI_LOG_W(TAG, "format: erasing %s", data->root);
    bool ok = remove_tree_contents(data->root, true);
    storage->status = StorageStatusOK;
    storage_data_timestamp(storage);
    return ok ? FSE_OK : FSE_INTERNAL;
}

FS_Error sd_card_info(StorageData* storage, SDInfo* sd_info) {
    PosixData* data = storage->data;
    memset(sd_info, 0, sizeof(SDInfo));
    struct statvfs vfs;
    if(statvfs(data->root, &vfs) != 0) return errno_to_fs(errno);
    sd_info->fs_type = FST_UNKNOWN;
    sd_info->kb_total = (uint32_t)((uint64_t)vfs.f_blocks * vfs.f_frsize / 1024);
    sd_info->kb_free = (uint32_t)((uint64_t)vfs.f_bavail * vfs.f_frsize / 1024);
    sd_info->cluster_size = vfs.f_bsize > UINT16_MAX ? UINT16_MAX : vfs.f_bsize;
    sd_info->sector_size = 512;
    snprintf(sd_info->label, sizeof(sd_info->label), "CardputerZero");
    snprintf(sd_info->product_name, sizeof(sd_info->product_name), "LINUX");
    return FSE_OK;
}

/* Resources (the Flipper's resources.tar: app assets, dolphin animations,
 * IR/Sub-GHz databases...) are copied into /ext once, never overwriting the
 * user's files. Source: $POCKETRF_RESOURCES, the installed share directory, or
 * resources/ next to the binary (build tree). */
static const char* resources_dest;
static size_t resources_src_len;
static unsigned resources_copied;

static bool copy_file(const char* from, const char* to) {
    int in = open(from, O_RDONLY | O_CLOEXEC);
    if(in < 0) return false;
    int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if(out < 0) {
        close(in);
        return false;
    }
    char buf[8192];
    ssize_t n;
    bool ok = true;
    while((n = read(in, buf, sizeof(buf))) > 0) {
        if(write(out, buf, n) != n) {
            ok = false;
            break;
        }
    }
    close(in);
    ok = close(out) == 0 && ok && n == 0;
    /* a truncated copy would be skipped as "already installed" forever */
    if(!ok) unlink(to);
    return ok;
}

static int resources_cb(const char* path, const struct stat* st, int flag, struct FTW* ftw) {
    UNUSED(st);
    UNUSED(ftw);
    char dest[1024];
    snprintf(dest, sizeof(dest), "%s%s", resources_dest, path + resources_src_len);
    if(flag == FTW_D) {
        cp0_mkdirs(dest);
    } else if(flag == FTW_F) {
        struct stat existing;
        if(stat(dest, &existing) != 0 && copy_file(path, dest)) resources_copied++;
    }
    return 0;
}

static void storage_ext_install_resources(const char* root) {
    char src[1024] = {0};
    const char* env = getenv("POCKETRF_RESOURCES");
    struct stat st;
    if(env && env[0]) {
        snprintf(src, sizeof(src), "%s", env);
    } else {
#ifdef POCKETRF_RESOURCES_DIR
        snprintf(src, sizeof(src), "%s", POCKETRF_RESOURCES_DIR);
#endif
        if(!src[0] || stat(src, &st) != 0) {
            char exe[900];
            ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
            if(n > 0) {
                exe[n] = '\0';
                char* slash = strrchr(exe, '/');
                if(slash) *slash = '\0';
                snprintf(src, sizeof(src), "%s/resources", exe);
            }
        }
    }
    if(!src[0] || stat(src, &st) != 0 || !S_ISDIR(st.st_mode)) {
        FURI_LOG_W(TAG, "no resources found");
        return;
    }
    resources_dest = root;
    resources_src_len = strlen(src);
    resources_copied = 0;
    FURI_LOG_I(TAG, "checking resources from %s", src);
    uint32_t start = furi_get_tick();
    nftw(src, resources_cb, 16, FTW_PHYS);
    FURI_LOG_I(
        TAG,
        "installed %u resource files in %lu ms",
        resources_copied,
        (unsigned long)(furi_get_tick() - start));
}

void storage_ext_init(StorageData* storage) {
    PosixData* data = malloc(sizeof(PosixData));
    const char* env = getenv("POCKETRF_SD");
    if(env && env[0]) {
        snprintf(data->root, sizeof(data->root), "%s", env);
    } else {
        cp0_data_path(data->root, sizeof(data->root), "sd");
    }
    storage->data = data;
    storage->api.tick = NULL;
    storage->fs_api = &fs_api;
    sd_mount_card(storage, false);
    storage_ext_install_resources(data->root);
    cp0_builtin_plugins_install(data->root);
    cp0_native_faps_install(data->root);
}
