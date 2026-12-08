/* PocketRF builds every app and plugin into the binary, so ARM .fap/.fal ELF
 * files are never loaded:
 *  - .fap apps: any path reports "target mismatch" and the loader shows its
 *    normal error dialog.
 *  - .fal plugins: a path ending in <appid>.fal is served from the built-in
 *    plugin table (CP0_BUILTIN_PLUGINS), so PluginManager, NFC card parsers
 *    and JS modules keep working unchanged. */
#include <flipper_application/flipper_application.h>
#include <loader/firmware_api/firmware_api.h>
#include <cp0_builtin_plugins.h>
#include <cp0_platform.h>

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define TAG "BuiltinPlugin"

struct FlipperApplication {
    FlipperApplicationManifest manifest;
    const Cp0BuiltinPlugin* plugin;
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
        return ".fap files are not supported, apps are built in";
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
    if(!app->plugin) return FlipperApplicationPreloadStatusTargetMismatch;
    memset(&app->manifest, 0, sizeof(app->manifest));
    snprintf(app->manifest.name, sizeof(app->manifest.name), "%s", app->plugin->appid);
    return FlipperApplicationPreloadStatusSuccess;
}

FlipperApplicationPreloadStatus
    flipper_application_preload_manifest(FlipperApplication* app, const char* path) {
    return flipper_application_preload(app, path);
}

const FlipperApplicationManifest* flipper_application_get_manifest(FlipperApplication* app) {
    return &app->manifest;
}

FlipperApplicationLoadStatus flipper_application_map_to_memory(FlipperApplication* app) {
    return app->plugin ? FlipperApplicationLoadStatusSuccess :
                         FlipperApplicationLoadStatusUnspecifiedError;
}

FuriThread* flipper_application_alloc_thread(FlipperApplication* app, const char* args) {
    UNUSED(app);
    UNUSED(args);
    furi_crash("fap threads are not supported");
}

bool flipper_application_is_plugin(FlipperApplication* app) {
    return app->plugin != NULL;
}

const FlipperAppPluginDescriptor*
    flipper_application_plugin_get_descriptor(FlipperApplication* app) {
    return app->plugin ? app->plugin->entry_point() : NULL;
}

bool flipper_application_load_name_and_icon(
    FuriString* path,
    Storage* storage,
    uint8_t** icon_ptr,
    FuriString* item_name) {
    UNUSED(path);
    UNUSED(storage);
    UNUSED(icon_ptr);
    UNUSED(item_name);
    return false;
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
