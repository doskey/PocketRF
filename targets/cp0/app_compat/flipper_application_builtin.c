/* Flipper app files on PocketRF:
 *  - Firmware apps and their plugins are built into the binary. A path ending
 *    in <appid>.fal is served from the built-in plugin table
 *    (CP0_BUILTIN_PLUGINS), so PluginManager, NFC card parsers and JS modules
 *    keep working unchanged.
 *  - Apps from the app packs are native shared objects with the Flipper's
 *    file names (.fap, .fal): see cp0_native_fap.c. Flipper Zero (ARM) files
 *    report "target mismatch" and the loader shows its normal error dialog. */
#include <flipper_application/flipper_application.h>
#include <loader/firmware_api/firmware_api.h>
#include <cp0_builtin_plugins.h>
#include <cp0_native_fap.h>
#include <cp0_platform.h>
#include <cp0_wifi_board.h>

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define TAG "BuiltinPlugin"

struct FlipperApplication {
    FlipperApplicationManifest manifest;
    const Cp0BuiltinPlugin* plugin;
    Cp0NativeFap native; /* loaded app pack file, when not built in */
};

static const Cp0BuiltinPlugin* builtin_plugin_by_path(const char* path) {
    const char* name = strrchr(path, '/');
    name = name ? name + 1 : path;
    size_t len = strlen(name);
    if(len <= 4 || strcmp(name + len - 4, ".fal") != 0) return NULL;
    len -= 4;
    for(size_t i = 0; i < CP0_BUILTIN_PLUGINS_COUNT; i++) {
        const Cp0BuiltinPlugin* p = &CP0_BUILTIN_PLUGINS[i];
        if(strlen(p->appid) == len && strncmp(p->appid, name, len) == 0) return p;
    }
    return NULL;
}

void cp0_builtin_plugins_install(const char* sd_root) {
    char path[1024];
    for(size_t i = 0; i < CP0_BUILTIN_PLUGINS_COUNT; i++) {
        const Cp0BuiltinPlugin* p = &CP0_BUILTIN_PLUGINS[i];
        snprintf(path, sizeof(path), "%s/apps_data/%s/plugins", sd_root, p->parent);
        cp0_mkdirs(path);
        snprintf(path, sizeof(path), "%s/apps_data/%s/plugins/%s.fal", sd_root, p->parent, p->appid);
        struct stat st;
        if(stat(path, &st) == 0) continue;
        FILE* f = fopen(path, "w");
        if(f) {
            fputs("PocketRF built-in plugin\n", f);
            fclose(f);
        }
    }
}

/* Symbol resolution is done by the static linker; these interfaces exist so
 * that code building a CompositeApiResolver keeps working. */
static bool cp0_no_symbols(const ElfApiInterface* interface, uint32_t hash, Elf32_Addr* address) {
    UNUSED(interface);
    UNUSED(hash);
    UNUSED(address);
    return false;
}

const ElfApiInterface cp0_static_api_interface = {
    .api_version_major = 0,
    .api_version_minor = 0,
    .resolver_callback = cp0_no_symbols,
};

const ElfApiInterface* const firmware_api_interface = &cp0_static_api_interface;

const char* flipper_application_preload_status_to_string(FlipperApplicationPreloadStatus status) {
    switch(status) {
    case FlipperApplicationPreloadStatusSuccess:
        return "Success";
    case FlipperApplicationPreloadStatusInvalidFile:
        return "Not a PocketRF app (Flipper Zero files cannot run here)";
    case FlipperApplicationPreloadStatusNotEnoughMemory:
        return "Not enough memory";
    case FlipperApplicationPreloadStatusInvalidManifest:
        return "Invalid manifest";
    case FlipperApplicationPreloadStatusApiTooOld:
        return "API too old";
    case FlipperApplicationPreloadStatusApiTooNew:
        return "API too new";
    case FlipperApplicationPreloadStatusTargetMismatch:
        return "Hardware target mismatch";
    }
    return "Unknown error";
}

const char* flipper_application_load_status_to_string(FlipperApplicationLoadStatus status) {
    switch(status) {
    case FlipperApplicationLoadStatusSuccess:
        return "Success";
    case FlipperApplicationLoadStatusUnspecifiedError:
        return "Unknown error";
    case FlipperApplicationLoadStatusMissingImports:
        return "Missing imports";
    }
    return "Unknown error";
}

FlipperApplication*
    flipper_application_alloc(Storage* storage, const ElfApiInterface* api_interface) {
    UNUSED(storage);
    UNUSED(api_interface);
    return calloc(1, sizeof(FlipperApplication));
}

void flipper_application_free(FlipperApplication* app) {
    free(app);
}

FlipperApplicationPreloadStatus
    flipper_application_preload(FlipperApplication* app, const char* path) {
    app->plugin = builtin_plugin_by_path(path);
    if(app->plugin) {
        memset(&app->manifest, 0, sizeof(app->manifest));
        snprintf(app->manifest.name, sizeof(app->manifest.name), "%s", app->plugin->appid);
        return FlipperApplicationPreloadStatusSuccess;
    }
    return cp0_native_fap_load(&app->native, path, &app->manifest);
}

FlipperApplicationPreloadStatus
    flipper_application_preload_manifest(FlipperApplication* app, const char* path) {
    app->plugin = builtin_plugin_by_path(path);
    if(app->plugin) {
        memset(&app->manifest, 0, sizeof(app->manifest));
        snprintf(app->manifest.name, sizeof(app->manifest.name), "%s", app->plugin->appid);
        return FlipperApplicationPreloadStatusSuccess;
    }
    return cp0_native_fap_read_manifest(path, &app->manifest);
}

const FlipperApplicationManifest* flipper_application_get_manifest(FlipperApplication* app) {
    return &app->manifest;
}

FlipperApplicationLoadStatus flipper_application_map_to_memory(FlipperApplication* app) {
    if(app->plugin || app->native.handle) return FlipperApplicationLoadStatusSuccess;
    return FlipperApplicationLoadStatusUnspecifiedError;
}

FuriThread* flipper_application_alloc_thread(FlipperApplication* app, const char* args) {
    furi_check(app->native.app_entry);
    /* Select the virtual WiFi board protocol (if any) for this app, so the
     * USART routes to the built-in WiFi while the app runs. */
    cp0_wifi_board_select_by_app(app->manifest.name);
    return furi_thread_alloc_ex(
        app->manifest.name,
        cp0_native_fap_stack_size(&app->manifest),
        app->native.app_entry,
        (void*)args);
}

bool flipper_application_is_plugin(FlipperApplication* app) {
    return app->plugin != NULL || app->native.plugin_entry != NULL;
}

const FlipperAppPluginDescriptor*
    flipper_application_plugin_get_descriptor(FlipperApplication* app) {
    if(app->plugin) return app->plugin->entry_point();
    if(app->native.plugin_entry) return app->native.plugin_entry();
    return NULL;
}

bool flipper_application_load_name_and_icon(
    FuriString* path,
    Storage* storage,
    uint8_t** icon_ptr,
    FuriString* item_name) {
    UNUSED(storage);
    FlipperApplicationManifest manifest;
    char real[1024];
    if(!cp0_native_fap_host_path(furi_string_get_cstr(path), real, sizeof(real))) return false;
    if(cp0_native_fap_read_manifest(real, &manifest) != FlipperApplicationPreloadStatusSuccess) {
        return false;
    }
    if(manifest.has_icon && icon_ptr && *icon_ptr) {
        memcpy(*icon_ptr, manifest.icon, FAP_MANIFEST_MAX_ICON_SIZE);
    }
    furi_string_set(item_name, manifest.name);
    return true;
}

/* JS FFI: firmware API symbols (api_symbols.csv) by name hash, full width. */
typedef struct {
    uint32_t hash;
    const void* address;
} Cp0ApiSymbol;

extern const Cp0ApiSymbol cp0_api_symbols[];
extern const size_t cp0_api_symbols_count;

void* cp0_api_resolve_hash(uint32_t hash) {
    size_t lo = 0, hi = cp0_api_symbols_count;
    while(lo < hi) {
        size_t mid = (lo + hi) / 2;
        if(cp0_api_symbols[mid].hash < hash) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    for(; lo < cp0_api_symbols_count && cp0_api_symbols[lo].hash == hash; lo++) {
        if(cp0_api_symbols[lo].address) return (void*)cp0_api_symbols[lo].address;
    }
    return NULL;
}

/* Built-in apps have no bundled assets to unpack, so nothing to report. */
void flipper_application_set_assets_progress_callback(
    FlipperApplication* app,
    FlipperApplicationAssetsProgress callback,
    void* context) {
    UNUSED(app);
    UNUSED(callback);
    UNUSED(context);
}
